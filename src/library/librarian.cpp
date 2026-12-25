#include "librarian.h"

#include "cue.h"
#include "media.h"
#include "shelver.h"
#include "text.h"
#include "wire.h"

#include <QBuffer>
#include <QCborArray>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QSaveFile>
#include <QSet>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <thread>

#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif

using namespace Qt::StringLiterals;

namespace {

constexpr int kCacheVersion = 1;
constexpr int kCoverSize = 900;

std::mutex outMutex;
std::atomic<int> currentScan{0};

void send(const QCborMap &m)
{
    const QByteArray data = packMessage(m);
    const std::lock_guard lock(outMutex);
    if (std::fwrite(data.constData(), 1, size_t(data.size()), stdout) != size_t(data.size()) || std::fflush(stdout) != 0)
        std::_Exit(0); // nobody is listening any more
}

const QSet<QString> &audioTypes()
{
    static const QSet<QString> set = [] {
        const auto list = QStringLiteral(
            "mp3 mp2 mp1 mpa flac fla ogg oga opus spx m4a m4b m4r aac adts wav wave w64 rf64 bwf aif aiff aifc "
            "ape apl wv tta tak ofr wma asf ac3 eac3 ec3 ac4 dts dtshd dtsma thd truehd mlp dsf dff wsd alac caf au snd ra rm ram mka weba mp4 webm "
            "mpc mp+ mpp shn amr awb gsm voc vqf oma aa3 at3 8svx iff qcp qoa osq rka la bonk caff sf ircam adx hca").split(u' ');
        return QSet<QString>(list.begin(), list.end());
    }();
    return set;
}

bool isSystemFolder(const QString &name)
{
    static const QSet<QString> set{QStringLiteral("$recycle.bin"), QStringLiteral("system volume information"),
                                   QStringLiteral("lost+found"), QStringLiteral("@eadir")};
    return set.contains(name.toLower());
}

struct Walked {
    Folder folder;
    QStringList cuePaths;
};

// Returns false when the root itself cannot be read.
bool walk(const QString &root, const std::function<bool()> &alive, QList<Walked> &out)
{
    static const QSet<QString> pictures{QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"),
                                        QStringLiteral("webp"), QStringLiteral("bmp"), QStringLiteral("gif")};
    const QFileInfo top(root);
    if (!top.isDir() || !top.isReadable())
        return false;
    QSet<QString> seen;
    QStringList stack{root};
    while (!stack.isEmpty() && alive()) {
        const QString path = stack.takeLast();
        const QString real = QFileInfo(path).canonicalFilePath();
        if (real.isEmpty() || seen.contains(real))
            continue; // gone, or a link that loops back
        seen.insert(real);
        Walked w;
        w.folder.path = path;
        const auto entries = QDir(path).entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::NoSort);
        for (const QFileInfo &e : entries) {
            const QString name = e.fileName();
            if (name.startsWith(u'.') || isSystemFolder(name))
                continue;
            const QString full = path.endsWith(u'/') ? path + name : path + u'/' + name;
            if (e.isDir()) {
                stack << full;
                continue;
            }
            const QString type = e.suffix().toLower();
            const bool audio = audioTypes().contains(type);
            if (type == u"cue")
                w.cuePaths << full;
            else if ((audio || pictures.contains(type)) && e.size() > 0) {
                const qint64 mtime = e.lastModified().toMSecsSinceEpoch();
                if (audio)
                    w.folder.files.append({full, mtime, e.size(), {}, {}});
                else
                    w.folder.images.append({full, mtime});
            }
        }
        out.append(std::move(w));
    }
    return true;
}

QCborMap infoToCbor(const MediaInfo &i)
{
    QCborMap tags;
    for (auto it = i.tags.begin(); it != i.tags.end(); ++it)
        tags[it.key()] = it.value();
    return {{u"d"_s, i.duration}, {u"t"_s, tags}};
}

MediaInfo infoFromCbor(const QCborMap &m)
{
    MediaInfo i;
    i.duration = m[u"d"_s].toDouble();
    for (const auto &[k, v] : m[u"t"_s].toMap())
        i.tags.insert(k.toString(), v.toString());
    return i;
}

void scan(int me, const QString &root, const QString &cachePath, const QSet<QString> &bad)
{
    const auto alive = [me] { return currentScan == me; };
    QList<Walked> walked;
    if (!walk(root, alive, walked)) {
        if (alive())
            send({{u"type"_s, u"unreachable"_s}, {u"root"_s, root}});
        return;
    }

    QCborMap old;
    if (QFile f(cachePath); f.open(QIODevice::ReadOnly)) {
        const QCborMap cache = QCborValue::fromCbor(f.readAll()).toMap();
        if (cache[u"version"_s].toInteger() == kCacheVersion && cache[u"root"_s].toString() == root)
            old = cache[u"files"_s].toMap();
    }
    QHash<QString, QCborMap> known;
    for (const auto &[k, v] : old)
        known.insert(k.toString(), v.toMap());

    QCborMap files; // what the next cache will hold
    struct Todo { qsizetype folder, file; };
    QList<Todo> todo;
    QSet<const AudioFile *> readable;
    const auto attachCue = [](AudioFile &f) {
        const QString text = f.info.tags.value(QStringLiteral("cuesheet"));
        if (text.isEmpty())
            return;
        CueSheet c = parseCue(text);
        if (c.tracks.size() > 1)
            f.cue = std::move(c);
    };
    for (qsizetype d = 0; d < walked.size(); ++d) {
        for (const QString &p : walked[d].cuePaths)
            if (QFile f(p); f.size() < 4'000'000 && f.open(QIODevice::ReadOnly))
                if (CueSheet c = parseCue(decodeFile(f.readAll())); !c.tracks.isEmpty())
                    walked[d].folder.cues.append(std::move(c));
        auto &list = walked[d].folder.files;
        for (qsizetype i = 0; i < list.size(); ++i) {
            AudioFile &f = list[i];
            const auto o = known.constFind(f.path);
            if (o == known.constEnd() || (*o)[u"m"_s].toInteger() != f.mtime || (*o)[u"s"_s].toInteger() != f.size) {
                todo.append({d, i});
                continue;
            }
            files[f.path] = *o;
            if ((*o)[u"i"_s].isMap()) {
                f.info = infoFromCbor((*o)[u"i"_s].toMap());
                attachCue(f);
                readable.insert(&f);
            }
        }
    }

    qsizetype done = 0;
    const auto publish = [&](bool last) {
        QList<Folder> ready;
        ready.reserve(walked.size());
        for (const Walked &w : walked) {
            Folder d{w.folder.path, {}, w.folder.images, w.folder.cues};
            for (const AudioFile &f : w.folder.files)
                if (readable.contains(&f))
                    d.files.append(f);
            ready.append(std::move(d));
        }
        QCborArray albums;
        for (const Album &a : buildAlbums(ready, root))
            albums.append(a.toCbor());
        send({{u"type"_s, u"albums"_s}, {u"root"_s, root}, {u"albums"_s, albums}, {u"done"_s, last}, {u"left"_s, last ? 0 : todo.size() - done}});
    };
    const auto save = [&] {
        QSaveFile f(cachePath);
        if (!f.open(QIODevice::WriteOnly))
            return;
        f.write(QCborMap{{u"version"_s, kCacheVersion}, {u"root"_s, root}, {u"files"_s, files}}.toCborValue().toCbor());
        f.commit();
    };

    QElapsedTimer shown, saved;
    shown.start();
    saved.start();
    double gap = 700;
    if (!todo.isEmpty() && !readable.isEmpty())
        publish(false);
    for (const Todo &t : todo) {
        if (!alive())
            return;
        AudioFile &f = walked[t.folder].folder.files[t.file];
        ProbeResult r = ProbeResult::NotMusic;
        if (!bad.contains(f.path)) {
            send({{u"type"_s, u"probing"_s}, {u"path"_s, f.path}});
            r = probeMedia(f.path, f.info);
        }
        ++done;
        if (r == ProbeResult::Ok) {
            attachCue(f);
            readable.insert(&f);
        }
        if (r != ProbeResult::DiskError) // a drive that hiccuped gets another chance next time
            files[f.path] = QCborMap{{u"m"_s, f.mtime}, {u"s"_s, f.size}, {u"i"_s, r == ProbeResult::Ok ? QCborValue(infoToCbor(f.info)) : QCborValue(nullptr)}};
        if (shown.elapsed() > gap && done < todo.size()) {
            publish(false);
            shown.restart();
            gap = std::min(gap * 1.5, 8000.0);
        }
        if (saved.elapsed() > 20000) {
            save();
            saved.restart();
        }
    }
    send({{u"type"_s, u"probing"_s}, {u"path"_s, QString()}});
    if (!alive())
        return;
    if (!todo.isEmpty() || files.size() != old.size())
        save();
    publish(true);
}

QImage readPicture(QIODevice *device)
{
    QImageReader reader(device);
    reader.setAutoTransform(true);
    reader.setDecideFormatFromContent(true);
    const QSize size = reader.size();
    if (size.isValid() && qMin(size.width(), size.height()) < 40)
        return {};
    // JPEG can shrink while decoding: a 6000-pixel scan costs a fraction of the memory.
    if (size.isValid() && qMax(size.width(), size.height()) > kCoverSize * 2)
        reader.setScaledSize(size.scaled(kCoverSize * 2, kCoverSize * 2, Qt::KeepAspectRatio));
    QImage image = reader.read();
    if (image.isNull() || qMin(image.width(), image.height()) < 40)
        return {};
    if (qMax(image.width(), image.height()) > kCoverSize)
        image = image.scaled(kCoverSize, kCoverSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return image.convertToFormat(QImage::Format_RGB32);
}

bool makeCover(const QCborMap &m)
{
    QImage image;
    if (const QString path = m[u"image"_s].toString(); !path.isEmpty())
        if (QFile f(path); f.size() < 80'000'000 && f.open(QIODevice::ReadOnly))
            image = readPicture(&f);
    QSet<QString> tried;
    for (const auto &v : m[u"paths"_s].toArray()) {
        if (!image.isNull())
            break;
        const QString path = v.toString();
        if (tried.contains(path))
            continue;
        tried.insert(path);
        QByteArray data = embeddedCover(path);
        QBuffer buffer(&data);
        if (!data.isEmpty() && buffer.open(QIODevice::ReadOnly))
            image = readPicture(&buffer);
    }
    if (image.isNull())
        return false;
    QSaveFile out(m[u"out"_s].toString());
    return out.open(QIODevice::WriteOnly) && image.save(&out, "JPG", 92) && out.commit();
}

bool readExactly(char *to, size_t n) { return std::fread(to, 1, n, stdin) == n; }

} // namespace

int runLibrarian()
{
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    QImageReader::setAllocationLimit(512);
    char head[4];
    while (readExactly(head, 4)) {
        QByteArray body(qFromLittleEndian<quint32>(head), Qt::Uninitialized);
        if (!readExactly(body.data(), size_t(body.size())))
            break;
        const QCborMap m = QCborValue::fromCbor(body).toMap();
        const QString type = m[u"type"_s].toString();
        if (type == u"scan") {
            QSet<QString> bad;
            for (const auto &v : m[u"bad"_s].toArray())
                bad.insert(v.toString());
            // The previous scan notices that it is no longer current and ends by itself.
            std::thread(scan, ++currentScan, m[u"root"_s].toString(), m[u"cache"_s].toString(), bad).detach();
        } else if (type == u"cover") {
            send({{u"type"_s, u"cover"_s}, {u"art"_s, m[u"art"_s]}, {u"ok"_s, makeCover(m)}});
        }
    }
    std::_Exit(0); // the jukebox has closed the pipe
}

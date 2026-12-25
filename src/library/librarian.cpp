#include "librarian.h"

#include "cue.h"
#include "folderwatch.h"
#include "media.h"
#include "paths.h"
#include "shelver.h"
#include "text.h"
#include "wire.h"

#include <QBuffer>
#include <QCborArray>
#include <QCborStreamWriter>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QSaveFile>
#include <QSet>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

#if defined(Q_OS_WIN)
#include <fcntl.h>
#include <io.h>
#elif !defined(Q_OS_MACOS)
#include <dirent.h>
#include <sys/stat.h>
#endif

using namespace Qt::StringLiterals;

namespace {

constexpr int kCacheVersion = 2;
constexpr int kMaxStrikes = 3; // a file that stopped the librarian so many times is not tried again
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

// Hidden files are no music, but "...And Justice for All" and ".5: The Gray Chapter" are.
bool isHidden(const QString &name)
{
    return name.startsWith(u'.') && !(name.size() > 1 && (name[1] == u'.' || name[1] == u' ' || name[1].isDigit()));
}

struct Entry {
    QString name;
    bool isDir = false;
    qint64 size = 0, mtime = 0;
};

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)

QList<Entry> listFolder(const QString &path)
{
    auto filter = QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot;
#ifdef Q_OS_MACOS
    filter |= QDir::Hidden; // a dot in front hides a file there
#endif
    QList<Entry> out;
    for (const QFileInfo &e : QDir(path).entryInfoList(filter, QDir::NoSort))
        out.append({e.fileName(), e.isDir(), e.size(), e.lastModified().toMSecsSinceEpoch()});
    return out;
}

QString identityOf(const QString &path) { return QFileInfo(path).canonicalFilePath(); }

#else

// Straight from the system: Qt cannot see names that are not valid UTF-8.
QList<Entry> listFolder(const QString &path)
{
    QList<Entry> out;
    DIR *dir = ::opendir(nativePath(path).constData());
    if (!dir)
        return out;
    while (const dirent *e = ::readdir(dir)) {
        struct stat s;
        if (!std::strcmp(e->d_name, ".") || !std::strcmp(e->d_name, "..") || ::fstatat(::dirfd(dir), e->d_name, &s, 0) != 0)
            continue;
        if (S_ISDIR(s.st_mode) || S_ISREG(s.st_mode))
            out.append({nameFromBytes(e->d_name), S_ISDIR(s.st_mode), qint64(s.st_size), qint64(s.st_mtim.tv_sec) * 1000 + s.st_mtim.tv_nsec / 1'000'000});
    }
    ::closedir(dir);
    return out;
}

QString identityOf(const QString &path)
{
    struct stat s;
    return ::stat(nativePath(path).constData(), &s) == 0 ? u"%1:%2"_s.arg(quint64(s.st_dev)).arg(quint64(s.st_ino)) : QString();
}

#endif

struct Walked {
    Folder folder;
    QStringList cuePaths;
};

// Returns false when the root itself cannot be read.
bool walk(const QString &root, const std::function<bool()> &alive, FolderWatch &watch, QList<Walked> &out)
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
        const QString id = identityOf(path);
        if (id.isEmpty() || seen.contains(id))
            continue; // gone, or a link that loops back
        seen.insert(id);
        watch.add(nativePath(path)); // before reading it, so that nothing slips through in between
        Walked w;
        w.folder.path = path;
        for (const Entry &e : listFolder(path)) {
            if (isHidden(e.name) || isSystemFolder(e.name))
                continue;
            const QString full = path.endsWith(u'/') ? path + e.name : path + u'/' + e.name;
            if (e.isDir) {
                stack << full;
                continue;
            }
            const QString type = e.name.section(u'.', -1).toLower();
            const bool audio = audioTypes().contains(type);
            if (type == u"cue")
                w.cuePaths << full;
            else if (audio && e.size > 0)
                w.folder.files.append({full, e.mtime, e.size, {}, {}});
            else if (pictures.contains(type) && e.size > 0)
                w.folder.images.append({full, e.mtime});
        }
        out.append(std::move(w));
    }
    return true;
}

// One watch serves all scans of the same folder.
std::shared_ptr<FolderWatch> watchOf(const QString &root)
{
    static std::mutex mutex;
    static QString watched;
    static std::shared_ptr<FolderWatch> watch;
    {
        const std::lock_guard lock(mutex);
        if (watch && watched == root && watch->reliable())
            return watch;
    }
    // Outside the lock, since a dead drive may keep us here for long. Copying a record makes a
    // great many changes. The jukebox waits a while after each message, so one in half a second
    // is enough.
    auto fresh = std::make_shared<FolderWatch>(root, [root, last = std::chrono::steady_clock::time_point()]() mutable {
        const auto now = std::chrono::steady_clock::now();
        if (now - last < std::chrono::milliseconds(500))
            return;
        last = now;
        send({{u"type"_s, u"changed"_s}, {u"root"_s, root}});
    });
    const std::lock_guard lock(mutex);
    watched = root;
    watch = fresh;
    return fresh;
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

// `bad` are the files that stopped the librarian during this pass, `failed` is the latest of them.
// `anew` gives another chance to everything that could not be read before.
void scan(int me, const QString &root, const QString &cachePath, const QSet<QString> &bad, const QString &failed, bool anew)
{
    const auto alive = [me] { return currentScan == me; };
    QList<Walked> walked;
    const auto watch = watchOf(root);
    if (!walk(root, alive, *watch, walked)) {
        if (alive())
            send({{u"type"_s, u"unreachable"_s}, {u"root"_s, root}});
        return;
    }

    // Thousands of files are looked up here, and QCborMap would search through all of them each time.
    QHash<QString, QCborMap> known, files; // the previous cache and the next one
    if (QFile f(cachePath); f.open(QIODevice::ReadOnly)) {
        const QCborMap cache = QCborValue::fromCbor(f.readAll()).toMap();
        if (cache[u"version"_s].toInteger() == kCacheVersion && cache[u"root"_s].toString() == root)
            for (const auto &[k, v] : cache[u"files"_s].toMap())
                known.insert(k.toString(), v.toMap());
    }
    // An empty folder is often a drive that is not mounted. What is known about it will be needed again.
    const bool vanished = !known.isEmpty() && std::all_of(walked.cbegin(), walked.cend(), [](const Walked &w) { return w.folder.files.isEmpty(); });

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
            if (QFile f; openForReading(f, p) && f.size() < 4'000'000)
                if (CueSheet c = parseCue(decodeFile(f.readAll())); !c.tracks.isEmpty())
                    walked[d].folder.cues.append(std::move(c));
        auto &list = walked[d].folder.files;
        for (qsizetype i = 0; i < list.size(); ++i) {
            AudioFile &f = list[i];
            const auto o = known.constFind(f.path);
            const bool same = o != known.constEnd() && (*o)[u"m"_s].toInteger() == f.mtime && (*o)[u"s"_s].toInteger() == f.size;
            // A drive that fell asleep looks like a broken file, so nobody is banned after one failure.
            const auto strikes = same ? (*o)[u"x"_s].toInteger() : 0;
            if (!same || (strikes > 0 && strikes < kMaxStrikes) || (anew && (*o)[u"i"_s].isNull())) {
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
    bool retry = false; // some files deserve another chance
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
        send({{u"type"_s, u"albums"_s}, {u"root"_s, root}, {u"albums"_s, albums}, {u"done"_s, last}, {u"left"_s, last ? 0 : todo.size() - done},
              {u"watched"_s, watch->reliable()}, {u"retry"_s, retry}});
    };
    const auto save = [&] {
        QSaveFile f(cachePath);
        if (!f.open(QIODevice::WriteOnly))
            return;
        QCborStreamWriter w(&f);
        w.startMap(3);
        w.append(u"version"_s);
        w.append(kCacheVersion);
        w.append(u"root"_s);
        w.append(root);
        w.append(u"files"_s);
        w.startMap(quint64(files.size()));
        for (auto it = files.cbegin(); it != files.cend(); ++it) {
            w.append(it.key());
            it->toCborValue().toCbor(w);
        }
        w.endMap();
        w.endMap();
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
        if (bad.contains(f.path)) {
            const auto o = known.constFind(f.path);
            const bool same = o != known.constEnd() && (*o)[u"m"_s].toInteger() == f.mtime && (*o)[u"s"_s].toInteger() == f.size;
            const auto strikes = std::max<qint64>(1, (same ? (*o)[u"x"_s].toInteger() : 0) + (f.path == failed));
            files[f.path] = QCborMap{{u"m"_s, f.mtime}, {u"s"_s, f.size}, {u"i"_s, nullptr}, {u"x"_s, strikes}};
            retry |= strikes < kMaxStrikes;
            ++done;
            continue;
        }
        send({{u"type"_s, u"probing"_s}, {u"path"_s, f.path}});
        const ProbeResult r = probeMedia(f.path, f.info);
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
    if (!vanished && (!todo.isEmpty() || files.size() != known.size()))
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
        if (QFile f; openForReading(f, path) && f.size() < 80'000'000)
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
            std::thread(scan, ++currentScan, m[u"root"_s].toString(), m[u"cache"_s].toString(), bad, m[u"failed"_s].toString(), m[u"anew"_s].toBool()).detach();
        } else if (type == u"cover") {
            send({{u"type"_s, u"cover"_s}, {u"art"_s, m[u"art"_s]}, {u"ok"_s, makeCover(m)}});
        }
    }
    std::_Exit(0); // the jukebox has closed the pipe
}

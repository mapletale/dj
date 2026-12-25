#include "librarianclient.h"

#include "../system/log.h"
#include "wire.h"

#include <QCborArray>
#include <QCoreApplication>
#include <QDir>

using namespace Qt::StringLiterals;

namespace {
constexpr int kStepMs = 2500;
constexpr int kProbeSteps = 10; // 25 seconds
constexpr int kCoverSteps = 6;  // 15 seconds
constexpr int kRescanMs = 15 * 60 * 1000;
constexpr int kSecondChanceMs = 60 * 1000; // a drive has woken up by then
constexpr int kWatchedRescanMs = 6 * 60 * 60 * 1000; // the system tells about changes, this is only to be sure
constexpr int kCalmMs = 4000;        // files are still being copied
constexpr int kLongestCopyMs = 60'000; // but show a part of them at last
} // namespace

LibrarianClient::LibrarianClient(const QString &home, QObject *parent) : QObject(parent), m_home(home)
{
    QDir(home).mkpath(QStringLiteral("covers"));
    m_rescan.setSingleShot(true);
    connect(&m_rescan, &QTimer::timeout, this, &LibrarianClient::scan);
    m_changed.setSingleShot(true);
    connect(&m_changed, &QTimer::timeout, this, [this] {
        scan();
        m_byChange = true;
    });
    m_calm = kCalmMs;
    connect(&m_watch, &QTimer::timeout, this, &LibrarianClient::watch);
    m_unpacker.setMaxThreadCount(1); // keeps the lists in order
    m_watch.start(kStepMs);
    start(m_catalogue);
    start(m_covers);
}

LibrarianClient::~LibrarianClient()
{
    m_closing = true;
    for (Worker *w : {&m_catalogue, &m_covers}) {
        if (!w->process)
            continue;
        w->process->disconnect(this);
        w->process->kill(); // it only reads, and its cache file is written atomically
        w->process->waitForFinished(500);
    }
}

void LibrarianClient::start(Worker &w)
{
    auto *p = new QProcess(this);
    w.process = p;
    w.buffer.clear();
    p->setProcessChannelMode(QProcess::SeparateChannels);
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p, &w] {
        if (p != w.process)
            return;
        w.buffer += p->readAllStandardOutput();
        while (w.buffer.size() >= 4) {
            const auto n = qFromLittleEndian<quint32>(w.buffer.constData());
            if (quint32(w.buffer.size()) < n + 4)
                break;
            const QByteArray body = w.buffer.mid(4, n);
            w.buffer.remove(0, n + 4);
            receive(w, body);
        }
    });
    connect(p, &QProcess::finished, this, [this, p, &w] { if (p == w.process) ended(w); });
    connect(p, &QProcess::errorOccurred, this, [this, p, &w](QProcess::ProcessError e) {
        if (p == w.process && e == QProcess::FailedToStart)
            ended(w);
    });
    p->start(QCoreApplication::applicationFilePath(), {QStringLiteral("--librarian")});
}

void LibrarianClient::ended(Worker &w)
{
    if (m_closing)
        return;
    w.process->deleteLater();
    w.process = nullptr;
    int pause = 200;
    if (&w == &m_catalogue && !m_probing.isEmpty()) {
        logLine(QStringLiteral("librarian stopped at %1, the file will be tried later").arg(m_probing));
        m_bad.insert(m_probing);
        m_failed = m_probing;
        m_probing.clear();
        w.crashes = 0;
    } else {
        logLine(QStringLiteral("librarian stopped"));
        pause = 200 << qMin(++w.crashes, 8);
    }
    if (&w == &m_covers) {
        const auto waiting = std::exchange(m_waiting, {});
        for (const auto &[done, since] : waiting)
            done({});
    }
    QTimer::singleShot(pause, this, [this, &w] {
        start(w);
        if (&w == &m_catalogue)
            scan();
    });
}

void LibrarianClient::setRoot(const QString &root)
{
    m_root = root;
    ++m_generation;
    m_bad.clear();
    m_failed.clear();
    m_retried = false;
    m_calm = kCalmMs;
    m_lastList = 0;
    scan();
}

void LibrarianClient::rescan()
{
    m_calm = kCalmMs;
    if (m_scanning) { // let it finish first, a big library takes a while
        m_anewNext = true;
        return;
    }
    m_anew = true;
    scan();
}

void LibrarianClient::scan()
{
    m_rescan.stop();
    m_changed.stop();
    m_sinceChange.invalidate();
    m_scanning = m_again = m_byChange = false;
    if (m_root.isEmpty() || !m_catalogue.process)
        return;
    QCborArray bad;
    for (const QString &p : std::as_const(m_bad))
        bad.append(p);
    m_catalogue.process->write(packMessage({{u"type"_s, u"scan"_s}, {u"root"_s, m_root}, {u"cache"_s, m_home + u"/library.cbor"_s}, {u"bad"_s, bad}, {u"failed"_s, std::exchange(m_failed, {})}, {u"anew"_s, m_anew}}));
    m_scanning = true;
}

// Something is new in the folder. Wait until it is quiet there, then look.
void LibrarianClient::changed()
{
    if (m_scanning) {
        m_again = true;
        return;
    }
    if (!m_sinceChange.isValid())
        m_sinceChange.start();
    const int most = qMax(m_calm, kLongestCopyMs);
    m_changed.start(qBound(0, int(most - m_sinceChange.elapsed()), m_calm));
}

void LibrarianClient::scanned(size_t list, bool empty, bool watched, bool retry)
{
    m_scanning = false;
    m_bad.clear(); // they get another chance next time
    // Some other program may write into this folder all day. Look at that less and less often.
    m_calm = m_byChange && list == m_lastList ? qMin(m_calm * 2, kRescanMs) : kCalmMs;
    m_lastList = list;
    // An empty folder is often a drive that is not mounted yet.
    const bool soon = retry && !m_retried;
    m_retried = retry;
    m_rescan.start(empty ? 10'000 : soon ? kSecondChanceMs : watched && !retry ? kWatchedRescanMs : kRescanMs);
    m_anew = std::exchange(m_anewNext, false);
    if (m_anew)
        scan();
    else if (m_again)
        changed();
}

void LibrarianClient::requestCover(const Album &album, std::function<void(QString)> done)
{
    const QString file = m_home + u"/covers/"_s + album.art + u".jpg"_s;
    if (QFile::exists(file)) {
        done(file);
        return;
    }
    if (!m_covers.process || m_waiting.contains(album.art)) {
        done({});
        return;
    }
    QCborArray paths;
    for (const Track &t : album.tracks.first(qMin<qsizetype>(3, album.tracks.size())))
        paths.append(t.path);
    m_waiting.insert(album.art, {std::move(done), 0});
    m_covers.process->write(packMessage({{u"type"_s, u"cover"_s}, {u"art"_s, album.art}, {u"image"_s, album.image}, {u"paths"_s, paths}, {u"out"_s, file}}));
}

void LibrarianClient::receive(Worker &w, const QByteArray &body)
{
    // Lists of a big library take a while to unpack. Tiny messages are handled right here.
    if (body.size() > 20'000) {
        m_unpacker.start([this, body, root = m_root, generation = m_generation] {
            const QCborMap m = QCborValue::fromCbor(body).toMap();
            if (m[u"root"_s].toString() != root)
                return;
            QList<Album> albums;
            for (const auto &v : m[u"albums"_s].toArray())
                albums.append(Album::fromCbor(v.toMap()));
            const bool done = m[u"done"_s].toBool();
            const int left = int(m[u"left"_s].toInteger());
            const bool watched = m[u"watched"_s].toBool(), retry = m[u"retry"_s].toBool();
            QMetaObject::invokeMethod(this, [this, albums, done, left, generation, watched, retry, list = qHash(body)] {
                if (generation != m_generation)
                    return;
                if (done)
                    scanned(list, false, watched, retry);
                emit albumsReady(albums, done, left);
            });
        });
        return;
    }
    const QCborMap m = QCborValue::fromCbor(body).toMap();
    const QString type = m[u"type"_s].toString();
    w.crashes = 0;
    if (type == u"probing") {
        m_probing = m[u"path"_s].toString();
        m_probingSteps = 0;
    } else if (type == u"albums" && m[u"root"_s].toString() == m_root) {
        QList<Album> albums;
        for (const auto &v : m[u"albums"_s].toArray())
            albums.append(Album::fromCbor(v.toMap()));
        const bool done = m[u"done"_s].toBool();
        if (done)
            scanned(qHash(body), albums.isEmpty(), m[u"watched"_s].toBool(), m[u"retry"_s].toBool());
        emit albumsReady(albums, done, int(m[u"left"_s].toInteger()));
    } else if (type == u"unreachable" && m[u"root"_s].toString() == m_root) {
        logLine(QStringLiteral("music folder is out of reach"));
        m_scanning = false;
        scanSoon(5000);
        emit unreachable();
    } else if (type == u"changed" && m[u"root"_s].toString() == m_root) {
        changed();
    } else if (type == u"cover") {
        const QString art = m[u"art"_s].toString();
        const auto done = m_waiting.take(art).first;
        if (done)
            done(m[u"ok"_s].toBool() ? m_home + u"/covers/"_s + art + u".jpg"_s : QString());
    }
}

void LibrarianClient::watch()
{
    if (!m_probing.isEmpty() && ++m_probingSteps > kProbeSteps && m_catalogue.process) {
        logLine(QStringLiteral("stuck on %1").arg(m_probing));
        m_probingSteps = 0;
        m_catalogue.process->kill();
    }
    bool stuck = false;
    for (auto &[done, steps] : m_waiting)
        stuck |= ++steps > kCoverSteps;
    if (stuck && m_covers.process)
        m_covers.process->kill(); // everybody who waits gets a drawn sleeve instead
}

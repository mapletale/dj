#include "librarianclient.h"

#include "../system/log.h"
#include "wire.h"

#include <QCborArray>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>

using namespace Qt::StringLiterals;

namespace {
constexpr int kProbeLimitMs = 25'000;
constexpr int kCoverLimitMs = 15'000;
constexpr int kRescanMs = 15 * 60 * 1000;
qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }
} // namespace

LibrarianClient::LibrarianClient(const QString &home, QObject *parent) : QObject(parent), m_home(home)
{
    QDir(home).mkpath(QStringLiteral("covers"));
    m_rescan.setSingleShot(true);
    connect(&m_rescan, &QTimer::timeout, this, &LibrarianClient::scan);
    connect(&m_watch, &QTimer::timeout, this, &LibrarianClient::watch);
    m_unpacker.setMaxThreadCount(1); // keeps the lists in order
    m_watch.start(2500);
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
        logLine(QStringLiteral("librarian stopped at %1, the file will be skipped").arg(m_probing));
        m_bad.insert(m_probing);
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
    scan();
}

void LibrarianClient::scan()
{
    m_rescan.stop();
    if (m_root.isEmpty() || !m_catalogue.process)
        return;
    QCborArray bad;
    for (const QString &p : std::as_const(m_bad))
        bad.append(p);
    m_catalogue.process->write(packMessage({{u"type"_s, u"scan"_s}, {u"root"_s, m_root}, {u"cache"_s, m_home + u"/library.cbor"_s}, {u"bad"_s, bad}}));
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
    m_waiting.insert(album.art, {std::move(done), now()});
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
            QMetaObject::invokeMethod(this, [this, albums, done, left, generation] {
                if (generation != m_generation)
                    return;
                if (done)
                    scanSoon(kRescanMs);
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
        m_probingSince = now();
    } else if (type == u"albums" && m[u"root"_s].toString() == m_root) {
        QList<Album> albums;
        for (const auto &v : m[u"albums"_s].toArray())
            albums.append(Album::fromCbor(v.toMap()));
        const bool done = m[u"done"_s].toBool();
        if (done) // an empty folder is often a drive that is not mounted yet
            scanSoon(albums.isEmpty() ? 10'000 : kRescanMs);
        emit albumsReady(albums, done, int(m[u"left"_s].toInteger()));
    } else if (type == u"unreachable" && m[u"root"_s].toString() == m_root) {
        logLine(QStringLiteral("music folder is out of reach"));
        scanSoon(5000);
        emit unreachable();
    } else if (type == u"cover") {
        const QString art = m[u"art"_s].toString();
        const auto done = m_waiting.take(art).first;
        if (done)
            done(m[u"ok"_s].toBool() ? m_home + u"/covers/"_s + art + u".jpg"_s : QString());
    }
}

void LibrarianClient::watch()
{
    if (!m_probing.isEmpty() && now() - m_probingSince > kProbeLimitMs && m_catalogue.process) {
        logLine(QStringLiteral("stuck on %1").arg(m_probing));
        m_catalogue.process->kill();
    }
    for (const auto &[done, since] : std::as_const(m_waiting)) {
        if (now() - since > kCoverLimitMs && m_covers.process) {
            m_covers.process->kill(); // everybody who waits gets a drawn sleeve instead
            break;
        }
    }
}

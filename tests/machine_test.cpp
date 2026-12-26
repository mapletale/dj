// The whole jukebox without a screen: real music files, the real librarian and player, and a
// picture painted into memory. It is driven the way a person does it, with keys and the mouse.
//
// To look at the pictures, name a folder for them:
//   JUKEBOX_PICTURES=/tmp/pictures ./machine-test
// JUKEBOX_MUSIC=/path uses other music, JUKEBOX_SIZES="800x600 1920x1080@2" other sizes,
// JUKEBOX_SEED=7 other random hands,
// JUKEBOX_SIZES=all every shape of screen we could think of (this takes a few minutes).

#include "../src/app.h"
#include "../src/library/paths.h"
#include "../src/library/wire.h"
#include "../src/system/log.h"
#include "../src/system/settings.h"
#include "../src/ui/canvas.h"
#include "../src/ui/machine.h"
#include "../src/ui/plate.h"
#include "../src/ui/words.h"

#include <QApplication>
#include <QCborArray>
#include <QDir>
#include <QFile>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QOpenGLPaintDevice>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>
#include <QWindow>
#include <QtEndian>
#include <clocale>
#include <cmath>
#include <cstdio>

using namespace Qt::StringLiterals;

namespace {

struct Size {
    double w, h, dpr = 1; // in logical pixels, as the window sees them
    QString name() const { return u"%1x%2%3"_s.arg(w).arg(h).arg(dpr == 1 ? QString() : u"@%1"_s.arg(dpr)); }
};

QList<Size> sizes()
{
    if (const QString s = qEnvironmentVariable("JUKEBOX_SIZES"); s.isEmpty()) {
        return {{800, 600}, {1920, 1080}, {3440, 1440}, {1080, 1920}, {1000, 1000}, {1536, 864, 1.25}};
    } else if (s != u"all") {
        QList<Size> out;
        for (const QString &one : s.split(u' ', Qt::SkipEmptyParts))
            out.append({one.section(u'x', 0, 0).toDouble(), one.section(u'x', 1).section(u'@', 0, 0).toDouble(), one.contains(u'@') ? one.section(u'@', 1).toDouble() : 1});
        return out;
    }
    return {{640, 480}, {800, 600}, {1024, 600}, {1024, 768}, {1280, 720}, {1280, 1024}, {1366, 768}, {1920, 1080}, {1920, 1200}, {2560, 1080}, {3440, 1440}, {3840, 2160}, {5120, 1440},
            {600, 1024}, {768, 1366}, {1080, 1920}, {1000, 1000}, {1536, 864, 1.25}, {1280, 720, 1.5}, {1097.142857, 617.142857, 1.75}, {1440, 900, 2}, {1920, 1080, 2}};
}

QString trackName(int i) { return u"Song number %1"_s.arg(i); }

// A quiet tone.
void writeWav(const QString &path, double seconds, double pitch)
{
    const int rate = 22050, n = int(rate * seconds);
    QByteArray data(n * 2, Qt::Uninitialized);
    for (int i = 0; i < n; ++i)
        qToLittleEndian<qint16>(qint16(3000 * std::sin(i * pitch * kTau / rate)), data.data() + i * 2);
    const auto u32 = [](quint32 v) { v = qToLittleEndian(v); return QByteArray(reinterpret_cast<const char *>(&v), 4); };
    const auto u16 = [](quint16 v) { v = qToLittleEndian(v); return QByteArray(reinterpret_cast<const char *>(&v), 2); };
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("RIFF" + u32(36 + quint32(data.size())) + "WAVEfmt " + u32(16) + u16(1) + u16(1) + u32(rate) + u32(rate * 2) + u16(2) + u16(16) + "data" + u32(quint32(data.size())) + data);
}

// The process that reads folders, without the jukebox around it.
class Librarian
{
public:
    explicit Librarian(const QString &root, const QString &cache) : m_root(root), m_cache(cache)
    {
        m_process.setStandardErrorFile(QProcess::nullDevice());
        m_process.start(QCoreApplication::applicationFilePath(), {u"--librarian"_s});
    }
    ~Librarian()
    {
        m_process.kill();
        m_process.waitForFinished();
    }

    struct Shelf {
        QList<Album> albums;
        int opened = 0; // how many files had to be read
        bool done = false;
    };
    // `failed` pretends that the reading of this file had to be broken off.
    Shelf scan(const QString &failed = {}, bool anew = false)
    {
        const QCborArray bad = failed.isEmpty() ? QCborArray() : QCborArray{failed};
        m_process.write(packMessage({{u"type"_s, u"scan"_s}, {u"root"_s, m_root}, {u"cache"_s, m_cache}, {u"bad"_s, bad}, {u"failed"_s, failed}, {u"anew"_s, anew}}));
        Shelf shelf;
        while (!shelf.done) {
            while (m_buffer.size() < 4 || m_buffer.size() < 4 + qFromLittleEndian<quint32>(m_buffer.constData())) {
                if (!m_process.waitForReadyRead(30000))
                    return shelf;
                m_buffer += m_process.readAllStandardOutput();
            }
            const auto n = qFromLittleEndian<quint32>(m_buffer.constData());
            const QCborMap m = QCborValue::fromCbor(m_buffer.mid(4, n)).toMap();
            m_buffer.remove(0, n + 4);
            if (m[u"type"_s].toString() == u"probing")
                shelf.opened += !m[u"path"_s].toString().isEmpty();
            if (m[u"type"_s].toString() != u"albums")
                continue;
            shelf.albums.clear();
            for (const auto &a : m[u"albums"_s].toArray())
                shelf.albums.append(Album::fromCbor(a.toMap()));
            shelf.done = m[u"done"_s].toBool();
        }
        return shelf;
    }

private:
    QString m_root, m_cache;
    QProcess m_process;
    QByteArray m_buffer;
};

} // namespace

class MachineTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_music, m_pictures;
    std::unique_ptr<QWindow> m_window;
    std::unique_ptr<Machine> m;
    Size m_size{1280, 720};
    int m_run = 0;

    QImage frame(bool forgiving = true)
    {
        QImage canvas(qRound(m_size.w * m_size.dpr), qRound(m_size.h * m_size.dpr), QImage::Format_ARGB32_Premultiplied);
        canvas.setDevicePixelRatio(m_size.dpr);
        if (!forgiving)
            canvas.fill(Qt::transparent);
        QPainter p(&canvas);
        m->paint(p, QSizeF(m_size.w, m_size.h), m_size.dpr);
        return canvas;
    }
    // Lets the machine live until something is true.
    bool until(const std::function<bool()> &done, int ms = 15000)
    {
        QElapsedTimer t;
        t.start();
        do {
            frame();
            QTest::qWait(5);
        } while (!done() && t.elapsed() < ms);
        return done();
    }
    void live(int ms)
    {
        QElapsedTimer t;
        t.start();
        until([&] { return t.elapsed() >= ms; }, ms + 1000);
    }
    void press(int key, const QString &text = {}, Qt::KeyboardModifiers mods = Qt::NoModifier)
    {
        QKeyEvent e(QEvent::KeyPress, key, mods, text);
        m->event(&e);
    }
    void mouse(QEvent::Type type, const QPointF &at, bool held)
    {
        QMouseEvent e(type, at, at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, held ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        m->event(&e);
    }
    void click(const QPointF &at)
    {
        mouse(QEvent::MouseMove, at, false);
        mouse(QEvent::MouseButtonPress, at, true);
        frame();
        mouse(QEvent::MouseButtonRelease, at, false);
    }
    void wheel(const QPointF &at, int delta)
    {
        QWheelEvent e(at, at, {}, QPoint(0, delta), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        m->event(&e);
    }
    void create(const QString &root, bool resume = false, const QString &home = {}, const QByteArray &sound = {})
    {
        m.reset();
        const QString at = home.isEmpty() ? m_dir.filePath(u"home%1"_s.arg(++m_run)) : home;
        QDir().mkpath(at);
        if (QFile f(at + u"/mpv.conf"_s); f.open(QIODevice::WriteOnly))
            f.write("ao=null\n" + sound);
        m = std::make_unique<Machine>(at, m_window.get());
        m->settings().root = root;
        m->settings().sounds = false;
        m->begin(resume);
    }
    void turnTo(int record)
    {
        press(Qt::Key_Home);
        for (int i = 0; i < record; ++i)
            press(Qt::Key_Right);
    }
    int recordBy(const QString &artist)
    {
        for (int i = 0; i < m->rack().albums().size(); ++i)
            if (m->rack().albums()[i].artist == artist)
                return i;
        return -1;
    }
    bool playing() { return m->mode() == Machine::Mode::Playing; }
    bool browsing() { return m->mode() == Machine::Mode::Browse; }
    QPointF deck(double r, double angle) const { return m->layout().stage.topLeft() + QPointF(m->deck().cx + std::cos(angle) * r * m->deck().D / 2, m->deck().cy + std::sin(angle) * r * m->deck().D / 2); }

    // The same moment on screens of every size. Nothing may shine through, and nothing may be left
    // over from the previous size.
    void everySize(const QString &what)
    {
        const Size before = m_size;
        for (const Size &s : sizes()) {
            m_size = s;
            frame();
            QVERIFY(until([&] { return m->painted(); }));
            live(200);
            const QImage picture = frame(false);
            int holes = 0;
            for (int y = 0; y < picture.height(); ++y) {
                const auto *line = reinterpret_cast<const QRgb *>(picture.constScanLine(y));
                for (int x = 0; x < picture.width(); ++x)
                    holes += qAlpha(line[x]) < 250;
            }
            if (!m_pictures.isEmpty())
                picture.save(u"%1/%2-%3.png"_s.arg(m_pictures, what, s.name()), nullptr, 80);
            if (holes)
                qWarning() << what << s.name() << "see-through pixels:" << holes;
            QCOMPARE(holes, 0);
        }
        m_size = before;
        frame();
    }

private slots:
    void initTestCase()
    {
        m_pictures = qEnvironmentVariable("JUKEBOX_PICTURES");
        if (!m_pictures.isEmpty())
            QDir().mkpath(m_pictures);
        QVERIFY(loadFonts());
        chooseLanguage(qEnvironmentVariable("JUKEBOX_LANGUAGE", u"ru"_s));
        m_window = std::make_unique<QWindow>();
        m_music = qEnvironmentVariable("JUKEBOX_MUSIC");
        if (!m_music.isEmpty())
            return;
        m_music = m_dir.filePath(u"music"_s);
        // Eleven records of three songs each, one long record and two 45s.
        for (int a = 0; a < 11; ++a)
            for (int i = 1; i <= 3; ++i)
                writeWav(u"%1/Artist %2 - 19%3 - Record %2/%4 - %5.wav"_s.arg(m_music, QString(QChar('A' + a))).arg(50 + a).arg(i, 2, 10, QChar('0')).arg(trackName(i)), a == 4 ? 60 : 8, 220 + 40 * i);
        for (int i = 1; i <= 24; ++i)
            writeWav(u"%1/Оркестр - 1971 - Очень длинная пластинка с очень длинным названием, которое никуда не помещается/%2 - Песня с названием, которое тоже никак не хочет помещаться в одну строку %2.wav"_s.arg(m_music).arg(i, 2, 10, QChar('0')), 5, 330);
        writeWav(m_music + u"/Лада - Твист.wav"_s, 3, 440);
        writeWav(m_music + u"/Zed - The Long One.wav"_s, 100, 440);
    }

    void cleanup() { m.reset(); }

    void typefaces()
    {
        const QString s = u"Dornix Музыка 123"_s;
        QVERIFY(textWidth(s, Face::Text, 100) < textWidth(s, Face::Bold, 100));
        QVERIFY(textWidth(s, Face::Bold, 100) < textWidth(s, Face::Black, 100));
    }

    // Arithmetic only, so it can try thousands of screens.
    void nothingOverlaps()
    {
        for (int w = 320; w <= 7680; w += 79)
            for (int h = 320; h <= 4320; h += 71) {
                const double shape = double(w) / h;
                if (shape > 4 || shape < 0.4)
                    continue;
                const Layout L = Layout::of(w, h);
                const Deck d = Deck::of(L);
                const QRectF all(0, 0, w, h), stage(QPointF(0, 0), L.stage.size());
                const auto where = [&](const char *what) { return u"%1 at %2x%3"_s.arg(QLatin1String(what)).arg(w).arg(h).toUtf8(); };
                QVERIFY2(all.contains(L.stage), where("window"));
                QVERIFY2(all.contains(L.dial) && all.contains(L.key) && all.contains(L.emblem), where("controls"));
                QVERIFY2(!L.dial.intersects(L.key) && !L.dial.intersects(L.emblem) && !L.key.intersects(L.emblem), where("overlap"));
                QVERIFY2(L.lock.x() - L.lockR > L.key.right() && L.lock.x() + L.lockR < w, where("lock"));
                QVERIFY2(L.stage.bottom() <= L.dial.top(), where("base"));
                const QRectF platter(d.cx - d.D * .56, d.cy - d.D * .56, d.D * 1.12, d.D * 1.12);
                QVERIFY2(stage.contains(QRectF(d.cx - d.D / 2, d.cy - d.D / 2, d.D, d.D)), where("record"));
                QVERIFY2(!platter.intersects(d.card), where("card over the record"));
                QVERIFY2(stage.contains(d.card) && stage.contains(d.strip), where("card"));
                QVERIFY2(d.card.width() > 20 * L.u && d.card.height() > 16 * L.u, where("card size"));
                QVERIFY2(std::isfinite(d.armAt(0.3)) && std::isfinite(d.armAt(1.14)), where("arm"));
            }
    }

    void withoutMusic()
    {
        create({});
        QVERIFY(m->panel().isOpen()); // the first start asks for a folder
        everySize(u"panel-first"_s);
        press(Qt::Key_Escape);
        everySize(u"empty"_s);
        press(Qt::Key_Return); // nothing to play, nothing to break
        press(Qt::Key_Right);
        wheel({300, 300}, 120);
        click(m->layout().key.center());
        live(50);
        QVERIFY(browsing());
        QTemporaryDir empty;
        m->chooseFolder(empty.path());
        live(2500);
        everySize(u"nothing"_s);
        QVERIFY(m->rack().albums().isEmpty());
    }

    void shelf()
    {
        create(m_music);
        QVERIFY(until([&] { return m->rack().albums().size() >= 12; }, 30000));
        live(700);
        everySize(u"shelf-first"_s);
        for (int i = 0; i < 4; ++i)
            press(Qt::Key_Right);
        QVERIFY(until([&] { return m->settled(); }));
        QCOMPARE(m->rack().index(), 4);
        everySize(u"shelf"_s);
        press(Qt::Key_End);
        QVERIFY(until([&] { return m->settled(); }));
        QCOMPARE(m->rack().index(), int(m->rack().albums().size()) - 1);
        everySize(u"shelf-last"_s);
        wheel({300, 300}, 120);
        QVERIFY(until([&] { return m->settled(); }));
        QCOMPARE(m->rack().index(), int(m->rack().albums().size()) - 2);
        press(Qt::Key_F2);
        QVERIFY(m->panel().isOpen());
        everySize(u"panel"_s);
        press(Qt::Key_F2);
        QVERIFY(!m->panel().isOpen());
        press(Qt::Key_Up); // the scale shows the volume for a moment
        everySize(u"volume"_s);
    }

    void typing()
    {
        if (qEnvironmentVariableIsSet("JUKEBOX_MUSIC"))
            QSKIP("other music");
        create(m_music);
        QVERIFY(until([&] { return m->rack().albums().size() == 14; }, 30000));
        live(500);
        const auto name = [&] { return nameOf(*m->rack().current()); };
        for (const QChar c : u"artist f"_s)
            press(c == u' ' ? Qt::Key_Space : Qt::Key_A, c);
        QVERIFY(until([&] { return m->settled(); }));
        QCOMPARE(name(), u"Artist F"_s);
        QVERIFY(browsing()); // the space was a part of the name
        live(1300);
        for (const QChar c : u"jhrtcnh"_s) // "оркестр" with the wrong layout on
            press(Qt::Key_A, c);
        QVERIFY(until([&] { return m->settled(); }));
        QCOMPARE(name(), u"Оркестр"_s);
    }

    void records_data()
    {
        QTest::addColumn<int>("songs");
        QTest::addColumn<QString>("name");
        QTest::newRow("a record") << 3 << u"playing"_s;
        QTest::newRow("a long record") << 24 << u"playing-long"_s;
        QTest::newRow("a 45") << 1 << u"playing-single"_s;
    }
    void records()
    {
        QFETCH(const int, songs);
        QFETCH(const QString, name);
        create(m_music);
        QVERIFY(until([&] { return m->rack().albums().size() >= 12; }, 30000));
        live(300);
        // The longest among those with so many songs: it must not end while the pictures are taken.
        int best = -1;
        const auto &albums = m->rack().albums();
        const auto length = [&](int i) { double t = 0; for (const Track &s : albums[i].tracks) t += s.duration; return t; };
        for (int i = 0; i < albums.size(); ++i)
            if ((songs == 24 ? albums[i].tracks.size() > 9 : albums[i].tracks.size() == songs) && (best < 0 || length(i) > length(best)))
                best = i;
        QVERIFY(best >= 0);
        turnTo(best);
        QVERIFY(until([&] { return m->settled(); }));
        const QString id = m->rack().current()->id;
        click(m->layout().stage.topLeft() + QPointF(m->rack().cx(), m->rack().cy())); // on the sleeve
        QCOMPARE(m->mode(), Machine::Mode::Loading);
        QVERIFY(until([&] { return playing(); }));
        QVERIFY(until([&] { return m->pos() > 0.2 || m->track() > 0; }));
        everySize(name);
        click(m->layout().key.center());
        QCOMPARE(m->mode(), Machine::Mode::Returning);
        QVERIFY(until([&] { return browsing(); }));
        QCOMPARE(m->rack().current()->id, id);
    }

    // Frames in the middle of the choreography, on screens of several shapes.
    void transitions()
    {
        create(m_music);
        QVERIFY(until([&] { return m->rack().albums().size() >= 12; }, 30000));
        for (const Size &s : {Size{1280, 720}, Size{720, 1280}, Size{1720, 720}}) {
            m_size = s;
            press(Qt::Key_Home);
            press(Qt::Key_Right);
            press(Qt::Key_Right);
            QVERIFY(until([&] { return m->settled(); }));
            const auto film = [&](const QString &what) {
                for (int i = 1; i <= 8; ++i) {
                    live(150);
                    if (!m_pictures.isEmpty())
                        frame().save(u"%1/%2-%3-%4.png"_s.arg(m_pictures, what, s.name()).arg(i), nullptr, 80);
                }
            };
            press(Qt::Key_Return);
            film(u"start"_s);
            QVERIFY(until([&] { return playing(); }));
            press(Qt::Key_Escape);
            film(u"stop"_s);
            QVERIFY(until([&] { return browsing(); }));
        }
        m_size = {1280, 720};
    }

    void needleAndSongs()
    {
        if (qEnvironmentVariableIsSet("JUKEBOX_MUSIC"))
            QSKIP("other music");
        create(m_music);
        QVERIFY(until([&] { return m->rack().albums().size() == 14; }, 30000));
        const int record = recordBy(u"Artist B"_s);
        turnTo(record);
        press(Qt::Key_Return);
        QVERIFY(until([&] { return playing() && m->pos() > 0.1; }));
        QCOMPARE(m->track(), 0);

        press(Qt::Key_Right); // the next song
        QVERIFY(until([&] { return playing() && m->pos() > 0.1; }));
        QCOMPARE(m->track(), 1);
        press(Qt::Key_Right);
        QVERIFY(until([&] { return playing() && m->pos() > 0.1; }));
        press(Qt::Key_Right); // there is no fourth
        live(100);
        QCOMPARE(m->track(), 2);

        click(deck(0.94, 2.5)); // the needle on the outer groove
        QVERIFY(until([&] { return playing() && m->pos() > 0.05; }));
        QCOMPARE(m->track(), 0);
        QVERIFY(m->pos() < 4);

        click(deck(0.1, 1)); // the label holds the record
        QCOMPARE(m->mode(), Machine::Mode::Paused);
        live(200); // the sound fades, it is not cut
        const double held = m->pos();
        live(800);
        QCOMPARE(m->pos(), held);
        press(Qt::Key_Space);
        QVERIFY(until([&] { return playing() && m->pos() > held + 0.1; }));

        const QRectF dial = m->layout().dial; // along the scale to the end of the song, and into the next one
        click({dial.right() - dial.width() * 0.08, dial.center().y()});
        QVERIFY(until([&] { return playing(); }));
        QCOMPARE(m->track(), 0);
        QVERIFY(m->pos() > 6);
        QVERIFY(until([&] { return m->track() == 1; }, 6000));
        QVERIFY(playing()); // songs follow one another without a stop

        const double volume = m->settings().volume;
        wheel({m->layout().stage.x() + 5, m->layout().stage.center().y()}, -120);
        QVERIFY(m->settings().volume < volume);

        press(Qt::Key_Right);
        QVERIFY(until([&] { return playing() && m->track() == 2; }));
        click({dial.right() - dial.width() * 0.04, dial.center().y()});
        QVERIFY(until([&] { return browsing(); })); // the record ends, the arm goes home
        QCOMPARE(m->rack().index(), record);
    }

    void endless()
    {
        if (qEnvironmentVariableIsSet("JUKEBOX_MUSIC"))
            QSKIP("other music");
        create(m_music);
        m->settings().endless = true;
        QVERIFY(until([&] { return m->rack().albums().size() == 14; }, 30000));
        turnTo(recordBy(u"Лада"_s)); // three seconds
        QVERIFY(until([&] { return m->settled(); }));
        const int last = m->rack().index();
        press(Qt::Key_Return);
        QVERIFY(until([&] { return playing(); }));
        QVERIFY(until([&] { return browsing(); }));
        QVERIFY(until([&] { return playing(); }));
        QVERIFY(m->rack().index() != last);
    }

    void impatientHands()
    {
        create(m_music);
        QVERIFY(until([&] { return m->rack().albums().size() >= 12; }, 30000));
        // Everything at once, at every moment of every movement. The same sequence, unless JUKEBOX_SEED says otherwise.
        quint32 seed = quint32(qEnvironmentVariable("JUKEBOX_SEED", u"20251225"_s).toUInt());
        const auto dice = [&](int n) { return int((seed = seed * 1664525u + 1013904223u) >> 16) % n; };
        const int keys[] = {Qt::Key_Return, Qt::Key_Escape, Qt::Key_Space, Qt::Key_Left, Qt::Key_Right, Qt::Key_F2, Qt::Key_F5, Qt::Key_Up, Qt::Key_Down, Qt::Key_PageDown, Qt::Key_Home, Qt::Key_End, Qt::Key_MediaPlay, Qt::Key_MediaNext};
        const QList<Size> shapes{{800, 600}, {1024, 600}, {600, 900}};
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 12000) {
            const QPointF at(dice(int(m_size.w)), dice(int(m_size.h)));
            switch (dice(6)) {
            case 0: case 1: press(keys[dice(int(std::size(keys)))]); break;
            case 2: click(at); break;
            case 3: wheel(at, dice(2) ? 120 : -120); break;
            case 4: mouse(QEvent::MouseButtonPress, at, true); mouse(QEvent::MouseMove, at + QPointF(dice(200) - 100, 0), true); break;
            case 5: if (dice(8) == 0) m_size = shapes[dice(3)]; break;
            }
            live(dice(60));
        }
        mouse(QEvent::MouseButtonRelease, {-5, -5}, false);
        if (m->panel().isOpen())
            press(Qt::Key_Escape);
        live(3000);
        press(Qt::Key_Escape);
        QVERIFY(until([&] { return browsing(); }));
        press(Qt::Key_Home);
        QVERIFY(until([&] { return m->settled(); }));
        press(Qt::Key_Return);
        QVERIFY(until([&] { return playing(); })); // and it still works
        m_size = {1280, 720};
    }

    void remembersAfterCrash()
    {
        const QString home = m_dir.filePath(u"crash"_s);
        create(m_music, false, home);
        QVERIFY(until([&] { return m->rack().albums().size() >= 12; }, 30000));
        const int record = recordBy(u"Artist C"_s);
        const Album a = m->rack().albums()[qMax(0, record)];
        m.reset();
        QVERIFY(writeJson(home + u"/session.json"_s, {{u"album"_s, a.id}, {u"track"_s, 1}, {u"pos"_s, 2.5}}));
        create(m_music, true, home);
        QVERIFY(until([&] { return playing() && m->pos() > 2.6; }));
        QCOMPARE(m->rack().index(), record);
        QCOMPARE(m->track(), 1);
        QVERIFY(m->pos() < 6);
    }

    void folderDisappears()
    {
        QTemporaryDir root;
        const QString music = root.filePath(u"m"_s);
        writeWav(music + u"/X - Y/1 - Z.wav"_s, 3, 300);
        create(music);
        QVERIFY(until([&] { return m->rack().albums().size() == 1; }, 30000));
        QVERIFY(QDir().rename(music, root.filePath(u"gone"_s)));
        m->chooseFolder(music); // looks again
        live(2500);
        press(Qt::Key_Return);
        live(4000); // cannot be read: comes back by itself with a word about it
        QVERIFY(until([&] { return browsing(); }));
        QVERIFY(QDir().rename(root.filePath(u"gone"_s), music));
        m->chooseFolder(music);
        QVERIFY(until([&] { return m->rack().albums().size() == 1; }, 30000));
        live(1500);
        press(Qt::Key_Return);
        QVERIFY(until([&] { return playing(); }));
    }

    // A drive that sleeps looks like a broken file. The song must come back, but a file that
    // really breaks the librarian must not be tried for ever.
    void sleepyDrive()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(u"m"_s), song = root + u"/A - B/1.wav"_s;
        writeWav(song, 1, 300);
        writeWav(root + u"/A - B/2.wav"_s, 1, 300);
        Librarian l(root, dir.filePath(u"c"_s));
        const auto songs = [&](const Librarian::Shelf &s) { return s.done && !s.albums.isEmpty() ? int(s.albums[0].tracks.size()) : -1; };
        QCOMPARE(songs(l.scan(song)), 1);
        QCOMPARE(songs(l.scan()), 2);
        QCOMPARE(l.scan().opened, 0);
        QFile(dir.filePath(u"c"_s)).remove();
        for (int i = 0; i < 3; ++i)
            QCOMPARE(songs(l.scan(song)), 1);
        const auto given = l.scan();
        QCOMPARE(songs(given), 1);
        QCOMPARE(given.opened, 0);
        QCOMPARE(songs(l.scan({}, true)), 2); // unless somebody asks
    }

    void driveNotMounted()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(u"m"_s);
        for (int i = 0; i < 5; ++i)
            writeWav(u"%1/A%2 - B/1.wav"_s.arg(root).arg(i), 1, 300);
        Librarian l(root, dir.filePath(u"c"_s));
        QCOMPARE(l.scan().opened, 5);
        QVERIFY(QDir().rename(root, dir.filePath(u"away"_s)));
        QVERIFY(QDir().mkpath(root));
        const auto none = l.scan();
        QVERIFY(none.done && none.albums.isEmpty());
        QVERIFY(QDir().rmdir(root));
        QVERIFY(QDir().rename(dir.filePath(u"away"_s), root));
        const auto back = l.scan();
        QCOMPARE(back.albums.size(), 5);
        QCOMPARE(back.opened, 0);
    }

    void namesWithDots()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(u"m"_s);
        for (const QString &name : {u"Metallica/...And Justice for All/1.wav"_s, u"Slipknot/.5 - The Gray Chapter/1.wav"_s, u"Plain/._1.wav"_s, u".git/1.wav"_s, u".Trash-1000/1.wav"_s})
            writeWav(root + u'/' + name, 1, 300);
        QCOMPARE(Librarian(root, dir.filePath(u"c"_s)).scan().albums.size(), 2);
    }

    // Four times as many files may take four times as long, not sixteen.
    void hugeCollection()
    {
#ifndef Q_OS_LINUX
        QSKIP("so many files take too long to create here");
#endif
        QTemporaryDir dir;
        double ms[2];
        for (const int k : {0, 1}) {
            const QString root = dir.filePath(u"m%1"_s.arg(k));
            QDir().mkpath(root);
            for (int i = 0; i < (k ? 32000 : 8000); ++i)
                if (QFile f(u"%1/%2.mp3"_s.arg(root).arg(i)); f.open(QIODevice::WriteOnly))
                    f.write("x");
            Librarian l(root, dir.filePath(u"c%1"_s.arg(k)));
            QVERIFY(l.scan().done);
            ms[k] = 1e9;
            for (int i = 0; i < 3; ++i) {
                QElapsedTimer t;
                t.start();
                QCOMPARE(l.scan().opened, 0);
                ms[k] = qMin(ms[k], double(t.nsecsElapsed()) / 1e6);
            }
        }
        qInfo() << "8000 files:" << ms[0] << "ms, 32000 files:" << ms[1] << "ms";
        QVERIFY(ms[1] < ms[0] * 8);
    }

    void namesInOldEncoding()
    {
#ifndef Q_OS_LINUX
        QSKIP("names are always Unicode here");
#endif
        QTemporaryDir root;
        const QString made = root.filePath(u"new"_s);
        writeWav(made + u"/1.wav"_s, 5, 300);
        QImage(300, 300, QImage::Format_RGB32).save(made + u"/2.png"_s);
        const QByteArray folder = root.path().toUtf8() + "/\xca\xe8\xed\xee - \xcd\xee\xf7\xfc"; // "Кино - Ночь" in cp1251
        QCOMPARE(std::rename((made + u"/1.wav"_s).toUtf8().constData(), (made.toUtf8() + "/\xcf\xe5\xf1\xed\xff.wav").constData()), 0);
        QCOMPARE(std::rename((made + u"/2.png"_s).toUtf8().constData(), (made.toUtf8() + "/\xce\xe1\xeb\xee\xe6\xea\xe0.png").constData()), 0);
        QCOMPARE(std::rename(made.toUtf8().constData(), folder.constData()), 0);
        create(root.path());
        QVERIFY(until([&] { return m->rack().albums().size() == 1; }));
        const Album a = m->rack().albums()[0];
        QCOMPARE(a.artist, u"Кино"_s);
        QCOMPARE(a.title, u"Ночь"_s);
        QCOMPARE(a.tracks[0].title, u"Песня"_s);
        QVERIFY(!a.image.isEmpty());
        QVERIFY(until([&] { return QFile::exists(m_dir.filePath(u"home%1/covers/%2.jpg"_s.arg(m_run).arg(a.art))); }));
        press(Qt::Key_Return);
        QVERIFY(until([&] { return playing() && m->pos() > 0.3; }));
        // The folder is removed by its bytes, Qt would not find it.
        m.reset();
        for (const char *name : {"/\xcf\xe5\xf1\xed\xff.wav", "/\xce\xe1\xeb\xee\xe6\xea\xe0.png", ""})
            QCOMPARE(std::remove((folder + name).constData()), 0);
    }

    // The folder is read again just while the record goes back to the shelf.
    void newsDuringReturn()
    {
        QTemporaryDir root;
        for (int i = 0; i < 3; ++i)
            writeWav(u"%1/A%2 - B/1.wav"_s.arg(root.path()).arg(i), 20, 300);
        create(root.path());
        QVERIFY(until([&] { return m->rack().albums().size() == 3; }));
        QVERIFY(until([&] { return m->settled(); }));
        press(Qt::Key_Return);
        QVERIFY(until([&] { return playing(); }));
        press(Qt::Key_Escape);
        writeWav(root.filePath(u"C - D/1.wav"_s), 20, 300);
        m->chooseFolder(root.path());
        QVERIFY(until([&] { return browsing(); }));
        QVERIFY(until([&] { return m->rack().albums().size() == 4; }, 3000));
        writeWav(root.filePath(u"E - F/1.wav"_s), 20, 300);
        m->chooseFolder(root.path());
        QVERIFY(until([&] { return m->rack().albums().size() == 5; }, 3000));
        press(Qt::Key_Return);
        QVERIFY(until([&] { return playing(); }));
        press(Qt::Key_Escape);
        QVERIFY(until([&] { return browsing(); }));
        live(300);
        QCOMPARE(m->rack().albums().size(), 5); // nothing old comes back
    }

    void newMusicAppears()
    {
        QTemporaryDir root;
        writeWav(root.filePath(u"A - B/1.wav"_s), 1, 300);
        create(root.path());
        QVERIFY(until([&] { return m->rack().albums().size() == 1; }));
        live(1000);
        writeWav(root.filePath(u"C - D/CD1/1.wav"_s), 1, 300);
        QVERIFY(until([&] { return m->rack().albums().size() == 2; }, 30000));
        writeWav(root.filePath(u"C - D/CD2/1.wav"_s), 1, 300); // in a folder that was not there at first
        QVERIFY(until([&] { return m->rack().albums().size() == 3; }, 30000));
        QVERIFY(QDir(root.filePath(u"A - B"_s)).removeRecursively());
        QVERIFY(until([&] { return m->rack().albums().size() == 2; }, 30000));
    }

    void looksAgainWhenAsked()
    {
        QTemporaryDir root;
        writeWav(root.filePath(u"A - B/1.wav"_s), 1, 300);
        create(root.path());
        QVERIFY(until([&] { return m->rack().albums().size() == 1; }));
        live(500);
        writeWav(root.filePath(u"C - D/1.wav"_s), 1, 300);
        press(Qt::Key_F2);
        press(Qt::Key_Down);
        press(Qt::Key_Down);
        press(Qt::Key_Return); // the second button behind the door
        QVERIFY(!m->panel().isOpen());
        QVERIFY(until([&] { return m->rack().albums().size() == 2; }, 3000)); // sooner than by itself
        everySize(u"refreshed"_s);
        writeWav(root.filePath(u"E - F/1.wav"_s), 1, 300);
        press(Qt::Key_F5);
        QVERIFY(until([&] { return m->rack().albums().size() == 3; }, 3000));
    }

    // The sound engine remembers no more than a thousand requests. The songs are too short to be
    // seen one by one, so a silence shows in the journal, and the last song has to be reached.
    void moreThanThousandSongs()
    {
        QTemporaryDir root;
        const int songs = 1100;
        for (int i = 0; i < songs; ++i)
            writeWav(u"%1/A - B/%2.wav"_s.arg(root.path()).arg(i, 5, 10, QChar('0')), i == songs - 1 ? 30 : 0.06, 300);
        const QString home = m_dir.filePath(u"thousand"_s);
        QDir().mkpath(home);
        openLog(home);
        create(root.path(), false, home, "speed=3\n");
        QVERIFY(until([&] { return m->rack().albums().size() == 1 && m->rack().albums()[0].tracks.size() == songs; }, 60000));
        press(Qt::Key_Return);
        QVERIFY(until([&] { return playing() && m->track() == songs - 1; }, 120000));
        QFile journal(home + u"/jukebox.log"_s);
        const QByteArray text = journal.open(QIODevice::ReadOnly) ? journal.readAll() : QByteArray(); // nothing to say, no journal
        QVERIFY2(!text.contains("Too many events") && !text.contains("stands still"), text.constData());
    }

    // Large layers live in the graphics card. They must look exactly as if Qt had painted them.
    void platesInGraphicsCard()
    {
        QOpenGLContext context;
        QOffscreenSurface surface;
        if (!context.create())
            QSKIP("no OpenGL here");
        surface.setFormat(context.format());
        surface.create();
        if (!surface.isValid() || !context.makeCurrent(&surface))
            QSKIP("no OpenGL here");
        for (const double dpr : {1.0, 1.25, 2.0}) {
            const QSize pixels(800, 600);
            QOpenGLFramebufferObject buffer(pixels, QOpenGLFramebufferObject::CombinedDepthStencil);
            QOpenGLPaintDevice device(pixels);
            device.setDevicePixelRatio(dpr);
            const auto sprite = [&](const QColor &c) {
                return paintSprite({13, 7, 300, 200}, 9, dpr, [&](QPainter &p) {
                    withShadow(p, {20, 20, 200, 100}, {rgba(0, 0, 0, .7), 9, 2, 3}, [&](QPainter &q) { q.fillPath(rounded({20, 20, 200, 100}, 30), c); });
                    drawText(p, u"Dornix"_s, Face::Script, 40, 30, 90);
                });
            };
            Plate plate;
            const auto painted = [&](const Sprite &s, bool asPlate) {
                buffer.bind();
                QPainter p(&device);
                p.fillRect(QRectF(0, 0, 800, 600), linear(0, 0, 400, 300, {{0, 0x204060}, {1, 0xf0c080}}));
                asPlate ? plate.draw(p) : s.draw(p);
                p.setPen(QPen(Qt::white, 3)); // Qt must find its brushes where it left them
                p.drawLine(10, 10, 300, 200);
                p.end();
                return buffer.toImage();
            };
            for (const QColor &c : {QColor(0x902010), QColor(0x10a0c0)}) {
                const Sprite s = sprite(c);
                plate = s;
                const QImage a = painted(s, false), b = painted(s, true), again = painted(s, true);
                QCOMPARE(b, again);
                int worst = 0;
                for (int y = 0; y < a.height(); ++y)
                    for (int x = 0; x < a.width(); ++x) {
                        const QRgb i = a.pixel(x, y), j = b.pixel(x, y);
                        worst = std::max({worst, std::abs(qRed(i) - qRed(j)), std::abs(qGreen(i) - qGreen(j)), std::abs(qBlue(i) - qBlue(j))});
                    }
                QVERIFY2(worst <= 1, qPrintable(u"differs by %1 at scale %2"_s.arg(worst).arg(dpr)));
            }
        }
    }

    // JUKEBOX_FORMATS names a folder with loose files, each must open and play.
    void everyFormat()
    {
        const QString root = qEnvironmentVariable("JUKEBOX_FORMATS");
        if (root.isEmpty())
            QSKIP("no folder given");
        create(root);
        const auto files = QDir(root).entryList(QDir::Files, QDir::Name);
        until([&] { return m->rack().albums().size() == files.size(); }, 8000);
        QStringList missing = files, silent;
        for (int i = 0; i < m->rack().albums().size(); ++i) {
            const Album a = m->rack().albums()[i];
            const QString file = QFileInfo(a.tracks[0].path).fileName();
            missing.removeOne(file);
            turnTo(i);
            press(Qt::Key_Return);
            until([&] { return browsing() || m->pos() > 0.4; }, 6000);
            if (!playing() || std::abs(a.tracks[0].duration - 3) > 0.3)
                silent << u"%1 (%2 s, at %3)"_s.arg(file).arg(a.tracks[0].duration).arg(m->pos());
            press(Qt::Key_Escape);
            QVERIFY(until([&] { return browsing(); }));
        }
        qInfo() << "played" << m->rack().albums().size() - silent.size() << "of" << files.size();
        QVERIFY2(missing.isEmpty() && silent.isEmpty(), qPrintable(u"not on the shelf: %1; not played: %2"_s.arg(missing.join(u", "_s), silent.join(u", "_s))));
    }

    void quitKeys()
    {
        create({});
        int asked = 0;
        connect(m.get(), &Machine::quitRequested, this, [&] { ++asked; });
        press(Qt::Key_Escape);
        press(Qt::Key_Escape);
        press(Qt::Key_Q, u"q"_s);
        press(Qt::Key_F4, {}, Qt::AltModifier);
        QCOMPARE(asked, 0);
        press(Qt::Key_Q, {}, Qt::ControlModifier); // even with the service door open or closed
        QCOMPARE(asked, 1);
        press(Qt::Key_F2);
        press(Qt::Key_Q, {}, Qt::ControlModifier);
        QCOMPARE(asked, 2);
    }
};

int main(int argc, char **argv)
{
    if (const auto code = runHelperRole(argc, argv))
        return *code;
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QCoreApplication::setApplicationName(u"machine-test"_s);
    QApplication app(argc, argv);
    std::setlocale(LC_NUMERIC, "C");
    MachineTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "machine_test.moc"

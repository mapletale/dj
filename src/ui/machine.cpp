#include "machine.h"

#include "../system/log.h"
#include "words.h"

#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QThreadPool>
#include <QWheelEvent>
#include <QWindow>
#include <cmath>
#include <future>

using namespace Qt::StringLiterals;

namespace {

#ifdef Q_OS_MACOS
const QString kQuitKeys = u"⌘Q"_s;
#else
const QString kQuitKeys = u"Ctrl+Q"_s;
#endif

QList<Song> songsOf(const Album &a)
{
    QList<Song> out;
    for (const Track &t : a.tracks)
        out.append({t.path, t.start, t.end, t.duration});
    return out;
}

Sprite paintKey(const Layout &L, double dpr, const QString &text, bool stop)
{
    const QRectF k = L.key;
    const double u = L.u;
    return paintSprite(k, 7 * u, dpr, [&](QPainter &p) {
        const QPainterPath shape = rounded(k, 1.8 * u);
        withShadow(p, k, stop ? Shadow{rgba(255, 60, 30, .55), 4 * u} : Shadow{rgba(255, 170, 60, .35), 2.4 * u}, [&](QPainter &q) {
            // an ellipse that reaches the far corners, like the one in a style sheet
            QRadialGradient g = stop ? radial(0, 0, 0, 1, {{0, 0xff7a5c}, {.45, 0xe5301c}, {.84, 0xa5120a}, {1, 0x5f0703}})
                                     : radial(0, 0, 0, 1, {{0, 0xfff1c9}, {.42, 0xf8cf79}, {.82, 0xdc9630}, {1, 0xa7610f}});
            QBrush b(g);
            b.setTransform(QTransform(k.width() * 0.707, 0, 0, k.height() * 0.99, k.center().x(), k.top() + k.height() * 0.31));
            q.fillPath(shape, b);
        });
        innerShadow(p, shape, stop ? Shadow{rgba(60, 0, 0, .6), 0.9 * u, 0, -0.7 * u} : Shadow{rgba(110, 40, 0, .55), 0.9 * u, 0, -0.7 * u});
        innerShadow(p, shape, stop ? Shadow{rgba(255, 220, 205, .75), 0.3 * u, 0, 0.35 * u} : Shadow{rgba(255, 255, 255, .85), 0.3 * u, 0, 0.35 * u});
        const double size = 5.2 * u, spacing = 0.05 * size;
        const double x = k.center().x() - (textWidth(text, Face::Black, size, spacing) - spacing) / 2, y = baselineIn(k.top(), k.height(), size, Face::Black);
        if (stop) {
            withShadow(p, k, {rgba(255, 220, 180, .7), u}, [&](QPainter &q) {
                q.setPen(QColor(0xfff0dc));
                drawText(q, text, Face::Black, size, x, y, Align::Left, spacing);
            });
        } else {
            p.setPen(rgba(255, 255, 255, .45));
            drawText(p, text, Face::Black, size, x, y + 0.1 * u, Align::Left, spacing);
            p.setPen(QColor(0x4a1d06));
            drawText(p, text, Face::Black, size, x, y, Align::Left, spacing);
        }
    });
}

Sprite paintStrip(const QRectF &r, double u, double dpr, const QString &small, const QString &big)
{
    return paintSprite(r, 6 * u, dpr, [&](QPainter &p) {
        const auto ring = [&](double d) { return r.adjusted(-d * u, -d * u, d * u, d * u); };
        withShadow(p, ring(.85), {rgba(0, 0, 0, .75), 2.4 * u, 0, 1.2 * u}, [&](QPainter &q) {
            QPainterPath frame;
            frame.addRect(ring(.85));
            q.fillPath(frame, QColor(0x57504a));
        });
        p.fillRect(ring(.62), QColor(0xf7efe2));
        p.fillRect(ring(.45), QColor(0x6d635b));
        p.fillRect(r, QColor(0xf3e6c6));
        const QColor red(0xb3160c);
        p.fillRect(QRectF(r.x(), r.y(), r.width(), .7 * u), red);
        p.fillRect(QRectF(r.x(), r.bottom() - .7 * u, r.width(), .7 * u), red);
        const double room = r.width() - 3.2 * u, cx = r.center().x();
        const auto line = [&](const QString &s, Face f, double size, const QColor &c, double top, double height) {
            p.setPen(c);
            const double k = qBound(0.72, room / qMax(1.0, textWidth(s, f, size)), 1.0); // a long name shrinks a little before it is cut
            drawText(p, elided(s, f, size * k, room), f, size * k, cx, baselineIn(top, height, size * k, f), Align::Center);
        };
        if (small.isEmpty()) {
            line(big, Face::Black, 4.4 * u, 0x2a1610, r.y(), r.height());
        } else {
            line(small, Face::Bold, 3.2 * u, red, r.y() + 1.15 * u, 3.2 * 1.08 * u);
            line(big, Face::Black, 4.4 * u, 0x2a1610, r.y() + (1.15 + 3.2 * 1.08) * u, 4.4 * 1.08 * u);
        }
    });
}

} // namespace

Machine::Machine(const QString &home, QWindow *window, QObject *parent)
    : QObject(parent), m_home(home), m_window(window), m_settings(home), m_librarian(home), m_player(home),
      m_rack([this](const Album &a, std::function<void(QString)> done) { m_librarian.requestCover(a, std::move(done)); })
{
    m_clock.start();
    connect(&m_librarian, &LibrarianClient::albumsReady, this, &Machine::gotAlbums);
    connect(&m_librarian, &LibrarianClient::unreachable, this, [this] {
        m_shelf = Shelf::Gone;
        if (std::exchange(m_asked, false))
            notice(words().goneHint, words().gone);
        refreshStrip();
    });

    connect(&m_player, &Player::progress, this, [this](int track, double pos) {
        if (m_mode != Mode::Playing && m_mode != Mode::Paused)
            return;
        m_pos = pos;
        if (track == m_track)
            return;
        m_track = track;
        m_card.setNow(track);
        tellDesktop();
    });
    connect(&m_player, &Player::level, this, [this](double loud) { m_levelTarget = m_mode == Mode::Playing ? qMin(1.0, std::pow(loud, 0.8) * 1.15) : 0; });
    connect(&m_player, &Player::skipped, this, [this](int track) { m_card.markBad(track); });
    connect(&m_player, &Player::ended, this, [this] {
        m_failures = 0;
        finish(true);
    });
    connect(&m_player, &Player::failed, this, [this] {
        ++m_failures;
        notice(titleOf(m_album), words().unreadable);
        finish(m_failures < 10);
    });
    connect(&m_player, &Player::noAudio, this, [this] { notice({}, words().noAudio); });

    connect(&m_rack, &Rack::picked, this, [this](int i) {
        m_rack.go(i);
        m_rack.settle();
        start(m_rack.albums()[i]);
    });
    connect(&m_rack, &Rack::flipped, this, [this] {
        say(Sounds::Flip);
        refreshStrip();
    });
    connect(&m_rack, &Rack::artReady, this, [this](const QString &art) {
        if (m_mode != Mode::Browse && art == m_album.art)
            paintDisc();
    });

    connect(&m_desktop, &Desktop::mediaKey, this, [this](int key) {
        QKeyEvent e(QEvent::KeyPress, key, Qt::NoModifier);
        keyPress(&e);
    });
    connect(&m_desktop, &Desktop::raise, this, [this] {
        m_window->raise();
        m_window->requestActivate();
    });

    m_noteTimer.setSingleShot(true);
    connect(&m_noteTimer, &QTimer::timeout, this, [this] {
        m_noted = false;
        if (m_mode == Mode::Browse || m_mode == Mode::Returning)
            refreshStrip();
        else
            m_stripIn.to(0, now(), 300);
    });
    m_idle.setSingleShot(true);
    m_idle.setInterval(4000);
    connect(&m_idle, &QTimer::timeout, this, [this] {
        if (!m_panel.isOpen())
            m_window->setCursor(Qt::BlankCursor);
    });
    connect(&m_session, &QTimer::timeout, this, [this] {
        saveSession();
        // A long gap between two beats means that the computer has been asleep.
        const qint64 t = QDateTime::currentSecsSinceEpoch();
        if (m_lastBeat && t - m_lastBeat > 20)
            m_librarian.scanSoon(3000);
        m_lastBeat = t;
    });
    m_session.start(3000);
}

Machine::~Machine()
{
    m_settings.save();
    m_painter.waitForDone();
}

void Machine::begin(bool resume)
{
    m_resume = resume;
    if (!resume)
        QFile::remove(m_home + u"/session.json"_s);
    m_player.setVolume(m_settings.volume);
    m_panel.setQuitKeys(kQuitKeys);
    m_panel.setFolder(QDir::toNativeSeparators(m_settings.root));
    m_panel.setSwitches(m_settings.sounds, m_settings.endless, 0, true);
    if (m_settings.root.isEmpty()) {
        openPanel(true);
    } else {
        m_shelf = Shelf::Scanning;
        m_librarian.setRoot(m_settings.root);
    }
    wakeCursor();
}

void Machine::after(int ms, std::function<void()> then)
{
    QTimer::singleShot(ms, Qt::PreciseTimer, this, [this, me = m_seq, then = std::move(then)] {
        if (me == m_seq)
            then();
    });
}

void Machine::say(Sounds::Name s)
{
    if (!m_settings.sounds)
        return;
    if (s == Sounds::Flip) {
        if (now() - m_lastFlip < 55)
            return;
        m_lastFlip = now();
    }
    m_sounds.play(s, m_settings.volume);
}

// ------------------------------------------------------------------ geometry

void Machine::resize(const QSizeF &size, double dpr)
{
    m_size = size;
    m_dpr = dpr;
    const double was = m_G.D;
    const Layout L = m_L = Layout::of(size.width(), size.height());
    const Deck G = m_G = Deck::of(L);
    m_stageAt = QPointF(std::round(L.stage.x() * dpr) / dpr, std::round(L.stage.y() * dpr) / dpr);
    const double D = G.D;

    // Everything large is painted at once, each piece on a processor core of its own.
    const auto job = [](auto fn) { return std::async(std::launch::async, fn); };
    auto cabinet = job([=] { return paintCabinet(L, dpr); });
    auto glow = job([=] { return paintGlow(L, dpr); });
    auto wall = job([=] { return paintWall(L, dpr); });
    auto glass = job([=] { return paintGlass(L, dpr); });
    auto platter = job([=] { return paintPlatter(D, dpr); });
    auto arm = job([=] { return paintArm(G.len, D / 62, dpr); });
    m_key[0][0] = paintKey(L, dpr, words().play, false);
    m_key[1][0] = paintKey(L, dpr, words().stop, true);
    for (auto &k : m_key) {
        k[1] = {brightened(k[0].image, 1.08), k[0].at};
        k[2] = {brightened(k[0].image, 0.9), k[0].at};
    }
    m_keyOff = {brightened(m_key[0][0].image, 0.5), m_key[0][0].at};
    const double vh = L.H / 100;
    const QRectF face(-G.sleeve / 2, -G.sleeve / 2, G.sleeve, G.sleeve);
    m_sleeveShadow = paintSprite(face, 6 * vh, dpr / 2, [&](QPainter &p) {
        withShadow(p, face, {rgba(0, 0, 0, .7), 3.5 * vh, 0, 1.6 * vh}, [&](QPainter &q) { q.fillRect(face, Qt::black); }, true);
    });
    m_cabinet = cabinet.get();
    m_glow = glow.get();
    m_wall = wall.get();
    m_glass = glass.get();
    m_platter = platter.get();
    m_arm = arm.get();
    m_sheenLabel = 0;

    m_rack.resize(L, dpr);
    m_card.resize(L, G, dpr);
    m_panel.resize(L, dpr);
    m_dial.resize(L, dpr);
    m_bubbles.resize(L, dpr);
    if (m_mode == Mode::Browse) {
        m_armTurn.set(armRest());
    } else {
        // The old record will do until the new one is painted.
        if (!m_disc.isNull() && was > 0)
            m_disc.at = QRectF(m_disc.at.topLeft() * D / was, m_disc.at.size() * D / was);
        m_rack.artOf(m_album, true);
        paintDisc();
        if (m_mode != Mode::Returning) {
            m_rx.set(G.cx);
            m_ry.set(G.cy);
            m_rs.set(1);
            m_armTurn.set(m_mode == Mode::Playing || m_mode == Mode::Paused ? armNow() : armRest());
        } else {
            const Nest n = nest();
            m_rx.set(n.x);
            m_ry.set(n.y);
            m_rs.set(n.scale);
        }
    }
    m_stripKey.clear();
    m_dialKey.clear();
    refreshStrip();
    m_resizeDone = true;
}

Machine::Nest Machine::nest() const { return {m_rack.cx(), m_rack.cy() - m_rack.size() * Rack::kRaise, m_rack.size() * 0.97 / m_G.D}; }

double Machine::armNow() const
{
    const double from = m_track < m_grooves.starts.size() ? m_grooves.starts[m_track] : 0;
    return m_G.armAt(m_grooves.radius(from + m_pos));
}

// ------------------------------------------------------------------ painting

void Machine::paintDisc()
{
    Press press = pressOf(m_album);
    const Rack::Art &art = m_rack.artOf(m_album);
    if (art.ready() && art.sleeve.hasInk) {
        const QColor k = art.sleeve.ink;
        const auto mix = [&](double f, int r, int g, int b) { return QColor(qMin(255, int(k.red() * f) + r), qMin(255, int(k.green() * f) + g), qMin(255, int(k.blue() * f) + b)); };
        press[1] = mix(0.16, 8, 5, 5);
        press[2] = k;
        press[3] = mix(0.62, 60, 50, 40);
    }
    if (m_sheenLabel != m_grooves.label) {
        m_sheenLabel = m_grooves.label;
        m_sheen = paintSheen(m_G.D, m_dpr, m_sheenLabel);
    }
    ++m_discJobs;
    // The grooves take a while. A simpler record stands in until they are cut.
    m_painter.start([this, job = ++m_discJob, a = m_album, D = m_G.D, dpr = m_dpr, press] {
        const Sprite disc = ::paintDisc(a, D, dpr, press);
        QMetaObject::invokeMethod(this, [this, job, disc] {
            if (job == m_discJob && m_mode != Mode::Browse)
                m_disc = disc;
            --m_discJobs;
        });
    });
}

void Machine::notice(const QString &small, const QString &big)
{
    m_noteSmall = small;
    m_noteBig = big;
    m_noted = true;
    m_noteTimer.start(4500);
    refreshStrip();
    m_stripIn.to(1, now(), 300);
}

void Machine::refreshStrip()
{
    const Words &t = words();
    QString small, big;
    if (m_noted) {
        small = m_noteSmall;
        big = m_noteBig;
    } else if (const Album *a = m_rack.current()) {
        small = nameOf(*a);
        big = titleOf(*a);
    } else {
        switch (m_shelf) {
        case Shelf::Empty: small = t.emptyHint; big = t.empty; break;
        case Shelf::Scanning: big = t.looking + u'…'; break;
        case Shelf::Nothing: small = t.nothingHint; big = t.nothing; break;
        case Shelf::Gone: small = t.goneHint; big = t.gone; break;
        case Shelf::Ready: break;
        }
    }
    const QString key = small + u'\n' + big;
    if (m_dpr <= 0 || key == m_stripKey)
        return;
    m_stripKey = key;
    m_strip = paintStrip(m_G.strip, m_L.u, m_dpr, small, big);
}

void Machine::updateDial()
{
    const Words &t = words();
    if (now() < m_volumeUntil) {
        if (m_dialKey == u"volume")
            return;
        m_dialKey = u"volume"_s;
        Dial::Scale s{{}, {}, t.volume, {}};
        for (int i = 0; i <= 10; ++i)
            s.marks.append({i / 10.0, QString::number(i), 11 - i % 5});
        for (int i = 0; i <= 50; ++i)
            s.ticks << i / 50.0;
        m_dial.show(s);
    } else if (m_mode == Mode::Browse || m_mode == Mode::Returning) {
        const auto &albums = m_rack.albums();
        const auto n = albums.size();
        const QString key = u"%1 %2 %3 %4"_s.arg(n).arg(m_rack.index()).arg(m_left).arg(int(m_shelf));
        if (key == m_dialKey)
            return;
        m_dialKey = key;
        Dial::Scale s;
        QHash<QString, qsizetype> first;
        for (qsizetype i = 0; i < n; ++i) {
            const auto at = first.constFind(albums[i].letter);
            if (at != first.constEnd()) {
                ++s.marks[*at].weight;
            } else {
                first.insert(albums[i].letter, s.marks.size());
                s.marks.append({n > 1 ? double(i) / double(n - 1) : 0.0, albums[i].letter, 1});
            }
        }
        const auto steps = qMin<qsizetype>(n, 121);
        for (qsizetype i = 0; n > 1 && i < steps; ++i)
            s.ticks << double(i) / double(steps - 1);
        const bool searching = m_shelf == Shelf::Scanning;
        s.title = searching && n ? t.looking : m_shelf == Shelf::Gone && n ? t.gone : QString();
        s.note = searching && m_left ? t.left.arg(m_left) : n ? u"%1 / %2"_s.arg(m_rack.index() + 1).arg(n) : QString();
        m_dial.show(s);
    } else {
        const QString key = u"%1:%2"_s.arg(m_track).arg(int(m_pos));
        if (key == m_dialKey)
            return;
        m_dialKey = key;
        const Track &song = m_album.tracks[m_track];
        const double d = qMax(1.0, song.duration);
        double step = 7200;
        for (const double s : {5, 10, 15, 30, 60, 120, 300, 600, 1200, 1800, 3600})
            if (d / s <= 9) {
                step = s;
                break;
            }
        Dial::Scale s;
        s.marks.append({0, u"0"_s, 9});
        for (double x = step; x < d - step * 0.35; x += step)
            s.marks.append({x / d, clockText(x)});
        for (double x = 0; x <= d; x += step / 5)
            s.ticks << x / d;
        s.title = u"%1. %2"_s.arg(m_track + 1).arg(song.title);
        s.note = clockText(std::floor(m_pos)) + u" / "_s + clockText(d);
        m_dial.show(s);
    }
}

void Machine::step()
{
    const double t = now(), dt = qBound(0.0, (t - m_last) / 1000, 0.1);
    m_last = t;
    bool moving = false;
    for (Glide *g : {&m_sunk, &m_rx, &m_ry, &m_rs, &m_plat, &m_cardIn, &m_slv, &m_armTurn, &m_lift, &m_spin, &m_stripIn, &m_keyHot}) {
        moving |= g->moving();
        g->step(t);
    }
    moving |= m_rack.step(dt, t);
    moving |= m_card.step(dt);
    moving |= m_panel.step(t);
    if (m_mode == Mode::Playing && !m_armTurn.moving())
        m_armTurn.set(m_armTurn + (armNow() - m_armTurn) * qMin(1.0, dt * 8));
    m_angle = std::fmod(m_angle + m_spin * dt * (m_album.single ? 270 : 200), 360);
    // Tied to time, not to frames: the light behaves the same on any monitor.
    m_level += (m_levelTarget - m_level) * (1 - std::exp(-dt * (m_levelTarget > m_level ? 42 : 5.7)));
    if (m_quality == 0)
        m_bubbles.step(dt, m_level);
    m_moving = moving;
    m_busy = moving || m_spin > 0.001;
    updateDial();
}

void Machine::paint(QPainter &p, const QSizeF &size, double dpr)
{
    dpr = qBound(1.0, m_quality > 1 ? 1.0 : dpr, 2.5);
    if (size.isEmpty())
        return;
    if (size != m_size || dpr != m_dpr) {
        resize(size, dpr);
        m_last = now(); // the pause must not look like a jump
    }
    step();
    const double t = now(), u = m_L.u, h = m_L.stage.height();
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);

    m_wall.draw(p);
    p.save();
    p.translate(m_stageAt);
    const bool browse = m_mode == Mode::Browse;
    if (!browse) {
        const double off = 1 - m_plat, fall = off * h * 1.1;
        if (m_slv > 0) {
            p.save();
            p.translate(m_G.sleeveX - (1 - m_slv) * (m_G.sleeveX + m_G.sleeve * 1.2) + m_G.sleeve / 2, m_G.sleeveY + m_G.sleeve / 2);
            p.rotate(-4 - (1 - m_slv) * 12);
            if (const auto &art = m_rack.artOf(m_album); art.ready() && !m_L.tall) {
                m_sleeveShadow.draw(p);
                const double k = m_G.sleeve / (art.sleeve.image.width() - 2), half = m_G.sleeve / 2 + k;
                p.drawImage(QRectF(-half, -half, half * 2, half * 2), art.sleeve.image);
            }
            p.restore();
        }
        if (m_plat > 0) {
            p.save();
            p.translate(m_G.cx, m_G.cy + fall);
            m_platter.draw(p);
            p.restore();
        }
        p.save();
        p.translate(m_rx, m_ry);
        p.scale(m_rs, m_rs);
        p.save();
        p.rotate(m_angle);
        m_disc.draw(p);
        p.restore();
        m_sheen.draw(p);
        p.restore();
        if (m_plat > 0) {
            p.save();
            p.translate(m_G.px + m_lift * u * 0.5, m_G.py - m_lift * u * 0.9 + fall);
            p.rotate(m_armTurn);
            p.scale(1 + m_lift * 0.018, 1 + m_lift * 0.018);
            m_arm.draw(p);
            p.restore();
        }
        m_card.paint(p, m_cardIn);
    }
    if (m_sunk < 0.995) {
        p.save();
        p.setOpacity(1 - std::pow(m_sunk, 3));
        p.translate(0, m_sunk * h * 0.95);
        m_rack.paint(p, t, !browse);
        p.restore();
    }
    if (m_stripIn > 0 && !m_panel.isOpen()) {
        p.save();
        p.translate(0, (1 - m_stripIn) * (m_G.strip.height() + 10 * u));
        m_strip.draw(p);
        p.restore();
    }
    p.restore();
    m_glass.draw(p);
    if (m_panel.isOpen())
        p.fillRect(m_L.stage.adjusted(-2, -2, 2, 2), rgba(0, 0, 0, .45));

    // The cabinet has a hole for the window, so whatever sticks out of it is hidden.
    m_cabinet.draw(p);
    if (m_quality < 2)
        m_glow.draw(p, 0.42 + m_level * 0.58);
    if (m_quality == 0)
        m_bubbles.paint(p, t);
    double value = m_settings.volume;
    if (t >= m_volumeUntil) {
        if (browse || m_mode == Mode::Returning)
            value = m_rack.pos() / double(qMax<qsizetype>(1, m_rack.albums().size() - 1));
        else
            value = m_pos / qMax(1.0, m_album.tracks[m_track].duration);
    }
    m_dial.paint(p, value);
    const auto &key = m_key[browse ? 0 : 1];
    if (browse && m_rack.albums().isEmpty()) {
        m_keyOff.draw(p);
    } else if (m_grip == Grip::Key && m_L.key.contains(m_mouse)) {
        p.save();
        p.translate(0, 0.35 * u);
        key[2].draw(p);
        p.restore();
    } else {
        key[0].draw(p);
        key[1].draw(p, m_keyHot);
    }
    m_panel.paint(p);
}

void Machine::simplify()
{
    if (m_quality < 2)
        logLine(u"the picture is slow, decoration level %1"_s.arg(++m_quality));
}

// ------------------------------------------------------------------ choreography

void Machine::setMode(Mode m)
{
    m_mode = m;
    m_dialKey.clear();
    tellDesktop();
    updateCursor(m_mouse);
}

void Machine::start(const Album &chosen, int track, double pos)
{
    if (m_mode != Mode::Browse || m_panel.isOpen() || chosen.tracks.isEmpty())
        return;
    const Album a = chosen; // the shelf may change while the record plays
    ++m_seq;
    m_album = a;
    m_grooves = Grooves::of(a);
    m_track = qBound(0, track, int(a.tracks.size()) - 1);
    m_pos = pos;
    m_noted = false;
    m_noteTimer.stop();
    refreshStrip();
    setMode(Mode::Loading);
    m_card.setAlbum(a);
    m_card.setNow(m_track, true);
    say(Sounds::Key);
    m_player.load(songsOf(a), m_track, pos);
    m_settings.last = a.id;
    m_settings.saveSoon();
    saveSession();

    const Nest n = nest();
    m_disc = {paintShelfDisc(pressOf(a)[2], 512), QRectF(-m_G.D / 2, -m_G.D / 2, m_G.D, m_G.D)};
    m_rack.artOf(a, true);
    paintDisc();
    m_rx.set(n.x);
    m_ry.set(n.y);
    m_rs.set(n.scale);
    m_armTurn.set(armRest());
    m_lift.set(1);
    m_spin.set(0);
    m_plat.set(0);
    m_slv.set(0);
    m_cardIn.set(0);
    m_angle = 0;
    const double t = now();
    after(90, [this] { say(Sounds::Whirr); });
    m_stripIn.to(0, t, 220);
    m_sunk.to(1, t, 760, ease::in);
    m_ry.to(m_rack.cy() - m_rack.size() * 0.42, t, 330);
    m_plat.to(1, t, 760, ease::out, 260);
    m_slv.to(1, t, 760, ease::out, 260);
    m_cardIn.to(1, t, 560, ease::out, 520);
    after(300, [this] {
        const double t = now();
        m_rx.to(m_G.cx, t, 760);
        m_ry.to(m_G.cy, t, 760);
        m_rs.to(1, t, 760);
        after(740, [this] {
            say(Sounds::Land);
            m_spin.to(1, now(), 800);
            drop(720, m_settings.sounds ? 720 : 60);
        });
    });
}

void Machine::drop(int travel, int hush)
{
    m_armTurn.to(armNow(), now(), travel);
    after(travel + 30, [this, hush] {
        m_lift.to(0, now(), 190, ease::in);
        after(180, [this, hush] {
            if (hush > 100)
                say(Sounds::Needle);
            after(hush, [this] {
                setMode(Mode::Playing);
                m_player.run(true);
            });
        });
    });
}

void Machine::jump(int track, double pos)
{
    if (m_mode != Mode::Playing && m_mode != Mode::Paused)
        return;
    ++m_seq;
    m_track = track;
    m_pos = pos;
    setMode(Mode::Loading);
    m_card.setNow(track);
    m_player.load(songsOf(m_album), track, pos);
    say(Sounds::Lift);
    m_levelTarget = 0;
    m_lift.to(1, now(), 130, ease::out);
    m_spin.to(1, now(), 400);
    after(130, [this] { drop(330, 40); });
}

void Machine::skip(int d)
{
    if (m_mode != Mode::Playing && m_mode != Mode::Paused)
        return;
    if (d < 0 && (m_pos > 4 || m_track == 0))
        jump(m_track, 0);
    else if (const int i = m_track + d; i >= 0 && i < m_album.tracks.size())
        jump(i, 0);
}

void Machine::pause()
{
    if (m_mode == Mode::Playing) {
        ++m_seq;
        setMode(Mode::Paused);
        m_player.run(false);
        m_levelTarget = 0;
        say(Sounds::Lift);
        m_lift.to(1, now(), 160, ease::out);
        m_spin.to(0, now(), 1100, ease::out);
    } else if (m_mode == Mode::Paused) {
        ++m_seq;
        setMode(Mode::Loading);
        m_spin.to(1, now(), 500);
        after(260, [this] { drop(60, 40); });
    }
}

void Machine::stop(std::function<void()> then)
{
    if (m_mode == Mode::Browse || m_mode == Mode::Returning)
        return;
    ++m_seq;
    setMode(Mode::Returning);
    m_player.stop();
    QFile::remove(m_home + u"/session.json"_s);
    say(Sounds::Key);
    m_levelTarget = 0;
    m_card.setHover(-1);
    if (m_pending)
        setAlbums(*std::exchange(m_pending, std::nullopt));
    const auto &albums = m_rack.albums();
    for (int i = 0; i < albums.size(); ++i)
        if (albums[i].id == m_album.id) {
            m_rack.go(i, true);
            m_rack.settle();
        }
    if (!m_noted)
        refreshStrip();
    const double t = now();
    m_lift.to(1, t, 120, ease::out);
    m_armTurn.to(armRest(), t, 420, ease::io, 80);
    m_spin.to(0, t, 700, ease::out);
    m_cardIn.to(0, t, 420, ease::in);
    after(380, [this, then = std::move(then)] {
        say(Sounds::Whirr);
        const double t = now();
        const Nest n = nest();
        m_plat.to(0, t, 620, ease::in, 120);
        m_slv.to(0, t, 620, ease::in, 120);
        m_rx.to(n.x, t, 760);
        m_ry.to(n.y, t, 760);
        m_rs.to(n.scale, t, 760);
        m_sunk.to(0, t, 760, ease::out, 60);
        after(840, [this, then] {
            ++m_discJob;
            m_disc = {};
            setMode(Mode::Browse);
            if (m_pending) // came while the record was on its way
                setAlbums(*std::exchange(m_pending, std::nullopt));
            refreshStrip();
            m_stripIn.to(1, now(), 240);
            if (then)
                then();
        });
    });
}

void Machine::finish(bool mayContinue)
{
    stop([this, id = m_album.id, mayContinue] {
        const auto n = m_rack.albums().size();
        if (!m_settings.endless || !mayContinue || n < 1)
            return;
        after(250, [this, id, n] {
            if (m_mode != Mode::Browse || m_rack.albums().size() != n)
                return;
            int i = 0;
            while (i < n && m_rack.albums()[i].id != id)
                ++i;
            m_rack.go(double((i + 1) % n));
            m_rack.settle();
            after(500, [this] {
                if (m_mode == Mode::Browse && m_rack.current())
                    start(*m_rack.current());
            });
        });
    });
}

// ------------------------------------------------------------------ the shelf

void Machine::gotAlbums(const QList<Album> &albums, bool finished, int left)
{
    m_shelf = !finished ? Shelf::Scanning : albums.isEmpty() ? Shelf::Nothing : Shelf::Ready;
    m_left = left;
    const auto &shown = m_pending ? *m_pending : m_rack.albums();
    if (albums != shown) {
        if (m_mode == Mode::Browse)
            setAlbums(albums); // m_pending is always empty here
        else
            m_pending = albums;
    }
    m_dialKey.clear();
    if (finished && std::exchange(m_asked, false))
        albums.isEmpty() ? notice(words().nothingHint, words().nothing) : notice(words().records.arg(albums.size()), words().refreshed);
    refreshStrip();

    if (m_resume && !albums.isEmpty()) { // crashed in the middle of a song: put the needle back where it was
        QFile f(m_home + u"/session.json"_s);
        const QJsonObject s = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        for (int i = 0; i < albums.size(); ++i) {
            if (albums[i].id != s[u"album"_s].toString() || m_mode != Mode::Browse)
                continue;
            m_resume = false;
            m_rack.go(i, true);
            m_rack.settle();
            start(albums[i], s[u"track"_s].toInt(), s[u"pos"_s].toDouble());
            break;
        }
        if (finished)
            m_resume = false;
    }
}

void Machine::setAlbums(const QList<Album> &albums)
{
    m_rack.setAlbums(albums);
    // Come back to the record that was on last time.
    if (m_restored || m_touched)
        return;
    for (int i = 0; i < albums.size(); ++i)
        if (albums[i].id == m_settings.last) {
            m_rack.go(i, true);
            m_rack.settle();
            m_restored = true;
        }
}

void Machine::chooseFolder(const QString &path)
{
    if (path.isEmpty())
        return;
    openPanel(false);
    if (path != m_settings.root) {
        m_settings.root = path;
        m_settings.save();
        m_panel.setFolder(QDir::toNativeSeparators(path));
        m_shelf = Shelf::Scanning;
        m_left = 0;
        if (m_mode == Mode::Browse) {
            m_rack.setAlbums({});
        } else {
            m_pending = QList<Album>();
            stop();
        }
        m_dialKey.clear();
        refreshStrip();
    }
    m_librarian.setRoot(path);
}

// ------------------------------------------------------------------ hands

void Machine::setVolume(double v)
{
    m_settings.volume = std::round(qBound(0.0, v, 1.0) * 50) / 50;
    m_player.setVolume(m_settings.volume);
    m_settings.saveSoon();
    m_volumeUntil = now() + 1500;
}

void Machine::pressKey()
{
    if (m_mode != Mode::Browse)
        stop();
    else if (!m_rack.albums().isEmpty())
        emit m_rack.picked(m_rack.heading()); // quick fingers mean the record that is on its way
}

void Machine::openPanel(bool on)
{
    m_panel.open(on);
    updateCursor(m_mouse);
}

void Machine::usePanel(ServicePanel::Part part)
{
    if (part == ServicePanel::Pick) {
        emit folderDialogRequested(m_settings.root);
        return;
    }
    if (part == ServicePanel::Rescan) {
        lookAgain();
        return;
    }
    if (part == ServicePanel::Nothing)
        return;
    bool &value = part == ServicePanel::Sounds ? m_settings.sounds : m_settings.endless;
    value = !value;
    m_settings.saveSoon();
    m_panel.setSwitches(m_settings.sounds, m_settings.endless, now());
    say(Sounds::Key);
}

// New music is noticed without this, but not on every network drive.
void Machine::lookAgain()
{
    if (m_settings.root.isEmpty()) {
        emit folderDialogRequested({});
        return;
    }
    openPanel(false);
    m_asked = true;
    notice({}, words().looking + u'…');
    m_librarian.rescan();
}

// Typing a name flips straight to it, whichever keyboard layout is on.
void Machine::type(const QString &text)
{
    static const QString en = u"qwertyuiop[]asdfghjkl;'zxcvbnm,."_s, ru = u"йцукенгшщзхъфывапролджэячсмитьбю"_s;
    m_typed = now() - m_typedAt < 1200 ? m_typed + text.toLower() : text.toLower();
    m_typedAt = now();
    QString swapped;
    for (const QChar c : std::as_const(m_typed)) {
        const auto i = en.indexOf(c), j = ru.indexOf(c);
        swapped += i >= 0 ? ru[i] : j >= 0 ? en[j] : c;
    }
    const auto plain = [](QString s) {
        s = s.toLower().replace(u'ё', u'е');
        for (const auto &article : {u"the "_s, u"a "_s})
            if (s.startsWith(article) && s.size() > article.size())
                return s.mid(article.size());
        return s;
    };
    const auto &albums = m_rack.albums();
    for (const QString &q : {plain(m_typed), plain(swapped)})
        for (const bool byArtist : {true, false})
            for (int i = 0; i < albums.size(); ++i)
                if (plain(byArtist ? albums[i].artist : albums[i].title).startsWith(q)) {
                    m_rack.go(i);
                    m_rack.settle();
                    return;
                }
}

void Machine::keyPress(QKeyEvent *e)
{
    // By position as well as by letter, so it works in the Russian layout too.
#if defined(Q_OS_WIN)
    const bool q = e->key() == Qt::Key_Q || e->nativeVirtualKey() == 'Q';
#elif defined(Q_OS_MACOS)
    const bool q = e->key() == Qt::Key_Q || e->nativeVirtualKey() == 0x0C;
#else
    const bool q = e->key() == Qt::Key_Q || e->key() == 0x0419 || e->nativeScanCode() == 24;
#endif
    const auto mods = e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    if (q && mods == Qt::ControlModifier) { // on a Mac this is the Command key
        emit quitRequested();
        return;
    }
    const bool browse = m_mode == Mode::Browse, repeat = e->isAutoRepeat();
    if ((e->key() == Qt::Key_F5 || e->key() == Qt::Key_Refresh) && !mods) {
        if (!repeat)
            lookAgain();
        return;
    }
    if (m_panel.isOpen()) {
        switch (e->key()) {
        case Qt::Key_F2: case Qt::Key_Escape: openPanel(false); break;
        case Qt::Key_Tab: case Qt::Key_Down: m_panel.moveFocus(1); break;
        case Qt::Key_Backtab: case Qt::Key_Up: m_panel.moveFocus(-1); break;
        case Qt::Key_Space: case Qt::Key_Return: case Qt::Key_Enter:
            if (!repeat)
                usePanel(m_panel.focus());
            break;
        default: break;
        }
        return;
    }
    if (mods)
        return;
    m_touched = true;
    switch (e->key()) {
    case Qt::Key_F2: openPanel(true); break;
    case Qt::Key_Up: setVolume(m_settings.volume + 0.04); break;
    case Qt::Key_Down: setVolume(m_settings.volume - 0.04); break;
    case Qt::Key_Right: browse ? m_rack.by(1) : repeat ? void() : skip(1); break;
    case Qt::Key_Left: browse ? m_rack.by(-1) : repeat ? void() : skip(-1); break;
    case Qt::Key_PageDown: if (browse) m_rack.by(10); break;
    case Qt::Key_PageUp: if (browse) m_rack.by(-10); break;
    case Qt::Key_Home: if (browse) m_rack.go(0); break;
    case Qt::Key_End: if (browse) m_rack.go(double(m_rack.albums().size()) - 1); break;
    case Qt::Key_Return: case Qt::Key_Enter: if (browse && !repeat) pressKey(); break;
    case Qt::Key_Escape: case Qt::Key_Backspace: case Qt::Key_MediaStop: if (!browse) stop(); break;
    case Qt::Key_MediaNext: skip(1); break;
    case Qt::Key_MediaPrevious: skip(-1); break;
    case Qt::Key_MediaPlay: case Qt::Key_MediaPause: case Qt::Key_MediaTogglePlayPause: if (!repeat) pause(); break;
    case Qt::Key_Space:
        if (repeat)
            break;
        if (!browse)
            pause();
        else if (!m_typed.isEmpty() && now() - m_typedAt < 1200)
            type(u" "_s);
        else
            pressKey();
        break;
    default:
        if (browse && !e->text().isEmpty() && e->text()[0].isPrint())
            type(e->text());
    }
}

std::optional<Machine::Spot> Machine::under(const QPointF &s) const
{
    const double r = std::hypot(s.x() - m_rx, s.y() - m_ry) / (m_G.D / 2 * m_rs);
    if (r > 0.99 || r < m_grooves.inner - 0.03)
        return std::nullopt;
    const double at = qBound(0.0, m_grooves.second(r), qMax(0.0, m_grooves.total - 0.5));
    int i = int(m_grooves.starts.size()) - 1;
    while (i > 0 && m_grooves.starts[i] > at)
        --i;
    return Spot{i, r >= m_grooves.outer ? 0 : qMax(0.0, at - m_grooves.starts[i])};
}

bool Machine::overLabel(const QPointF &s) const { return std::hypot(s.x() - m_rx, s.y() - m_ry) < m_G.D / 2 * m_rs * (m_grooves.inner - 0.03); }

void Machine::mousePress(const QPointF &p)
{
    m_touched = true;
    m_mouse = p;
    m_grip = Grip::None;
    m_rack.letGo();
    const QPointF d = p - m_L.lock;
    const bool onLock = std::hypot(d.x(), d.y()) < m_L.lockR * 1.5;
    if (m_panel.isOpen()) {
        if (m_panel.contains(p)) {
            m_grip = Grip::Panel;
            m_panel.dropFocus();
            m_panel.setHover(m_panel.partAt(p));
            m_panel.setPressed(true);
        } else {
            openPanel(false);
        }
        return;
    }
    if (onLock) {
        m_grip = Grip::Lock;
    } else if (m_L.key.contains(p)) {
        m_grip = Grip::Key;
    } else if (m_L.dial.contains(p)) {
        m_grip = Grip::Dial;
        if (m_mode == Mode::Browse && !m_rack.albums().isEmpty())
            m_rack.go(m_dial.valueAt(p.x()) * double(m_rack.albums().size() - 1));
    } else if (m_L.stage.contains(p)) {
        m_grip = m_mode == Mode::Browse ? Grip::Shelf : Grip::Deck;
        if (m_grip == Grip::Shelf)
            m_rack.press(toStage(p), now());
    }
}

void Machine::mouseMove(const QPointF &p, bool held)
{
    m_mouse = p;
    if (!held) {
        m_grip = Grip::None;
        m_rack.letGo();
    }
    if (m_grip == Grip::Shelf)
        m_rack.drag(toStage(p), now());
    else if (m_grip == Grip::Dial && m_mode == Mode::Browse && !m_rack.albums().isEmpty())
        m_rack.go(m_dial.valueAt(p.x()) * double(m_rack.albums().size() - 1));
    updateCursor(p);
}

void Machine::mouseRelease(const QPointF &p)
{
    m_mouse = p;
    const Grip grip = std::exchange(m_grip, Grip::None);
    const QPointF s = toStage(p);
    m_panel.setPressed(false);
    switch (grip) {
    case Grip::Panel: usePanel(m_panel.partAt(p)); break;
    case Grip::Lock: openPanel(true); break;
    case Grip::Key: if (m_L.key.contains(p)) pressKey(); break;
    case Grip::Shelf: m_rack.release(s, now()); break;
    case Grip::Dial:
        if (m_mode == Mode::Playing || m_mode == Mode::Paused)
            jump(m_track, m_dial.valueAt(p.x()) * qMax(0.0, m_album.tracks[m_track].duration - 1));
        break;
    case Grip::Deck:
        if (m_mode != Mode::Playing && m_mode != Mode::Paused)
            break;
        if (const int i = m_card.trackAt(s); i >= 0)
            jump(i, 0);
        else if (const auto spot = under(s))
            jump(spot->track, spot->pos);
        else if (overLabel(s))
            pause();
        break;
    case Grip::None: break;
    }
    updateCursor(p);
}

void Machine::updateCursor(const QPointF &p)
{
    if (m_dpr <= 0)
        return;
    Qt::CursorShape shape = Qt::ArrowCursor;
    const QPointF d = p - m_L.lock, s = toStage(p);
    const bool open = m_panel.isOpen(), onKey = !open && m_L.key.contains(p) && !m_rack.albums().isEmpty();
    if (open) {
        const auto part = m_panel.partAt(p);
        m_panel.setHover(part);
        if (part != ServicePanel::Nothing)
            shape = Qt::PointingHandCursor;
    } else if (onKey || std::hypot(d.x(), d.y()) < m_L.lockR * 1.5) {
        shape = Qt::PointingHandCursor;
    } else if (m_L.dial.contains(p)) {
        shape = Qt::SizeHorCursor;
    } else if (m_mode == Mode::Browse) {
        if (m_L.stage.contains(p) && m_rack.itemAt(s) >= 0)
            shape = Qt::PointingHandCursor;
    } else if (m_mode != Mode::Returning) {
        int over = m_card.trackAt(s);
        if (over >= 0 || overLabel(s)) {
            shape = Qt::PointingHandCursor;
        } else if (const auto spot = under(s)) {
            over = spot->track;
            shape = Qt::PointingHandCursor;
        }
        m_card.setHover(over);
    }
    if (onKey != m_overKey) {
        m_overKey = onKey;
        m_keyHot.to(onKey, now(), 120);
    }
    if (m_window->cursor().shape() != shape && (m_idle.isActive() || open))
        m_window->setCursor(shape);
}

void Machine::wakeCursor()
{
    m_idle.start();
    if (m_window->cursor().shape() == Qt::BlankCursor)
        m_window->setCursor(Qt::ArrowCursor);
}

void Machine::wheel(QWheelEvent *e)
{
    if (m_panel.isOpen())
        return;
    m_touched = true;
    const QPoint a = e->angleDelta();
    const double d = -(std::abs(a.x()) > std::abs(a.y()) ? a.x() : a.y()) / 120.0;
    if (m_mode == Mode::Browse) {
        m_rack.go((m_rack.moving() ? m_rack.target() : std::round(m_rack.target())) + d);
        return;
    }
    if (m_card.listContains(toStage(e->position()))) {
        m_card.scrollBy(d * 8 * m_L.u);
        return;
    }
    m_wheel += d;
    if (std::abs(m_wheel) >= 0.5) {
        setVolume(m_settings.volume - std::copysign(0.04, m_wheel));
        m_wheel = 0;
    }
}

bool Machine::event(QEvent *e)
{
    switch (e->type()) {
    case QEvent::KeyPress:
        keyPress(static_cast<QKeyEvent *>(e));
        break;
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
        wakeCursor();
        if (static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton)
            mousePress(static_cast<QMouseEvent *>(e)->position());
        break;
    case QEvent::MouseMove: {
        const auto *m = static_cast<QMouseEvent *>(e);
        if (m->position() == m_mouse)
            break;
        wakeCursor();
        mouseMove(m->position(), m->buttons() & Qt::LeftButton);
        break;
    }
    case QEvent::MouseButtonRelease:
        if (static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton)
            mouseRelease(static_cast<QMouseEvent *>(e)->position());
        break;
    case QEvent::Wheel:
        wakeCursor();
        wheel(static_cast<QWheelEvent *>(e));
        break;
    default:
        return QObject::event(e);
    }
    emit frameNeeded();
    return true;
}

// ------------------------------------------------------------------ the rest of the world

void Machine::tellDesktop()
{
    if (m_mode == Mode::Browse || m_mode == Mode::Returning) {
        m_desktop.update(Desktop::State::Stopped);
        return;
    }
    const Track &t = m_album.tracks[m_track];
    m_desktop.update(m_mode == Mode::Paused ? Desktop::State::Paused : Desktop::State::Playing, t.title, t.artist.isEmpty() ? m_album.artist : t.artist, m_album.title);
}

void Machine::saveSession()
{
    if (m_mode != Mode::Loading && m_mode != Mode::Playing && m_mode != Mode::Paused)
        return;
    QFile f(m_home + u"/session.json"_s);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(QJsonDocument(QJsonObject{{u"album"_s, m_album.id}, {u"track"_s, m_track}, {u"pos"_s, m_pos}}).toJson(QJsonDocument::Compact));
}

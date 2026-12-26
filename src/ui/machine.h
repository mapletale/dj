#pragma once
#include "../audio/player.h"
#include "../audio/sounds.h"
#include "../library/librarianclient.h"
#include "../system/desktop.h"
#include "../system/settings.h"
#include "bubbles.h"
#include "cabinet.h"
#include "dial.h"
#include "plate.h"
#include "rack.h"
#include "servicepanel.h"
#include "trackcard.h"
#include "tween.h"

#include <QElapsedTimer>
#include <QObject>
#include <QThreadPool>
#include <functional>
#include <optional>

class QKeyEvent;
class QMouseEvent;
class QWheelEvent;
class QWindow;

// The jukebox itself: what happens when somebody turns the shelf, presses the key or the needle
// reaches the end. It draws with a plain QPainter, so the same picture comes out of a graphics
// card and out of the processor.
class Machine : public QObject
{
    Q_OBJECT
public:
    enum class Mode { Browse, Loading, Playing, Paused, Returning };

    Machine(const QString &home, QWindow *window, QObject *parent = nullptr);
    ~Machine() override;

    void begin(bool resume);                                     // resume: after a crash, go on from the same place
    void paint(QPainter &p, const QSizeF &size, double dpr);
    bool busy() const { return m_busy; }                         // something moves faster than a bubble
    bool moving() const { return m_moving; }                     // something besides the record turns
    bool event(QEvent *e) override;                              // input, passed on by the window
    void simplify();                                             // a slow computer: give up decoration, not smoothness

    // For tests.
    Mode mode() const { return m_mode; }
    int track() const { return m_track; }
    double pos() const { return m_pos; }
    const Rack &rack() const { return m_rack; }
    const Layout &layout() const { return m_L; }
    const Deck &deck() const { return m_G; }
    const TrackCard &card() const { return m_card; }
    const ServicePanel &panel() const { return m_panel; }
    Settings &settings() { return m_settings; }
    void chooseFolder(const QString &path);
    bool painted() const { return !m_rack.painting() && m_discJobs == 0; }
    bool settled() const { return m_resizeDone && !m_busy; }

signals:
    void quitRequested();
    void folderDialogRequested(const QString &startAt);
    void frameNeeded();

private:
    double now() const { return double(m_clock.nsecsElapsed()) / 1e6; }
    // Runs later, unless something else has happened to the record in the meantime.
    void after(int ms, std::function<void()> then);

    void resize(const QSizeF &size, double dpr);
    void paintDisc();
    void step();

    void start(const Album &a, int track = 0, double pos = 0);
    void drop(int travel, int hush);
    void jump(int track, double pos);
    void skip(int d);
    void pause();
    void stop(std::function<void()> then = {});
    void finish(bool mayContinue);
    void setMode(Mode m);

    void gotAlbums(const QList<Album> &albums, bool finished, int left);
    void setAlbums(const QList<Album> &albums);
    void refreshStrip();
    void notice(const QString &small, const QString &big);
    void updateDial();
    void setVolume(double v);
    void say(Sounds::Name s);
    void type(const QString &text);
    void openPanel(bool on);
    void usePanel(ServicePanel::Part part);
    void lookAgain();
    void tellDesktop();
    void saveSession();
    void pressKey();

    void keyPress(QKeyEvent *e);
    void mousePress(const QPointF &p);
    void mouseMove(const QPointF &p, bool held);
    void mouseRelease(const QPointF &p);
    void wheel(QWheelEvent *e);
    void updateCursor(const QPointF &p);
    void wakeCursor();

    struct Nest { double x, y, scale; };
    Nest nest() const;               // where a record sits while it waits on the shelf
    double armRest() const { return m_G.armAt(1.14); }
    double armNow() const;
    struct Spot { int track; double pos; };
    std::optional<Spot> under(const QPointF &stagePoint) const; // the place in the music under the pointer
    bool overLabel(const QPointF &stagePoint) const;
    QPointF toStage(const QPointF &p) const { return p - m_stageAt; }

    QString m_home;
    QWindow *m_window;
    QElapsedTimer m_clock;
    Settings m_settings;
    LibrarianClient m_librarian;
    Player m_player;
    Sounds m_sounds;
    Desktop m_desktop;

    Mode m_mode = Mode::Browse;
    int m_seq = 0; // cancels stale choreography
    Album m_album;
    Grooves m_grooves;
    int m_track = 0;
    double m_pos = 0;
    int m_failures = 0;
    std::optional<QList<Album>> m_pending;
    enum class Shelf { Empty, Scanning, Ready, Nothing, Gone } m_shelf = Shelf::Empty;
    int m_left = 0;
    bool m_asked = false; // somebody wants to know when the folder has been read again
    bool m_restored = false, m_touched = false, m_resume = false;

    // geometry and artwork
    QSizeF m_size;
    double m_dpr = 0;
    Layout m_L;
    Deck m_G;
    QPointF m_stageAt;
    bool m_resizeDone = false;
    Plate m_cabinet, m_wall, m_glass;
    Sprite m_glow;
    Sprite m_disc, m_sheen, m_platter, m_arm, m_sleeveShadow;
    double m_sheenLabel = 0;
    QThreadPool m_painter;
    int m_discJob = 0, m_discJobs = 0;
    Sprite m_strip;
    Sprite m_key[2][3]; // play or stop; at rest, under the pointer, pressed
    Sprite m_keyOff;
    Rack m_rack;
    TrackCard m_card;
    ServicePanel m_panel;
    Dial m_dial;
    Bubbles m_bubbles;

    // motion
    Glide m_sunk, m_rx, m_ry, m_rs{1}, m_plat, m_cardIn, m_slv, m_armTurn, m_lift{1}, m_spin, m_stripIn{1}, m_keyHot;
    double m_angle = 0, m_level = 0, m_levelTarget = 0;
    double m_last = 0;
    bool m_busy = true, m_moving = true;
    int m_quality = 0;

    // small talk
    QString m_noteSmall, m_noteBig;
    bool m_noted = false;
    QTimer m_noteTimer;
    QString m_stripKey, m_dialKey;
    double m_volumeUntil = 0, m_lastFlip = -1000;
    QString m_typed;
    double m_typedAt = -10000;

    // hands
    enum class Grip { None, Key, Lock, Dial, Shelf, Deck, Panel } m_grip = Grip::None;
    QPointF m_mouse{-1, -1};
    bool m_overKey = false;
    double m_wheel = 0;
    QTimer m_idle, m_session;
    qint64 m_lastBeat = 0;
};

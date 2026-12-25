#include "desktop.h"

#include <QtGlobal>

#if defined(Q_OS_WIN)
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <IOKit/pwr_mgt/IOPMLib.h>
#else
#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QVariantMap>
#endif

#if defined(Q_OS_WIN)

struct Desktop::Private { };
Desktop::Desktop(QObject *parent) : QObject(parent), d(new Private) { }
Desktop::~Desktop() { keepAwake(false); }
void Desktop::keepAwake(bool on) { SetThreadExecutionState(on ? ES_CONTINUOUS | ES_SYSTEM_REQUIRED : ES_CONTINUOUS); }
void Desktop::update(State state, const QString &, const QString &, const QString &) { keepAwake(state == State::Playing); }

#elif defined(Q_OS_MACOS)

struct Desktop::Private { IOPMAssertionID assertion = kIOPMNullAssertionID; };
Desktop::Desktop(QObject *parent) : QObject(parent), d(new Private) { }
Desktop::~Desktop() { keepAwake(false); }
void Desktop::keepAwake(bool on)
{
    if (on == (d->assertion != kIOPMNullAssertionID))
        return;
    if (on) {
        IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleSystemSleep, kIOPMAssertionLevelOn, CFSTR("Dornix Jukebox is playing"), &d->assertion);
    } else {
        IOPMAssertionRelease(d->assertion);
        d->assertion = kIOPMNullAssertionID;
    }
}
void Desktop::update(State state, const QString &, const QString &, const QString &) { keepAwake(state == State::Playing); }

#else

class MprisRoot : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ no CONSTANT)
    Q_PROPERTY(bool CanRaise READ yes CONSTANT)
    Q_PROPERTY(bool HasTrackList READ no CONSTANT)
    Q_PROPERTY(QString Identity READ identity CONSTANT)
    Q_PROPERTY(QString DesktopEntry READ entry CONSTANT)
    Q_PROPERTY(QStringList SupportedUriSchemes READ none CONSTANT)
    Q_PROPERTY(QStringList SupportedMimeTypes READ none CONSTANT)
public:
    explicit MprisRoot(Desktop *p) : QDBusAbstractAdaptor(p), m_desktop(p) { }
    bool yes() const { return true; }
    bool no() const { return false; }
    QString identity() const { return QStringLiteral("Dornix Jukebox"); }
    QString entry() const { return QStringLiteral("dornix-jukebox"); }
    QStringList none() const { return {}; }
public slots:
    void Raise() { emit m_desktop->raise(); }
    void Quit() { }
private:
    Desktop *m_desktop;
};

class MprisPlayer : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ status)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Rate READ one CONSTANT)
    Q_PROPERTY(double MinimumRate READ one CONSTANT)
    Q_PROPERTY(double MaximumRate READ one CONSTANT)
    Q_PROPERTY(double Volume READ one CONSTANT)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(bool CanGoNext READ active)
    Q_PROPERTY(bool CanGoPrevious READ active)
    Q_PROPERTY(bool CanPlay READ active)
    Q_PROPERTY(bool CanPause READ active)
    Q_PROPERTY(bool CanSeek READ no CONSTANT)
    Q_PROPERTY(bool CanControl READ yes CONSTANT)
public:
    explicit MprisPlayer(Desktop *p) : QDBusAbstractAdaptor(p), m_desktop(p) { }
    Desktop::State state = Desktop::State::Stopped;
    QVariantMap data;
    QString status() const { return state == Desktop::State::Playing ? QStringLiteral("Playing") : state == Desktop::State::Paused ? QStringLiteral("Paused") : QStringLiteral("Stopped"); }
    QVariantMap metadata() const { return data; }
    double one() const { return 1; }
    qlonglong position() const { return 0; }
    bool yes() const { return true; }
    bool no() const { return false; }
    bool active() const { return state != Desktop::State::Stopped; }
public slots:
    void Next() { emit m_desktop->mediaKey(Qt::Key_MediaNext); }
    void Previous() { emit m_desktop->mediaKey(Qt::Key_MediaPrevious); }
    void PlayPause() { emit m_desktop->mediaKey(Qt::Key_MediaTogglePlayPause); }
    void Play() { if (state == Desktop::State::Paused) PlayPause(); }
    void Pause() { if (state == Desktop::State::Playing) PlayPause(); }
    void Stop() { emit m_desktop->mediaKey(Qt::Key_MediaStop); }
private:
    Desktop *m_desktop;
};

struct Desktop::Private {
    MprisPlayer *player = nullptr;
    bool awake = false;
    QDBusUnixFileDescriptor inhibitor; // closing it lets the computer sleep again
};

Desktop::Desktop(QObject *parent) : QObject(parent), d(new Private)
{
    new MprisRoot(this);
    d->player = new MprisPlayer(this);
    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.registerObject(QStringLiteral("/org/mpris/MediaPlayer2"), this))
        bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.dornixjukebox"));
}
Desktop::~Desktop() = default;

void Desktop::keepAwake(bool on)
{
    if (on == d->awake)
        return;
    d->awake = on;
    d->inhibitor = QDBusUnixFileDescriptor();
    if (!on)
        return;
    auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                               QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
    call << QStringLiteral("idle") << QStringLiteral("Dornix Jukebox") << QStringLiteral("Playing a record") << QStringLiteral("block");
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<QDBusUnixFileDescriptor> reply = *watcher;
        if (reply.isValid() && d->awake)
            d->inhibitor = reply.value();
        watcher->deleteLater();
    });
}

void Desktop::update(State state, const QString &title, const QString &artist, const QString &album)
{
    keepAwake(state == State::Playing);
    d->player->state = state;
    d->player->data.clear();
    if (state != State::Stopped)
        d->player->data = {{QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath("/org/dornix/record"))},
                           {QStringLiteral("xesam:title"), title},
                           {QStringLiteral("xesam:artist"), QStringList{artist}},
                           {QStringLiteral("xesam:album"), album}};
    auto signal = QDBusMessage::createSignal(QStringLiteral("/org/mpris/MediaPlayer2"), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
    const bool active = state != State::Stopped;
    signal << QStringLiteral("org.mpris.MediaPlayer2.Player")
           << QVariantMap{{QStringLiteral("PlaybackStatus"), d->player->status()}, {QStringLiteral("Metadata"), d->player->data},
                          {QStringLiteral("CanGoNext"), active}, {QStringLiteral("CanGoPrevious"), active},
                          {QStringLiteral("CanPlay"), active}, {QStringLiteral("CanPause"), active}}
           << QStringList();
    QDBusConnection::sessionBus().send(signal);
}

#include "desktop.moc"
#endif

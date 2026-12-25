#pragma once
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <functional>

struct mpv_handle;
struct mpv_event;

// One stretch of a music file. Songs of a one-file album are stretches of the same file.
struct Song {
    QString path;
    double start = 0, end = 0; // end 0 means "to the end of the file"
    double duration = 0;
};

// Keeps the music going: owns libmpv and recovers from everything it can. Never waits for
// mpv: every request is asynchronous, so a dying drive cannot freeze the picture.
class Player : public QObject
{
    Q_OBJECT
public:
    explicit Player(const QString &home, QObject *parent = nullptr);
    ~Player() override;

    // Opens the record and fills the buffers. Sound begins when run(true) is called.
    void load(const QList<Song> &songs, int index, double offset, bool run = false);
    void run(bool on);
    void stop();
    void setVolume(double v); // 0..1

signals:
    void progress(int song, double position);
    void level(double loudness); // 0..1, about 25 times a second
    void skipped(int song);      // cannot be read, playing on
    void ended();
    void failed();               // nothing on the record could be played
    void noAudio();              // no sound device; keeps trying

private:
    // Neighbouring stretches of one file are played as one piece, without any seam.
    struct Piece { int first, last; };

    void create();
    void abandon();
    void reload();
    void drain();
    void handle(const mpv_event &e);
    void finished(int piece, bool error, int code);
    void tick();
    void fade(double to, std::function<void()> then = {});
    void applyGain();
    void submit();
    void feed();
    template<typename... A> void command(quint64 tag, const A &...args);
    void setFlag(const char *name, bool on);

    QString m_home;
    mpv_handle *m_mpv = nullptr;

    QList<Song> m_songs;
    QList<Piece> m_pieces;
    QHash<qint64, int> m_pieceOf; // playlist entry id -> piece
    quint32 m_gen = 0;
    bool m_loaded = false; // a record is on
    bool m_running = false;
    bool m_submitting = false; // fading out what played before
    bool m_live = false;   // the current piece really plays, positions can be trusted
    bool m_heard = false;
    int m_song = 0;
    double m_pos = 0;
    int m_piece = -1;
    int m_fed = 0; // pieces already handed to mpv

    double m_volume = 1, m_gain = 1, m_gainTarget = 1;
    std::function<void()> m_afterFade;
    QTimer m_fade, m_tick, m_retry;

    QElapsedTimer m_clock;
    qint64 m_lastReply = 0, m_lastMove = 0;
    bool m_asked = false;
    int m_rescues = 0;
};

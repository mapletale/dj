#include "player.h"

#include "../library/paths.h"
#include "../system/log.h"

#include <QDir>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mpv/client.h>
#include <thread>

namespace {

constexpr int kTickMs = 40;
constexpr int kFadeStepMs = 8;
constexpr double kFadeStep = 0.2;       // five steps hide the click of every start and stop
constexpr qint64 kSilentCoreMs = 8000;  // mpv does not answer at all
constexpr qint64 kStuckMs = 12000;      // answers, but the music does not move
constexpr int kAhead = 200;             // songs handed to mpv in advance
constexpr int kMaxRescues = 3;          // for one place on the record

// What an asynchronous reply belongs to: the kind, the generation, the piece.
enum Tag : quint64 { TagNone, TagLoad, TagPosition, TagLevel };
constexpr quint64 makeTag(Tag t, quint32 gen, quint32 piece = 0) { return quint64(t) << 56 | quint64(gen & 0xFFFFFF) << 32 | piece; }

QByteArray num(double v) { return QByteArray::number(v, 'f', 6); }

} // namespace

Player::Player(const QString &home, QObject *parent) : QObject(parent), m_home(home)
{
    m_clock.start();
    m_fade.setInterval(kFadeStepMs);
    m_fade.setTimerType(Qt::PreciseTimer);
    connect(&m_fade, &QTimer::timeout, this, [this] {
        const double d = m_gainTarget - m_gain;
        m_gain = std::abs(d) <= kFadeStep ? m_gainTarget : m_gain + std::copysign(kFadeStep, d);
        applyGain();
        if (m_gain != m_gainTarget)
            return;
        m_fade.stop();
        if (const auto then = std::exchange(m_afterFade, {}))
            then();
    });
    connect(&m_tick, &QTimer::timeout, this, &Player::tick);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &Player::reload);
    create();
}

Player::~Player()
{
    m_fade.stop();
    if (!m_mpv)
        return;
    mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
    // A core that hangs in a dead drive must not keep the program from closing.
    auto *done = new std::atomic<bool>(false);
    std::thread([h = m_mpv, done] {
        mpv_terminate_destroy(h);
        *done = true;
    }).detach();
    for (int i = 0; i < 200 && !*done; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

void Player::create()
{
    m_mpv = mpv_create();
    if (!m_mpv) {
        logLine(QStringLiteral("mpv_create failed"));
        return;
    }
    const auto option = [this](const char *name, const QByteArray &value) {
        if (const int e = mpv_set_option_string(m_mpv, name, value.constData()); e < 0)
            logLine(QStringLiteral("mpv option %1: %2").arg(QLatin1String(name), QLatin1String(mpv_error_string(e))));
    };
    // The owner may put an mpv.conf next to the settings, for example to send the sound straight
    // to a DAC: audio-exclusive=yes, audio-device=...
    option("config", "yes");
    option("config-dir", QDir::toNativeSeparators(m_home).toUtf8());
    option("load-scripts", "no");
    option("ytdl", "no");
    option("audio-client-name", "Dornix Jukebox");
    // One record is one uninterrupted stream. The device is reopened only when the format
    // really changes, so a lossless file reaches it in its own sample rate.
    option("gapless-audio", "weak");
    option("prefetch-playlist", "yes");
    // Read far ahead: a sleepy drive or a network share must not be heard.
    option("cache", "yes");
    option("demuxer-readahead-secs", "30");
    option("demuxer-max-bytes", "64MiB");
    option("demuxer-max-back-bytes", "8MiB");
    option("af", "@meter:lavfi=[astats=metadata=1:reset=1]");
    if (const int e = mpv_initialize(m_mpv); e < 0) {
        logLine(QStringLiteral("mpv_initialize: %1").arg(QLatin1String(mpv_error_string(e))));
        mpv_destroy(m_mpv);
        m_mpv = nullptr;
        return;
    }
    // Set after mpv.conf was read, so nothing in it can break the machine.
    for (const auto &[name, value] : std::initializer_list<std::pair<const char *, const char *>>{
             {"idle", "yes"}, {"vid", "no"}, {"sid", "no"}, {"audio-display", "no"}, {"keep-open", "no"}, {"loop-file", "no"},
             {"loop-playlist", "no"}, {"shuffle", "no"}, {"autoload-files", "no"}, {"cover-art-auto", "no"}, {"terminal", "no"},
             {"resume-playback", "no"}, {"save-position-on-quit", "no"}, {"pause", "yes"}})
        mpv_set_property_string(m_mpv, name, value);
    mpv_request_log_messages(m_mpv, "error");

    mpv_set_wakeup_callback(m_mpv, [](void *data) {
        auto *player = static_cast<Player *>(data);
        QMetaObject::invokeMethod(player, [player] { player->drain(); }, Qt::QueuedConnection);
    }, this);
    m_asked = false;
    m_lastReply = m_lastMove = m_clock.elapsed();
    m_pieceOf.clear();
    applyGain();
}

// The core is stuck in a call that never returns. Leave it alone and carry on with a new one.
void Player::abandon()
{
    if (!m_mpv)
        return;
    mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
    std::thread([h = std::exchange(m_mpv, nullptr)] { mpv_terminate_destroy(h); }).detach();
}

template<typename... A> void Player::command(quint64 tag, const A &...args)
{
    if (!m_mpv)
        return;
    const char *list[] = {static_cast<const char *>(args)..., nullptr};
    mpv_command_async(m_mpv, tag, list);
}

void Player::setFlag(const char *name, bool on)
{
    if (!m_mpv)
        return;
    int v = on;
    mpv_set_property_async(m_mpv, 0, name, MPV_FORMAT_FLAG, &v);
}

void Player::applyGain()
{
    if (!m_mpv)
        return;
    // mpv cubes its volume; the knob of the jukebox is a square.
    double v = 100 * std::pow(m_volume * m_volume * m_gain, 1.0 / 3);
    mpv_set_property_async(m_mpv, 0, "volume", MPV_FORMAT_DOUBLE, &v);
}

void Player::fade(double to, std::function<void()> then)
{
    m_gainTarget = to;
    m_afterFade = std::move(then);
    m_fade.start();
}

void Player::setVolume(double v)
{
    m_volume = qBound(0.0, v, 1.0);
    applyGain();
}

void Player::load(const QList<Song> &songs, int index, double offset, bool run)
{
    ++m_gen;
    m_songs = songs;
    m_song = qBound(0, index, int(songs.size()) - 1);
    m_pos = offset;
    m_running = run;
    m_heard = m_live = false;
    m_loaded = !songs.isEmpty();
    m_rescues = 0;
    m_retry.stop();
    if (!m_loaded)
        return;
    m_tick.start(kTickMs);
    m_submitting = true;
    if (m_gain > 0 && m_piece >= 0)
        fade(0, [this] { submit(); });
    else
        submit();
}

// Hands the rest of the record to mpv, starting at m_song and m_pos.
void Player::submit()
{
    m_submitting = false;
    m_fade.stop();
    m_afterFade = {};
    m_gain = 0;
    m_pieces.clear();
    m_pieceOf.clear();
    m_piece = -1;
    m_live = false;
    m_lastMove = m_clock.elapsed();
    if (!m_mpv)
        create();
    if (!m_mpv) {
        m_retry.start(3000);
        emit noAudio();
        return;
    }
    applyGain();
    setFlag("pause", true);
    for (int i = m_song; i < m_songs.size(); ++i) {
        const Song &s = m_songs[i];
        if (!m_pieces.isEmpty()) {
            const Song &before = m_songs[i - 1];
            if (before.path == s.path && before.end > 0 && std::abs(before.end - s.start) < 0.001) {
                m_pieces.last().last = i;
                continue;
            }
        }
        m_pieces.append({i, i});
    }
    m_fed = 0;
    feed();
    if (m_running)
        this->run(true);
}

// mpv remembers about a thousand unanswered requests and drops the rest, so a very long record
// is handed over in portions, always well ahead of the needle.
void Player::feed()
{
    const int until = qMin(int(m_pieces.size()), qMax(0, m_piece) + kAhead);
    if (m_fed >= until || (m_fed > 0 && until < m_pieces.size() && until - m_fed < kAhead / 2))
        return;
    for (int p = m_fed; p < until; ++p) {
        const double from = m_songs[m_pieces[p].first].start + (p == 0 ? m_pos : 0);
        const double to = m_songs[m_pieces[p].last].end;
        // Named arguments mean the same in every version of mpv, positional ones do not.
        QByteArray path = nativePath(QDir::toNativeSeparators(m_songs[m_pieces[p].first].path));
        QByteArray start = num(from), end = num(to), name = "loadfile", flags = p == 0 ? "replace" : m_fed == 0 ? "append" : "append-play";
        const auto text = [](QByteArray &b) {
            mpv_node n;
            n.format = MPV_FORMAT_STRING;
            n.u.string = b.data();
            return n;
        };
        const char *optionKeys[2];
        mpv_node optionValues[2];
        mpv_node_list options{0, optionValues, const_cast<char **>(optionKeys)};
        if (from > 0) {
            optionKeys[options.num] = "start";
            optionValues[options.num++] = text(start);
        }
        if (to > 0) {
            optionKeys[options.num] = "end";
            optionValues[options.num++] = text(end);
        }
        const char *keys[] = {"name", "url", "flags", "options"};
        mpv_node values[] = {text(name), text(path), text(flags), {}};
        values[3].format = MPV_FORMAT_NODE_MAP;
        values[3].u.list = &options;
        mpv_node_list map{4, values, const_cast<char **>(keys)};
        mpv_node call;
        call.format = MPV_FORMAT_NODE_MAP;
        call.u.list = &map;
        mpv_command_node_async(m_mpv, makeTag(TagLoad, m_gen, quint32(p)), &call);
    }
    m_fed = until;
}

void Player::reload()
{
    if (!m_loaded)
        return;
    ++m_gen;
    submit();
}

void Player::run(bool on)
{
    m_running = on;
    m_lastMove = m_clock.elapsed();
    if (!m_loaded || m_submitting)
        return; // the pending submit() looks at m_running itself
    if (on) {
        if (m_pos < 0.05) { // the first note is played in full: the sound system reads ahead of the fade
            m_gain = 1;
            applyGain();
        }
        setFlag("pause", false);
        fade(1);
    } else {
        fade(0, [this] { setFlag("pause", true); });
    }
}

void Player::stop()
{
    ++m_gen;
    m_loaded = m_running = m_live = false;
    m_retry.stop();
    m_tick.stop();
    fade(0, [this] {
        m_piece = -1;
        m_pieceOf.clear();
        command(TagNone, "stop");
    });
}

void Player::drain()
{
    while (m_mpv) {
        const mpv_event *e = mpv_wait_event(m_mpv, 0);
        if (e->event_id == MPV_EVENT_NONE)
            break;
        handle(*e);
    }
}

void Player::handle(const mpv_event &e)
{
    m_lastReply = m_clock.elapsed();
    const auto kind = Tag(e.reply_userdata >> 56);
    const bool current = (e.reply_userdata >> 32 & 0xFFFFFF) == (m_gen & 0xFFFFFF);
    switch (e.event_id) {
    case MPV_EVENT_LOG_MESSAGE: {
        const auto *m = static_cast<mpv_event_log_message *>(e.data);
        logLine(QStringLiteral("mpv %1: %2").arg(QString::fromUtf8(m->prefix), QString::fromUtf8(m->text).trimmed()));
        break;
    }
    case MPV_EVENT_COMMAND_REPLY: {
        if (kind != TagLoad || !current)
            break;
        const int piece = int(e.reply_userdata & 0xFFFFFFFF);
        if (e.error < 0) {
            finished(piece, true, e.error);
            break;
        }
        const mpv_node &r = static_cast<mpv_event_command *>(e.data)->result;
        if (r.format == MPV_FORMAT_NODE_MAP)
            for (int i = 0; i < r.u.list->num; ++i)
                if (!std::strcmp(r.u.list->keys[i], "playlist_entry_id"))
                    m_pieceOf.insert(r.u.list->values[i].u.int64, piece);
        break;
    }
    case MPV_EVENT_START_FILE: {
        m_live = false;
        m_piece = m_pieceOf.value(static_cast<mpv_event_start_file *>(e.data)->playlist_entry_id, -1);
        m_lastMove = m_clock.elapsed();
        if (m_piece >= 0 && m_loaded && !m_submitting)
            feed();
        break;
    }
    case MPV_EVENT_PLAYBACK_RESTART:
        m_live = m_piece >= 0;
        m_lastMove = m_clock.elapsed();
        break;
    case MPV_EVENT_END_FILE: {
        const auto *end = static_cast<mpv_event_end_file *>(e.data);
        const int piece = m_pieceOf.value(end->playlist_entry_id, -1);
        if (piece >= 0 && m_loaded && !m_submitting && (end->reason == MPV_END_FILE_REASON_EOF || end->reason == MPV_END_FILE_REASON_ERROR))
            finished(piece, end->reason == MPV_END_FILE_REASON_ERROR, end->error);
        break;
    }
    case MPV_EVENT_GET_PROPERTY_REPLY: {
        if (kind == TagLevel)
            m_asked = false;
        const auto *p = static_cast<mpv_event_property *>(e.data);
        if (!current || !m_loaded || m_submitting || e.error < 0 || !p) // while submitting, mpv still talks about the old place
            break;
        if (kind == TagPosition && p->format == MPV_FORMAT_DOUBLE && m_live && m_piece >= 0) {
            const double at = *static_cast<double *>(p->data);
            const Piece &piece = m_pieces[m_piece];
            int song = piece.last;
            while (song > piece.first && m_songs[song].start > at + 0.02)
                --song;
            const double pos = qMax(0.0, at - m_songs[song].start);
            if (song != m_song || std::abs(pos - m_pos) > 0.001) {
                m_lastMove = m_clock.elapsed();
                if (m_running && pos > 0.2 && !m_heard)
                    m_heard = true;
                if (m_running && m_heard)
                    m_rescues = 0;
            }
            m_song = song;
            m_pos = pos;
            emit progress(song, pos);
        } else if (kind == TagLevel && p->format == MPV_FORMAT_NODE) {
            double loud = 0;
            const mpv_node &n = *static_cast<mpv_node *>(p->data);
            if (m_running && m_live && n.format == MPV_FORMAT_NODE_MAP)
                for (int i = 0; i < n.u.list->num; ++i)
                    if (n.u.list->values[i].format == MPV_FORMAT_STRING && !std::strcmp(n.u.list->keys[i], "lavfi.astats.Overall.Peak_level")) {
                        const double db = QByteArray(n.u.list->values[i].u.string).toDouble();
                        loud = std::isfinite(db) ? std::pow(10, db / 20) * m_gain : 0;
                    }
            emit level(qBound(0.0, loud, 1.0));
        }
        break;
    }
    case MPV_EVENT_SHUTDOWN:
        logLine(QStringLiteral("mpv closed itself"));
        abandon();
        break;
    default:
        break;
    }
}

void Player::finished(int piece, bool error, int code)
{
    const bool last = piece + 1 >= m_pieces.size();
    if (error && code == MPV_ERROR_AO_INIT_FAILED) {
        // No sound device right now. The record waits with the needle in the same place.
        logLine(QStringLiteral("no sound device"));
        m_live = false;
        ++m_gen; // the rest of this playlist would fail the same way
        m_pieceOf.clear();
        command(TagNone, "stop");
        m_retry.start(2000);
        emit noAudio();
        return;
    }
    if (error) {
        logLine(QStringLiteral("cannot play %1: %2").arg(readableName(m_songs[m_pieces[piece].first].path), QLatin1String(mpv_error_string(code))));
        for (int i = m_pieces[piece].first; i <= m_pieces[piece].last; ++i)
            emit skipped(i);
    }
    if (!last)
        return;
    const bool heard = m_heard;
    ++m_gen;
    m_loaded = m_running = m_live = false;
    m_piece = -1;
    m_tick.stop();
    if (heard)
        emit ended();
    else
        emit failed();
}

void Player::tick()
{
    const qint64 now = m_clock.elapsed();
    if (m_mpv && !m_asked) {
        m_asked = true;
        mpv_get_property_async(m_mpv, makeTag(TagPosition, m_gen), "time-pos", MPV_FORMAT_DOUBLE);
        mpv_get_property_async(m_mpv, makeTag(TagLevel, m_gen), "af-metadata/meter", MPV_FORMAT_NODE);
    }
    if (m_retry.isActive() || !m_loaded)
        return;
    const bool silent = m_asked && now - m_lastReply > kSilentCoreMs;
    const bool stuck = m_running && !m_submitting && now - m_lastMove > kStuckMs;
    if (!silent && !stuck)
        return;
    logLine(silent ? QStringLiteral("mpv does not answer, starting another one") : QStringLiteral("the music stands still, starting again"));
    if (++m_rescues > kMaxRescues) {
        m_rescues = 0;
        emit skipped(m_song);
        if (m_song + 1 >= m_songs.size()) {
            const bool heard = m_heard;
            abandon();
            stop();
            heard ? emit ended() : emit failed();
            return;
        }
        ++m_song;
        m_pos = 0;
    }
    ++m_gen;
    abandon();
    create();
    submit();
}

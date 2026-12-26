#include "media.h"

#include "paths.h"
#include "text.h"

#include <QElapsedTimer>
#include <QSet>
#include <memory>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace {

struct FormatCloser { void operator()(AVFormatContext *f) const { avformat_close_input(&f); } };
struct CodecCloser { void operator()(AVCodecContext *c) const { avcodec_free_context(&c); } };
struct PacketFree { void operator()(AVPacket *p) const { av_packet_free(&p); } };
struct FrameFree { void operator()(AVFrame *f) const { av_frame_free(&f); } };
using Format = std::unique_ptr<AVFormatContext, FormatCloser>;

Format open(const QString &path, int *error)
{
    av_log_set_level(AV_LOG_QUIET);
    AVFormatContext *raw = nullptr;
    // "file:" keeps FFmpeg from reading a protocol into an unusual file name.
    *error = avformat_open_input(&raw, ("file:" + nativePath(path)).constData(), nullptr, nullptr);
    if (*error < 0)
        return nullptr;
    Format format(raw);
    *error = avformat_find_stream_info(raw, nullptr);
    return *error < 0 ? nullptr : std::move(format);
}

bool isDiskError(int e)
{
    return e == AVERROR(EIO) || e == AVERROR(ENOENT) || e == AVERROR(EACCES) || e == AVERROR(ENODEV) || e == AVERROR(ETIMEDOUT);
}

void readTags(const AVDictionary *dict, QHash<QString, QString> &tags)
{
    static const QSet<QString> wanted{
        QStringLiteral("title"), QStringLiteral("artist"), QStringLiteral("album"), QStringLiteral("album_artist"),
        QStringLiteral("album artist"), QStringLiteral("albumartist"), QStringLiteral("date"), QStringLiteral("year"),
        QStringLiteral("track"), QStringLiteral("tracknumber"), QStringLiteral("disc"), QStringLiteral("cuesheet")};
    const AVDictionaryEntry *e = nullptr;
    while ((e = av_dict_get(dict, "", e, AV_DICT_IGNORE_SUFFIX))) {
        const QString key = decodeText(e->key).toLower();
        if (!wanted.contains(key) || tags.contains(key))
            continue;
        QString value = decodeText(e->value);
        if (key != u"cuesheet")
            value.truncate(300);
        if (!value.isEmpty())
            tags.insert(key, value);
    }
}

// Decodes until the first sound. With `whole`, goes through the entire file and returns its length.
double decode(AVFormatContext *format, int stream, const AVCodec *codec, bool whole)
{
    const AVStream *st = format->streams[stream];
    std::unique_ptr<AVCodecContext, CodecCloser> dec(avcodec_alloc_context3(codec));
    if (!dec || avcodec_parameters_to_context(dec.get(), st->codecpar) < 0)
        return 0;
    dec->pkt_timebase = st->time_base;
    if (avcodec_open2(dec.get(), codec, nullptr) < 0)
        return 0;
    std::unique_ptr<AVPacket, PacketFree> packet(av_packet_alloc());
    std::unique_ptr<AVFrame, FrameFree> frame(av_frame_alloc());
    QElapsedTimer clock;
    clock.start();
    double seconds = 0;
    int bad = 0;
    for (bool draining = false; clock.elapsed() < 8000;) {
        if (!draining) {
            const int r = av_read_frame(format, packet.get());
            if (r == AVERROR(EAGAIN))
                continue;
            if (r < 0) {
                avcodec_send_packet(dec.get(), nullptr);
                draining = true;
            } else {
                if (packet->stream_index == stream && avcodec_send_packet(dec.get(), packet.get()) < 0 && ++bad > 2000)
                    return seconds;
                av_packet_unref(packet.get());
            }
        }
        while (avcodec_receive_frame(dec.get(), frame.get()) >= 0) {
            if (frame->sample_rate > 0)
                seconds += double(frame->nb_samples) / frame->sample_rate;
            if (!whole && seconds > 0)
                return seconds;
        }
        if (draining)
            break;
    }
    return seconds;
}

} // namespace

ProbeResult probeMedia(const QString &path, MediaInfo &info)
{
    int error = 0;
    const Format format = open(path, &error);
    if (!format)
        return isDiskError(error) ? ProbeResult::DiskError : ProbeResult::NotMusic;

    const AVCodec *codec = nullptr;
    const int stream = av_find_best_stream(format.get(), AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (stream < 0 || !codec)
        return ProbeResult::NotMusic;
    // Songs do come in .mp4 and .webm, but a film next to the music is not a record.
    for (unsigned i = 0; i < format->nb_streams; ++i)
        if (const AVStream *st = format->streams[i]; st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !(st->disposition & AV_DISPOSITION_ATTACHED_PIC)
            && (path.endsWith(QStringLiteral(".mp4"), Qt::CaseInsensitive) || path.endsWith(QStringLiteral(".webm"), Qt::CaseInsensitive)))
            return ProbeResult::NotMusic;
    for (unsigned i = 0; i < format->nb_streams; ++i)
        if (int(i) != stream)
            format->streams[i]->discard = AVDISCARD_ALL;

    const AVStream *st = format->streams[stream];
    readTags(format->metadata, info.tags);
    readTags(st->metadata, info.tags);
    if (const QString no = info.tags.take(QStringLiteral("tracknumber")); !no.isEmpty() && !info.tags.contains(QStringLiteral("track")))
        info.tags.insert(QStringLiteral("track"), no);

    if (st->duration != AV_NOPTS_VALUE && st->duration > 0)
        info.duration = double(st->duration) * av_q2d(st->time_base);
    else if (format->duration != AV_NOPTS_VALUE && format->duration > 0)
        info.duration = double(format->duration) / AV_TIME_BASE;

    const bool guessed = format->duration_estimation_method == AVFMT_DURATION_FROM_BITRATE && codec->id != AV_CODEC_ID_MP3;
    if (info.duration <= 0 || guessed)
        // The header does not know how long the song is. Play it through once, fast.
        info.duration = decode(format.get(), stream, codec, true);
    else if (decode(format.get(), stream, codec, false) <= 0)
        return ProbeResult::NotMusic; // opens, yet has no sound in it
    return info.duration > 0.05 ? ProbeResult::Ok : ProbeResult::NotMusic;
}

QByteArray embeddedCover(const QString &path)
{
    int error = 0;
    const Format format = open(path, &error);
    if (!format)
        return {};
    const AVPacket *best = nullptr;
    for (unsigned i = 0; i < format->nb_streams; ++i) {
        const AVStream *st = format->streams[i];
        if (!(st->disposition & AV_DISPOSITION_ATTACHED_PIC) || st->attached_pic.size < 100)
            continue;
        const AVDictionaryEntry *kind = av_dict_get(st->metadata, "comment", nullptr, 0);
        const bool front = kind && qstrcmp(kind->value, "Cover (front)") == 0;
        if (!best || front)
            best = &st->attached_pic;
        if (front)
            break;
    }
    return best ? QByteArray(reinterpret_cast<const char *>(best->data), best->size) : QByteArray();
}

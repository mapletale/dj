#include "cue.h"

#include <QRegularExpression>

namespace {

QString unquote(const QString &s)
{
    static const QRegularExpression quoted(QStringLiteral("^\"(.*)\""));
    const auto m = quoted.match(s.trimmed());
    return (m.hasMatch() ? m.captured(1) : s).trimmed();
}

double seconds(const QString &s)
{
    static const QRegularExpression time(QStringLiteral("(\\d+):(\\d+)(?::(\\d+))?"));
    const auto m = time.match(s);
    return m.hasMatch() ? m.captured(1).toDouble() * 60 + m.captured(2).toDouble() + m.captured(3).toDouble() / 75 : -1;
}

} // namespace

CueSheet parseCue(const QString &text)
{
    static const QRegularExpression newline(QStringLiteral("\\r\\n|\\r|\\n"));
    static const QRegularExpression line(QStringLiteral("^(\\S+)\\s*(.*)$"));
    static const QRegularExpression quotedFile(QStringLiteral("^\"(.*)\""));
    static const QRegularExpression plainFile(QStringLiteral("^(.*?)(?:\\s+\\S+)?$"));
    static const QRegularExpression date(QStringLiteral("^DATE\\s+\"?(\\d{4})"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression index1(QStringLiteral("^0?1\\s"));

    CueSheet sheet;
    QString file;
    bool inTrack = false, audio = false; // a data track swallows its own titles
    for (QString raw : text.split(newline)) {
        if (raw.startsWith(QChar(0xFEFF)))
            raw.remove(0, 1);
        const auto m = line.match(raw.trimmed());
        if (!m.hasMatch())
            continue;
        const QString word = m.captured(1).toUpper(), rest = m.captured(2);
        CueTrack *track = audio ? &sheet.tracks.last() : nullptr;
        if (word == u"FILE") {
            const auto q = quotedFile.match(rest);
            file = (q.hasMatch() ? q : plainFile.match(rest)).captured(1).trimmed();
        } else if (word == u"TRACK") {
            inTrack = true;
            audio = rest.contains(u"AUDIO", Qt::CaseInsensitive);
            if (audio)
                sheet.tracks.append({file, {}, {}, -1});
        } else if (word == u"TITLE") {
            if (track)
                track->title = unquote(rest);
            else if (!inTrack)
                sheet.title = unquote(rest);
        } else if (word == u"PERFORMER") {
            if (track)
                track->artist = unquote(rest);
            else if (!inTrack)
                sheet.artist = unquote(rest);
        } else if (word == u"REM") {
            const auto d = date.match(rest);
            if (d.hasMatch())
                sheet.year = d.captured(1);
        } else if (word == u"INDEX" && track && index1.match(rest).hasMatch()) {
            // INDEX 01 is where the song starts. INDEX 00 is the pause before it, and it
            // may even live in the previous FILE.
            track->start = seconds(rest.mid(2));
            track->file = file;
        }
    }
    sheet.tracks.removeIf([](const CueTrack &t) { return t.start < 0; });
    return sheet;
}

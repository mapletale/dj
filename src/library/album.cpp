#include "album.h"

#include <QCborArray>

using namespace Qt::StringLiterals;

// Short keys: a big library sends tens of thousands of these.
QCborMap Album::toCbor() const
{
    QCborArray list;
    for (const Track &t : tracks)
        list.append(QCborArray{t.path, t.start, t.end, t.title, t.artist, t.duration});
    return {{u"id"_s, id}, {u"t"_s, title}, {u"a"_s, artist}, {u"y"_s, year}, {u"art"_s, art}, {u"img"_s, image},
            {u"l"_s, letter}, {u"v"_s, various}, {u"s"_s, single}, {u"tr"_s, list}};
}

Album Album::fromCbor(const QCborMap &m)
{
    Album a;
    a.id = m[u"id"_s].toString();
    a.title = m[u"t"_s].toString();
    a.artist = m[u"a"_s].toString();
    a.year = m[u"y"_s].toString();
    a.art = m[u"art"_s].toString();
    a.image = m[u"img"_s].toString();
    a.letter = m[u"l"_s].toString();
    a.various = m[u"v"_s].toBool();
    a.single = m[u"s"_s].toBool();
    for (const auto &v : m[u"tr"_s].toArray()) {
        const QCborArray t = v.toArray();
        a.tracks.append({t[0].toString(), t[1].toDouble(), t[2].toDouble(), t[3].toString(), t[4].toString(), t[5].toDouble()});
    }
    return a;
}

bool Album::operator==(const Album &o) const
{
    const auto same = [](const Track &x, const Track &y) {
        return x.path == y.path && x.start == y.start && x.end == y.end && x.title == y.title && x.artist == y.artist && x.duration == y.duration;
    };
    return id == o.id && title == o.title && artist == o.artist && year == o.year && art == o.art && image == o.image
        && letter == o.letter && various == o.various && single == o.single
        && std::equal(tracks.begin(), tracks.end(), o.tracks.begin(), o.tracks.end(), same);
}

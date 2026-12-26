#include "shelver.h"

#include "paths.h"

#include <QCollator>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace {

using RE = QRegularExpression;
const auto kText = RE::CaseInsensitiveOption | RE::UseUnicodePropertiesOption;

QString baseName(const QString &path) { return readableName(path.section(u'/', -1)); }
QString parentOf(const QString &path)
{
    const auto i = path.lastIndexOf(u'/');
    return i <= 0 ? QStringLiteral("/") : path.left(i);
}
QString stemOf(const QString &path)
{
    const QString n = baseName(path);
    const auto i = n.lastIndexOf(u'.');
    return i > 0 ? n.left(i) : n;
}

const RE &discFolder()
{
    static const RE re(QStringLiteral("^(?:cd|disc|disk|диск|side|сторона)\\s*[-_#№.]?\\s*(\\d{1,2}|[ab])\\b"), kText);
    return re;
}

int number(const QString &s)
{
    static const RE re(QStringLiteral("[0-9]+"));
    return re.match(s).captured().toInt();
}

QString yearOf(const QString &s)
{
    static const RE re(QStringLiteral("\\b(1[89]\\d\\d|20\\d\\d)\\b"));
    return re.match(s).captured(1);
}

QString id(std::initializer_list<QString> parts)
{
    QCryptographicHash h(QCryptographicHash::Sha1);
    for (const QString &p : parts) {
        h.addData(p.toUtf8());
        h.addData(QByteArray(1, '\0'));
    }
    return QString::fromLatin1(h.result().toHex().left(16));
}

const QCollator &collator()
{
    static const QCollator c = [] {
        QCollator x{QLocale(QLocale::Russian)};
        x.setNumericMode(true);
        x.setCaseSensitivity(Qt::CaseInsensitive);
        return x;
    }();
    return c;
}

QString mostCommon(const QStringList &list)
{
    QHash<QString, int> seen;
    QString best;
    for (const QString &s : list)
        if (!s.isEmpty())
            ++seen[s];
    for (const QString &s : list) // first of equals wins, so the result does not depend on hashing
        if (!s.isEmpty() && (best.isEmpty() || seen[s] > seen[best]))
            best = s;
    return best;
}

struct Song {
    Track track;
    int disc = 0, no = 0;
    qint64 mtime = 0;
};

struct Draft {
    QString title, artist, year;
    bool various = false;
    QList<Song> songs;
};

Song songOf(const AudioFile &f)
{
    const auto &tags = f.info.tags;
    Song s;
    s.track.path = f.path;
    s.track.title = tags.value(QStringLiteral("title"));
    if (s.track.title.isEmpty())
        s.track.title = titleFromFile(f.path);
    s.track.artist = tags.value(QStringLiteral("artist"));
    if (s.track.artist.isEmpty())
        s.track.artist = tags.value(QStringLiteral("album_artist"));
    s.track.duration = f.info.duration;
    s.disc = number(tags.value(QStringLiteral("disc")));
    s.no = number(tags.value(QStringLiteral("track")));
    s.mtime = f.mtime;
    return s;
}

Album finish(const Draft &d, const Picture *image, const QString &key)
{
    Album a;
    double total = 0;
    for (const Song &s : d.songs) {
        a.tracks.append(s.track);
        total += s.track.duration;
    }
    a.id = id({key});
    a.title = d.title;
    a.artist = d.artist;
    a.year = d.year;
    a.various = d.various;
    a.single = a.tracks.size() <= 2 && total < 15 * 60;
    a.image = image ? image->path : QString();
    a.art = id({key, QString::number(d.songs.first().mtime), image ? image->path + QString::number(image->mtime) : QString()});
    return a;
}

void sortSongs(QList<Song> &songs)
{
    QSet<QPair<int, int>> places;
    bool numbered = true;
    for (const Song &s : songs) {
        numbered &= s.no > 0;
        places.insert({s.disc, s.no});
    }
    numbered &= places.size() == songs.size();
    std::stable_sort(songs.begin(), songs.end(), [&](const Song &a, const Song &b) {
        if (numbered)
            return a.disc != b.disc ? a.disc < b.disc : a.no < b.no;
        return collator().compare(a.track.path, b.track.path) < 0;
    });
}

Draft groupAlbum(const Folder &dir, const QList<const AudioFile *> &files, const QString &root)
{
    Draft d;
    QStringList albumArtists, artists, titles, dates;
    for (const AudioFile *f : files) {
        const auto &t = f->info.tags;
        d.songs.append(songOf(*f));
        QString aa;
        for (const auto &k : {QStringLiteral("album_artist"), QStringLiteral("album artist"), QStringLiteral("albumartist")})
            if (aa.isEmpty())
                aa = t.value(k);
        albumArtists << aa;
        artists << t.value(QStringLiteral("artist"));
        titles << t.value(QStringLiteral("album"));
        dates << (t.contains(QStringLiteral("date")) ? t.value(QStringLiteral("date")) : t.value(QStringLiteral("year")));
    }
    sortSongs(d.songs);

    const auto count = files.size();
    const bool isRoot = dir.path == root;
    const QString name = baseName(dir.path);
    const QString parent = isRoot || parentOf(dir.path) == root ? QString() : baseName(parentOf(dir.path));
    const auto disc = discFolder().match(name);
    const FolderName guess = parseFolder(disc.hasMatch() && !parent.isEmpty() ? parent : name);

    const bool oneAlbumArtist = std::all_of(albumArtists.begin(), albumArtists.end(), [&](const QString &x) {
        return !x.isEmpty() && x.compare(albumArtists.first(), Qt::CaseInsensitive) == 0;
    });
    const QString common = mostCommon(artists);
    d.artist = oneAlbumArtist ? albumArtists.first() : artists.count(common) > count / 2 ? common : QString();
    d.title = mostCommon(titles);
    // One tagged file in a pile of others must not name the whole pile.
    if (!d.title.isEmpty() && titles.count(d.title) <= count / 2 && count > 1)
        d.title.clear();
    QSet<QString> distinct(artists.begin(), artists.end());
    distinct.remove(QString());
    d.various = d.artist.isEmpty() && distinct.size() > 1;
    if (d.title.isEmpty()) {
        d.title = isRoot ? d.songs.first().track.title : guess.title;
        if (d.artist.isEmpty() && !d.various)
            d.artist = !guess.artist.isEmpty() ? guess.artist : disc.hasMatch() ? QString() : parent;
    }
    if (d.artist.isEmpty() && !d.various && !isRoot)
        d.artist = guess.artist;
    static const RE saysDisc(QStringLiteral("\\b(cd|disc|disk|диск)\\b"), kText);
    if (disc.hasMatch() && !saysDisc.match(d.title).hasMatch())
        d.title += QStringLiteral(" · ") + disc.captured(1).toUpper();
    d.year = yearOf(mostCommon(dates));
    if (d.year.isEmpty() && !isRoot)
        d.year = guess.year;
    return d;
}

// Finds the audio a cue sheet talks about, forgiving wrong case and a stale ".wav".
const AudioFile *resolveCueFile(const Folder &dir, QString ref)
{
    const QString want = baseName(ref.replace(u'\\', u'/')).toLower();
    for (const AudioFile &f : dir.files)
        if (baseName(f.path).toLower() == want)
            return &f;
    for (const AudioFile &f : dir.files)
        if (stemOf(f.path).toLower() == stemOf(want))
            return &f;
    return nullptr;
}

struct CueAlbum {
    Draft draft;
    QSet<const AudioFile *> used;
};

std::optional<CueAlbum> cueAlbum(const Folder &dir, const CueSheet &cue, const AudioFile *fallback, const QString &root)
{
    CueAlbum r;
    QList<const AudioFile *> files;
    for (const CueTrack &t : cue.tracks) {
        const AudioFile *f = resolveCueFile(dir, t.file);
        if (!f) {
            f = fallback;
            if (!f || (!r.used.isEmpty() && !r.used.contains(f)))
                return std::nullopt;
        }
        r.used.insert(f);
        files.append(f);
    }
    // One file per song: the files describe themselves better than the cue does.
    if (files.size() < 2 || r.used.size() == files.size())
        return std::nullopt;

    const auto &tags = files.first()->info.tags;
    const FolderName guess = parseFolder(baseName(dir.path));
    const auto first = [](std::initializer_list<QString> options) {
        for (const QString &o : options)
            if (!o.isEmpty())
                return o;
        return QString();
    };
    for (qsizetype i = 0; i < files.size(); ++i) {
        const CueTrack &t = cue.tracks[i];
        const AudioFile *f = files[i];
        Song s;
        s.mtime = f->mtime;
        s.track.path = f->path;
        s.track.start = t.start;
        s.track.end = i + 1 < files.size() && files[i + 1] == f ? cue.tracks[i + 1].start : 0;
        s.track.title = first({t.title, QString::number(i + 1)});
        s.track.artist = first({t.artist, cue.artist, tags.value(QStringLiteral("artist"))});
        s.track.duration = (s.track.end > 0 ? s.track.end : f->info.duration) - t.start;
        if (s.track.duration > 0)
            r.draft.songs.append(s);
    }
    if (r.draft.songs.isEmpty())
        return std::nullopt;
    r.draft.title = first({cue.title, tags.value(QStringLiteral("album")), dir.path == root ? titleFromFile(files.first()->path) : guess.title});
    r.draft.artist = first({cue.artist, tags.value(QStringLiteral("album_artist")), tags.value(QStringLiteral("artist")), guess.artist});
    r.draft.year = first({cue.year, yearOf(tags.value(QStringLiteral("date"))), guess.year});
    return r;
}

const Picture *pickImage(const Folder &dir)
{
    static const RE exact(QStringLiteral("^(cover|front|folder|обложка)$"), kText);
    static const RE front(QStringLiteral("front|cover|обложк|перед"), kText);
    static const RE back(QStringLiteral("back"), kText);
    static const RE wmp(QStringLiteral("^albumart(?!.*small)"), kText);
    static const RE inner(QStringLiteral("back|cd|disc|inlay|inside|booklet|small|зад|\\d{2}$"), kText);
    const auto rank = [&](const QString &path) {
        const QString n = stemOf(path);
        if (exact.match(n).hasMatch())
            return 0;
        if (front.match(n).hasMatch() && !back.match(n).hasMatch())
            return 1;
        if (wmp.match(n).hasMatch())
            return 2;
        return inner.match(n).hasMatch() ? 9 : 5;
    };
    const Picture *best = nullptr;
    int bestRank = 99;
    for (const Picture &p : dir.images) {
        const int r = rank(p.path);
        if (!best || r < bestRank || (r == bestRank && collator().compare(p.path, best->path) < 0)) {
            best = &p;
            bestRank = r;
        }
    }
    return best && (bestRank < 5 || (dir.images.size() == 1 && bestRank < 9)) ? best : nullptr;
}

} // namespace

QString titleFromFile(const QString &path)
{
    static const RE leading(QStringLiteral("^\\(?\\d{1,3}\\)?\\s*(?:[-.)]\\s*|\\s+(?=\\D))"));
    const QString base = stemOf(path).replace(u'_', u' ').trimmed();
    const QString title = QString(base).remove(leading).trimmed();
    return title.isEmpty() ? base : title;
}

// "1973 - The Dark Side [FLAC]", "Pink Floyd - 1973 - The Dark Side", "Кино - Группа крови (1988)"
FolderName parseFolder(const QString &name)
{
    static const RE brackets(QStringLiteral("[\\[{][^\\]}]*[\\]}]"));
    static const RE yearNote(QStringLiteral("\\((?:1[89]|20)\\d\\d[^)]*\\)"));
    static const RE dash(QStringLiteral("\\s+[-–—]\\s+"));
    QString s = QString(name).replace(u'_', u' ').replace(brackets, QStringLiteral(" "));
    const QString year = yearOf(s);
    if (const auto m = yearNote.match(s); m.hasMatch())
        s.replace(m.capturedStart(), m.capturedLength(), QStringLiteral(" "));
    QStringList parts;
    for (const QString &p : s.split(dash))
        if (const QString t = p.trimmed(); !t.isEmpty() && t != year)
            parts << t;
    if (!parts.isEmpty() && !year.isEmpty())
        parts[0].remove(RE(QStringLiteral("^%1[\\s.]+").arg(year)));
    if (parts.size() > 1)
        return {parts[0], parts.mid(1).join(QStringLiteral(" - ")), year};
    return {QString(), parts.isEmpty() ? name.trimmed() : parts[0], year};
}

QList<Album> buildAlbums(const QList<Folder> &folders, const QString &root)
{
    static const RE scans(QStringLiteral("^(covers?|scans?|art(work)?|images?|обложк.|сканы)$"), kText);
    QHash<QString, const Folder *> byPath;
    QHash<QString, const Folder *> scansOf; // folders with nothing but pictures, by parent
    for (const Folder &d : folders) {
        byPath.insert(d.path, &d);
        if (d.files.isEmpty() && !d.images.isEmpty() && scans.match(baseName(d.path)).hasMatch())
            scansOf.insert(parentOf(d.path), &d);
    }

    QList<Album> out;
    for (const Folder &dir : folders) {
        if (dir.files.isEmpty())
            continue;
        const Picture *image = pickImage(dir);
        if (!image)
            if (const Folder *sub = scansOf.value(dir.path))
                image = pickImage(*sub);
        if (!image && discFolder().match(baseName(dir.path)).hasMatch())
            if (const Folder *parent = byPath.value(parentOf(dir.path)))
                image = pickImage(*parent);

        QSet<const AudioFile *> taken;
        const auto shelveCue = [&](const CueSheet &cue, const AudioFile *fallback) {
            const auto r = cueAlbum(dir, cue, fallback, root);
            if (!r || taken.intersects(r->used))
                return;
            taken.unite(r->used);
            out.append(finish(r->draft, image, r->draft.songs.first().track.path + QStringLiteral("#cue")));
        };
        for (const CueSheet &cue : dir.cues)
            shelveCue(cue, dir.files.size() == 1 ? &dir.files.first() : nullptr);
        for (const AudioFile &f : dir.files)
            if (f.cue)
                shelveCue(*f.cue, &f);

        QList<const AudioFile *> rest;
        for (const AudioFile &f : dir.files)
            if (!taken.contains(&f))
                rest.append(&f);
        if (rest.isEmpty())
            continue;

        // One folder is one record, except for piles: loose files in the root,
        // or a folder where several whole albums were thrown together.
        QStringList order;
        QHash<QString, QList<const AudioFile *>> groups;
        for (const AudioFile *f : rest) {
            const QString k = f->info.tags.value(QStringLiteral("album")).toLower();
            if (!groups.contains(k))
                order << k;
            groups[k].append(f);
        }
        const bool pile = dir.path == root || (order.size() > 1 && std::all_of(order.begin(), order.end(), [&](const QString &k) {
            return !k.isEmpty() && groups[k].size() >= 3;
        }));
        if (!pile) {
            out.append(finish(groupAlbum(dir, rest, root), image, dir.path));
            continue;
        }
        for (const QString &k : order) {
            if (!k.isEmpty()) {
                out.append(finish(groupAlbum(dir, groups[k], root), nullptr, dir.path + u'#' + k));
                continue;
            }
            for (const AudioFile *f : groups[k])
                out.append(finish(groupAlbum(dir, {f}, root), nullptr, f->path));
        }
    }

    static const RE article(QStringLiteral("^(the|a)\\s+"), kText);
    static const RE junk(QStringLiteral("^[^\\p{L}\\p{N}]+"), kText);
    struct Keyed {
        QCollatorSortKey name, title;
        QString first;
        Album album;
    };
    std::vector<Keyed> keyed;
    keyed.reserve(out.size());
    for (Album &a : out) {
        const QString k = QString(a.artist.isEmpty() ? a.title : a.artist).remove(article).remove(junk);
        const QCollatorSortKey name = collator().sortKey(k), title = collator().sortKey(a.title);
        keyed.push_back({name, title, k.left(1).toUpper(), std::move(a)});
    }
    std::sort(keyed.begin(), keyed.end(), [](const Keyed &x, const Keyed &y) {
        if (const int c = x.name.compare(y.name))
            return c < 0;
        if (x.album.year != y.album.year)
            return x.album.year < y.album.year;
        if (const int c = x.title.compare(y.title))
            return c < 0;
        return x.album.id < y.album.id;
    });
    out.clear();
    for (Keyed &k : keyed) {
        k.album.letter = !k.first.isEmpty() && k.first[0].isLetter() ? k.first : QStringLiteral("#");
        out.append(std::move(k.album));
    }
    return out;
}

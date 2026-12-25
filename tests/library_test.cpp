// How folders full of files become records.

#include "../src/library/cue.h"
#include "../src/library/paths.h"
#include "../src/library/shelver.h"
#include "../src/library/text.h"
#include "../src/system/settings.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

namespace {

const QString kRoot = u"/music"_s;

AudioFile file(const QString &path, const QHash<QString, QString> &tags = {}, double duration = 200)
{
    AudioFile f;
    f.path = kRoot + u'/' + path;
    f.mtime = 1;
    f.info = {duration, tags};
    return f;
}

Folder folder(const QString &path, const QList<AudioFile> &files)
{
    Folder f;
    f.path = path.isEmpty() ? kRoot : kRoot + u'/' + path;
    f.files = files;
    return f;
}

QStringList titles(const Album &a)
{
    QStringList out;
    for (const Track &t : a.tracks)
        out << t.title;
    return out;
}

} // namespace

class LibraryTest : public QObject
{
    Q_OBJECT
private slots:
    void repairsLyingTags()
    {
        QCOMPARE(repairMojibake(u"Ãðóïïà êðîâè"_s), u"Группа крови"_s);
        QCOMPARE(repairMojibake(u"ÊÈÍÎ"_s), u"КИНО"_s);
        for (const QString &s : {u"Motörhead"_s, u"Björk"_s, u"Café del Mar"_s, u"Señorita"_s, u"AC/DC"_s, u"Кино"_s, u"Für Elise"_s, u"Ágætis byrjun"_s, u"坂本龍一"_s})
            QCOMPARE(repairMojibake(s), s);
        QCOMPARE(repairMojibake(QString::fromLatin1(u"Кино"_s.toUtf8())), u"Кино"_s);
        QCOMPARE(decodeText("\xca\xe8\xed\xee"), u"Кино"_s);
    }

    void readsTextInAnyEncoding()
    {
        const QString s = u"\ufeffTITLE \"Ы\""_s;
        QCOMPARE(decodeFile(QByteArray(reinterpret_cast<const char *>(s.utf16()), s.size() * 2)), u"TITLE \"Ы\""_s);
        QCOMPARE(decodeFile("\xdb"), u"Ы"_s);
        QCOMPARE(decodeFile(u"Ы"_s.toUtf8()), u"Ы"_s);
    }

    void readsCueSheets()
    {
        const CueSheet c = parseCue(u"REM DATE 1988\r\nPERFORMER \"Кино\"\r\nTITLE \"Группа крови\"\r\nFILE \"a.wav\" WAVE\r\n  TRACK 01 AUDIO\r\n    TITLE \"One\"\r\n"
                                    "    INDEX 01 00:00:00\r\n  TRACK 02 AUDIO\r\n    TITLE \"Two\"\r\n    PERFORMER \"X\"\r\n    INDEX 00 03:59:00\r\n    INDEX 01 04:00:37"_s);
        QCOMPARE(c.year, u"1988"_s);
        QCOMPARE(c.artist, u"Кино"_s);
        QCOMPARE(c.tracks.size(), 2);
        QVERIFY(qAbs(c.tracks[1].start - (240 + 37 / 75.0)) < 1e-9);
        QCOMPARE(c.tracks[1].artist, u"X"_s);
        QVERIFY(parseCue(u"\0\1garbage \"\"\" TRACK INDEX"_s).tracks.isEmpty());
    }

    void understandsNames()
    {
        QCOMPARE(parseFolder(u"Pink Floyd - 1973 - The Dark Side [FLAC]"_s), (FolderName{u"Pink Floyd"_s, u"The Dark Side"_s, u"1973"_s}));
        QCOMPARE(parseFolder(u"1973. The Dark Side"_s), (FolderName{{}, u"The Dark Side"_s, u"1973"_s}));
        QCOMPARE(parseFolder(u"Кино - Группа крови (1988)"_s), (FolderName{u"Кино"_s, u"Группа крови"_s, u"1988"_s}));
        QCOMPARE(titleFromFile(u"/x/01 - Intro.mp3"_s), u"Intro"_s);
        QCOMPARE(titleFromFile(u"/x/07.Song.mp3"_s), u"Song"_s);
        QCOMPARE(titleFromFile(u"/x/1999.mp3"_s), u"1999"_s);
    }

    void folderIsRecord()
    {
        const QString at = u"Кино/1988 - Группа крови"_s;
        const auto r = buildAlbums({folder(at, {file(at + u"/b.flac"_s, {{u"track"_s, u"1/2"_s}, {u"title"_s, u"A"_s}}),
                                                file(at + u"/a.flac"_s, {{u"track"_s, u"2/2"_s}, {u"title"_s, u"B"_s}})})}, kRoot);
        QCOMPARE(r.size(), 1);
        QCOMPARE(r[0].title, u"Группа крови"_s);
        QCOMPARE(r[0].artist, u"Кино"_s);
        QCOMPARE(r[0].year, u"1988"_s);
        QCOMPARE(titles(r[0]), (QStringList{u"A"_s, u"B"_s}));
        QCOMPARE(Album::fromCbor(r[0].toCbor()), r[0]);
    }

    void cueCutsOneFile()
    {
        const CueSheet cue = parseCue(u"TITLE \"T\"\nPERFORMER \"P\"\nFILE \"x.wav\" WAVE\nTRACK 01 AUDIO\nINDEX 01 00:00:00\nTRACK 02 AUDIO\nINDEX 01 01:00:00"_s);
        Folder x = folder(u"x"_s, {file(u"x/X.flac"_s)});
        x.cues = {cue, cue};
        const auto a = buildAlbums({x}, kRoot);
        QCOMPARE(a.size(), 1);
        QCOMPARE(a[0].tracks.size(), 2);
        QCOMPARE(a[0].tracks[0].end, 60.0);
        QCOMPARE(a[0].tracks[1].duration, 140.0);

        // a sheet that names a file for every song adds nothing
        Folder y = folder(u"y"_s, {file(u"y/1.flac"_s, {{u"title"_s, u"one"_s}}), file(u"y/2.flac"_s, {{u"title"_s, u"two"_s}})});
        y.cues = {parseCue(u"FILE \"1.wav\" WAVE\nTRACK 01 AUDIO\nINDEX 01 00:00:00\nFILE \"2.wav\" WAVE\nTRACK 02 AUDIO\nINDEX 01 00:00:00"_s)};
        QCOMPARE(titles(buildAlbums({y}, kRoot).value(0)), (QStringList{u"one"_s, u"two"_s}));
    }

    void pilesAndCompilations()
    {
        QCOMPARE(buildAlbums({folder({}, {file(u"a.mp3"_s), file(u"b.mp3"_s)})}, kRoot).size(), 2); // loose files are singles
        QList<AudioFile> pile, mix;
        for (int i = 1; i <= 3; ++i) {
            pile << file(u"p/a%1.mp3"_s.arg(i), {{u"album"_s, u"A"_s}, {u"artist"_s, u"X"_s}}) << file(u"p/b%1.mp3"_s.arg(i), {{u"album"_s, u"B"_s}, {u"artist"_s, u"Y"_s}});
            mix << file(u"Best of/%1.mp3"_s.arg(i), {{u"album"_s, u"Al%1"_s.arg(i)}, {u"artist"_s, u"Ar%1"_s.arg(i)}});
        }
        QCOMPARE(buildAlbums({folder(u"p"_s, pile)}, kRoot).size(), 2);
        const auto m = buildAlbums({folder(u"Best of"_s, mix)}, kRoot);
        QCOMPARE(m.size(), 1);
        QCOMPARE(m[0].title, u"Best of"_s);
        QVERIFY(m[0].various);
        QVERIFY(m[0].artist.isEmpty());
    }

    void severalDiscs()
    {
        Folder top = folder(u"Queen - Live"_s, {});
        top.images = {{kRoot + u"/Queen - Live/cover.jpg"_s, 1}};
        const auto r = buildAlbums({top, folder(u"Queen - Live/CD1"_s, {file(u"Queen - Live/CD1/1.flac"_s)}), folder(u"Queen - Live/CD2"_s, {file(u"Queen - Live/CD2/1.flac"_s)})}, kRoot);
        QCOMPARE(r.size(), 2);
        QCOMPARE(r[0].title, u"Live · 1"_s);
        QCOMPARE(r[1].title, u"Live · 2"_s);
        for (const Album &a : r) {
            QCOMPARE(a.artist, u"Queen"_s);
            QVERIFY(a.image.endsWith(u"cover.jpg"));
        }
    }

    // Names from old disks are not valid UTF-8 and still have to lead to the file.
    void foreignNames()
    {
        const QByteArray old("\xcf\xe5\xf1\xed\xff.mp3"), plain("Песня.mp3");
        QCOMPARE(nameFromBytes(plain), QString::fromUtf8(plain));
        QCOMPARE(nativePath(nameFromBytes(plain)), plain);
        QCOMPARE(readableName(nameFromBytes(old)), u"Песня.mp3"_s);
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
        QCOMPARE(nativePath(u"/музыка/"_s + nameFromBytes(old)), "/музыка/" + old);
#endif
        const auto r = buildAlbums({folder(u"x"_s, {file(u"x/"_s + nameFromBytes(old))})}, kRoot);
        QCOMPARE(titles(r.value(0)), (QStringList{u"Песня"_s}));
    }

    void settingsSurvive()
    {
        QTemporaryDir dir;
        const auto spoil = [&](const QByteArray &data) {
            QFile f(dir.filePath(u"settings.json"_s));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        };
        for (const QByteArray &junk : {QByteArray(), QByteArray(64, '\0'), QByteArray("[1]"), QByteArray(R"({"root":7,"volume":"loud","sounds":3})")}) {
            spoil(junk);
            const Settings s(dir.path());
            QCOMPARE(s.root, QString());
            QCOMPARE(s.volume, 1.0);
            QVERIFY(s.sounds);
        }
        Settings s(dir.path());
        s.root = u"/first"_s;
        s.save();
        s.root = u"/second"_s;
        s.save();
        QCOMPARE(Settings(dir.path()).root, u"/second"_s);
        spoil("{\"root\": \"/th"); // power cut on a careless file system: the previous copy helps
        QCOMPARE(Settings(dir.path()).root, u"/first"_s);
    }
};

QTEST_GUILESS_MAIN(LibraryTest)
#include "library_test.moc"

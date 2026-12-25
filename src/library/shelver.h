#pragma once
#include "album.h"
#include "cue.h"

#include <QHash>
#include <optional>

// Turns folders full of files into records on a shelf. Pure functions, no disk access.

struct MediaInfo {
    double duration = 0;
    QHash<QString, QString> tags; // lower-case keys
};

struct AudioFile {
    QString path;
    qint64 mtime = 0, size = 0;
    MediaInfo info;
    std::optional<CueSheet> cue; // embedded in the tags
};

struct Picture {
    QString path;
    qint64 mtime = 0;
};

struct Folder {
    QString path; // always with forward slashes, no trailing slash
    QList<AudioFile> files;
    QList<Picture> images;
    QList<CueSheet> cues;
};

struct FolderName {
    QString artist, title, year;
    bool operator==(const FolderName &) const = default;
};

FolderName parseFolder(const QString &name);
QString titleFromFile(const QString &path);
QList<Album> buildAlbums(const QList<Folder> &folders, const QString &root);

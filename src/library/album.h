#pragma once
#include <QCborMap>
#include <QList>
#include <QString>

struct Track {
    QString path;
    double start = 0, end = 0; // seconds inside the file; end 0 means "to the end of the file"
    QString title, artist;
    double duration = 0;
};

struct Album {
    QString id, title, artist, year;
    QString art;    // changes whenever the picture might have changed
    QString image;  // a picture next to the music, if there is one
    QString letter; // where the record stands on the scale
    bool various = false;
    bool single = false; // a 45
    QList<Track> tracks;

    bool operator==(const Album &o) const;
    QCborMap toCbor() const;
    static Album fromCbor(const QCborMap &m);
};

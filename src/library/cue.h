#pragma once
#include <QList>
#include <QString>

struct CueTrack {
    QString file, title, artist;
    double start = -1; // seconds
};

struct CueSheet {
    QString title, artist, year;
    QList<CueTrack> tracks;
};

CueSheet parseCue(const QString &text);

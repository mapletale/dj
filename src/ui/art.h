#pragma once
#include "../library/album.h"
#include "canvas.h"

#include <array>

// Sleeves, labels, vinyl and the tonearm.

// paper, ink, then two inks of the printer's choice
using Press = std::array<QColor, 4>;

quint32 hashOf(const QString &s);
Press pressOf(const Album &a);
QString nameOf(const Album &a);
QString titleOf(const Album &a);
QString clockText(double seconds);

// Where the music lives on the disc, as fractions of its radius.
struct Grooves {
    double outer = 0.955, inner = 0.41, label = 0.335, total = 1;
    QList<double> starts;

    static Grooves of(const Album &a);
    double radius(double second) const;
    double second(double radius) const;
};

struct Sleeve {
    QImage image;            // S pixels and a transparent border of one
    bool hasInk = false;     // a photograph lends its colour to the label
    QColor ink;
};
Sleeve paintSleeve(const Album &a, int S, const QImage &picture);

// These are centred on 0,0.
Sprite paintDisc(const Album &a, double D, double dpr, const Press &press);
Sprite paintSheen(double D, double dpr, double label);
Sprite paintPlatter(double D, double dpr);
Sprite paintArm(double len, double u, double dpr);   // pivot at 0,0, the needle at 0,len
QImage paintShelfDisc(const QColor &label, int S);   // for the records waiting on the shelf

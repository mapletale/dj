#pragma once
#include "canvas.h"
#include "layout.h"

// The lit glass scale. On the shelf it is a tuning scale of names, during a record it is the
// running time, for a moment after a turn of the knob it is the volume.
class Dial
{
public:
    struct Mark { double at; QString text; int weight = 0; };
    struct Scale {
        QList<Mark> marks;
        QList<double> ticks;
        QString title, note;
    };

    void resize(const Layout &L, double dpr);
    void show(Scale scale);
    void paint(QPainter &p, double value) const;
    double valueAt(double x) const;

private:
    void repaint();
    Layout m_L;
    double m_dpr = 1, m_pad = 0, m_span = 1;
    Scale m_scale;
    Sprite m_ground, m_face, m_gloss, m_needle;
};

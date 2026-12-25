#pragma once
#include "canvas.h"
#include "layout.h"

#include <random>

// Bubbles climbing through the liquid in the tubes. The only thing that always moves.
class Bubbles
{
public:
    void resize(const Layout &L, double dpr);
    void step(double dt, double level);
    void paint(QPainter &p, double now) const;

private:
    struct Bubble { bool right; double s, size, v, phase, off; };
    Bubble spawn(bool right, double at = 0);
    double random() { return std::uniform_real_distribution<>(0, 1)(m_random); }
    Layout m_L;
    double m_d = 0, m_r = 0, m_side = 0, m_arc = 0, m_total = 0, m_dpr = 1;
    QList<QImage> m_sprites; // each half the size of the one before
    QList<Bubble> m_list;
    std::minstd_rand m_random{std::random_device{}()};
};

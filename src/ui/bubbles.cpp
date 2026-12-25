#include "bubbles.h"

#include <cmath>

void Bubbles::resize(const Layout &L, double dpr)
{
    m_L = L;
    m_dpr = dpr;
    m_d = L.wood + L.chrome + L.tube / 2;
    m_r = L.R - m_d;
    m_side = L.by - m_d - m_r; // straight part
    m_arc = kPi / 2 * m_r;
    m_total = m_side + m_arc + (L.W / 2 - m_d - m_r) - 7 * L.u;
    m_sprites.clear();
    for (double r = qMax(4.0, 1.1 * L.u * dpr); r > 1; r /= 2) {
        m_sprites << paintSprite(QRectF(-r, -r, r * 2, r * 2), 0, 1, [r](QPainter &p) {
            p.fillPath(circle(0, 0, r), radial(0, 0, r * 0.45, r * 0.95, {{0, rgba(255, 236, 190, .12)}, {.72, rgba(255, 230, 170, .35)}, {.9, rgba(255, 248, 225, .95)}, {1, rgba(255, 240, 200, 0)}}));
            p.translate(-r * 0.32, -r * 0.38);
            p.rotate(-40);
            QPainterPath shine;
            shine.addEllipse(QPointF(0, 0), r * 0.2, r * 0.13);
            p.fillPath(shine, rgba(255, 255, 255, .95));
        }).image;
    }
    m_list.clear();
    const int n = int(std::lround(m_total / (3.6 * L.u)));
    for (int i = 0; i < n * 2; ++i)
        m_list << spawn(i % 2, random() * m_total);
}

Bubbles::Bubble Bubbles::spawn(bool right, double at)
{
    const double k = random(), u = m_L.u;
    return {right, at, (0.3 + k * k * 0.75) * u, (5 + random() * 6 + k * 5) * u, random() * 7, random() - 0.5};
}

void Bubbles::step(double dt, double level)
{
    for (Bubble &b : m_list) {
        b.s += b.v * dt * (1 + level * 1.6);
        if (b.s > m_total)
            b = spawn(b.right);
    }
}

void Bubbles::paint(QPainter &p, double now) const
{
    const double u = m_L.u, before = p.opacity();
    for (const Bubble &b : m_list) {
        const double off = (std::sin(now / 420 + b.phase) * 0.1 + b.off * 0.5) * m_L.tube;
        double x, y;
        if (b.s < m_side) {
            x = m_d + off;
            y = m_L.by - b.s;
        } else if (b.s < m_side + m_arc) {
            const double a = (b.s - m_side) / m_r;
            x = m_d + m_r - std::cos(a) * (m_r - off);
            y = m_d + m_r - std::sin(a) * (m_r - off);
        } else {
            x = m_d + m_r + (b.s - m_side - m_arc);
            y = m_d + off;
        }
        if (b.right)
            x = m_L.W - x;
        const double end = qBound(0.0, qMin((m_total - b.s) / (4 * u), b.s / (2 * u)), 1.0);
        const double r = b.size * (0.6 + 0.4 * end);
        const QImage *sprite = &m_sprites.first();
        for (const QImage &s : m_sprites)
            if (s.width() >= r * 2 * m_dpr)
                sprite = &s;
        p.setOpacity(before * end * 0.9);
        p.drawImage(QRectF(x - r, y - r, r * 2, r * 2), *sprite);
    }
    p.setOpacity(before);
}

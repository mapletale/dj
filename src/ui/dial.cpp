#include "dial.h"

#include <algorithm>

void Dial::resize(const Layout &L, double dpr)
{
    m_L = L;
    m_dpr = dpr;
    m_pad = 3.2 * L.u;
    m_span = L.dial.width() - m_pad * 2;
    const QRectF r = L.dial;
    const QPainterPath shape = rounded(r, 1.6 * L.u);
    m_ground = paintSprite(r, 0, dpr, [&](QPainter &p) {
        p.fillPath(shape, linear(0, r.top(), 0, r.bottom(), {{0, 0xd98a22}, {.16, 0xf7bf55}, {.5, 0xffe09a}, {.86, 0xf3b347}, {1, 0xb96713}}));
        p.fillPath(shape, linear(r.left(), 0, r.right(), 0, {{0, rgba(110, 30, 0, .62)}, {.12, rgba(160, 60, 0, .12)}, {.5, rgba(255, 255, 255, .08)}, {.88, rgba(160, 60, 0, .12)}, {1, rgba(110, 30, 0, .62)}}));
    });
    m_gloss = paintSprite(r, 0, dpr, [&](QPainter &p) {
        p.fillPath(shape, linear(0, r.top(), 0, r.bottom(), {{0, rgba(255, 255, 255, .5)}, {.32, rgba(255, 255, 255, .1)}, {.33, rgba(255, 255, 255, 0)}, {1, rgba(255, 255, 255, 0)}}));
        innerShadow(p, shape, {rgba(80, 20, 0, .6), 1.6 * L.u});
    });
    const double u = L.u, nw = 0.44 * u;
    const QRectF needle(-nw / 2, r.top() + r.height() * 0.05, nw, r.height() * 0.62);
    m_needle = paintSprite(needle, u, dpr, [&](QPainter &p) {
        withShadow(p, needle, {rgba(70, 20, 0, .55), 0.5 * u, 0.3 * u, 0.2 * u}, [&](QPainter &q) {
            q.fillRect(needle, linear(needle.left(), 0, needle.right(), 0, {{0, 0x7d0a04}, {.45, 0xff3a22}, {1, 0x8b0d06}}));
        });
    });
    repaint();
}

void Dial::show(Scale scale)
{
    m_scale = std::move(scale);
    repaint();
}

void Dial::repaint()
{
    if (m_ground.isNull())
        return;
    m_face = m_ground;
    m_face.image.detach();
    QPainter p(&m_face.image);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(m_dpr, m_dpr);
    p.translate(m_L.dial.topLeft() - m_ground.at.topLeft());
    const double u = m_L.u, w = m_L.dial.width(), h = m_L.dial.height(), base = h * 0.6;
    const QColor ink(0x3a1606), red(0xb3160c);
    const auto X = [&](double v) { return m_pad + v * m_span; };
    p.fillRect(QRectF(m_pad, base, m_span, qMax(1 / m_dpr, u * 0.14)), ink);
    for (const double t : std::as_const(m_scale.ticks))
        p.fillRect(QRectF(X(t) - u * 0.05, base - h * 0.09, qMax(0.8 / m_dpr, u * 0.1), h * 0.09), ink);
    // Crowded names give way to the ones with the most records.
    QList<Mark> marks = m_scale.marks;
    std::stable_sort(marks.begin(), marks.end(), [](const Mark &a, const Mark &b) { return a.weight > b.weight; });
    QList<QPair<double, double>> taken;
    p.setPen(ink);
    for (const Mark &m : std::as_const(marks)) {
        const double size = h * 0.3, half = textWidth(m.text, Face::Bold, size) / 2, edge = m_pad * 0.6 + half;
        const double x = qMin(w - edge, qMax(edge, X(m.at)));
        if (std::any_of(taken.begin(), taken.end(), [&](const auto &t) { return x - half < t.second + u * 0.8 && x + half > t.first - u * 0.8; }))
            continue;
        taken.append({x - half, x + half});
        p.fillRect(QRectF(X(m.at) - u * 0.09, base - h * 0.14, u * 0.18, h * 0.14), ink);
        drawText(p, m.text, Face::Bold, size, x, base - h * 0.2, Align::Center);
    }
    const double sub = h * 0.225, spacing = sub * 0.05;
    drawText(p, m_scale.note, Face::Bold, sub, w - m_pad, h * 0.885, Align::Right, spacing);
    p.setPen(red);
    const double room = m_span - textWidth(m_scale.note, Face::Bold, sub, spacing) - 2 * u;
    if (!m_scale.title.isEmpty() && room > 4 * u)
        drawText(p, elided(m_scale.title, Face::Bold, sub, room, spacing), Face::Bold, sub, m_pad, h * 0.885, Align::Left, spacing);
}

void Dial::paint(QPainter &p, double value) const
{
    m_face.draw(p);
    p.save();
    p.translate(m_L.dial.left() + m_pad + qBound(0.0, value, 1.0) * m_span, 0);
    m_needle.draw(p);
    p.restore();
    m_gloss.draw(p);
}

double Dial::valueAt(double x) const { return qBound(0.0, (x - m_L.dial.left() - m_pad) / m_span, 1.0); }

#include "layout.h"

#include "canvas.h"

#include <cmath>

Layout Layout::of(double W, double H)
{
    Layout L;
    L.W = W;
    L.H = H;
    L.tall = W < H * 0.9;
    const double u = L.u = L.tall ? qMin(W / 72, H / 110) : qMin(H / 100, W / 122);
    L.wood = 1.7 * u;
    L.tube = 4.6 * u;
    L.chrome = 0.9 * u;
    L.jade = 1.5 * u;
    L.inset = L.wood + L.chrome + L.tube + L.chrome + L.jade + L.chrome;
    L.base = (L.tall ? 27 : 17.5) * u;
    L.R = qMin(30 * u, W * 0.3);
    L.stage = QRectF(L.inset, L.inset, W - L.inset * 2, H - L.inset - L.base);
    L.stageR = qMax(5 * u, L.R - L.inset);
    L.by = H - L.base;
    const double keyW = 21 * u, keyH = 8.4 * u, by = L.by;
    if (L.tall) {
        L.dial = QRectF(L.inset, by + 3.4 * u, W - L.inset * 2, 9 * u);
        L.key = QRectF(W / 2 - keyW / 2, by + 15.2 * u, keyW, keyH);
        L.emblem = QRectF(L.inset, by + 15.2 * u, W / 2 - keyW / 2 - L.inset - 2 * u, keyH);
        L.lock = QPointF(W - L.inset - 4 * u, by + 19.4 * u);
    } else {
        const double side = qMax(35 * u, L.inset + 31 * u);
        L.dial = QRectF(side, by + 4.2 * u, W - side * 2, 9.6 * u);
        L.emblem = QRectF(L.inset * 0.62, by + 4.2 * u, side - L.inset * 0.62 - 3 * u, 9.6 * u);
        L.key = QRectF(W - side + 3 * u, by + 4.8 * u, keyW, keyH);
        L.lock = QPointF(W - L.inset * 0.72, by + 9 * u);
    }
    L.lockR = 1.5 * u;
    return L;
}

Deck Deck::of(const Layout &L)
{
    Deck g;
    const double w = L.stage.width(), h = L.stage.height(), u = L.u;
    double kx, ky;
    if (L.tall) {
        g.D = qMin(w * 0.76, h * 0.45);
        g.cx = w * 0.44;
        g.cy = g.D * 0.5 + 6 * u;
        const double y = g.cy + g.D * 0.5 + 6 * u;
        g.card = QRectF(3 * u, y, w - 6 * u, h - y - 3 * u);
        g.sleeve = g.D * 0.7;
        g.sleeveX = -g.D;
        kx = 0.6;
        ky = -0.38;
    } else {
        g.D = qMin(h * 0.87, w * 0.44);
        const double cw = qMin(46 * u, w * 0.31);
        g.card = QRectF(w - cw - 5.5 * u, 7 * u, cw, h - 13 * u);
        g.cx = g.card.x() - 4 * u - g.D * 0.665;
        g.cy = h * 0.5;
        g.sleeve = g.D * 0.8;
        g.sleeveX = qMax(3 * u, g.cx - g.D * 0.5 - g.sleeve * 0.62);
        g.sleeveY = g.cy - g.sleeve / 2;
        // On an ultrawide screen keep the group together in the middle.
        const double spare = qMax(0.0, (g.sleeveX - (w - g.card.right())) / 2);
        g.card.translate(-spare, 0);
        g.sleeveX -= spare;
        g.cx -= spare;
        kx = 0.62;
        ky = -0.36;
    }
    g.px = g.cx + g.D * kx;
    g.py = g.cy + g.D * ky;
    g.len = g.D * 0.66;
    const double sw = qMin(62 * u, w * 0.86), sh = 11.4 * u;
    g.strip = QRectF(w / 2 - sw / 2, h - sh - 3.2 * u, sw, sh);
    return g;
}

double Deck::armAt(double r) const
{
    const double dx = cx - px, dy = cy - py, d = std::hypot(dx, dy), R = r * D / 2;
    const double a = std::acos(qBound(-1.0, (d * d + len * len - R * R) / (2 * d * len), 1.0));
    return (std::atan2(dy, dx) - a) * 180 / kPi - 90;
}

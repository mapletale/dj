#include "cabinet.h"

#include <cmath>
#include <vector>

namespace {

// The arch as an open path, d inwards from the window edge.
QPainterPath arch(const Layout &L, double d, double bottom)
{
    const double r = qMax(1.0, L.R - d);
    QPainterPath p(QPointF(d, bottom));
    p.lineTo(d, d + r);
    p.arcTo(QRectF(d, d, r * 2, r * 2), 180, -90);
    p.lineTo(L.W - d - r, d);
    p.arcTo(QRectF(L.W - d - r * 2, d, r * 2, r * 2), 90, -90);
    p.lineTo(L.W - d, bottom);
    return p;
}
QPainterPath arch(const Layout &L, double d) { return arch(L, d, L.by + 1); }

QPen flat(const QBrush &brush, double width) { return QPen(brush, width, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin); }

QPainterPath windowShape(const Layout &L)
{
    // Round shoulders, straight sides, flat floor.
    const QRectF s = L.stage;
    const double r = qMin(L.stageR, qMin(s.width() / 2, s.height()));
    QPainterPath p(QPointF(s.left(), s.bottom()));
    p.lineTo(s.left(), s.top() + r);
    p.arcTo(QRectF(s.left(), s.top(), r * 2, r * 2), 180, -90);
    p.lineTo(s.right() - r, s.top());
    p.arcTo(QRectF(s.right() - r * 2, s.top(), r * 2, r * 2), 90, -90);
    p.lineTo(s.right(), s.bottom());
    p.closeSubpath();
    return p;
}

void cutWindow(QPainter &p, const Layout &L)
{
    p.save();
    p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
    p.fillPath(windowShape(L), Qt::black);
    p.restore();
}

double valueNoise(double x, double y)
{
    static const std::vector<float> table = [] {
        std::vector<float> t(4096);
        qint64 s = 1234567;
        for (float &v : t)
            v = float(double(s = s * 16807 % 2147483647) / 2147483647);
        return t;
    }();
    const double fx = std::floor(x), fy = std::floor(y), xf = x - fx, yf = y - fy;
    const auto h = [&](int a, int b) { return double(table[size_t((a * 73 + b * 1931 + 40960000) & 4095)]); };
    const int xi = int(fx), yi = int(fy);
    const double sx = xf * xf * (3 - 2 * xf), sy = yf * yf * (3 - 2 * yf);
    const double a = h(xi, yi), b = h(xi + 1, yi), d = h(xi, yi + 1), e = h(xi + 1, yi + 1);
    return a + (b - a) * sx + (d - a) * sy + (a - b - d + e) * sx * sy;
}

QLinearGradient chromeAcross(double x0, double x1)
{
    return linear(x0, 0, x1, 0, {{0, 0x4e4a47}, {0.14, 0xd9d4cc}, {0.32, 0xfffdf6}, {0.46, 0xa39b92}, {0.52, 0x3b3532}, {0.66, 0x8d8278}, {0.86, 0xf0e6d6}, {1, 0x5b524b}});
}

// A half-round chrome moulding following the arch.
void chromeArch(QPainter &p, const Layout &L, double d, double w)
{
    for (const auto &[k, color] : Stops{{1, 0x2a2523}, {0.84, 0x8f867d}, {0.62, 0xe9e1d4}, {0.4, 0x7b7068}, {0.2, 0xfffaf0}})
        p.strokePath(arch(L, d - w * (1 - k) * 0.12), flat(color, w * k));
}

void glowing(QPainter &p, const Layout &L, const QPainterPath &path, const QPen &pen, const QColor &light, double blur)
{
    withShadow(p, QRectF(0, 0, L.W, L.H), {light, blur}, [&](QPainter &q) { q.strokePath(path, pen); });
}

void tubes(QPainter &p, const Layout &L)
{
    const double dT = L.wood + L.chrome + L.tube / 2, dJ = L.wood + L.chrome * 2 + L.tube + L.jade / 2;
    const auto down = [&](const Stops &s) { return linear(0, 0, 0, L.by, s); };
    // amber catalin
    p.strokePath(arch(L, dT), flat(down({{0, 0x8a4a0c}, {0.45, 0x8f3207}, {1, 0x5c0c06}}), L.tube));
    p.strokePath(arch(L, dT), flat(down({{0, 0xf2a02c}, {0.3, 0xf08a1a}, {0.62, 0xdc4a12}, {1, 0xa81a10}}), L.tube * 0.78));
    p.strokePath(arch(L, dT), flat(down({{0, 0xffc65c}, {0.4, 0xffab3a}, {0.75, 0xf5702a}, {1, 0xd93a1c}}), L.tube * 0.5));
    glowing(p, L, arch(L, dT), flat(rgba(255, 240, 196, .75), L.tube * 0.2), 0xffd98a, L.tube * 0.5);
    p.strokePath(arch(L, dT - L.tube * 0.27), flat(rgba(255, 255, 255, .5), L.tube * 0.07));
    // jade
    p.strokePath(arch(L, dJ), flat(QColor(0x06382b), L.jade));
    p.strokePath(arch(L, dJ), flat(QColor(0x149a6d), L.jade * 0.7));
    glowing(p, L, arch(L, dJ), flat(QColor(0x9dffd9), L.jade * 0.3), 0x3dffb8, L.jade * 1.5);
}

// Chrome collars that hold the tube, the sockets it stands in, and the crown.
void collars(QPainter &p, const Layout &L)
{
    const double u = L.u, x0 = L.wood + L.chrome * 0.4, w = L.tube + L.chrome * 1.2, h = 1.5 * u;
    const auto put = [&](double y, double hh) {
        for (const double x : {x0, L.W - x0 - w}) {
            p.fillRect(QRectF(x, y + hh, w, 0.5 * u), rgba(0, 0, 0, .45));
            p.fillRect(QRectF(x, y, w, hh), chromeAcross(x, x + w));
            p.fillRect(QRectF(x, y + hh * 0.46, w, hh * 0.1), rgba(30, 20, 16, .55));
            p.fillRect(QRectF(x, y, w, hh * 0.1), rgba(255, 255, 255, .35));
        }
    };
    const double top = L.R + 4 * u, span = L.by - top;
    const int n = qMax(2, int(std::lround(span / (17 * u))));
    for (int i = 0; i <= n; ++i)
        put(top + span / n * i - (i == n ? h * 1.6 : h / 2), i == n ? h * 1.8 : h);

    const double cx = L.W / 2, cw = 11 * u, y = L.wood * 0.5, hh = L.inset - L.wood * 0.5 + 0.8 * u;
    const auto blade = [&](QPainter &q, int i) {
        const double k = cw * (0.32 + i * 0.17), low = y + hh * (1 - i * 0.1);
        QPainterPath path(QPointF(cx - k / 2, y));
        path.lineTo(cx + k / 2, y);
        path.lineTo(cx + k * 0.36, low);
        path.lineTo(cx - k * 0.36, low);
        path.closeSubpath();
        if (i % 2 || i == 0)
            q.fillPath(path, chromeAcross(cx - k / 2, cx + k / 2));
        else
            q.fillPath(path, QColor(0xa3150f));
    };
    withShadow(p, QRectF(cx - cw, y, cw * 2, hh), {rgba(0, 0, 0, .6), u, 0, 0.4 * u}, [&](QPainter &q) { blade(q, 4); });
    for (int i = 3; i >= 0; --i)
        blade(p, i);
}

void emblem(QPainter &p, const Layout &L)
{
    const QRectF e = L.emblem;
    if (e.width() < 9 * L.u)
        return;
    const QString name = QStringLiteral("Dornix");
    double size = e.height() * 1.02;
    size *= qMin(1.0, e.width() * 0.86 / textWidth(name, Face::Script, size));
    const double w = textWidth(name, Face::Script, size);
    QPainterPath shape = QTransform::fromTranslate(-w / 2, 0).map(textPath(name, Face::Script, size));
    shape.setFillRule(Qt::WindingFill);
    QPainterPath swoosh(QPointF(-w * 0.42, size * 0.27));
    swoosh.quadTo(w * 0.05, size * 0.12, w * 0.56, size * 0.2);
    swoosh.quadTo(w * 0.05, size * 0.2, -w * 0.42, size * 0.27);
    swoosh.closeSubpath();

    p.save();
    p.translate(e.x() + e.width() / 2, e.y() + e.height() * 0.72);
    p.rotate(-0.055 * 180 / kPi);
    const QRectF bounds = shape.boundingRect().united(swoosh.boundingRect()).adjusted(-size * 0.1, -size * 0.1, size * 0.1, size * 0.1);
    withShadow(p, bounds, {rgba(0, 0, 0, .75), size * 0.05, size * 0.03, size * 0.05}, [&](QPainter &q) {
        const QPen edge(QColor(0x3a332f), size * 0.045, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        q.strokePath(shape, edge);
        q.strokePath(swoosh, edge);
    });
    const auto metal = linear(0, -size * 0.72, 0, size * 0.28, {{0, 0xffffff}, {0.3, 0xcfc8be}, {0.5, 0xfffdf8}, {0.56, 0x6d645d}, {0.74, 0xd8cfc2}, {1, 0xfff6e6}});
    p.fillPath(shape, metal);
    p.fillPath(swoosh, metal);
    p.restore();
}

void lock(QPainter &p, const Layout &L)
{
    const double x = L.lock.x(), y = L.lock.y(), r = L.lockR;
    withShadow(p, QRectF(x - r, y - r, r * 2, r * 2), {rgba(0, 0, 0, .7), r * 0.6, 0, r * 0.2}, [&](QPainter &q) {
        q.fillPath(circle(x, y, r), conic(0.6, x, y, {{0, 0xf8f3ea}, {1. / 6, 0x7d736a}, {2. / 6, 0xefe7da}, {0.5, 0x5e554e}, {4. / 6, 0xfffaf0}, {5. / 6, 0x8b8177}, {1, 0xf8f3ea}}));
    });
    p.fillPath(circle(x, y, r * 0.72), QColor(0xb9afa3));
    p.strokePath(circle(x, y, r * 0.72), QPen(rgba(40, 30, 25, .6), r * 0.08));
    QPainterPath hole = circle(x, y - r * 0.16, r * 0.2);
    hole.setFillRule(Qt::WindingFill);
    hole.addPolygon(QPolygonF({{x - r * 0.09, y - r * 0.1}, {x + r * 0.09, y - r * 0.1}, {x + r * 0.17, y + r * 0.42}, {x - r * 0.17, y + r * 0.42}}));
    p.fillPath(hole, QColor(0x120c0a));
}

} // namespace

// Book-matched walnut veneer, grain running along x.
QImage walnut(int w, int h, double scale)
{
    QImage img(qMax(2, w), qMax(2, h), QImage::Format_RGB32);
    const double mid = img.width() / 2.0;
    for (int y = 0; y < img.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const double X = std::abs(x - mid) / scale, Y = y / scale;
            const double warp = valueNoise(X * 0.018 + 9, Y * 0.05) * 9 + valueNoise(X * 0.05, Y * 0.11 + 40) * 2.4;
            const double ring = std::sin((Y * 0.42 + warp) * 1.9) * 0.5 + 0.5;
            const double fine = valueNoise(X * 0.09, Y * 3.1);
            const double pore = valueNoise(X * 0.22 + 70, Y * 6.3) > 0.83 ? 0.72 : 1;
            const double k = (0.36 + ring * 0.4 + fine * 0.3) * pore;
            line[x] = qRgb(int(122 * k), int(63 * k), int(30 * k));
        }
    }
    return img;
}

Sprite paintCabinet(const Layout &L, double dpr)
{
    const double W = L.W, H = L.H, u = L.u, by = L.by;
    return paintSprite(QRectF(0, 0, W, H), 0, dpr, [&](QPainter &p) {
        const QRectF all(-4, -4, W + 8, H + 8);
        p.fillRect(all, QColor(0x070403));
        // light spilling from the machine into the dark room
        p.fillRect(all, radial(W / 2, H * 0.4, qMin(W, H) * 0.3, qMax(W, H) * 0.72, {{0, 0x4a1d0a}, {1, 0x0a0504}}));

        // The wooden shell. Its grain is worked out at half size, which is all the detail wood has.
        QPainterPath body = arch(L, 0, H + 4);
        body.closeSubpath();
        const QImage grain = walnut(int(std::ceil(W * dpr / 2)), int(std::ceil(H * dpr / 2)), u * dpr * 0.55);
        QBrush wood(grain);
        wood.setTransform(QTransform::fromScale(W / grain.width(), H / grain.height()));
        p.fillPath(body, wood);
        p.fillRect(QRectF(-4, by, W + 8, H - by + 4), linear(0, by, 0, H, {{0, rgba(0, 0, 0, .35)}, {0.16, rgba(255, 190, 120, .16)}, {0.5, rgba(0, 0, 0, .05)}, {1, rgba(0, 0, 0, .62)}}));
        p.strokePath(arch(L, u * 0.15, H + 4), flat(rgba(255, 200, 140, .35), u * 0.3));

        // the arch, from the outside in
        p.strokePath(arch(L, L.inset / 2 + L.wood / 2), flat(QColor(0x120807), L.inset - L.wood));
        chromeArch(p, L, L.wood + L.chrome / 2, L.chrome);
        tubes(p, L);
        chromeArch(p, L, L.wood + L.chrome * 1.5 + L.tube, L.chrome);
        chromeArch(p, L, L.inset - L.chrome * 0.5, L.chrome);
        collars(p, L);

        // chrome belt between the window and the base, and two speed lines at the bottom
        withShadow(p, QRectF(-4, by - 0.4 * u, W + 8, 2.1 * u), {rgba(0, 0, 0, .7), u, 0, u * 0.5}, [&](QPainter &q) {
            q.fillRect(QRectF(-u * 4, by - 0.4 * u, W + u * 8, 2.1 * u), linear(0, by - 0.4 * u, 0, by + 1.7 * u,
                {{0, 0x2b2522}, {0.1, 0xf4ecdf}, {0.3, 0xfffdf8}, {0.48, 0x94897f}, {0.55, 0x3f3733}, {0.8, 0xb5aa9d}, {1, 0x2b2320}}));
        });
        for (int i = 0; i < 2; ++i) {
            const double y = H - 1.9 * u + i * 0.85 * u;
            p.fillRect(QRectF(-4, y + 0.22 * u, W + 8, 0.16 * u), rgba(0, 0, 0, .6));
            p.fillRect(QRectF(-4, y, W + 8, 0.24 * u), QColor(0xcfc6b9));
        }

        // recesses for the dial and for the key
        for (const auto &[b, r] : {std::pair{L.dial, 1.6 * u}, std::pair{L.key, 1.8 * u}}) {
            const double m = 0.75 * u;
            const QRectF rim = b.adjusted(-m, -m, m, m);
            withShadow(p, rim, {rgba(0, 0, 0, .8), 1.2 * u, 0, 0.3 * u}, [&, r = r](QPainter &q) {
                q.fillPath(rounded(rim, r + m), linear(0, rim.top(), 0, rim.bottom(), {{0, 0xfffaf0}, {0.1, 0xa89d91}, {0.5, 0xe8dfd2}, {0.58, 0x5a504a}, {0.9, 0xcdc3b6}, {1, 0x6a5f57}}));
            });
            p.fillPath(rounded(b.adjusted(-m * 0.3, -m * 0.3, m * 0.3, m * 0.3), r + m * 0.3), QColor(0x0c0605));
        }
        emblem(p, L);
        lock(p, L);
        cutWindow(p, L);
    });
}

Sprite paintGlow(const Layout &L, double dpr)
{
    const double dT = L.wood + L.chrome + L.tube / 2, dJ = L.wood + L.chrome * 2 + L.tube + L.jade / 2;
    // Soft light has no detail: half the resolution is plenty.
    const double low = dpr / 2;
    Sprite soft = paintSprite(QRectF(0, 0, L.W, L.H), 0, low, [&](QPainter &p) {
        p.setCompositionMode(QPainter::CompositionMode_Plus);
        glowing(p, L, arch(L, dT), flat(linear(0, 0, 0, L.by, {{0, rgba(255, 190, 80, .55)}, {0.5, rgba(255, 120, 20, .5)}, {1, rgba(255, 40, 10, .5)}}), L.tube * 0.9), 0xff8a1c, L.tube * 2.6);
        glowing(p, L, arch(L, dT), flat(rgba(255, 225, 150, .55), L.tube * 0.4), 0xff8a1c, L.tube);
        glowing(p, L, arch(L, dJ), flat(rgba(90, 255, 190, .5), L.jade * 0.7), 0x2fe3a0, L.jade * 4);
    });
    // "Screen" blending expressed as ordinary transparency: every pixel hides exactly as much
    // of what is below as the light it adds. This works the same on any graphics card.
    for (int y = 0; y < soft.image.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(soft.image.scanLine(y));
        for (int x = 0; x < soft.image.width(); ++x) {
            const QRgb c = line[x];
            line[x] = qRgba(qRed(c), qGreen(c), qBlue(c), qMax(qRed(c), qMax(qGreen(c), qBlue(c))));
        }
    }
    return paintSprite(QRectF(0, 0, L.W, qMin(L.H, L.by + 14 * L.u)), 0, dpr, [&](QPainter &p) {
        soft.draw(p);
        cutWindow(p, L);
    });
}

// Inside the window: pleated oxblood cloth lit from above.
Sprite paintWall(const Layout &L, double dpr)
{
    const QRectF s = L.stage;
    const double w = s.width(), h = s.height();
    return paintSprite(s, 2, dpr, [&](QPainter &p) {
        const QRectF all = s.adjusted(-4, -4, 4, 4);
        p.fillRect(all, linear(0, s.top(), 0, s.bottom(), {{0, 0x5e1712}, {0.55, 0x3c0d0c}, {1, 0x1b0606}}));
        // The pleats are one repeating pattern, so there are no seams between them.
        const double pleat = 3.1 * L.u;
        QLinearGradient fold = linear(s.center().x(), 0, s.center().x() + pleat, 0, {{0, rgba(0, 0, 0, .42)}, {0.35, rgba(255, 140, 100, .10)}, {0.6, rgba(255, 160, 110, .05)}, {1, rgba(0, 0, 0, .42)}});
        fold.setSpread(QGradient::RepeatSpread);
        p.fillRect(all, fold);
        const double cx = s.center().x();
        p.fillRect(all, radial(cx, s.top() - h * 0.1, 0, qMax(w * 0.55, h), {{0, rgba(255, 196, 120, .60)}, {0.4, rgba(255, 140, 60, .2)}, {1, rgba(255, 140, 60, 0)}}));
        p.fillRect(all, radial(cx, s.top() + h * 0.45, qMin(w, h) * 0.3, std::hypot(w, h) * 0.56, {{0, rgba(6, 1, 1, 0)}, {1, rgba(6, 1, 1, .86)}}));
    });
}

Sprite paintGlass(const Layout &L, double dpr)
{
    const QRectF s = L.stage;
    const double u = L.u;
    return paintSprite(s, 2, dpr, [&](QPainter &p) {
        // reflections, slanted as in a CSS gradient of 112 degrees
        const double a = (112 - 90) * kPi / 180, half = (std::abs(s.width() * std::cos(a)) + std::abs(s.height() * std::sin(a))) / 2;
        const QPointF d(std::cos(a) * half, std::sin(a) * half), c = s.center();
        const auto light = [](double v) { return rgba(255, 240, 220, v); };
        p.fillRect(s.adjusted(-4, -4, 4, 4), linear(c.x() - d.x(), c.y() - d.y(), c.x() + d.x(), c.y() + d.y(),
            {{0, light(.10)}, {.17, light(.045)}, {.173, light(0)}, {.24, light(0)}, {.242, light(.04)}, {.30, light(.02)}, {.302, light(0)}, {1, light(0)}}));
        const QPainterPath shape = windowShape(L);
        innerShadow(p, shape, {rgba(0, 0, 0, .75), 5 * u});
        innerShadow(p, shape, {rgba(0, 0, 0, .8), 1.4 * u, 0, 0.5 * u});
    });
}

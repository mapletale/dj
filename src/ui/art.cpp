#include "art.h"

#include "words.h"

#include <QSet>
#include <cmath>
#include <functional>

using namespace Qt::StringLiterals;

namespace {

// The same small generator everywhere, so a record has the same sleeve on every computer.
class Dice
{
public:
    explicit Dice(quint32 seed) : m(seed) { }
    double operator()()
    {
        m += 0x6d2b79f5;
        quint32 x = (m ^ (m >> 15)) * (1 | m);
        x = (x + ((x ^ (x >> 7)) * (61 | x))) ^ x;
        return (x ^ (x >> 14)) / 4294967296.0;
    }
    int upTo(int n) { return int((*this)() * n); }

private:
    quint32 m;
};

const Press kPress[] = {
    {0xf0e3c4, 0x1f1a17, 0xd5432a, 0xe0a02a}, {0xefe4cb, 0x13292c, 0x1d6d70, 0xea7a2f},
    {0xf2ead6, 0x1a2744, 0xee6a4b, 0x86b6c4}, {0xeadfbd, 0x3c2415, 0x6c7a38, 0xd99a26},
    {0xf4e2d3, 0x5f1a29, 0xe98f86, 0x5fa9a0}, {0xe9e0cc, 0x171514, 0xb9281c, 0x8a8175},
    {0xefe2bb, 0x22302a, 0x2f7a53, 0xd8562b}, {0xf3e6cf, 0x2b1b34, 0x7c4a78, 0xe2a13b},
};
constexpr Face kFaces[] = {Face::Dela, Face::Yeseva, Face::Poiret, Face::Seymour, Face::Oranienbaum, Face::Kelly, Face::Lobster};

enum class Place { Top, Middle, Bottom };
struct Setting {
    int max = 4;
    Align align = Align::Left;
    Place place = Place::Top;
    double lead = 1.04, cap = 1e9;
};

// Breaks text into at most `max` lines and finds the largest size that fits the box.
double setType(QPainter &p, const QColor &color, const QString &text, Face face, double x, double y, double w, double h, const Setting &o = {})
{
    const QStringList words = text.simplified().split(u' ', Qt::SkipEmptyParts);
    if (words.isEmpty())
        return 0;
    QList<double> widths;
    double sum = 0, longest = 0;
    for (const QString &s : words) {
        widths << textWidth(s + u' ', face, 100);
        sum += widths.last();
        longest = qMax(longest, widths.last());
    }
    const auto wrap = [&](double limit) {
        QStringList lines;
        double cur = 0;
        for (qsizetype i = 0; i < words.size(); ++i) {
            if (lines.isEmpty() || (cur > 0 && cur + widths[i] > limit + 0.01)) {
                lines << words[i];
                cur = widths[i];
            } else {
                lines.last() += u' ' + words[i];
                cur += widths[i];
            }
        }
        return lines;
    };
    double size = 0;
    QStringList lines;
    for (int n = 1; n <= qMin(o.max, int(words.size())); ++n) {
        double lo = longest, hi = sum;
        for (int i = 0; i < 18; ++i) {
            const double mid = (lo + hi) / 2;
            (wrap(mid).size() <= n ? hi : lo) = mid;
        }
        const QStringList attempt = wrap(hi);
        double widest = 1;
        for (const QString &l : attempt)
            widest = qMax(widest, textWidth(l, face, 100));
        const double s = qMin(o.cap, qMin(w / widest * 100, h / (double(attempt.size()) * o.lead)));
        if (lines.isEmpty() || s > size * 1.08) {
            size = s;
            lines = attempt;
        }
    }
    const double total = double(lines.size()) * size * o.lead;
    double yy = o.place == Place::Top ? y : o.place == Place::Bottom ? y + h - total : y + (h - total) / 2;
    p.setPen(color);
    for (const QString &l : lines) {
        drawText(p, l, face, size, o.align == Align::Center ? x + w / 2 : o.align == Align::Right ? x + w : x, yy + size * 0.83, o.align);
        yy += size * o.lead;
    }
    return total;
}

struct Job {
    QPainter &p;
    double S;
    const Press &c;
    Dice &r;
    const Album &a;
    Face f;

    double line(const QColor &color, const QString &s, Face face, double x, double y, double w, double h, const Setting &o = {}) const
    {
        return setType(p, color, s, face, S * x, S * y, S * w, S * h, o);
    }
    void box(const QColor &color, double x, double y, double w, double h) const { p.fillRect(QRectF(S * x, S * y, S * w, S * h), color); }
};

// blocks: type does the work
void blocks(const Job &j)
{
    j.box(j.c[2], -.01, -.01, 1.02, .6);
    const int n = 5 + j.r.upTo(4);
    for (int i = 0; i < n; ++i)
        j.box(j.c[3], double(i) / n, 0.58 - (0.12 + j.r() * 0.42), 0.72 / n, 1);
    j.box(j.c[0], -.01, .58, 1.02, .45);
    j.line(j.c[1], titleOf(j.a), j.f, .06, .62, .88, .24, {.max = 3});
    j.line(j.c[2], nameOf(j.a), Face::Black, .06, .885, .88, .07, {.max = 1});
}

// sun over the sea
void sun(const Job &j)
{
    const double S = j.S, cy = S * 0.62;
    j.box(j.c[3], -.01, -.01, 1.02, 1.02);
    for (int i = 0; i < 22; ++i)
        j.p.fillPath(sector(S / 2, cy, S, i / 22.0 * kTau, (i + 0.5) / 22 * kTau), j.c[0]);
    for (const auto &[k, color] : {std::pair{.33, j.c[2]}, {.25, j.c[0]}, {.18, j.c[2]}, {.1, j.c[1]}})
        j.p.fillPath(circle(S / 2, cy, S * k), color);
    j.box(j.c[1], -.01, .62, 1.02, .4);
    j.line(j.c[0], titleOf(j.a), j.f, .07, .67, .86, .2, {.max = 2, .align = Align::Center, .place = Place::Middle});
    j.line(j.c[3], nameOf(j.a), Face::Black, .07, .89, .86, .065, {.max = 1, .align = Align::Center});
}

// atomic age
void atoms(const Job &j)
{
    const double S = j.S;
    j.box(j.c[1], -.01, -.01, 1.02, 1.02);
    for (int i = 0; i < 9; ++i) {
        const double x = j.r() * S, y = j.r() * S * 0.62, R = S * (0.05 + j.r() * 0.12);
        const int k = 6 + j.r.upTo(5);
        const double turn = j.r();
        const QColor color = j.c[size_t(std::array{0, 2, 3}[size_t(i % 3)])];
        for (int n = 0; n < k; ++n) {
            const double an = turn + double(n) / k * kTau, len = R * (n % 2 ? 0.62 : 1);
            const QPointF end(x + std::cos(an) * len, y + std::sin(an) * len);
            j.p.setPen(QPen(color, S * 0.006, Qt::SolidLine, Qt::FlatCap));
            j.p.drawLine(QPointF(x, y), end);
            j.p.fillPath(circle(end.x(), end.y(), S * (n % 2 ? 0.007 : 0.013)), color);
        }
    }
    j.p.save();
    j.p.translate(0, S * 0.66);
    j.p.rotate(-0.04 * 180 / kPi);
    j.p.fillRect(QRectF(-S * 0.1, 0, S * 1.2, S * 0.24), j.c[2]);
    j.p.restore();
    j.line(j.c[0], titleOf(j.a), j.f, .06, .665, .88, .19, {.max = 2, .place = Place::Middle});
    j.line(j.c[3], nameOf(j.a), Face::Black, .06, .9, .88, .065, {.max = 1});
}

// tiles of quarter circles
void tiles(const Job &j)
{
    const double k = j.S / 4;
    j.box(j.c[0], -.01, -.01, 1.02, 1.02);
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 4; ++x) {
            const int q = j.r.upTo(4);
            const QColor color = j.c[size_t(1 + j.r.upTo(3))], ground = j.c[size_t(j.r.upTo(4))];
            // Whole pixels, or hairlines of paper would show between the tiles.
            const QRectF cell(QPointF(std::round(x * k), std::round(y * k)), QPointF(std::round((x + 1) * k), std::round((y + 1) * k)));
            j.p.fillRect(cell, ground);
            const double cx = q & 1 ? cell.right() : cell.left(), cy = q >> 1 ? cell.bottom() : cell.top();
            const double from = (q == 0 ? 0 : q == 1 ? 0.25 : q == 3 ? 0.5 : 0.75) * kTau;
            j.p.fillPath(sector(cx, cy, cell.width(), from, from + kTau / 4), color == ground ? j.c[0] : color);
        }
    }
    j.box(j.c[0], -.01, .75, 1.02, .3);
    const double used = j.line(j.c[1], titleOf(j.a), j.f, .04, .772, .92, .125, {.max = 2}) / j.S;
    j.line(j.c[2], nameOf(j.a), Face::Black, .04, .79 + used, .92, .06, {.max = 1});
}

// speed: stripes bending round a corner
void speed(const Job &j)
{
    const double S = j.S, w = S * 0.062;
    j.box(j.c[0], -.01, -.01, 1.02, 1.02);
    const QColor colors[] = {j.c[2], j.c[3], j.c[1], j.c[2], j.c[3]};
    for (int i = 0; i < 5; ++i) {
        const double R = S * 0.52 - i * w * 1.12;
        QPainterPath path(QPointF(S * 0.36 - R, S * 1.1));
        path.lineTo(S * 0.36 - R, S * 0.64);
        path.arcTo(QRectF(S * 0.36 - R, S * 0.64 - R, R * 2, R * 2), 180, -90);
        path.lineTo(S * 1.1, S * 0.64 - R);
        j.p.strokePath(path, QPen(colors[i], w, Qt::SolidLine, Qt::FlatCap));
    }
    j.line(j.c[1], titleOf(j.a), j.f, .4, .5, .54, .32, {.max = 4, .align = Align::Right, .place = Place::Bottom, .cap = S * 0.15});
    j.line(j.c[2], nameOf(j.a), Face::Black, .4, .85, .54, .075, {.max = 1, .align = Align::Right});
}

// op-art rings, off centre
void rings(const Job &j)
{
    const double S = j.S;
    j.box(j.c[2], -.01, -.01, 1.02, 1.02);
    const double x = S * (0.3 + j.r() * 0.4), y = S * 0.36;
    for (int i = 13; i > 0; --i)
        j.p.fillPath(circle(x + std::sin(i * 0.5) * S * 0.025, y + i * S * 0.006, i * S * 0.052), j.c[i % 2 ? 1 : 0]);
    j.p.fillPath(circle(x, y, S * 0.03), j.c[3]);
    j.box(j.c[0], .05, .7, .9, .25);
    j.line(j.c[1], titleOf(j.a), j.f, .08, .72, .84, .14, {.max = 2, .align = Align::Center, .place = Place::Middle});
    j.line(j.c[2], nameOf(j.a), Face::Black, .08, .875, .84, .058, {.max = 1, .align = Align::Center});
}

// a poster: nothing but huge letters
void poster(const Job &j)
{
    j.box(j.c[3], -.01, -.01, 1.02, 1.02);
    j.box(j.c[1], -.01, -.01, 1.02, .17);
    const QString name = nameOf(j.a);
    j.line(j.c[0], name.isEmpty() ? u"Dornix"_s : name, Face::Black, .05, .03, .9, .1, {.max = 1});
    j.line(j.c[1], titleOf(j.a), j.f, .05, .21, .9, .7, {.max = 6, .place = Place::Middle, .lead = 1});
    j.box(j.c[2], -.01, .94, 1.02, .08);
}

constexpr void (*kDesigns[])(const Job &) = {blocks, sun, atoms, tiles, speed, rings, poster};

void arcText(QPainter &p, const QString &text, double R, double mid, double spread, double size, const QColor &color)
{
    const double w = textWidth(text, Face::Bold, size);
    size *= qMin(1.0, spread * R / w);
    double an = mid + textWidth(text, Face::Bold, size) / R / 2;
    p.setPen(color);
    for (const QChar ch : text) {
        const double cw = textWidth(QString(ch), Face::Bold, size) / R;
        an -= cw / 2;
        p.save();
        p.rotate(an * 180 / kPi);
        p.translate(0, -R);
        p.rotate(180);
        drawText(p, QString(ch), Face::Bold, size, 0, size * 0.25, Align::Center);
        p.restore();
        an -= cw / 2;
    }
}

// Paper label, centred on 0,0.
void label(QPainter &p, double R, const Album &a, const Press &c, bool holeOpen)
{
    const auto middle = [](double y, double size) { return y + size * 0.25; };
    const bool single = a.single;
    const int kind = int(hashOf(a.id) % 3);
    p.fillPath(circle(0, 0, R), c[2]);
    if (kind == 0) {
        QPainterPath top;
        top.addRect(-R, -R, R * 2, R * 0.86);
        p.fillPath(top & circle(0, 0, R), c[1]);
    } else if (kind == 1) {
        for (int i = 0; i < 24; ++i)
            p.fillPath(sector(0, 0, R, kPi + i / 24.0 * kPi, kPi + (i + 0.5) / 24 * kPi), c[3]);
    } else {
        p.strokePath(circle(0, 0, R * 0.93), QPen(c[1], R * 0.1));
    }
    const QColor on = c[2].red() * 0.3 + c[2].green() * 0.59 + c[2].blue() * 0.11 > 128 ? c[1] : c[0];
    if (kind == 1) {
        QPainterPath oval;
        oval.addEllipse(QPointF(0, -R * 0.55), R * 0.52, R * 0.19);
        p.fillPath(oval, c[2]);
    }
    p.setPen(kind == 0 ? c[0] : on);
    drawText(p, u"Dornix"_s, Face::Script, R * 0.36, 0, -R * 0.55 + R * 0.36 * 0.27, Align::Center);
    p.setPen(on);
    drawText(p, words().stereo.toUpper(), Face::Black, R * 0.12, -R * 0.66, middle(-R * 0.02, R * 0.12), Align::Center);
    drawText(p, single ? u"45"_s : u"33⅓"_s, Face::Black, R * 0.12, R * 0.66, middle(-R * 0.02, R * 0.12), Align::Center);
    const auto fit = [&](const QString &s, double y, double size, Face face, double w) {
        const double k = qBound(0.5, w / qMax(1e-6, textWidth(s, face, size)), 1.0);
        drawText(p, elided(s, face, size * k, w * 1.02), face, size * k, 0, middle(y, size * k), Align::Center);
    };
    const double top = single ? 0.55 : 0.36;
    fit(titleOf(a), R * top, R * 0.17, Face::Black, R * 1.5);
    fit(nameOf(a), R * (top + 0.17), R * 0.135, Face::Bold, R * 1.36);
    QStringList rim{u"DORNIX JUKEBOX"_s};
    if (!a.year.isEmpty())
        rim << a.year;
    rim << (single ? words().rpm45 : words().rpm33).toUpper();
    arcText(p, rim.join(u"  ·  "_s), R * (kind == 2 ? 0.932 : 0.9), kPi, 2.2, R * 0.075, kind == 2 ? c[2] : on); // on the ring, if there is one
    p.strokePath(circle(0, 0, R * 0.985), QPen(rgba(0, 0, 0, .35), R * 0.01));
    if (!holeOpen)
        return;
    if (single) { // the big hole with its adapter
        const double h = R * 0.42;
        p.fillPath(circle(0, 0, h), QColor(0x17100d));
        QPainterPath adapter = circle(0, 0, h * 0.34);
        for (int i = 0; i < 3; ++i) {
            QPainterPath arm(QPointF(-h * 0.16, 0));
            arm.quadTo(-h * 0.2, -h * 0.6, -h * 0.42, -h * 0.9);
            arm.arcTo(QRectF(-h, -h, h * 2, h * 2), 90 + 0.45 * 180 / kPi, -0.9 * 180 / kPi);
            arm.quadTo(h * 0.2, -h * 0.6, h * 0.16, 0);
            arm.closeSubpath();
            adapter |= QTransform().rotate(i * 120).map(arm);
        }
        p.fillPath(adapter, QColor(0xe9b11e));
    }
    p.fillPath(circle(0, 0, R * 0.075 * 1.5), rgba(0, 0, 0, .25));
}

// The paper bag a 45 comes in, with the label showing through the hole.
void companySleeve(const Job &j)
{
    const double S = j.S, R = S * 0.225;
    QPainter &p = j.p;
    j.box(j.c[2], -.01, -.01, 1.02, 1.02);
    p.save();
    p.translate(S / 2, S / 2);
    const int kind = j.r.upTo(3);
    if (kind == 0) {
        for (int i = 0; i < 18; ++i)
            p.fillPath(sector(0, 0, S, i / 18.0 * kTau, (i + 0.5) / 18 * kTau), j.c[0]);
    } else if (kind == 1) {
        for (int i = 0; i < 9; ++i)
            p.strokePath(circle(0, 0, S * (0.28 + i * 0.056)), QPen(j.c[0], S * 0.028));
    } else {
        for (int i = -14; i < 15; ++i) {
            QPainterPath wave;
            for (double x = -S / 2 - 6; x <= S / 2 + 6; x += S / 120) {
                const QPointF at(x, i * S * 0.075 + std::sin(x / S * kTau * 3) * S * 0.022);
                wave.isEmpty() ? wave.moveTo(at) : wave.lineTo(at);
            }
            p.strokePath(wave, QPen(j.c[0], S * 0.03, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        }
    }
    p.fillPath(circle(0, 0, R * 1.18), j.c[1]);
    p.fillPath(circle(0, 0, R), QColor(0x0d0b0b));
    label(p, R * 0.93, j.a, j.c, false);
    p.strokePath(circle(0, 0, R), QPen(rgba(0, 0, 0, .45), S * 0.008));
    p.restore();
    j.box(j.c[1], -.01, .045, 1.02, .13);
    j.box(j.c[1], -.01, .825, 1.02, .13);
    const QString name = nameOf(j.a);
    j.line(j.c[0], titleOf(j.a), Face::Black, .04, .055, .92, .11, {.max = 1, .align = Align::Center, .place = Place::Middle});
    j.line(j.c[0], name.isEmpty() ? u"Dornix"_s : name, Face::Bold, .04, .835, .92, .11, {.max = 1, .align = Align::Center, .place = Place::Middle});
}

const QImage &paperGrain()
{
    static const QImage grain = [] {
        QImage img(256, 256, QImage::Format_ARGB32);
        Dice r(7);
        for (int y = 0; y < 256; ++y)
            for (int x = 0; x < 256; ++x) {
                const int v = r() > 0.5 ? 255 : 0;
                img.setPixel(x, y, qRgba(v, v, v, r.upTo(16)));
            }
        return img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }();
    return grain;
}

// Years on a shelf: ring wear, soft corners, a little dust.
void wear(QPainter &p, double S, quint32 seed, bool own)
{
    Dice r(seed);
    p.fillRect(QRectF(0, 0, S, S), QBrush(paperGrain()));
    p.save();
    p.setCompositionMode(QPainter::CompositionMode_SoftLight);
    p.strokePath(circle(S / 2, S / 2, S * 0.475), QPen(rgba(255, 250, 235, own ? 0.35 : 0.2), S * 0.012));
    p.restore();
    for (int i = 0; own && i < 26; ++i) {
        const QColor color = rgba(255, 248, 230, r() * 0.3);
        const int e = r.upTo(4);
        const double q = r() * S, l = r() * S * 0.05, w = r() * S * 0.006;
        p.fillRect(e == 0 ? QRectF(q, 0, l, w) : e == 1 ? QRectF(q, S - w, l, w) : e == 2 ? QRectF(0, q, w, l) : QRectF(S - w, q, w, l), color);
    }
    p.fillRect(QRectF(0, 0, S, S), linear(0, 0, S, S, {{0, rgba(255, 240, 215, .20)}, {0.35, rgba(255, 240, 215, 0)}, {0.351, rgba(0, 0, 0, 0)}, {1, rgba(0, 0, 0, .22)}}));
    p.fillRect(QRectF(0, 0, S * 0.008, S), rgba(0, 0, 0, .28));
    p.fillRect(QRectF(S * 0.008, 0, S * 0.005, S), rgba(255, 255, 255, .16));
}

// The colour a label should have next to this cover: the most vivid common one.
QColor inkOf(const QImage &sleeve)
{
    const QImage s = sleeve.scaled(24, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    struct Bin { double r = 0, g = 0, b = 0, n = 0, score = 0; };
    QHash<int, Bin> bins;
    for (int y = 0; y < 24; ++y)
        for (int x = 0; x < 24; ++x) {
            const QRgb c = s.pixel(x, y);
            const int r = qRed(c), g = qGreen(c), b = qBlue(c), hi = qMax(r, qMax(g, b)), lo = qMin(r, qMin(g, b));
            Bin &e = bins[(r >> 5) << 6 | (g >> 5) << 3 | b >> 5];
            e.r += r;
            e.g += g;
            e.b += b;
            e.n += 1;
            e.score += 0.12 + (hi - lo) / 255.0 * (hi > 50 ? 1.5 : 0.3);
        }
    Bin best;
    for (const Bin &b : std::as_const(bins))
        if (b.score > best.score)
            best = b;
    return QColor(int(best.r / best.n), int(best.g / best.n), int(best.b / best.n));
}

constexpr int kVinyl[8][3] = {{12, 11, 12}, {12, 11, 12}, {12, 11, 12}, {96, 10, 14}, {12, 11, 12}, {16, 40, 72}, {12, 11, 12}, {104, 52, 8}};

QColor mixed(double r, double g, double b, double a) { return rgba(qMin(255, int(r)), qMin(255, int(g)), qMin(255, int(b)), a); }

} // namespace

quint32 hashOf(const QString &s)
{
    quint32 h = 2166136261u;
    for (const QChar c : s)
        h = (h ^ c.unicode()) * 16777619u;
    return h;
}

Press pressOf(const Album &a) { return kPress[hashOf(a.id) % std::size(kPress)]; }
QString nameOf(const Album &a) { return !a.artist.isEmpty() ? a.artist : a.various ? words().various : QString(); }
QString titleOf(const Album &a) { return a.title.isEmpty() ? words().unknown : a.title; }

QString clockText(double seconds)
{
    const int s = qMax(0, int(std::lround(seconds)));
    const auto two = [](int v) { return QString::number(v).rightJustified(2, u'0'); };
    return s >= 3600 ? QString::number(s / 3600) + u':' + two(s / 60 % 60) + u':' + two(s % 60) : QString::number(s / 60) + u':' + two(s % 60);
}

Grooves Grooves::of(const Album &a)
{
    Grooves g;
    if (a.single) {
        g.inner = 0.56;
        g.label = 0.47;
    }
    double s = 0;
    for (const Track &t : a.tracks) {
        g.starts << s;
        s += t.duration;
    }
    g.total = s > 0 ? s : 1;
    return g;
}
double Grooves::radius(double second) const { return outer - (outer - inner) * qBound(0.0, second / total, 1.0); }
double Grooves::second(double r) const { return (outer - r) / (outer - inner) * total; }

Sleeve paintSleeve(const Album &a, int S, const QImage &picture)
{
    QImage face(S, S, QImage::Format_ARGB32_Premultiplied);
    const Press c = pressOf(a);
    face.fill(c[0]);
    Sleeve out;
    QPainter p(&face);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    if (!picture.isNull()) {
        const double w = picture.width(), h = picture.height();
        // Scans are rarely square to the pixel. Crop slight differences, mat the big ones.
        const bool crop = qMax(w / h, h / w) < 1.2;
        const double k = crop ? qMax(S / w, S / h) : qMin(S / w, S / h);
        const QSize size(qMax(crop ? S : 1, int(std::lround(w * k))), qMax(crop ? S : 1, int(std::lround(h * k))));
        p.fillRect(QRectF(0, 0, S, S), QColor(0x15100e));
        p.drawImage(QPoint((S - size.width()) / 2, (S - size.height()) / 2), picture.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    } else {
        Dice r(hashOf(a.id));
        if (a.single) {
            companySleeve({p, double(S), c, r, a, Face::Black});
        } else {
            const int design = r.upTo(int(std::size(kDesigns)));
            const Face f = kFaces[r.upTo(int(std::size(kFaces)))];
            kDesigns[design]({p, double(S), c, r, a, f});
        }
    }
    wear(p, S, hashOf(a.id), picture.isNull());
    p.end();
    if (!picture.isNull()) {
        out.hasInk = true;
        out.ink = inkOf(face);
    }
    out.image = QImage(S + 2, S + 2, QImage::Format_ARGB32_Premultiplied);
    out.image.fill(Qt::transparent);
    QPainter q(&out.image);
    q.drawImage(1, 1, face);
    return out;
}

Sprite paintDisc(const Album &a, double D, double dpr, const Press &press)
{
    const double R = D / 2;
    Dice r(hashOf(a.id) ^ 99);
    const Grooves g = Grooves::of(a);
    const int *v = kVinyl[a.single ? hashOf(a.id) >> 3 & 7 : 0];
    return paintSprite(QRectF(-R, -R, D, D), 1, dpr, [&](QPainter &p) {
        p.fillPath(circle(0, 0, R * 0.995), QColor(v[0], v[1], v[2]));
        const double step = qMax(0.55, 1 / dpr);
        // grooves: loud passages shimmer brighter than quiet ones
        double loud = 0.5;
        for (double q = R * g.outer; q > R * g.inner; q -= step) {
            loud = qBound(0.1, loud + (r() - 0.5) * 0.24, 1.0);
            const double k = 18 + loud * 34;
            p.strokePath(circle(0, 0, q), QPen(mixed(v[0] * 0.6 + k * 1.35, v[1] * 0.6 + k * 1.28, v[2] * 0.6 + k * 1.25, 0.35 + r() * 0.4), step * 0.6));
        }
        // smooth bands: rim, pauses between songs, run-out
        const double gap = qMin(R * 0.011, R * (g.outer - g.inner) / double(a.tracks.size()) * 0.35);
        for (qsizetype i = 1; i < g.starts.size(); ++i) {
            const QPainterPath ring = circle(0, 0, R * g.radius(g.starts[i]));
            p.strokePath(ring, QPen(mixed(v[0] * 0.8, v[1] * 0.8, v[2] * 0.8, .95), gap));
            p.strokePath(ring, QPen(rgba(210, 205, 200, .28), qMax(0.5, gap * 0.14)));
        }
        const double lead = R * (g.inner - g.label);
        p.strokePath(circle(0, 0, R * g.inner - lead / 2), QPen(QColor(v[0] + 6, v[1] + 6, v[2] + 6), lead));
        QPolygonF spiral;
        for (int i = 0; i <= 240; ++i) {
            const double an = i / 240.0 * kTau * 2.2, q = R * (g.inner - (g.inner - g.label) * 0.82 * i / 240);
            spiral << QPointF(std::cos(an) * q, std::sin(an) * q);
        }
        p.setPen(QPen(rgba(200, 195, 190, .2), 0.7));
        p.drawPolyline(spiral);
        p.strokePath(circle(0, 0, R * 0.985), QPen(rgba(255, 255, 255, .10), R * 0.012));
        // a hair and a few specks turn with the record and prove that it turns
        for (int i = 0; i < 9; ++i) {
            const double an = r() * kTau, q = R * (g.inner + r() * (g.outer - g.inner));
            const QColor color = rgba(255, 250, 240, 0.12 + r() * 0.25);
            p.fillPath(circle(std::cos(an) * q, std::sin(an) * q, R * 0.0025 * (0.6 + r())), color);
        }
        const double l = R * g.label;
        withShadow(p, QRectF(-l, -l, l * 2, l * 2), {rgba(0, 0, 0, .8), R * 0.02}, [&](QPainter &q) { q.fillPath(circle(0, 0, l), press[2]); });
        label(p, l, a, press, true);
    });
}

Sprite paintSheen(double D, double dpr, double labelShare)
{
    const double R = D / 2;
    const auto deg = [](double d) { return d / 360; };
    const auto warm = [](double a) { return rgba(255, 236, 208, a); };
    return paintSprite(QRectF(-R, -R, D, D), 1, dpr, [&](QPainter &p) {
        const auto light = conic((18 - 90) * kPi / 180, 0, 0,
            {{0, warm(0)}, {deg(14), warm(.26)}, {deg(21), rgba(255, 244, 226, .40)}, {deg(31), warm(.16)}, {deg(50), warm(0)}, {deg(176), rgba(255, 214, 170, 0)},
             {deg(194), rgba(255, 214, 170, .18)}, {deg(202), warm(.28)}, {deg(226), warm(0)}, {deg(262), rgba(110, 255, 200, 0)}, {deg(280), rgba(110, 255, 200, .08)}, {deg(300), rgba(110, 255, 200, 0)}, {1, warm(0)}});
        p.fillPath(circle(0, 0, R * 0.985) - circle(0, 0, R * labelShare), light);
    });
}

Sprite paintPlatter(double D, double dpr)
{
    const double R = D * 1.17 / 2;
    return paintSprite(QRectF(-R, -R, R * 2, R * 2), R * 0.12, dpr, [&](QPainter &p) {
        withShadow(p, QRectF(-R, -R, R * 2, R * 2), {rgba(0, 0, 0, .85), R * 0.09, 0, R * 0.03}, [&](QPainter &q) {
            q.fillPath(circle(0, 0, R * 0.93), conic(0.4, 0, 0, {{0, 0x5f5851}, {.125, 0xe6ddd0}, {.25, 0x6b635b}, {.375, 0x2f2a27}, {.5, 0x90877d}, {.625, 0xfff8ec}, {.75, 0x726a62}, {.875, 0x332e2a}, {1, 0x5f5851}}));
        });
        for (int i = 0; i < 150; ++i) {
            const double an = i / 150.0 * kTau;
            p.fillPath(circle(std::cos(an) * R * 0.905, std::sin(an) * R * 0.905, R * 0.0085), rgba(20, 14, 12, .8));
        }
        p.fillPath(circle(0, 0, R * 0.87), QColor(0x16100e));
        for (double q = 0.2; q < 0.86; q += 0.035)
            p.strokePath(circle(0, 0, R * q), QPen(rgba(255, 220, 190, .05), R * 0.012));
        p.fillPath(circle(0, 0, R * 0.022), QColor(0xe9e0d2));
    });
}

Sprite paintArm(double len, double u, double dpr)
{
    const QRectF bounds(-8.5 * u, -15 * u, 17 * u, len + 20 * u);
    return paintSprite(bounds, 0, dpr, [&](QPainter &p) {
        const auto tube = [](double x0, double x1) { return linear(x0, 0, x1, 0, {{0, 0x4d4540}, {.25, 0xf4ecdf}, {.45, 0xffffff}, {.62, 0x8f857b}, {1, 0x2f2926}}); };
        const Shadow cast{rgba(0, 0, 0, .6), 0.9 * u, 0.7 * u, 0.9 * u};
        // counterweight
        withShadow(p, QRectF(-2 * u, -12.5 * u, 4 * u, 13 * u), cast, [&](QPainter &q) {
            q.fillRect(QRectF(-0.5 * u, -11 * u, u, 11 * u), tube(-0.5 * u, 0.5 * u));
            q.fillPath(rounded(QRectF(-2 * u, -12.5 * u, 4 * u, 5.5 * u), 0.7 * u), tube(-2 * u, 2 * u));
        });
        for (int i = 0; i < 9; ++i)
            p.fillRect(QRectF((-2 + i * 0.46) * u, -9.2 * u, 0.16 * u, 1.9 * u), rgba(30, 20, 16, .5));
        // the tube, with the classic bend towards the head
        QPainterPath path(QPointF(0, 0));
        path.cubicTo(0, len * 0.3, 2.6 * u, len * 0.38, 2.6 * u, len * 0.58);
        path.cubicTo(2.6 * u, len * 0.74, 1.4 * u, len * 0.72, 0.9 * u, len - 6.4 * u);
        const auto pen = [](const QColor &c, double w) { return QPen(c, w, Qt::SolidLine, Qt::RoundCap); };
        withShadow(p, path.boundingRect().adjusted(-u, -u, u, u), cast, [&](QPainter &q) { q.strokePath(path, pen(0x4a423d, 1.15 * u)); });
        p.strokePath(path, pen(0xa79c90, 0.9 * u));
        p.strokePath(path.translated(-0.12 * u, 0), pen(0xfffaf0, 0.38 * u));
        // headshell in red catalin
        p.save();
        p.translate(0, len);
        p.rotate(0.13 * 180 / kPi);
        QPainterPath shell(QPointF(-0.8 * u, -7.4 * u));
        shell.lineTo(0.8 * u, -7.4 * u);
        shell.lineTo(1.7 * u, -5.2 * u);
        shell.lineTo(1.5 * u, 0.5 * u);
        shell.quadTo(0, 1.5 * u, -1.5 * u, 0.5 * u);
        shell.lineTo(-1.7 * u, -5.2 * u);
        shell.closeSubpath();
        withShadow(p, shell.boundingRect(), {rgba(0, 0, 0, .55), cast.blur, cast.dx, cast.dy}, [&](QPainter &q) {
            q.fillPath(shell, linear(-1.7 * u, 0, 1.7 * u, 0, {{0, 0x6d0f0a}, {.35, 0xf04a30}, {.55, 0xc9241a}, {1, 0x560a07}}));
        });
        p.save();
        p.translate(-0.6 * u, -3 * u);
        p.rotate(0.04 * 180 / kPi);
        QPainterPath shine;
        shine.addEllipse(QPointF(0, 0), 0.25 * u, 2 * u);
        p.fillPath(shine, rgba(255, 255, 255, .35));
        p.restore();
        p.fillRect(QRectF(-0.9 * u, -7.9 * u, 1.8 * u, 0.9 * u), tube(-0.9 * u, 0.9 * u));
        QPainterPath lift(QPointF(1.5 * u, -2.4 * u));
        lift.quadTo(3.6 * u, -2.4 * u, 3.9 * u, -0.6 * u);
        p.strokePath(lift, pen(0xd9d0c4, 0.3 * u));
        p.restore();
        // pivot
        const auto metal = conic(0.8, 0, 0, {{0, 0xfffaf0}, {1. / 6, 0x6a6058}, {2. / 6, 0xe3d9cb}, {.5, 0x453d38}, {4. / 6, 0xfff6e8}, {5. / 6, 0x80766c}, {1, 0xfffaf0}});
        withShadow(p, QRectF(-3.3 * u, -3.3 * u, 6.6 * u, 6.6 * u), {rgba(0, 0, 0, .7), cast.blur, cast.dx, cast.dy}, [&](QPainter &q) { q.fillPath(circle(0, 0, 3.3 * u), metal); });
        p.fillPath(circle(0, 0, 2.2 * u), QColor(0x251c19));
        p.fillPath(circle(0, 0, 1.5 * u), metal);
    });
}

QImage paintShelfDisc(const QColor &labelColor, int S)
{
    // Records on the shelf are never larger than this, so shrinking stays gentle.
    return paintSprite(QRectF(-S / 2.0, -S / 2.0, S, S), 0, 1, [&](QPainter &p) {
        const double k = S / 512.0;
        p.scale(k, k);
        p.fillPath(circle(0, 0, 255), QColor(0x0e0c0c));
        Dice r(3);
        for (double q = 246; q > 100; q -= qMax(1.5, 1.2 / k)) {
            const int v = int(30 + r() * 34);
            p.strokePath(circle(0, 0, q), QPen(rgba(v + 8, v, v, .8), 1));
        }
        const auto light = [](double a) { return rgba(255, 235, 210, a); };
        p.fillPath(circle(0, 0, 250), conic(-0.9, 0, 0, {{0, light(0)}, {.06, light(.3)}, {.14, light(0)}, {.5, light(0)}, {.56, light(.26)}, {.64, light(0)}, {1, light(0)}}));
        p.fillPath(circle(0, 0, 512 * 0.16), labelColor);
    }).image;
}

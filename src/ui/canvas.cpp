#include "canvas.h"

#include <QRegularExpression>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <array>
#include <cmath>
#include <vector>

namespace {

constexpr double kRuler = 100; // text is measured at this size and then scaled

struct FaceInfo {
    const char *file;
    QString family;
    double ascent = 0.9, descent = 0.3;
};

std::array<FaceInfo, 12> &faces()
{
    static std::array<FaceInfo, 12> list{{{"Text"}, {"Label"}, {"Headline"}, {"PTMono"}, {"Yellowtail"}, {"DelaGothicOne"}, {"YesevaOne"},
                                          {"PoiretOne"}, {"SeymourOne"}, {"Oranienbaum"}, {"KellySlab"}, {"Lobster"}}};
    return list;
}

QFont fontOf(Face face)
{
    QFont f;
    QStringList families{faces()[size_t(face)].family};
    if (face != Face::Text && face != Face::Black && face != Face::Bold)
        families << faces()[size_t(Face::Text)].family;
    families << QStringLiteral("Noto Sans CJK JP") << QStringLiteral("sans-serif");
    f.setFamilies(families);
    f.setPixelSize(int(kRuler));
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setStyleStrategy(QFont::PreferOutline);
    return f;
}

// Three box blurs are a gaussian to the naked eye.
void boxLine(const quint32 *in, quint32 *out, int n, int inStep, int outStep, int radius)
{
    const int width = radius * 2 + 1;
    const quint32 round = quint32(width / 2);
    quint32 sum[4] = {};
    const auto add = [&](quint32 v, int sign) {
        for (int c = 0; c < 4; ++c)
            sum[c] += quint32(sign) * (v >> (c * 8) & 255);
    };
    for (int i = -radius; i <= radius; ++i)
        if (i >= 0 && i < n)
            add(in[qsizetype(i) * inStep], 1);
    for (int i = 0; i < n; ++i) {
        quint32 v = 0;
        for (int c = 0; c < 4; ++c)
            v |= (sum[c] + round) / quint32(width) << (c * 8);
        out[qsizetype(i) * outStep] = v;
        if (i + radius + 1 < n)
            add(in[qsizetype(i + radius + 1) * inStep], 1);
        if (i - radius >= 0)
            add(in[qsizetype(i - radius) * inStep], -1);
    }
}

QImage newLayer(const QSize &size)
{
    QImage i(size, QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    return i;
}

void prepare(QPainter &p) { p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing); }

} // namespace

QColor rgba(int r, int g, int b, double a) { return QColor(r, g, b, qBound(0, int(std::lround(a * 255)), 255)); }

void Sprite::draw(QPainter &p, double opacity) const
{
    if (image.isNull() || opacity <= 0)
        return;
    const double before = p.opacity();
    p.setOpacity(before * opacity);
    p.drawImage(at, image);
    p.setOpacity(before);
}

Sprite paintSprite(QRectF area, double margin, double dpr, const std::function<void(QPainter &)> &paint)
{
    area.adjust(-margin, -margin, margin, margin);
    const int x0 = int(std::floor(area.left() * dpr)) - 1, y0 = int(std::floor(area.top() * dpr)) - 1;
    const int x1 = int(std::ceil(area.right() * dpr)) + 1, y1 = int(std::ceil(area.bottom() * dpr)) + 1;
    Sprite s;
    s.image = newLayer({qMax(1, x1 - x0), qMax(1, y1 - y0)});
    s.at = QRectF(x0 / dpr, y0 / dpr, s.image.width() / dpr, s.image.height() / dpr);
    QPainter p(&s.image);
    prepare(p);
    p.translate(-x0, -y0);
    p.scale(dpr, dpr);
    paint(p);
    return s;
}

QImage blurred(const QImage &source, double sigma)
{
    if (sigma < 0.3 || source.isNull())
        return source;
    // A wide blur has no detail left, so it can be worked out small.
    const int shrink = qMax(1, int(sigma / 4));
    QImage a = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (shrink > 1)
        a = a.scaled((a.width() + shrink - 1) / shrink, (a.height() + shrink - 1) / shrink, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const double s = sigma / shrink;
    // Radii of the three passes, chosen so that together they have the wanted deviation.
    const double ideal = std::sqrt(12 * s * s / 3 + 1);
    int low = int(ideal);
    if (low % 2 == 0)
        --low;
    const int lows = int(std::lround((12 * s * s - 3 * low * low - 12 * low - 9) / (-4.0 * low - 4)));
    QImage b = newLayer(a.size());
    const int w = a.width(), h = a.height();
    std::vector<quint32> t1(size_t(qMax(w, h))), t2(t1.size());
    for (const bool vertical : {false, true}) {
        const auto *in = reinterpret_cast<const quint32 *>((vertical ? b : a).constBits());
        auto *out = reinterpret_cast<quint32 *>((vertical ? a : b).bits());
        const int lines = vertical ? w : h, n = vertical ? h : w;
        const int along = vertical ? w : 1, across = vertical ? 1 : w;
        for (int l = 0; l < lines; ++l) {
            const auto radius = [&](int pass) { return ((pass < lows ? low : low + 2) - 1) / 2; };
            boxLine(in + qsizetype(l) * across, t1.data(), n, along, 1, radius(0));
            boxLine(t1.data(), t2.data(), n, 1, 1, radius(1));
            boxLine(t2.data(), out + qsizetype(l) * across, n, 1, along, radius(2));
        }
    }
    if (shrink == 1)
        return a;
    return a.scaled(source.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

void withShadow(QPainter &p, const QRectF &bounds, const Shadow &shadow, const std::function<void(QPainter &)> &paint, bool shadowOnly)
{
    const QTransform t = p.transform();
    const double scale = std::sqrt(std::abs(t.determinant()));
    const double blur = shadow.blur * scale;
    const QPointF offset(shadow.dx * scale, shadow.dy * scale);
    const int reach = int(std::ceil(blur * 1.6 + qMax(std::abs(offset.x()), std::abs(offset.y())))) + 2;
    const QRect canvas(0, 0, p.device()->width(), p.device()->height());
    // Even outside the canvas things can throw a shadow into it.
    const QRect area = t.mapRect(bounds).toAlignedRect().adjusted(-reach, -reach, reach, reach) & canvas.adjusted(-reach, -reach, reach, reach);
    if (area.isEmpty())
        return;
    QImage layer = newLayer(area.size());
    {
        QPainter q(&layer);
        prepare(q);
        q.setTransform(t * QTransform::fromTranslate(-area.x(), -area.y()));
        paint(q);
    }
    QImage dark = layer.copy();
    {
        QPainter q(&dark);
        q.setCompositionMode(QPainter::CompositionMode_SourceIn);
        q.fillRect(dark.rect(), shadow.color);
    }
    dark = blurred(dark, blur / 2);
    p.save();
    p.resetTransform();
    p.drawImage(QPointF(area.topLeft()) + offset, dark);
    if (!shadowOnly)
        p.drawImage(area.topLeft(), layer);
    p.restore();
}

void innerShadow(QPainter &p, const QPainterPath &shape, const Shadow &shadow)
{
    const double reach = shadow.blur * 2 + qMax(std::abs(shadow.dx), std::abs(shadow.dy)) + 2;
    QPainterPath outside;
    outside.addRect(shape.boundingRect().adjusted(-reach, -reach, reach, reach));
    outside -= shape;
    // Clipped with a soft mask: a painter's own clip would leave jagged corners.
    const QTransform t = p.transform();
    const QRect area = t.mapRect(shape.boundingRect()).toAlignedRect().adjusted(-1, -1, 1, 1);
    QImage layer = newLayer(area.size());
    QPainter q(&layer);
    prepare(q);
    q.setTransform(t * QTransform::fromTranslate(-area.x(), -area.y()));
    withShadow(q, outside.boundingRect(), shadow, [&](QPainter &r) { r.fillPath(outside, Qt::black); }, true);
    q.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    QImage mask = newLayer(area.size());
    {
        QPainter m(&mask);
        prepare(m);
        m.setTransform(q.transform());
        m.fillPath(shape, Qt::black);
    }
    q.resetTransform();
    q.drawImage(0, 0, mask);
    q.end();
    p.save();
    p.resetTransform();
    p.drawImage(area.topLeft(), layer);
    p.restore();
}

QLinearGradient linear(double x0, double y0, double x1, double y1, const Stops &stops)
{
    QLinearGradient g(x0, y0, x1, y1);
    for (const auto &[at, color] : stops)
        g.setColorAt(qBound(0.0, at, 1.0), color);
    return g;
}

QRadialGradient radial(double x, double y, double r0, double r1, const Stops &stops)
{
    QRadialGradient g(x, y, r1);
    for (const auto &[at, color] : stops)
        g.setColorAt(qBound(0.0, (r0 + (r1 - r0) * at) / r1, 1.0), color);
    return g;
}

QConicalGradient conic(double start, double x, double y, const Stops &stops)
{
    // Qt turns the other way round.
    QConicalGradient g(x, y, -start * 180 / kPi);
    for (const auto &[at, color] : stops)
        g.setColorAt(qBound(0.0, 1 - at, 1.0), color);
    return g;
}

QPainterPath circle(double x, double y, double r)
{
    QPainterPath p;
    p.addEllipse(QPointF(x, y), r, r);
    return p;
}

QPainterPath rounded(const QRectF &r, double radius)
{
    QPainterPath p;
    p.addRoundedRect(r, radius, radius);
    return p;
}

QPainterPath sector(double x, double y, double r, double from, double to)
{
    QPainterPath p(QPointF(x, y));
    p.arcTo(QRectF(x - r, y - r, r * 2, r * 2), -from * 180 / kPi, -(to - from) * 180 / kPi);
    p.closeSubpath();
    return p;
}

QImage brightened(const QImage &source, double factor)
{
    QImage out = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < out.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x) {
            const QRgb c = line[x];
            const int a = qAlpha(c);
            line[x] = qRgba(qMin(a, int(qRed(c) * factor)), qMin(a, int(qGreen(c) * factor)), qMin(a, int(qBlue(c) * factor)), a);
        }
    }
    return out;
}

bool loadFonts()
{
    bool ok = true;
    for (FaceInfo &f : faces()) {
        const int id = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/%1.ttf").arg(QLatin1String(f.file)));
        const QStringList families = QFontDatabase::applicationFontFamilies(id);
        if (families.isEmpty()) {
            ok = false;
            continue;
        }
        f.family = families.first();
    }
    for (size_t i = 0; i < faces().size(); ++i) {
        // No family may be called Bold or Black: Windows takes such words for a weight and picks another face.
        ok &= QFontInfo(fontOf(Face(i))).family() == faces()[i].family;
        const QFontMetricsF m(fontOf(Face(i)));
        faces()[i].ascent = m.ascent() / kRuler;
        faces()[i].descent = m.descent() / kRuler;
    }
    return ok;
}

double textWidth(const QString &s, Face face, double size, double spacing)
{
    return QFontMetricsF(fontOf(face)).horizontalAdvance(s) * size / kRuler + spacing * double(s.size());
}

QPainterPath textPath(const QString &s, Face face, double size, double spacing)
{
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    QFont f = fontOf(face);
    if (spacing != 0)
        f.setLetterSpacing(QFont::AbsoluteSpacing, spacing * kRuler / size);
    path.addText(0, 0, f, s);
    return QTransform::fromScale(size / kRuler, size / kRuler).map(path);
}

void drawText(QPainter &p, const QString &s, Face face, double size, double x, double y, Align align, double spacing)
{
    if (s.isEmpty())
        return;
    if (align != Align::Left) {
        const double w = textWidth(s, face, size, spacing);
        x -= align == Align::Right ? w : w / 2;
    }
    p.save();
    p.translate(x, y);
    const QBrush brush = p.pen().brush();
    p.fillPath(textPath(s, face, size, spacing), brush);
    p.restore();
}

double baselineIn(double top, double lineHeight, double size, Face face)
{
    const FaceInfo &f = faces()[size_t(face)];
    return top + (lineHeight - (f.ascent + f.descent) * size) / 2 + f.ascent * size;
}

QString elided(const QString &s, Face face, double size, double width, double spacing)
{
    if (textWidth(s, face, size, spacing) <= width)
        return s;
    qsizetype lo = 0, hi = s.size();
    const auto cut = [&](qsizetype n) {
        if (n > 0 && s[n - 1].isHighSurrogate())
            --n;
        return s.left(n).trimmed() + u'…';
    };
    while (lo < hi) {
        const auto mid = (lo + hi + 1) / 2;
        if (textWidth(cut(mid), face, size, spacing) <= width)
            lo = mid;
        else
            hi = mid - 1;
    }
    return cut(lo);
}

QStringList wrapped(const QString &s, Face face, double size, double width, int maxLines, bool balance, bool anywhere)
{
    static const QRegularExpression kBreaks(QStringLiteral("[ \\t\\r\\n]+")); // not at a no-break space
    QStringList pieces;
    if (anywhere) {
        for (qsizetype i = 0; i < s.size(); ++i) {
            const bool pair = s[i].isHighSurrogate() && i + 1 < s.size();
            pieces << s.mid(i, pair ? 2 : 1);
            i += pair;
        }
    } else {
        for (const QString &w : s.split(kBreaks, Qt::SkipEmptyParts)) {
            // A word longer than the line has to be broken somewhere.
            QString rest = w;
            while (textWidth(rest, face, size) > width && rest.size() > 1) {
                qsizetype n = rest.size() - 1;
                while (n > 1 && textWidth(rest.left(n), face, size) > width)
                    n = n > 16 && textWidth(rest.left(n / 2), face, size) > width ? n / 2 : n - 1;
                if (rest[n - 1].isHighSurrogate())
                    ++n;
                pieces << rest.left(n);
                rest = rest.mid(n);
            }
            pieces << rest;
        }
    }
    const QString glue = anywhere ? QString() : QStringLiteral(" ");
    const auto fill = [&](double limit) {
        QStringList lines;
        QString line;
        for (const QString &w : std::as_const(pieces)) {
            const QString longer = line.isEmpty() ? w : line + glue + w;
            if (!line.isEmpty() && textWidth(longer, face, size) > limit) {
                lines << line;
                line = w;
            } else {
                line = longer;
            }
        }
        lines << line;
        return lines;
    };
    QStringList lines = fill(width);
    if (lines.size() > maxLines) {
        const QString tail = QStringList(lines.mid(maxLines - 1)).join(glue);
        lines = lines.first(maxLines);
        lines.last() = elided(tail, face, size, width);
    } else if (balance && lines.size() > 1) {
        // The narrowest column that needs no extra line leaves no lonely word at the end.
        double lo = 0, hi = width;
        for (const QString &w : std::as_const(pieces))
            lo = qMax(lo, textWidth(w, face, size));
        for (int i = 0; i < 12 && lo < hi; ++i) {
            const double mid = (lo + hi) / 2;
            (fill(mid).size() <= lines.size() ? hi : lo) = mid;
        }
        lines = fill(hi);
    }
    return lines;
}

#pragma once
#include <QColor>
#include <QGradient>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRectF>
#include <QString>
#include <functional>
#include <initializer_list>

// The brushes everything on the machine is painted with.

constexpr double kPi = 3.14159265358979323846;
constexpr double kTau = 2 * kPi;

QColor rgba(int r, int g, int b, double a);

// A finished piece of artwork and where it belongs.
struct Sprite {
    QImage image;
    QRectF at;
    void draw(QPainter &p, double opacity = 1) const;
    bool isNull() const { return image.isNull(); }
};

// Paints `area` (window coordinates) into an image whose pixels fall exactly on the pixels of
// the screen. The painter works in window coordinates. `margin` leaves room for shadows; at
// least one transparent pixel always surrounds the picture, which keeps turned edges smooth.
Sprite paintSprite(QRectF area, double margin, double dpr, const std::function<void(QPainter &)> &paint);

struct Shadow {
    QColor color;
    double blur = 0, dx = 0, dy = 0; // blur as in CSS: twice the deviation
};
// Whatever `paint` draws casts a shadow. `bounds` limits the work and must cover the drawing.
void withShadow(QPainter &p, const QRectF &bounds, const Shadow &shadow, const std::function<void(QPainter &)> &paint, bool shadowOnly = false);
// A shadow falling inside a shape, from its edge.
void innerShadow(QPainter &p, const QPainterPath &shape, const Shadow &shadow);
QImage blurred(const QImage &source, double sigma);

using Stops = std::initializer_list<std::pair<double, QColor>>;
QLinearGradient linear(double x0, double y0, double x1, double y1, const Stops &stops);
QRadialGradient radial(double x, double y, double r0, double r1, const Stops &stops);
// Clockwise from `start` radians, zero pointing right.
QConicalGradient conic(double start, double x, double y, const Stops &stops);

QPainterPath circle(double x, double y, double r);
QPainterPath rounded(const QRectF &r, double radius);
QPainterPath sector(double x, double y, double r, double from, double to); // clockwise, radians
QImage brightened(const QImage &source, double factor);

// Typefaces built into the program.
enum class Face { Text, Bold, Black, Mono, Script, Dela, Yeseva, Poiret, Seymour, Oranienbaum, Kelly, Lobster };
bool loadFonts();

enum class Align { Left, Center, Right };
double textWidth(const QString &s, Face face, double size, double spacing = 0);
// y is the baseline. Sizes are exact fractions of a pixel, the same on every system.
void drawText(QPainter &p, const QString &s, Face face, double size, double x, double y, Align align = Align::Left, double spacing = 0);
QPainterPath textPath(const QString &s, Face face, double size, double spacing = 0);
// Baseline that centres a line of text in a box, as a browser would do it.
double baselineIn(double top, double lineHeight, double size, Face face);
QString elided(const QString &s, Face face, double size, double width, double spacing = 0);
QStringList wrapped(const QString &s, Face face, double size, double width, int maxLines, bool balance = false, bool anywhere = false);

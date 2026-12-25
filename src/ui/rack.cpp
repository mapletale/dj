#include "rack.h"

#include <algorithm>
#include <QPaintEngine>
#include <QSemaphore>
#include <cmath>
#include <utility>

namespace {
constexpr int kSide = 7;  // records visible on each side
constexpr double kSink = 0.07; // records at the sides peek out less
constexpr int kKeep = 48; // finished sleeves kept in memory
} // namespace

Rack::Rack(CoverSource covers, QObject *parent) : QObject(parent), m_covers(std::move(covers))
{
    m_rest.setSingleShot(true);
    m_rest.setInterval(130);
    connect(&m_rest, &QTimer::timeout, this, &Rack::settle);
    m_painters.setMaxThreadCount(3);
}

Rack::~Rack()
{
    m_painters.clear();
    m_painters.waitForDone();
}

int Rack::index() const { return qBound(0, int(std::lround(m_pos)), qMax(0, int(m_albums.size()) - 1)); }
const Album *Rack::current() const { return m_albums.isEmpty() ? nullptr : &m_albums[index()]; }

void Rack::resize(const Layout &L, double dpr)
{
    const double w = L.stage.width(), h = L.stage.height();
    m_size = qMin(h * 0.585, w * (L.tall ? 0.62 : w < h * 1.1 ? 0.42 : 0.34));
    m_px = qBound(16, int(std::lround(m_size * dpr)), 1400);
    m_stageH = h;
    m_still = {};
    m_cx = w / 2;
    m_cy = h * (L.tall ? 0.42 : 0.455);
    ++m_generation;
    m_queue.clear();
    // Sleeves painted for the old size stay until the new ones are ready.
    for (auto it = m_art.begin(); it != m_art.end();) {
        if ((*it)->ready()) {
            (*it)->queued = (*it)->fresh = false;
            ++it;
        } else {
            m_used.removeOne(it.key());
            it = m_art.erase(it);
        }
    }
    const double S = m_size, vh = L.H / 100, half = S / 2;
    const QRectF face(-half, -half, S, S);
    // Shadows are soft: half the resolution is enough for them.
    m_shadow = paintSprite(face, 5 * vh, dpr / 2, [&](QPainter &p) {
        const auto box = [&](QPainter &q) { q.fillRect(face, Qt::black); };
        withShadow(p, face, {rgba(0, 0, 0, .62), 2.8 * vh, 0, 1.6 * vh}, box, true);
        withShadow(p, face, {rgba(0, 0, 0, .6), 0.5 * vh}, box, true);
    });
    m_discShadow = paintSprite(face, 2.5 * vh, dpr / 2, [&](QPainter &p) {
        withShadow(p, face, {rgba(0, 0, 0, .7), 1.2 * vh}, [&](QPainter &q) { q.fillPath(circle(0, 0, half * 0.965), Qt::black); }, true);
    });
    const auto bordered = [](const QBrush &brush) {
        QImage i(66, 66, QImage::Format_ARGB32_Premultiplied);
        i.fill(Qt::transparent);
        QPainter(&i).fillRect(1, 1, 64, 64, brush);
        return i;
    };
    m_blank = bordered(linear(0, 0, 66, 66, {{0, 0xc9b48c}, {1, 0xa98f66}}));
    m_shade = bordered(QColor(0x140403));
    m_disc = paintShelfDisc(QColor(0x7c1d16), qMin(m_px, 1024)); // the label never shows
    // Every record at the side looks the same from behind the sleeve: paint it once.
    m_side = paintSprite(face, S * kRaise + 5 * vh, dpr, [&](QPainter &p) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.save();
        p.translate(0, -S * (kRaise - kSink));
        paintDisc(p);
        p.restore();
        m_shadow.draw(p);
        p.fillRect(face, QColor(0x140403));
    });
    m_moving = true;
}

void Rack::paintDisc(QPainter &p) const
{
    m_discShadow.draw(p);
    const double r = m_size / 2 * 0.97;
    p.drawImage(QRectF(-r, -r, r * 2, r * 2), m_disc);
}

void Rack::setAlbums(const QList<Album> &albums)
{
    const QString keep = current() ? current()->id : QString();
    m_albums = albums;
    auto i = std::find_if(albums.begin(), albums.end(), [&](const Album &a) { return a.id == keep; }) - albums.begin();
    if (keep.isEmpty() || i >= albums.size())
        i = qMin<qsizetype>(index(), albums.size() - 1);
    m_target = double(qMax<qsizetype>(0, i));
    m_pos = m_target;
    m_moving = true;
}

void Rack::go(double target, bool now)
{
    if (m_albums.isEmpty())
        return;
    // a short rubbery overshoot at both ends
    m_target = qBound(-0.35, target, double(m_albums.size()) - 0.65);
    if (now)
        m_pos = m_target;
    m_moving = true;
    m_rest.start();
}

void Rack::settle()
{
    m_rest.stop();
    m_target = qBound(0.0, std::round(m_target), double(qMax<qsizetype>(1, m_albums.size()) - 1));
    m_moving = true;
}

// A turn round the vertical axis seen in perspective, the way a browser would show it.
QTransform Rack::placeOf(double d) const
{
    const double S = m_size, a = std::abs(d), s = d < 0 ? -1 : 1, near = qMin(1.0, a), far = qMax(0.0, a - 1);
    const double x = s * (near * S * 0.80 + far * S * 0.235), z = -near * S * 0.55 - far * S * 0.07;
    const double angle = -s * near * 57 * kPi / 180, eye = S * 3.2;
    return QTransform(std::cos(angle), 0, std::sin(angle) / eye, 0, 1, 0, x, 0, 1 - z / eye) * QTransform::fromTranslate(m_cx, m_cy);
}

bool Rack::step(double dt, double now)
{
    m_now = now;
    bool changed = m_moving;
    if (m_moving) {
        const int before = index();
        m_pos += (m_target - m_pos) * (1 - std::exp(-dt * 11));
        if (std::abs(m_target - m_pos) < 0.0015) {
            m_pos = m_target;
            m_moving = m_held || m_rest.isActive();
        }
        const int from = qMax(0, int(std::floor(m_pos)) - kSide), to = qMin(int(m_albums.size()) - 1, int(std::ceil(m_pos)) + kSide);
        for (int i = from; i <= to; ++i)
            artOf(m_albums[i]);
        if (index() != before)
            emit flipped();
    }
    for (const ArtPtr &e : std::as_const(m_art))
        changed |= e->ready() && now - e->born < 200;
    m_rests = !changed;
    return changed;
}

void Rack::paint(QPainter &p, double now, bool discTaken) const
{
    if (p.paintEngine()->type() != QPaintEngine::Raster) {
        paintRecords(p, now, discTaken);
        return;
    }
    // Without a graphics card the shelf is the most expensive thing to paint. Several processor
    // cores share it, and a shelf at rest is painted only once.
    const double dpr = p.device()->devicePixelRatio();
    if (m_still.isNull() || !m_rests || m_stillTaken != discTaken) {
        m_stillTaken = discTaken;
        const QSize size = (QSizeF(m_cx * 2, m_stageH) * dpr).toSize();
        if (m_still.size() != size)
            m_still = QImage(size, QImage::Format_ARGB32_Premultiplied);
        m_still.setDevicePixelRatio(1);
        uchar *bits = m_still.bits();
        const qsizetype line = m_still.bytesPerLine();
        QSemaphore done;
        constexpr int kParts = 4;
        for (int i = 0; i < kParts; ++i) {
            const int from = size.width() * i / kParts, to = size.width() * (i + 1) / kParts;
            QThreadPool::globalInstance()->start([=, this, &done] {
                {
                    QImage part(bits + qsizetype(from) * 4, to - from, size.height(), line, QImage::Format_ARGB32_Premultiplied);
                    part.fill(Qt::transparent);
                    part.setDevicePixelRatio(dpr);
                    QPainter q(&part);
                    q.setRenderHint(QPainter::SmoothPixmapTransform);
                    q.translate(-from / dpr, 0);
                    paintRecords(q, now, discTaken);
                }
                done.release();
            });
        }
        done.acquire(kParts);
        m_still.setDevicePixelRatio(dpr);
    }
    const QPointF at = p.deviceTransform().map(QPointF(0, 0)); // where the stage begins, in pixels
    p.save();
    p.resetTransform();
    p.drawImage(QPointF(std::round(at.x()), std::round(at.y())) / dpr, m_still);
    p.restore();
}

void Rack::paintRecords(QPainter &p, double now, bool discTaken) const
{
    if (m_albums.isEmpty())
        return;
    QList<int> order;
    for (int i = qMax(0, int(std::floor(m_pos)) - kSide); i <= qMin(int(m_albums.size()) - 1, int(std::ceil(m_pos)) + kSide); ++i)
        order << i;
    std::stable_sort(order.begin(), order.end(), [this](int a, int b) { return std::abs(a - m_pos) > std::abs(b - m_pos); });
    const double S = m_size, half = S / 2, before = p.opacity();
    // Pictures carry a transparent border of one pixel, so they are drawn a little larger. The
    // border also makes their edges smooth, which is much cheaper than asking the painter to.
    const auto grown = [&](const QImage &i) {
        const double k = S / (i.width() - 2);
        return QRectF(-half - k, -half - k, S + 2 * k, S + 2 * k);
    };
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    for (const int i : std::as_const(order)) {
        const Album &a = m_albums[i];
        const double d = i - m_pos, dist = std::abs(d), near = qMin(1.0, dist);
        const double opacity = qBound(0.0, kSide + 0.5 - dist, 1.0);
        if (opacity <= 0)
            continue;
        const QTransform place = placeOf(d);
        const QRectF box = place.mapRect(QRectF(-half, -half, S, S)).adjusted(-S, -S, S, S);
        p.save();
        // Most of every record is hidden behind the next one, there is no need to paint it.
        QRectF seen = box;
        if (dist > 0.5) {
            const QRectF nearer = placeOf(d < 0 ? d + 1 : d - 1).mapRect(QRectF(-half, -half, S, S));
            d < 0 ? seen.setRight(qMin(seen.right(), nearer.left() + 2)) : seen.setLeft(qMax(seen.left(), nearer.right() - 2));
        }
        p.setOpacity(before * opacity);
        const double dim = qMin(0.72, near * 0.2 + qMax(0.0, dist - 1) * 0.11);
        if (dist >= 1) {
            p.setTransform(place, true);
            m_side.draw(p);
        } else {
            if (!(discTaken && i == index())) {
                // only the part above the sleeve
                QRectF above = box;
                above.setBottom(qMax(place.map(QPointF(-half, -half)).y(), place.map(QPointF(half, -half)).y()) + 2);
                p.save();
                p.setClipRect(above, Qt::IntersectClip);
                p.setTransform(place, true);
                p.translate(0, -S * (kRaise - near * kSink));
                paintDisc(p);
                p.restore();
            }
            p.setClipRect(seen, Qt::IntersectClip);
            p.setTransform(place, true);
            m_shadow.draw(p);
            if (dim > 0)
                p.drawImage(grown(m_shade), m_shade);
        }
        // The dark face under the picture dims it.
        const double light = before * opacity * (1 - dim);
        const auto art = m_art.value(a.art);
        const double shown = art && art->ready() ? qBound(0.0, (now - art->born) / 160, 1.0) : 0;
        p.setOpacity(light);
        if (shown < 1)
            p.drawImage(grown(m_blank), m_blank);
        if (shown > 0) {
            p.setOpacity(light * shown);
            p.drawImage(grown(art->sleeve.image), art->sleeve.image);
        }
        p.restore();
    }
    p.restore();
}

int Rack::itemAt(const QPointF &pt) const
{
    int best = -1;
    double nearest = 1e9;
    const double S = m_size;
    for (int i = qMax(0, int(std::floor(m_pos)) - kSide); i <= qMin(int(m_albums.size()) - 1, int(std::ceil(m_pos)) + kSide); ++i) {
        const double d = std::abs(i - m_pos);
        const QPolygonF face = placeOf(i - m_pos).map(QPolygonF(QRectF(-S / 2, -S / 2, S, S)));
        const QPolygonF disc = placeOf(i - m_pos).map(QPolygonF(QRectF(-S * 0.35, -S * (0.5 + kRaise), S * 0.7, S * 0.3)));
        if (d < nearest && (face.containsPoint(pt, Qt::OddEvenFill) || (d < 0.5 && disc.containsPoint(pt, Qt::OddEvenFill)))) {
            nearest = d;
            best = i;
        }
    }
    return best;
}

void Rack::press(const QPointF &p, double now)
{
    m_held = true;
    m_dragged = false;
    m_from = p;
    m_fromTarget = m_target;
    m_lastX = p.x();
    m_lastT = now;
    m_speed = 0;
    m_pressed = itemAt(p);
}

void Rack::drag(const QPointF &p, double now)
{
    if (!m_held)
        return;
    const double dx = p.x() - m_from.x();
    m_dragged |= std::abs(dx) > 7;
    if (!m_dragged)
        return;
    const double dt = qMax(1.0, now - m_lastT);
    m_speed = m_speed * 0.7 + (p.x() - m_lastX) / dt * 0.3;
    m_lastX = p.x();
    m_lastT = now;
    go(m_fromTarget - dx / (m_size * 0.42));
    m_rest.stop();
}

void Rack::release(const QPointF &p, double now)
{
    if (!m_held)
        return;
    m_held = false;
    Q_UNUSED(p);
    if (m_dragged)
        go(m_target - (now - m_lastT < 80 ? m_speed * 260 / (m_size * 0.42) : 0));
    else if (m_pressed >= 0 && m_pressed < m_albums.size())
        emit picked(m_pressed);
}

void Rack::letGo()
{
    if (std::exchange(m_held, false))
        settle();
}

// A finished sleeve for the album, or a promise of one. Nearest records are served first.
const Rack::Art &Rack::artOf(const Album &a, bool wanted)
{
    ArtPtr &e = m_art[a.art];
    if (!e) {
        e = std::make_shared<Art>();
        e->album = a;
        m_used.append(a.art);
        for (qsizetype i = 0; m_used.size() > kKeep && i < m_used.size() - kSide * 3;) {
            const ArtPtr old = m_art.value(m_used[i]);
            if (old && old->queued) {
                ++i;
                continue;
            }
            m_art.remove(m_used[i]);
            m_used.removeAt(i);
        }
    } else if (m_used.last() != a.art) {
        m_used.removeOne(a.art);
        m_used.append(a.art);
    }
    const ArtPtr found = m_art.value(a.art);
    found->wanted |= wanted;
    if (!found->fresh && !found->queued) {
        found->queued = true;
        m_queue.append(found);
        QMetaObject::invokeMethod(this, &Rack::pump, Qt::QueuedConnection);
    }
    return *found;
}

void Rack::pump()
{
    while (m_busy < 3 && !m_queue.isEmpty()) {
        QHash<QString, double> distance;
        for (int i = qMax(0, index() - kSide * 2); i <= qMin(int(m_albums.size()) - 1, index() + kSide * 2); ++i)
            distance.insert(m_albums[i].art, std::abs(i - m_target));
        const auto rank = [&](const ArtPtr &e) { return e->wanted ? -1 : distance.value(e->album.art, 1e9); };
        const auto best = std::min_element(m_queue.begin(), m_queue.end(), [&](const ArtPtr &a, const ArtPtr &b) { return rank(a) < rank(b); });
        const ArtPtr e = *best;
        m_queue.erase(best);
        if (rank(e) > 1e8) { // scrolled far away before its turn came
            e->queued = false;
            if (!e->ready()) {
                m_art.remove(e->album.art);
                m_used.removeOne(e->album.art);
            }
            continue;
        }
        ++m_busy;
        load(e);
    }
}

void Rack::load(const ArtPtr &e)
{
    m_covers(e->album, [this, e, generation = m_generation, S = m_px](const QString &file) {
        m_painters.start([this, e, generation, S, file, album = e->album] {
            const Sleeve sleeve = paintSleeve(album, S, file.isEmpty() ? QImage() : QImage(file));
            QMetaObject::invokeMethod(this, [this, e, generation, sleeve] {
                --m_busy;
                if (generation == m_generation) {
                    if (!e->ready())
                        e->born = m_now;
                    e->sleeve = sleeve;
                    e->queued = false;
                    e->fresh = true;
                    m_moving = true;
                    emit artReady(e->album.art);
                }
                pump();
            });
        });
    });
}

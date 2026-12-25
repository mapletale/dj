#include "trackcard.h"

#include "art.h"

#include <cmath>

namespace {
const QColor kPaper(0xf3e6c6), kInk(0x2a1610), kRed(0xb3160c);
constexpr double kTilt = 0.8; // degrees
constexpr double kFade = 1.5;  // softness of the ends of a list that goes on
constexpr double kSize = 2.75, kLine = kSize * 1.12;
} // namespace

void TrackCard::resize(const Layout &L, const Deck &deck, double dpr)
{
    m_L = L;
    m_deck = deck;
    m_dpr = dpr;
    if (!m_album.tracks.isEmpty())
        lay();
}

void TrackCard::setAlbum(const Album &a)
{
    m_album = a;
    m_bad.clear();
    m_hover = -1;
    m_now = 0;
    m_scroll = m_scrollTo = 0;
    lay();
}

void TrackCard::lay()
{
    const double u = m_L.u, w = m_deck.card.width();
    const bool tight = m_deck.card.height() < 32 * u; // every line counts
    m_title = wrapped(titleOf(m_album), Face::Black, 4.3 * u, w - 7.2 * u, tight ? 1 : m_L.tall ? 2 : 3, true);
    const bool named = !nameOf(m_album).isEmpty() || !m_album.year.isEmpty();
    m_head = (2.4 + (named ? 2.9 * 1.1 : 0) + double(m_title.size()) * 4.3 * 0.98 + 1.2 + 0.28) * u;

    QSet<QString> artists;
    for (const Track &t : std::as_const(m_album.tracks))
        artists.insert(t.artist);
    m_rows.clear();
    m_length = 0;
    const double listW = w - 1.96 * u, em = kSize * u;
    for (const Track &t : std::as_const(m_album.tracks)) {
        const double room = listW - 2.6 * u - 2.5 * em - textWidth(clockText(t.duration), Face::Bold, em);
        Row r;
        r.top = m_length;
        // Measured in bold, so that the line does not break differently when its turn comes.
        r.title = wrapped(t.title, Face::Bold, em, room, tight ? 1 : 3);
        if (artists.size() > 1 && !t.artist.isEmpty()) {
            const double left = room - textWidth(r.title.last() + u' ', Face::Bold, em);
            r.artistBelow = textWidth(t.artist, Face::Bold, em * 0.8) > left;
            r.artist = elided(t.artist, Face::Bold, em * 0.8, r.artistBelow ? room : left);
        }
        r.height = (double(r.title.size()) + r.artistBelow) * kLine * u + 0.84 * u;
        m_length += r.height;
        m_rows << r;
    }
    const double wanted = m_head + m_length + 1.8 * u, h = qMin(wanted, m_deck.card.height());
    m_card = QRectF(m_deck.card.x(), m_L.tall ? m_deck.card.y() : (m_L.stage.height() - h) / 2, w, h);
    m_list = QRectF(m_card.x() + 0.98 * u, m_card.y() + m_head + 0.4 * u, listW, h - m_head - 1.8 * u);
    m_scroll = m_scrollTo = scrollFor(m_now);
    paintBase();
    paintRows();
}

QTransform TrackCard::turn() const
{
    if (m_L.tall)
        return {};
    const QPointF c = m_card.center();
    return QTransform().translate(c.x(), c.y()).rotate(kTilt).translate(-c.x(), -c.y());
}

// The tilt is painted in, not added later, so the letters stay crisp.
void TrackCard::paintBase()
{
    const double u = m_L.u, vh = m_L.H / 100;
    m_base = paintSprite(turn().mapRect(m_card), 5 * vh, m_dpr, [&](QPainter &p) {
        p.setTransform(turn(), true);
        withShadow(p, m_card, {rgba(0, 0, 0, .65), 3 * vh, 0, 1.4 * vh}, [&](QPainter &q) {
            QPainterPath sheet;
            sheet.addRect(m_card);
            q.fillPath(sheet, kPaper);
        });
        QPainterPath frame;
        frame.addRect(m_card.adjusted(0.84 * u, 0.84 * u, -0.84 * u, -0.84 * u));
        p.strokePath(frame, QPen(kRed, 0.28 * u, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        const double cx = m_card.center().x();
        double y = m_card.y() + 2.4 * u;
        QStringList top;
        for (const QString &s : {nameOf(m_album), m_album.year})
            if (!s.isEmpty())
                top << s;
        if (!top.isEmpty()) {
            const double room = m_card.width() - 7.2 * u;
            QString line = top.join(QStringLiteral(" · "));
            if (textWidth(line, Face::Bold, 2.9 * u) > room && top.size() == 2) { // shorten the name, not the year
                const QString tail = QStringLiteral(" · ") + top[1];
                line = elided(top[0], Face::Bold, 2.9 * u, room - textWidth(tail, Face::Bold, 2.9 * u)) + tail;
            }
            p.setPen(kRed);
            drawText(p, elided(line, Face::Bold, 2.9 * u, room), Face::Bold, 2.9 * u, cx, baselineIn(y, 2.9 * 1.1 * u, 2.9 * u, Face::Bold), Align::Center);
            y += 2.9 * 1.1 * u;
        }
        p.setPen(kInk);
        for (const QString &l : std::as_const(m_title)) {
            drawText(p, l, Face::Black, 4.3 * u, cx, baselineIn(y, 4.3 * 0.98 * u, 4.3 * u, Face::Black), Align::Center);
            y += 4.3 * 0.98 * u;
        }
        QPainterPath rule;
        rule.addRect(m_card.x() + 0.98 * u, m_card.y() + m_head - 0.28 * u, m_card.width() - 1.96 * u, 0.28 * u);
        p.fillPath(rule, kRed);
    });
}

void TrackCard::paintRows()
{
    const double u = m_L.u, em = kSize * u;
    m_songs = paintSprite(turn().mapRect(m_list), 1, m_dpr, [&](QPainter &p) {
        p.setTransform(turn(), true);
        for (int i = 0; i < m_rows.size(); ++i) {
            const Row &r = m_rows[i];
            const double top = m_list.y() + r.top - m_scroll;
            if (top + r.height < m_list.top() || top > m_list.bottom())
                continue;
            const bool now = i == m_now, bad = m_bad.contains(i);
            const double alpha = bad ? 0.4 : 1;
            QPainterPath strip;
            strip.addRect(m_list.x() - 0.07 * u, top, m_list.width() + 0.14 * u, r.height); // reaches into the red frame
            if (now)
                p.fillPath(strip, rgba(179, 22, 12, alpha));
            else if (i == m_hover)
                p.fillPath(strip, rgba(179, 22, 12, .12));
            const auto pen = [&](const QColor &c, double a) {
                QColor x = now ? QColor(0xfff3d8) : c;
                x.setAlphaF(float(a * alpha));
                p.setPen(x);
            };
            const Face face = now ? Face::Bold : Face::Text;
            const double x = m_list.x() + 1.3 * u;
            double y = baselineIn(top + 0.42 * u, kLine * u, em, Face::Text);
            pen(kRed, 1);
            drawText(p, QString::number(i + 1), Face::Bold, em, x + 1.7 * em, y, Align::Right);
            pen(kInk, now ? 1 : 0.7);
            drawText(p, clockText(m_album.tracks[i].duration), face, em, m_list.right() - 1.3 * u, y, Align::Right);
            const double tx = x + 2.1 * em;
            for (const QString &l : r.title) {
                pen(kInk, 1);
                drawText(p, l, face, em, tx, y);
                if (bad)
                    p.fillRect(QRectF(tx, y - em * 0.28, textWidth(l, face, em), em * 0.07), p.pen().color());
                y += kLine * u;
            }
            if (!r.artist.isEmpty()) {
                pen(kInk, now ? 0.9 : 0.75);
                if (r.artistBelow)
                    drawText(p, r.artist, face, em * 0.8, tx, y);
                else
                    drawText(p, r.artist, face, em * 0.8, tx + textWidth(r.title.last() + u' ', face, em), y - kLine * u);
            }
        }
        // Everything outside the list is wiped away with a smooth edge.
        QPainterPath around;
        around.addRect(m_list.adjusted(-u * 9, -u * 9, u * 9, u * 9));
        QPainterPath window;
        window.addRect(m_list.adjusted(-0.07 * u, 0, 0.07 * u, 0));
        p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
        p.fillPath(around - window, Qt::black);
        // Where the list goes on it melts into the paper instead of being cut through the letters.
        const auto melt = [&](double from, double to, double hidden) {
            const double a = qBound(0.0, hidden / (kFade * u), 1.0);
            QPainterPath band;
            band.addRect(QRectF(QPointF(m_list.left() - u, qMin(from, to)), QPointF(m_list.right() + u, qMax(from, to))));
            p.fillPath(band, linear(0, from, 0, to, {{0, rgba(0, 0, 0, a)}, {1, rgba(0, 0, 0, 0)}}));
        };
        melt(m_list.top(), m_list.top() + kFade * u, m_scroll);
        melt(m_list.bottom(), m_list.bottom() - kFade * u, maxScroll() - m_scroll);
    });
}

double TrackCard::scrollFor(int track) const
{
    if (track < 0 || track >= m_rows.size())
        return 0;
    const Row &r = m_rows[track];
    const double whole = qMin(r.top - kFade * m_L.u, qMax(r.top - m_list.height() * 0.4, r.top + r.height + kFade * m_L.u - m_list.height()));
    return qBound(0.0, whole, maxScroll());
}

void TrackCard::setNow(int track, bool jump)
{
    if (track < 0 || track >= m_rows.size())
        return;
    m_now = track;
    m_scrollTo = scrollFor(track);
    if (jump)
        m_scroll = m_scrollTo;
    paintRows();
}

void TrackCard::setHover(int track)
{
    if (track == m_hover)
        return;
    m_hover = track;
    if (!m_rows.isEmpty())
        paintRows();
}

void TrackCard::markBad(int track)
{
    m_bad.insert(track);
    if (!m_rows.isEmpty())
        paintRows();
}

void TrackCard::scrollBy(double pixels) { m_scrollTo = qBound(0.0, m_scrollTo + pixels, maxScroll()); }

bool TrackCard::step(double dt)
{
    if (m_scroll == m_scrollTo)
        return false;
    m_scroll += (m_scrollTo - m_scroll) * (1 - std::exp(-dt * 14));
    if (std::abs(m_scrollTo - m_scroll) < 0.4)
        m_scroll = m_scrollTo;
    paintRows();
    return true;
}

void TrackCard::paint(QPainter &p, double shown) const
{
    if (shown <= 0 || m_base.isNull())
        return;
    const double u = m_L.u, away = 1 - shown;
    p.save();
    if (away > 0 && m_L.tall)
        p.translate(0, away * (m_L.stage.height() - m_card.y() + 6 * u));
    else if (away > 0) {
        const QPointF c = m_card.center();
        p.translate(away * (m_L.stage.width() - m_card.x() + 12 * u), 0);
        p.translate(c);
        p.rotate(away * 5);
        p.translate(-c);
    }
    m_base.draw(p);
    m_songs.draw(p);
    p.restore();
}

bool TrackCard::listContains(const QPointF &p) const { return !m_rows.isEmpty() && m_list.contains(turn().inverted().map(p)); }

int TrackCard::trackAt(const QPointF &p) const
{
    if (!listContains(p))
        return -1;
    const double y = turn().inverted().map(p).y() - m_list.y() + m_scroll;
    for (int i = 0; i < m_rows.size(); ++i)
        if (y >= m_rows[i].top && y < m_rows[i].top + m_rows[i].height)
            return i;
    return -1;
}

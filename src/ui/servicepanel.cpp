#include "servicepanel.h"

#include "words.h"

namespace {
const QColor kText(0xf6e8cf), kGold(0xffdf9e);
}

void ServicePanel::resize(const Layout &L, double dpr)
{
    m_L = L;
    m_dpr = dpr;
    if (m_open)
        repaint();
}

void ServicePanel::setFolder(const QString &path)
{
    m_folder = path;
    if (m_open)
        repaint();
}

void ServicePanel::setSwitches(bool sounds, bool endless, double now, bool jump)
{
    const bool on[] = {sounds, endless};
    for (int i = 0; i < 2; ++i) {
        if (jump)
            m_on[i].set(on[i]);
        else
            m_on[i].to(on[i], now, 160, ease::out);
    }
}

void ServicePanel::open(bool on)
{
    m_open = on;
    m_focus = m_hover = Nothing;
    m_pressed = false;
    if (on)
        repaint();
    else
        m_base = {};
}

void ServicePanel::repaint()
{
    const Words &t = words();
    // On a narrow screen everything shrinks together.
    const double u = qMin(m_L.u, m_L.W * 0.92 / 84), W = 84 * u, side = 5.2 * u;
    const double pickW = qMax(textWidth(t.pick, Face::Black, 3.3 * u), textWidth(t.rescan, Face::Black, 3.3 * u)) + 5.2 * u, pickH = 6.3 * u, gap = 1.6 * u;
    const QString folder = m_folder.isEmpty() ? t.noFolder : m_folder;
    const double room = W - side * 2 - pickW - 3 * u;
    const QStringList path = wrapped(folder, Face::Mono, 1.9 * u, room, 3, false, true);
    const QStringList help = wrapped(t.help.arg(m_quit), Face::Text, 2.45 * u, W - side * 2, 6);

    const double labelH = 3.5 * 1.1 * u, pathLine = 1.9 * 1.3 * u;
    const double row0 = qMax(labelH + 0.6 * u + double(path.size()) * pathLine, pickH * 2 + gap) + 3.8 * u, row = 4.4 * u + 3.8 * u;
    const double H = (4 + 5.4 + 1.6) * u + row0 + row * 2 + 1.8 * u + double(help.size()) * 2.45 * 1.32 * u + 3.6 * u;
    m_box = QRectF((m_L.W - W) / 2, (m_L.H - H) / 2, W, H);
    const double x = m_box.x() + side, right = m_box.right() - side;
    double y = m_box.y() + 11 * u;
    for (int i = 0; i < 2; ++i)
        m_buttons[i] = QRectF(right - pickW, y + (row0 - gap) / 2 + (i ? gap : -pickH), pickW, pickH);
    for (int i = 0; i < 2; ++i) {
        const double top = y + row0 + row * i;
        m_rows[i] = QRectF(x, top, right - x, row);
        m_switches[i] = QRectF(right - 9 * u, top + (row - 4.4 * u) / 2, 9 * u, 4.4 * u);
    }

    m_base = paintSprite(m_box, 9 * u, m_dpr, [&](QPainter &p) {
        const double r = 1.2 * u;
        const auto grown = [&](double d) { return rounded(m_box.adjusted(-d, -d, d, d), r + d); };
        withShadow(p, m_box, {rgba(0, 0, 0, 1), 9 * u, 0, 2 * u}, [&](QPainter &q) { q.fillPath(grown(0.95 * u), QColor(0x5a504a)); });
        p.fillPath(grown(0.7 * u), QColor(0xd8cfc2));
        p.fillPath(grown(0.3 * u), QColor(0x40302a));
        p.fillPath(grown(0), linear(0, m_box.top(), 0, m_box.bottom(), {{0, 0x7c1510}, {.6, 0x560c0a}, {1, 0x430908}}));
        innerShadow(p, grown(0), {rgba(0, 0, 0, .4), 6 * u});
        p.setPen(kGold);
        drawText(p, t.service, Face::Black, 5.4 * u, x, baselineIn(m_box.y() + 4 * u, 5.4 * u, 5.4 * u, Face::Black));
        const auto rule = [&](double at) { p.fillRect(QRectF(x, std::round(at * m_dpr) / m_dpr, right - x, qMax(1.0, 0.12 * u)), rgba(255, 223, 158, .28)); };
        rule(y);
        double ty = y + (row0 - labelH - 0.6 * u - double(path.size()) * pathLine) / 2;
        p.setPen(kText);
        drawText(p, t.folder, Face::Bold, 3.5 * u, x, baselineIn(ty, labelH, 3.5 * u, Face::Bold));
        ty += labelH + 0.6 * u;
        p.setPen(rgba(246, 232, 207, .85));
        for (const QString &l : path) {
            drawText(p, l, Face::Mono, 1.9 * u, x, baselineIn(ty, pathLine, 1.9 * u, Face::Mono));
            ty += pathLine;
        }
        p.setPen(kText);
        const QString labels[] = {t.sounds, t.endless};
        for (int i = 0; i < 2; ++i) {
            rule(m_rows[i].top());
            drawText(p, labels[i], Face::Bold, 3.5 * u, x, baselineIn(m_rows[i].top(), row, 3.5 * u, Face::Bold));
        }
        double hy = m_rows[1].bottom();
        rule(hy);
        hy += 1.8 * u;
        p.setPen(rgba(246, 232, 207, .92));
        for (const QString &l : help) {
            drawText(p, l, Face::Text, 2.45 * u, x, baselineIn(hy, 2.45 * 1.32 * u, 2.45 * u, Face::Text));
            hy += 2.45 * 1.32 * u;
        }
    });
    for (int i = 0; i < 2; ++i) {
        const QRectF at = m_buttons[i];
        m_button[i] = paintSprite(at, 2 * u, m_dpr, [&](QPainter &p) {
            const QPainterPath shape = rounded(at, 1.2 * u);
            withShadow(p, at, {rgba(0, 0, 0, .5), u, 0, 0.5 * u}, [&](QPainter &q) {
                q.fillPath(shape, linear(0, at.top(), 0, at.bottom(), {{0, 0xffe9b5}, {.6, 0xf1b750}, {1, 0xc97d1f}}));
            });
            innerShadow(p, shape, {rgba(255, 255, 255, .8), 0.2 * u, 0, 0.25 * u});
            p.setPen(QColor(0x4a1d06));
            drawText(p, i ? t.rescan : t.pick, Face::Black, 3.3 * u, at.center().x(), baselineIn(at.top(), pickH, 3.3 * u, Face::Black), Align::Center);
        });
        m_buttonHot[i] = {brightened(m_button[i].image, 1.07), m_button[i].at};
        m_buttonDown[i] = {brightened(m_button[i].image, 0.92), m_button[i].at};
    }
    const QRectF track(0, 0, 9 * u, 4.4 * u);
    const auto socket = [&](const QBrush &fill) {
        return paintSprite(track, u, m_dpr, [&](QPainter &p) {
            p.fillPath(rounded(track.adjusted(-0.2 * u, -0.2 * u, 0.2 * u, 0.2 * u), 2.4 * u), QColor(0xcfc5b7));
            p.fillPath(rounded(track, 2.2 * u), fill);
            innerShadow(p, rounded(track, 2.2 * u), {rgba(0, 0, 0, 1), 0.8 * u, 0, 0.3 * u});
        });
    };
    m_off = socket(QColor(0x1c0605));
    m_lit = socket(radial(4.5 * u, 2.2 * u, 0, 5 * u, {{0, 0xffcf6a}, {1, 0xe07f17}}));
    const double k = 1.75 * u;
    m_knob = paintSprite(QRectF(-k, -k, k * 2, k * 2), 0, m_dpr, [&](QPainter &p) {
        QRadialGradient g = radial(-k * 0.3, -k * 0.4, 0, k * 1.75, {{0, 0xffffff}, {.55, 0xb5aa9d}, {1, 0x5d534c}});
        p.fillPath(circle(0, 0, k), g);
    });
}

bool ServicePanel::step(double now)
{
    bool moving = false;
    for (Glide &g : m_on) {
        moving |= g.moving();
        g.step(now);
    }
    return moving;
}

void ServicePanel::paint(QPainter &p) const
{
    if (!m_open)
        return;
    m_base.draw(p);
    for (int i = 0; i < 2; ++i)
        (m_hover == Pick + i ? (m_pressed ? m_buttonDown : m_buttonHot) : m_button)[i].draw(p);
    const double u = m_switches[0].height() / 4.4;
    for (int i = 0; i < 2; ++i) {
        p.save();
        p.translate(m_switches[i].topLeft());
        m_off.draw(p);
        m_lit.draw(p, m_on[i]);
        p.translate((2.2 + 4.6 * m_on[i]) * u, 2.2 * u);
        m_knob.draw(p);
        p.restore();
    }
    if (m_focus != Nothing) {
        const bool button = m_focus < Sounds;
        const QRectF r = (button ? m_buttons[m_focus - Pick] : m_switches[m_focus - Sounds]).adjusted(-0.6 * u, -0.6 * u, 0.6 * u, 0.6 * u);
        p.setPen(QPen(kGold, 0.3 * u));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, button ? 1.6 * u : 2.8 * u, button ? 1.6 * u : 2.8 * u);
    }
}

ServicePanel::Part ServicePanel::partAt(const QPointF &p) const
{
    return !m_open ? Nothing : m_buttons[0].contains(p) ? Pick : m_buttons[1].contains(p) ? Rescan : m_rows[0].contains(p) ? Sounds : m_rows[1].contains(p) ? Endless : Nothing;
}

void ServicePanel::moveFocus(int d)
{
    m_focus = Part(m_focus == Nothing ? (d > 0 ? Pick : Endless) : (m_focus - 1 + d + 4) % 4 + 1);
}

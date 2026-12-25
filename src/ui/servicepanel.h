#pragma once
#include "canvas.h"
#include "layout.h"
#include "tween.h"

// The service door: the folder with music and two switches.
class ServicePanel
{
public:
    enum Part { Nothing, Pick, Sounds, Endless };

    void resize(const Layout &L, double dpr);
    void setFolder(const QString &path);
    void setQuitKeys(const QString &keys) { m_quit = keys; }
    void setSwitches(bool sounds, bool endless, double now, bool jump = false);
    void open(bool on);
    bool isOpen() const { return m_open; }

    bool step(double now);
    void paint(QPainter &p) const;
    bool contains(const QPointF &p) const { return m_box.contains(p); }
    Part partAt(const QPointF &p) const;
    void setHover(Part part) { m_hover = part; }
    void setPressed(bool on) { m_pressed = on; }
    Part focus() const { return m_focus; }
    void moveFocus(int d);
    void dropFocus() { m_focus = Nothing; }

private:
    void repaint();
    Layout m_L;
    double m_dpr = 1;
    bool m_open = false, m_pressed = false;
    QString m_folder, m_quit;
    QRectF m_box, m_pick, m_switches[2], m_rows[2];
    Glide m_on[2];
    Part m_hover = Nothing, m_focus = Nothing;
    Sprite m_base, m_button, m_buttonHot, m_buttonDown, m_off, m_lit, m_knob;
};

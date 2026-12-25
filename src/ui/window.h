#pragma once
#include <QElapsedTimer>
#include <QOpenGLWindow>
#include <QRasterWindow>
#include <QTimer>
#include <functional>
#include <memory>

class Machine;
class QEvent;

// Two windows with one picture: drawn by the graphics card, or by the processor when there is
// no usable card. Which one is chosen in Screen.
class Screen : public QObject
{
    Q_OBJECT
public:
    // forceSoftware: the last start died before the first picture appeared.
    explicit Screen(bool forceSoftware);
    ~Screen() override;

    QWindow *window() const { return m_window.get(); }
    void attach(Machine *machine);
    void show();
    bool usesGraphicsCard() const { return m_gl; }

signals:
    void firstFrame();
    void closed();

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void paint(QPainter &p);
    void frameDone();
    std::unique_ptr<QPaintDeviceWindow> m_window;
    Machine *m_machine = nullptr;
    bool m_gl = false, m_first = true;
    QTimer m_next, m_fullscreen;
    QElapsedTimer m_clock;
    qint64 m_began = 0, m_lastBegan = 0;
    int m_frames = 0, m_slow = 0, m_returns = 0;
    friend class GlWindow;
    friend class PlainWindow;
};

#include "window.h"

#include "../system/log.h"
#include "machine.h"

#include <QCloseEvent>
#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QScreen>

using namespace Qt::StringLiterals;

namespace {

// Is there a real graphics card behind OpenGL? A pretended one is slower than plain painting.
bool graphicsCardWorks()
{
    const QByteArray wish = qgetenv("JUKEBOX_RENDER"); // "gl" or "raster", for tests and stubborn drivers
    if (wish == "raster")
        return false;
    QOpenGLContext context;
    if (!context.create())
        return false;
    QOffscreenSurface surface;
    surface.setFormat(context.format());
    surface.create();
    if (!surface.isValid() || !context.makeCurrent(&surface))
        return false;
    const auto *name = reinterpret_cast<const char *>(context.functions()->glGetString(GL_RENDERER));
    GLint largest = 0;
    context.functions()->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &largest);
    const QString renderer = QString::fromLatin1(name);
    context.doneCurrent();
    logLine(u"graphics: %1, textures up to %2"_s.arg(renderer).arg(largest));
    if (wish == "gl")
        return true;
    for (const auto &fake : {u"llvmpipe"_s, u"softpipe"_s, u"swrast"_s, u"GDI Generic"_s, u"SwiftShader"_s, u"Software Renderer"_s, u"Basic Render"_s})
        if (renderer.contains(fake, Qt::CaseInsensitive))
            return false;
    return largest >= 4096;
}

} // namespace

class GlWindow : public QOpenGLWindow
{
public:
    explicit GlWindow(Screen *s) : m_screen(s) { }

protected:
    void paintGL() override
    {
        QPainter p(this);
        m_screen->paint(p);
    }

private:
    Screen *m_screen;
};

class PlainWindow : public QRasterWindow
{
public:
    explicit PlainWindow(Screen *s) : m_screen(s) { }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        m_screen->paint(p);
        p.end();
        m_screen->frameDone();
    }

private:
    Screen *m_screen;
};

Screen::Screen(bool forceSoftware)
{
    m_gl = !forceSoftware && graphicsCardWorks();
    if (m_gl) {
        auto w = std::make_unique<GlWindow>(this);
        connect(w.get(), &QOpenGLWindow::frameSwapped, this, &Screen::frameDone);
        m_window = std::move(w);
    } else {
        m_window = std::make_unique<PlainWindow>(this);
    }
    m_window->setTitle(u"Dornix Jukebox"_s);
    m_window->setIcon(QIcon(u":/icon.png"_s));
    m_window->installEventFilter(this);
    m_clock.start();
    m_next.setSingleShot(true);
    m_next.setTimerType(Qt::PreciseTimer);
    connect(&m_next, &QTimer::timeout, this, [this] { m_window->update(); });
    m_fullscreen.setSingleShot(true);
    m_fullscreen.setInterval(400);
    connect(&m_fullscreen, &QTimer::timeout, this, [this] {
        const auto s = m_window->windowStates();
        if (m_window->isVisible() && !(s & Qt::WindowFullScreen) && !(s & Qt::WindowMinimized))
            m_window->showFullScreen();
    });
}

Screen::~Screen() = default;

void Screen::attach(Machine *machine)
{
    m_machine = machine;
    connect(machine, &Machine::frameNeeded, this, [this] {
        // Answer a click at once, but never pile up more frames than the screen can show.
        if (m_next.isActive() && m_next.remainingTime() > 8)
            m_next.start(0);
    });
}

void Screen::show()
{
    // JUKEBOX_SIZE=1280x720 opens an ordinary window, for tests and debugging.
    const auto size = qEnvironmentVariable("JUKEBOX_SIZE").split(u'x');
    if (size.size() == 2) {
        m_returns = 1000;
        m_window->resize(size[0].toInt(), size[1].toInt());
        m_window->show();
        return;
    }
    if (QScreen *s = QGuiApplication::screenAt(QCursor::pos())) {
        m_window->setScreen(s);
        m_window->setGeometry(s->geometry());
    }
    m_window->showFullScreen();
    m_window->requestActivate();
}

void Screen::paint(QPainter &p)
{
    m_lastBegan = m_began;
    m_began = m_clock.nsecsElapsed();
    p.fillRect(QRect(QPoint(0, 0), m_window->size()), QColor(0x0b0605));
    if (m_machine)
        m_machine->paint(p, m_window->size(), m_window->devicePixelRatio());
}

void Screen::frameDone()
{
    if (std::exchange(m_first, false))
        QTimer::singleShot(0, this, &Screen::firstFrame);
    if (!m_machine)
        return;
    const double spent = double(m_clock.nsecsElapsed() - m_began) / 1e6;
    const double interval = double(m_began - m_lastBegan) / 1e6;
    // An old machine? Count honest work only, not the pauses between frames.
    if (m_machine->busy() && interval < 500) {
        ++m_frames;
        m_slow += spent > 42;
        if (m_frames >= 150) {
            if (m_slow > 90)
                m_machine->simplify();
            m_frames = m_slow = 0;
        }
    }
    // When only bubbles move, thirty frames a second are enough. With a graphics card the
    // monitor sets the pace, the floor is for drivers that do not wait for it. Without one the
    // record turns at forty.
    const double wanted = !m_machine->busy() ? 33 : m_gl ? 4 : m_machine->moving() ? 15 : 25;
    m_next.start(qMax(0, int(wanted - spent)));
}

bool Screen::eventFilter(QObject *o, QEvent *e)
{
    switch (e->type()) {
    case QEvent::KeyPress:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseMove:
    case QEvent::Wheel:
        if (m_machine)
            return QCoreApplication::sendEvent(m_machine, e);
        break;
    case QEvent::Close:
        emit closed();
        break;
    case QEvent::WindowStateChange:
        // The jukebox has no windowed mode. Give up quietly if the window manager insists.
        if (!(m_window->windowStates() & Qt::WindowFullScreen) && ++m_returns < 20)
            m_fullscreen.start();
        break;
    case QEvent::Expose:
        if (m_window->isExposed() && !m_next.isActive())
            m_next.start(0);
        break;
    default:
        break;
    }
    return QObject::eventFilter(o, e);
}

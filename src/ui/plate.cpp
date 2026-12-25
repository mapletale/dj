#include "plate.h"

#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QPaintEngine>

Plate &Plate::operator=(Sprite sprite)
{
    forget();
    m_sprite = std::move(sprite);
    return *this;
}

// A texture can only be deleted in its own context. Without one it goes away together with the window.
void Plate::forget()
{
    if (m_texture && m_context && QOpenGLContext::currentContext() == m_context)
        m_context->functions()->glDeleteTextures(1, &m_texture);
    m_texture = 0;
}

void Plate::draw(QPainter &p)
{
    if (m_sprite.isNull())
        return;
    if (p.paintEngine()->type() != QPaintEngine::OpenGL2 || !QOpenGLContext::currentContext() || !drawTexture(p))
        m_sprite.draw(p);
}

bool Plate::drawTexture(QPainter &p)
{
    auto *context = QOpenGLContext::currentContext();
    auto *gl = context->functions();
    if (m_context != context) {
        m_texture = 0;
        m_blitter.destroy();
        m_context = context;
    }
    const QRectF target = p.deviceTransform().mapRect(m_sprite.at);

    p.beginNativePainting();
    GLint window[4] = {}; // in pixels, while a painter's device may count in points
    gl->glGetIntegerv(GL_VIEWPORT, window);
    bool ok = m_blitter.isCreated() || m_blitter.create();
    if (ok && !m_texture) {
        GLint largest = 0;
        gl->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &largest);
        const QImage image = m_sprite.image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
        ok = image.width() <= largest && image.height() <= largest;
        if (ok) {
            gl->glGenTextures(1, &m_texture);
            gl->glBindTexture(GL_TEXTURE_2D, m_texture);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width(), image.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, image.constBits());
        }
    }
    if (ok) {
        gl->glEnable(GL_BLEND);
        gl->glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        m_blitter.bind();
        m_blitter.blit(m_texture, QOpenGLTextureBlitter::targetTransform(target, QRect(0, 0, window[2], window[3])), QOpenGLTextureBlitter::OriginTopLeft);
        m_blitter.release();
    }
    p.endNativePainting();
    return ok;
}

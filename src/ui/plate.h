#pragma once
#include "canvas.h"

#include <QOpenGLTextureBlitter>
#include <QPointer>

class QOpenGLContext;

// Artwork as large as the window. Qt keeps no more than 256 MB of pictures in the graphics card,
// and on a 5K monitor four such layers would push each other out and travel there again for
// every frame. So a plate keeps its own copy in the card.
class Plate
{
public:
    Plate() = default;
    ~Plate() { forget(); }
    Q_DISABLE_COPY_MOVE(Plate)

    Plate &operator=(Sprite sprite);
    void draw(QPainter &p);

private:
    bool drawTexture(QPainter &p);
    void forget();

    Sprite m_sprite;
    QOpenGLTextureBlitter m_blitter;
    QPointer<QOpenGLContext> m_context; // where the texture lives
    unsigned m_texture = 0;
};

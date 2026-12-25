#pragma once
#include "../library/album.h"
#include "canvas.h"
#include "layout.h"

#include <QSet>

// The paper card with the songs of the record. All coordinates are those of the stage.
class TrackCard
{
public:
    void resize(const Layout &L, const Deck &deck, double dpr);
    void setAlbum(const Album &a);
    void setNow(int track, bool jump = false);
    void setHover(int track);
    void markBad(int track);
    void scrollBy(double pixels);

    bool step(double dt); // true while the list glides
    void paint(QPainter &p, double shown) const;
    int trackAt(const QPointF &p) const;     // -1: none
    bool listContains(const QPointF &p) const;

private:
    struct Row {
        double top = 0, height = 0;
        QStringList title;
        QString artist;
        bool artistBelow = false;
    };
    void lay();
    void paintBase();
    void paintRows();
    QTransform turn() const;
    double scrollFor(int track) const; // where the song can be seen whole
    double maxScroll() const { return qMax(0.0, m_length - m_list.height()); }

    Layout m_L;
    Deck m_deck;
    double m_dpr = 1;
    Album m_album;
    QRectF m_card, m_list;
    double m_head = 0, m_length = 0;
    QStringList m_title;
    QList<Row> m_rows;
    int m_now = 0, m_hover = -1;
    QSet<int> m_bad;
    double m_scroll = 0, m_scrollTo = 0;
    Sprite m_base, m_songs;
};

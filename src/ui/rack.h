#pragma once
#include "../library/album.h"
#include "art.h"
#include "layout.h"

#include <QHash>
#include <QObject>
#include <QThreadPool>
#include <QTimer>
#include <cmath>
#include <functional>
#include <memory>

// The shelf: flips through any number of records while only a handful exist at a time.
class Rack : public QObject
{
    Q_OBJECT
public:
    struct Art {
        Album album;
        Sleeve sleeve;
        double born = -1; // when the sleeve appeared, for a soft entrance
        bool wanted = false;
        bool queued = false; // waits for its turn or is being painted
        bool fresh = false;  // painted for the present size of the window
        bool ready() const { return !sleeve.image.isNull(); }
    };
    using CoverSource = std::function<void(const Album &, std::function<void(QString)>)>;

    explicit Rack(CoverSource covers, QObject *parent = nullptr);
    ~Rack() override;

    static constexpr double kRaise = 0.17; // how far a record peeks out of its sleeve

    void resize(const Layout &L, double dpr);
    void setAlbums(const QList<Album> &albums);
    const QList<Album> &albums() const { return m_albums; }
    int index() const;
    int heading() const { return qBound(0, int(std::lround(m_target)), qMax(0, int(m_albums.size()) - 1)); }
    const Album *current() const;
    double pos() const { return m_pos; }
    double target() const { return m_target; }
    bool moving() const { return m_moving; }

    void go(double target, bool now = false);
    void by(int d) { go(std::round(m_target) + d); }
    void settle();
    bool step(double dt, double now); // true while something changes
    // In stage coordinates. A shelf at rest is remembered as one picture when the processor paints.
    void paint(QPainter &p, double now, bool discTaken) const;
    int itemAt(const QPointF &p) const;

    void press(const QPointF &p, double now);
    void drag(const QPointF &p, double now);
    void release(const QPointF &p, double now);
    void letGo(); // the hand is gone, nobody said how

    bool painting() const { return m_busy > 0 || !m_queue.isEmpty(); }
    const Art &artOf(const Album &a, bool wanted = false);

    double size() const { return m_size; }
    double cx() const { return m_cx; }
    double cy() const { return m_cy; }

signals:
    void picked(int index);
    void flipped();
    void artReady(const QString &art);

private:
    using ArtPtr = std::shared_ptr<Art>;
    QTransform placeOf(double d) const;
    void paintDisc(QPainter &p) const;
    void paintRecords(QPainter &p, double now, bool discTaken) const;
    void pump();
    void load(const ArtPtr &e);

    CoverSource m_covers;
    QList<Album> m_albums;
    double m_pos = 0, m_target = 0;
    bool m_moving = true;
    QTimer m_rest;

    double m_size = 1, m_cx = 0, m_cy = 0, m_stageH = 0;
    int m_px = 1;
    int m_generation = 0;
    QHash<QString, ArtPtr> m_art;
    QStringList m_used; // art ids, the most recently used last
    QList<ArtPtr> m_queue;
    int m_busy = 0;
    double m_now = 0;
    QImage m_blank, m_shade, m_disc;
    Sprite m_shadow, m_discShadow, m_side;
    mutable QImage m_still;
    mutable bool m_stillTaken = false;
    bool m_rests = false; // nothing changes on the shelf

    bool m_held = false, m_dragged = false;
    QPointF m_from;
    double m_fromTarget = 0, m_lastX = 0, m_lastT = 0, m_speed = 0;
    int m_pressed = -1;

    QThreadPool m_painters;
};

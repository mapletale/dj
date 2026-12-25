#pragma once
#include <QPointF>
#include <QRectF>

// Where everything on the machine is, for a window of any size and shape. All sizes hang on
// `u`, one hundredth of the height on ordinary screens.
struct Layout {
    double W = 0, H = 0, u = 1;
    bool tall = false;                       // a screen standing on end
    double wood = 0, tube = 0, chrome = 0, jade = 0;
    double inset = 0;                        // thickness of the arch
    double base = 0, by = 0;                 // height and top of the wooden base
    double R = 0;                            // outer radius of the arch
    double stageR = 0;                       // and of the window in it
    QRectF stage, dial, key, emblem;
    QPointF lock;
    double lockR = 0;

    static Layout of(double W, double H);
};

// The turntable and what lies around it, in stage coordinates.
struct Deck {
    double D = 0, cx = 0, cy = 0;            // the record
    QRectF card;                             // the largest space the track list may take
    double sleeve = 0, sleeveX = 0, sleeveY = 0;
    double px = 0, py = 0, len = 0;          // pivot of the arm, pivot to needle
    QRectF strip;

    static Deck of(const Layout &L);
    double armAt(double r) const;            // degrees that put the needle at a fraction of the radius
};

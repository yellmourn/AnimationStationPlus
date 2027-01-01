#pragma once

#include "Model.h"

#include <QHash>
#include <QRectF>
#include <QSet>

class QPainter;

namespace Asp {

struct RenderOptions {
    bool background = true;
    QSet<QString> only;             // when not empty: only these parts
    int onionBefore = 0, onionAfter = 0; // faint copies of parts with `onion` on, this many frames around
    QHash<QString, QTransform> traced;   // faint copies moved aside for tracing: "part/drawing" -> how (in the picture)
    QString plain;                  // this part is shown without its bend (while it is being drawn on)
    enum Which { All, Below, Above };
    Which which = All;              // only what is behind `middle` (its faint copies too), or only what is in front of it
    QString middle;
    bool styled = true;             // in the style of the scene, if it has one
    bool quick = false;             // coarser, for playing and dragging (only matters with a style)
};

// Draws a frame with a painter whose coordinates are those of the picture. Always from the original pixels.
void drawFrame(QPainter& p, const Scene& s, int frame, const QSize& size, const RenderOptions& o = {});
// One part as it was drawn, and its faint copies: pieces of drawFrame for Style.cpp.
void drawOne(QPainter& p, const Part& part, const Pose& q, const QTransform& to, bool plain = false);
void drawGhosts(QPainter& p, const Scene& s, const Stand& now, int part, int frame, const RenderOptions& o);
// A finished frame, as large as asked for (premultiplied; see-through where nothing is when background is off).
QImage renderFrame(const Scene& s, int frame, const QSize& size, const QSize& out, bool background);
// The part under a point (front first), only where it isn't see-through. Hidden and locked ones are passed over.
int partAt(const Scene& s, int frame, const QPointF& at, const QSet<QString>& only = {});
// Is something of this drawing there? `at` in the space of the part, bent as in the pose.
bool drawnAt(const Drawing& d, const Bend& b, const Pose& p, const QPointF& at);

// The faint copies of a part: frames that look different from this one and from each other, the farthest first.
struct Ghost {
    int frame;
    bool before;
    double strength;
    Pose pose;
    QTransform to;
};
QList<Ghost> ghosts(const Scene& s, const Stand& now, int part, int frame, int before, int after);

} // namespace Asp

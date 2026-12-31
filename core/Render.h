#pragma once

#include "Model.h"

#include <QRectF>
#include <QSet>

class QPainter;

namespace Asp {

struct RenderOptions {
    bool background = true;
    QSet<QString> only;             // when not empty: only these parts
    int onionBefore = 0, onionAfter = 0; // faint copies of parts with `onion` on, this many frames around
};

// Draws a frame with a painter whose coordinates are those of the picture. Always from the original pixels.
void drawFrame(QPainter& p, const Scene& s, int frame, const QSize& size, const RenderOptions& o = {});
// A finished frame, as large as asked for (premultiplied; see-through where nothing is when background is off).
QImage renderFrame(const Scene& s, int frame, const QSize& size, const QSize& out, bool background);
// The part under a point (front first), only where it isn't see-through. Hidden and locked ones are passed over.
int partAt(const Scene& s, int frame, const QPointF& at, const QSet<QString>& only = {});

} // namespace Asp

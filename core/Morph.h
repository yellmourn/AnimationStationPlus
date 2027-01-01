#pragma once

// From one drawing into another: the outline of the first is led to the outline of the second, and what lies inside goes along.
// Only between drawings made by hand, in the picture itself: nothing here works out places in 3D from several drawings.

#include "Bend.h"

#include <memory>

namespace Asp::Morph {

// The outline of the largest piece of a drawing, in the space of its part: `count` points with the same distance, clockwise.
QList<QPointF> outline(const Drawing& d, int count);
// Which spot of one outline belongs to which spot of the other. Both lists have the same length.
struct Match {
    QList<QPointF> a, b;
};
Match match(const QList<QPointF>& a, const QList<QPointF>& b);

// The mesh of a drawing on its way to another one: t = 0 as it is, 1 = with the outline of the other.
// Bent afterwards as the pose says. Worked out once for two drawings and kept.
Bending::Mesh mesh(const DrawingPtr& from, const DrawingPtr& to, double t, const Bend& b, const Pose& p);
// How much of the second drawing is seen (0 to 1): they change over in the middle of the way.
double second(double t);
bool on(const Part& part, const Pose& p); // is this pose between two drawings?

} // namespace Asp::Morph

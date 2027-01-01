#pragma once

// Bending a picture (grid, pins, bones) and limbs that follow a hand. Everything works on plain poses.

#include "Model.h"

#include <QTransform>

#include <memory>

namespace Asp::Bending {

// A picture on a skeleton, cut into cells. Two limbs that lie close together can share a cell without touching: it is there once for each of
// them, with corners of its own, so they come apart when one moves. Also how much farther every corner is from each bone when one has to
// stay inside the picture: a hand that hangs beside a leg is near to the leg, but the way there leads through the arm.
// Worked out once for a drawing and its bones.
struct Ways {
    struct Piece {
        int cell = 0;
        int corner[4] = {-1, -1, -1, -1}; // top left, top right, bottom left, bottom right
        bool alone = true;                // nothing else in this cell
    };
    int cols = 0, rows = 0, bones = 0;
    QList<QPointF> src;     // the corners, in the space of the part
    QList<Piece> pieces;
    QList<float> more;      // for every corner one number for each bone: 1 = no detour
    int pieceAt(const QPointF& spot, int cell = -1) const; // -1 = there is nothing
    void detour(const QPointF& spot, float* out) const;    // one number for each bone

    QPoint at;              // the drawing as small pixels, each with the number of its piece
    int level = 0, width = 0, height = 0;
    QList<int> piece, column, row; // column, row: in which cells a small pixel lies
    QList<QPoint> across, down;    // the small pixels of every column and row of cells, first and last
};
std::shared_ptr<const Ways> ways(const Drawing& d, const Bend& b); // null = not needed

// Where a point of the picture goes. With nothing to bend it stays.
QPointF map(const Bend& b, const Pose& p, const QPointF& at, const float* detour = nullptr);
QPointF unmap(const Bend& b, const Pose& p, const QPointF& at); // the other way around
// How the picture is moved and turned around one spot: for parts attached there.
QTransform at(const Bend& b, const Pose& p, const QPointF& spot);
QList<QPointF> joints(const Bend& b, const Pose& p); // where the points of a bend are now
bool isBent(const Bend& b, const Pose& p);           // false = drawing it plainly gives the same

Bend grid(const QRectF& around, int cols, int rows);
// Another point: the picture keeps the shape it has in every pose. Returns its number.
int addPoint(Part* part, const QPointF& rest, int parent = -1);
void removePoint(Part* part, int i); // bones: with everything that grows from it

// The picture as triangles, for drawing and for finding what is under the mouse.
struct Mesh {
    int cols = 0, rows = 0;
    QList<QPointF> src, dst; // (cols + 1) * (rows + 1) corners, in the space of the part
    QList<bool> used;        // cells that hold something
    std::shared_ptr<const Ways> ways; // its pieces instead of all cells
    bool find(const QPointF& at, QPointF* src) const; // the topmost place that shows there
};
Mesh mesh(const Drawing& d, const Bend& b, const Pose& p);
// Draws the bent picture: `to` leads from the part to the pixels of the result, whose top left corner is at *origin.
QImage draw(const Drawing& d, const Mesh& m, const QTransform& to, const QRect& within, QPoint* origin);

// A hand or foot goes to a spot and the limb it belongs to gives way: the bones of its own picture, those of the picture it is
// attached to, or the two parts above it.
struct Reach {
    bool other = false;    // elbow or knee to the other side
    bool keepAngle = true; // the hand itself doesn't turn
    QTransform keep;       // how the hand stood (from its drawing to the picture)
    int joint = -1;        // bones of its own picture: the one to pull; -1 = the last one
};
// `hold` = the point of the part (at rest) that goes to `target` in the picture. Changes angles and bends in `s`.
// Returns the parts that changed.
QList<int> reach(const Scene& scene, Stand* s, int part, const QPointF& hold, const QPointF& target, const Reach& r);
// Shoulder a, elbow b, hand e: where the elbow goes when the hand goes to t. other = to the other side.
QPointF elbow(const QPointF& a, const QPointF& b, const QPointF& e, const QPointF& t, bool other);
// Which bone holds a spot of a picture, and how much: a share for every point of the bend, together 1. [0] = what stays with the part itself.
QList<double> shares(const Bend& b, const QPointF& at, const Ways* ways = nullptr);
double median(QList<double> v);
bool isHand(const Scene& s, int part);          // pulled by its joint while it keeps its angle, such as a hand or a foot
QList<int> givesWay(const Scene& s, int part);  // the parts above it that turn when it is pulled, the nearest first
QPointF grip(const Scene& s, int part); // what a pin holds: the last joint of its bones, or its turning point, or the end of a bone

} // namespace Asp::Bending

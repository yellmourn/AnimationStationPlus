#pragma once

// A head (or a whole body) drawn from several sides. Every view becomes drawings of the parts there are and a place on the turn
// board; on the way from one view to the next the drawings turn into each other (Morph).

#include "Model.h"

namespace Asp::Turnaround {

// One layer of a view: the part with this name (or this role, such as an eye) as it looks from there.
struct Piece {
    QString name;
    QImage image;        // premultiplied
    QPoint at;           // in the picture of the view
    bool gone = false;   // not seen any more from there; its picture tells where it went
    bool whole = false;  // the head with everything on it
};
using View = QList<Piece>;   // front to back

// From a picture file: every layer that has the name of a part, or the whole picture as one piece.
View fromFile(const Scene& s, int root, const QString& path, QString* error);
// Which part of the family of `root` a layer belongs to, -1 = none.
int partFor(const Scene& s, int root, const QString& name);
// The same height and the same middle as the head in front view, when the picture was drawn elsewhere or in another size.
// Nothing happens when it fits already. `wasMoved`: to tell the person.
// (a plain picture: with the front view as one picture, everything on the head included)
View fitted(const Scene& s, int root, int frame, const View& v, bool* wasMoved);
// Seen from the other side: mirrored, with left and right changed over.
View mirrored(const Scene& s, int root, int frame, const View& v);
// `at`: on the turn board (-1 = the side view to the left). Takes the place of a view that was there. Notes: what was left out.
bool add(Scene* s, int root, int frame, const QString& name, const QPointF& at, const View& v, QStringList* notes, QString* error);
// The views to the left and right go away (up and down stay).
void clear(Scene* s, int root);

} // namespace Asp::Turnaround

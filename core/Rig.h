#pragma once

// Characters built on a skeleton: a base with the character's name, bones below it, and pictures that hang on one bone (they stay as they
// are and go along) or on several (they bend). Everything here works on how things stand in one frame: in the character creator that is
// the frame in which the character is set up. No windows in here.

#include "Model.h"

#include <QRectF>

namespace Asp::Rig {

int baseOf(const Scene& s, int part);                  // the base it belongs to, -1 = none
QRectF box(const Scene& s, const Stand& st, int part); // everything that belongs to it, in the space of `part`; bones count too
QRectF seen(const Scene& s, const Stand& st, const QList<int>& parts); // where something of these pictures can be seen, in the picture
Part bone(const QString& name, const QPointF& tip);    // starts at (0, 0) of its own space
QLineF line(const Scene& s, const Stand& st, int i);   // where a bone is in the picture

// A new base above `root` (-1 = above nothing), at the feet. Nothing moves. Returns its place in the list.
int addBase(Scene* s, int root, const QString& name, const QPointF& at, int frame);
// from and to: in the picture. parent = a bone or the base. Starts at the tip of its parent when it is close enough.
int addBone(Scene* s, int parent, const QPointF& from, const QPointF& to, int frame, const QString& name);
// Another length and direction. What hangs on it stays where it is; bones that start at its tip go along with the tip.
void setBone(Scene* s, int i, int frame, const QPointF& from, const QPointF& to);
bool joined(const Scene& s, int i);                    // starts at the tip of the bone it is attached to

// Hangs a picture on bones. One: it stays as it is. Several: it bends with them (and with those in between). None: it is let go.
void connect(Scene* s, int picture, const QList<int>& bones, int frame);
QList<int> bonesOf(const Scene& s, int picture);
void reconnect(Scene* s, int root, int frame);         // after bones were moved: the pictures are straight again, weights stay
int connectAll(Scene* s, int root, int frame);         // finds the bones for every picture that has none; returns how many
double width(const Part& p);                           // about how thick the picture is around its bones, half of it
void letGo(Scene* s, int part);                        // before a bone is taken away
// Which bone moves a spot of a picture (in its drawing, at rest), -1 = none
int boneAt(const Scene& s, int picture, const QPointF& rest);

// Ready skeletons, as large as `where` (in the picture).
struct Ready {
    const char *id, *name, *note;
};
const QList<Ready>& ready();
int addReady(Scene* s, int base, const QString& id, const QRectF& where, int frame);
// A skeleton from parts that are attached to each other already: every joint becomes a bone with the picture on it.
int fromParts(Scene* s, int root, int frame);
// The bone and everything on it once more on the other side of `middle` (across, in the picture); left and right change in the names.
int mirror(Scene* s, int bone, double middle, int frame);

// ---- Between the animation and the character creator
// The character alone, in the pose it was set up in (or, the first time, as it stands in `frame`).
Scene takeOut(const Scene& s, int root, int frame);
// Puts a changed one back: its poses, sounds and helpers stay, counted from how it is set up now.
// before = what takeOut() gave, base = id of the topmost part.
void putBack(Scene* s, const Scene& before, const Scene& after);

// ---- As a file of its own, to use in other animations
QByteArray toFile(const Scene& s, int root, int frame);
// Returns the place of its topmost part in the list, -1 = it can't be read
int fromFile(Scene* s, const QByteArray& data, const QSize& size, QString* error);

} // namespace Asp::Rig

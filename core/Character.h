#pragma once

// What a character can do beyond its poses: who is who among its parts, views and expressions on a board, things it does by itself
// (walk, blink, breathe, swinging hair), outfits, and movements that fit other characters. No windows in here.

#include "Model.h"

namespace Asp::Character {

// ---- Who is who
struct Role {
    const char *id, *name;
};
const QList<Role>& roles(); // the first is "nothing special"
QString guessRole(const QString& partName);
// Gives parts without a role the one their name tells; of two arms without a side the left one in the picture gets "left".
int guessRoles(Scene* s, int root);
int rootOf(const Scene& s, int part);                                // the topmost part it is attached to
int bodyOf(const Scene& s, int part);                                // what walks and breathes: the root, or the body above the base of a character
int pictureOf(const Scene& s, int part);                             // the picture on a bone; a picture itself; -1 = none
int find(const Scene& s, int root, const QString& role);             // in the family of root, bones first, -1 = none
QPointF farEnd(const Part& p);                                       // the point of its picture farthest from its turning point

// ---- On top of the poses (called by Scene::stand)
bool busy(const Scene& s);
void help(const Scene& s, int frame, Stand* st);   // boards, walk, breathing, blinking
void swing(const Scene& s, int frame, Stand* st);  // hair, tails: follows everything else, so it comes last
void note(const QList<Pose>& hand, Stand* st);
int steps(const Scene& s, const Helper& h);        // how many a walk has
double walks(const Scene& s, const Helper& h);     // how far it goes, in the picture
double legLength(const Scene& s, int root, int frame); // 0 = no legs were found
// The movement of one helper or board becomes ordinary poses, and it is taken away.
bool toPoses(Scene* s, const QString& helperOrControl);

// ---- Views and expressions
// Four views made from the front one: what is in front of the head moves over it like on a ball.
bool makeTurn(Scene* s, int root, int frame, QString* error);
// Happy, sad, angry, surprised, sleepy: from the brows, eyes and mouth there are.
bool makeFaces(Scene* s, int root, int frame, QString* error);
QPointF freeSpot(const Control& c);
// The looks of what was changed by hand since `before` in this frame become one look; the poses go back to how they were.
bool keepLook(Scene* s, int control, const Scene& before, int frame, const QString& name, const QPointF& at);

// ---- Outfits
void addOutfit(Scene* s, const QString& name, const QList<int>& parts); // these parts get drawings of their own in it; it is worn right away
void wear(Scene* s, const QString& outfit);
void removeOutfit(Scene* s, const QString& outfit);
// Colors near `from` become `to`, with their light and shade. tolerance 0 to 1. Returns how many drawings changed.
int recolor(Part* p, const QColor& from, const QColor& to, double tolerance);

} // namespace Asp::Character

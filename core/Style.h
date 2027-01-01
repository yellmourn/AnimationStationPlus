#pragma once

// Art styles for a whole scene: cel shading, anime, watercolor... Nobody draws the style into the pictures. Every drawing is split once into
// its flat colors and its ink line; shadows come from the outline, pumped up like a balloon and lit from one side. No windows in here.

#include "Model.h"

#include <QPainter>

namespace Asp {
struct RenderOptions;

namespace Styles {

struct Kind {
    const char *id, *name, *group, *note;
};
const QList<Kind>& all();   // "" (as drawn) is not one of them
const Kind* find(const QString& id);
struct Time {
    const char *id, *name;
    double angle;           // where the light comes from in degrees: 0 = right, 90 = above, 180 = left
};
const QList<Time>& times();
double lightAngle(const SceneStyle& s);

QString of(const Scene& s, int part);   // the style this part is drawn in; "" = as drawn
double shadeOf(const Scene& s, int part); // more (1) or less (-1) of it in shadow, with what is set for the parts it hangs on
bool used(const Scene& s);              // is anything in the scene drawn in a style?
// What the program makes of a part whose shape is Part::ShapeAuto.
Part::Shape shapeOf(const Scene& s, int part, const QSize& size);

// The ink line and the colors of a drawing apart from each other (kept after the first time).
struct Split {
    DrawingPtr color, line; // both as large as the drawing; the line is black, only its alpha counts
    bool any = false;       // has it an ink line at all?
};
Split split(const DrawingPtr& d);

// Like drawFrame (which calls this when a scene has a style).
void draw(QPainter& p, const Scene& s, int frame, const QSize& size, const RenderOptions& o);
void forget();                          // empties what is kept between frames (for the checks)

} // namespace Styles
} // namespace Asp

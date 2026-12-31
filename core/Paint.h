#pragma once

// Drawing by hand: strokes with pen pressure, filling, cutting a piece out of a picture.

#include "Model.h"

#include <QPolygonF>

namespace Asp::Paint {

struct Brush {
    enum Kind { Ink, Pencil, Eraser };
    Kind kind = Ink;
    double size = 12;       // width in pixels of the drawing
    double opacity = 1;
    double hardness = 0.95; // 1 = sharp edge
    bool pressureSize = true, pressureOpacity = false;
    int smooth = 3;         // 0 = exactly as the hand moves, 10 = very calm lines
    QColor color = Qt::black;
    double unit = 1;        // how many pixels of the drawing one pixel of the screen is
};

// One stroke on a drawing. The drawing itself stays; image() shows it with the stroke so far.
class Stroke
{
public:
    Stroke(const Drawing& on, const Brush& brush);
    // Each returns what changed, in the space of the part.
    QRect add(const QPointF& at, double pressure);
    QRect finish(); // (calmed lines lag behind: this catches up)
    QRect rect() const { return QRect(m_at, m_now.size()); }
    const QImage& image() const { return m_now; }
    DrawingPtr result(const QString& name) const;

private:
    struct Dot {
        QPointF at;
        double r, strength;
    };
    QRect step(const QPointF& at, double pressure);
    void reserve(const QRect& r);
    QRect draw(const Dot& a, const Dot& b);
    Dot dot(const QPointF& at, double pressure) const;
    Brush m_brush;
    QPoint m_at;
    QImage m_base, m_now, m_mask; // the same size, growing while drawing
    bool m_any = false;
    QPointF m_calm, m_mouse, m_input;
    double m_inputPressure = 1;
    double m_calmPressure = 1, m_pressure = 1;
    Dot m_last{};
};

struct Fill {
    QColor color = Qt::black;
    int tolerance = 40; // 0 to 255
    int gap = 0;        // openings in the line up to this many pixels wide count as closed
};
// Fills the area around `at`; `within` = how far it may go at most. Null when there is nothing to do.
DrawingPtr fill(const Drawing& d, const QPoint& at, const QRect& within, const Fill& f);

struct Cut {
    enum Hole { Auto, Close, Leave };
    Hole hole = Auto;    // what happens behind the piece. Auto: closed when the piece lies in the middle of the picture
    bool overlap = true; // both sides get a round end at the joint, so that no gap opens when the piece turns
};
struct CutResult {
    DrawingPtr piece, rest;
    QPointF joint; // where the piece should turn
    bool round = false, closed = false;
};
// Cuts along a line (in the space of the part). False when there is nothing inside, or nothing left outside.
bool cut(const Drawing& d, const QPolygonF& line, const Cut& c, CutResult* out);

} // namespace Asp::Paint

// Drawing on the picture: brushes, fill, cutting out pieces, and moving faint copies aside to trace them.

#include "Canvas.h"

#include "Rig.h"
#include "Theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTabletEvent>

#include <algorithm>
#include <cmath>

using namespace Asp;

double Canvas::brushScale() const { return m_zoom; }

QRect Canvas::cursorRect() const
{
    const double r = draws(m_tool) && m_tool != Fill ? settings.brush[m_tool - Brush].size * brushScale() / 2 : 0;
    return QRectF(m_mouse - QPointF(r + 4, r + 4), QSizeF(2 * r + 8, 2 * r + 8)).toAlignedRect();
}

void Canvas::changeBrushSize(double factor)
{
    if (m_tool != Brush && m_tool != Pencil && m_tool != Eraser)
        return;
    double& s = settings.brush[m_tool - Brush].size;
    s = std::clamp(factor > 1 ? std::max(s * factor, s + 1) : std::min(s * factor, s - 1), 1.0, 500.0);
    updateCursor(m_mouse);
    update();
    emit brushSizeChanged();
}

void Canvas::drawCursor(QPainter& p)
{
    if (!m_line.isEmpty()) {
        QPolygonF l = view().map(m_line);
        if (m_corners && m_drag == None && rect().contains(m_mouse.toPoint()))
            l.append(m_mouse);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 220), 3));
        p.drawPolyline(l);
        p.setPen(QPen(QColor("#e5484d"), 1.5, Qt::DashLine));
        p.drawPolyline(l);
        if (m_corners) {
            p.setPen(QPen(QColor("#e5484d"), 1.5));
            p.setBrush(Qt::white);
            p.drawEllipse(l.first(), 4.5, 4.5);
        }
    }
    if (m_tool != Brush && m_tool != Pencil && m_tool != Eraser)
        return;
    const double r = settings.brush[m_tool - Brush].size * brushScale() / 2;
    if (r <= 3.5)
        return;
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 200), 2.5));
    p.drawEllipse(m_mouse, r, r);
    p.setPen(QPen(QColor(40, 44, 48), 1));
    p.drawEllipse(m_mouse, r, r);
}

void Canvas::leaveEvent(QEvent*)
{
    const QRect was = cursorRect();
    m_mouse = {-1000, -1000};
    update(was);
}

bool Canvas::prepare(Project* next, int* part)
{
    *next = m_doc->project();
    Scene& s = next->scenes[0];
    int i = m_doc->selected();
    const int f = m_doc->frame();
    if (i < 0) {
        int n = 1;
        for (const Part& p : std::as_const(s.parts))
            n += p.name.startsWith("Drawing ");
        s.parts.prepend(next->drawingPart(QString("Drawing %1").arg(n), settings.detail));
        s.toView(&s.parts[0], m_doc->frame());
        i = 0;
    }
    Part& p = s.parts[i];
    QString why;
    if (p.kind != Part::Picture)
        why = p.kind == Part::Bone ? "is a bone. Choose the picture you want to draw on in the timeline first." : "is a whole character. Choose the picture you want to draw on in the timeline first.";
    else if (p.locked)
        why = "is locked. Click its lock in the timeline first.";
    else if (p.hidden)
        why = "is hidden. Click its eye in the timeline first.";
    else if (!p.visible(f))
        why = "isn't on screen in this frame.";
    else if (!m_doc->solo.isEmpty() && !m_doc->solo.contains(p.id))
        why = "isn't shown because only other parts are.";
    if (!why.isEmpty()) {
        emit say("\"" + p.name + "\" " + why);
        return false;
    }
    if (settings.eachFrame && !p.drawing(f)->empty() && p.usedFrom(f) != p.drawingFrame(f)) {
        QImage none(1, 1, QImage::Format_ARGB32_Premultiplied);
        none.fill(Qt::transparent);
        p.drawings.append(Drawing::fromImage(QString::number(p.drawings.size() + 1), none, {}, p.pivot.toPoint()));
        p.setDrawing(f, int(p.drawings.size()) - 1);
    }
    *part = i;
    return true;
}

void Canvas::startStroke(const QPointF& at, double pressure, bool eraser)
{
    int i = -1;
    if (m_drag != None || !prepare(&m_start, &i))
        return;
    const Scene& s = m_start.scenes[0];
    const int f = m_doc->frame();
    const QTransform to = s.transform(i, f);
    const double scale = std::sqrt(std::abs(to.determinant()));
    if (scale < 1e-6)
        return;
    m_part = s.parts[i].id;
    m_strokeTo = to * view();
    m_strokeOpacity = s.opacity(i, f);
    Paint::Brush b = settings.brush[eraser ? 2 : m_tool - Brush];
    b.size /= scale;
    b.unit = 1 / (scale * m_zoom);
    b.color = settings.color;
    if (!m_pen)
        b.pressureSize = b.pressureOpacity = false; // (a mouse has none)
    m_stroke = std::make_unique<Paint::Stroke>(*s.parts[i].drawing(f), b);
    m_below = m_above = QPixmap();
    m_drag = Draw;
    m_mouse = at;
    m_stroke->add(m_strokeTo.inverted().map(at), pressure);
    update();
}

void Canvas::moveStroke(const QPointF& at, double pressure)
{
    if (!m_stroke)
        return;
    const QRect was = cursorRect();
    m_mouse = at;
    const QRect changed = m_stroke->add(m_strokeTo.inverted().map(at), pressure);
    QRect area = was | cursorRect();
    if (!changed.isEmpty())
        area |= m_strokeTo.mapRect(QRectF(changed)).toAlignedRect().adjusted(-3, -3, 3, 3);
    update(area);
}

void Canvas::endStroke(bool keep)
{
    m_drag = None;
    m_pen = false;
    if (!m_stroke)
        return;
    const auto stroke = std::move(m_stroke);
    m_below = m_above = QPixmap();
    if (!keep)
        return refresh();
    stroke->finish();
    Project next = m_start;
    const int i = next.scenes[0].indexOf(m_part);
    if (i < 0)
        return refresh();
    const char* names[] = {"Brush", "Pencil", "Eraser"};
    finishDrawing(next, i, stroke->result(next.scenes[0].parts[i].drawing(m_doc->frame())->name), names[std::clamp(int(m_tool) - int(Brush), 0, 2)]);
}

void Canvas::finishDrawing(Project& next, int i, const DrawingPtr& d, const QString& name)
{
    if (!d)
        return;
    Part& p = next.scenes[0].parts[i];
    p.replaceDrawing(p.drawingIndex(m_doc->frame()), d);
    if (!p.pivotSet && !d->empty())
        p.movePivot(QRectF(d->rect()).center());
    const QString id = p.id;
    m_doc->apply(next, name);
    m_doc->select(id);
}

// The part that is being drawn on, only where something changed: from its own fine pixels, made smaller first when it is shown small.
void Canvas::paintStroke(QPainter& p, const QRect& area)
{
    const QImage& img = m_stroke->image();
    const QTransform back = m_strokeTo.inverted();
    double scale = std::max(std::hypot(m_strokeTo.m11(), m_strokeTo.m12()), std::hypot(m_strokeTo.m21(), m_strokeTo.m22())) * devicePixelRatioF();
    int level = 0;
    for (; scale <= 0.5 && level < 8; scale *= 2)
        ++level;
    const int step = 1 << level;
    QRect r = back.mapRect(QRectF(area.adjusted(-2, -2, 2, 2))).toAlignedRect().adjusted(-step, -step, step, step).translated(-m_stroke->rect().topLeft());
    r = QRect(QPoint(std::max(0, r.left()) / step * step, std::max(0, r.top()) / step * step), QPoint(std::min(img.width() - 1, r.right()), std::min(img.height() - 1, r.bottom())));
    if (r.isEmpty())
        return;
    QImage part = img.copy(r);
    for (int i = 0; i < level; ++i)
        part = halved(part);
    const QRectF page = view().mapRect(QRectF(QPointF(0, 0), QSizeF(m_doc->project().size)));
    QPainterPath outside;
    outside.addRect(rect());
    outside.addRect(page);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setRenderHint(QPainter::Antialiasing, false); // (pieces next to each other must not get a seam)
    for (bool in : {false, true}) {
        p.save();
        in ? p.setClipRect(page) : p.setClipPath(outside);
        p.setClipRect(area, Qt::IntersectClip);
        p.setOpacity(m_strokeOpacity * (in ? 1 : 0.25));
        p.setTransform(m_strokeTo, true);
        p.drawImage(QRectF(QPointF(r.topLeft() + m_stroke->rect().topLeft()), QSizeF(part.size() * step)), part);
        p.restore();
    }
}

void Canvas::tabletEvent(QTabletEvent* e)
{
    const bool brush = m_tool == Brush || m_tool == Pencil || m_tool == Eraser;
    if (!brush || m_playing || (e->modifiers() & Qt::AltModifier))
        return e->ignore(); // it then arrives as a mouse
    const QPointF at = e->position();
    switch (e->type()) {
    case QEvent::TabletPress:
        if (e->button() != Qt::LeftButton)
            return e->ignore();
        if (m_drag == None) {
            m_pen = true;
            startStroke(at, e->pressure(), e->pointerType() == QPointingDevice::PointerType::Eraser);
            m_pen = m_drag == Draw;
        }
        break;
    case QEvent::TabletMove:
        if (m_pen) {
            moveStroke(at, e->pressure());
        } else {
            const QRect was = cursorRect();
            m_mouse = at;
            update(was | cursorRect());
            updateCursor(at);
        }
        break;
    case QEvent::TabletRelease:
        if (!m_pen)
            return e->ignore();
        if (e->button() == Qt::LeftButton)
            endStroke(true);
        break;
    default: return e->ignore();
    }
    e->accept();
}

void Canvas::fillAt(const QPointF& at)
{
    Project next;
    int i = -1;
    if (!prepare(&next, &i))
        return;
    const Scene& s = next.scenes[0];
    const int f = m_doc->frame();
    bool ok = false;
    const QTransform to = s.transform(i, f), back = to.inverted(&ok);
    if (!ok)
        return;
    const QPointF q = back.map(view().inverted().map(at));
    const QRect within = back.mapRect(QRectF(QPointF(0, 0), QSizeF(next.size))).toAlignedRect();
    Paint::Fill how = settings.fill;
    how.color = settings.color;
    how.gap = int(std::lround(how.gap / std::sqrt(std::abs(to.determinant()))));
    setCursor(Qt::WaitCursor);
    const DrawingPtr d = Paint::fill(*s.parts[i].drawing(f), QPoint(int(std::floor(q.x())), int(std::floor(q.y()))), within, how);
    updateCursor(at);
    if (d)
        finishDrawing(next, i, d, "Fill");
    else
        emit say("This area already has that color.");
}

void Canvas::pickAt(const QPointF& at)
{
    const QPointF q = view().inverted().map(at);
    if (!QRectF(QPointF(0, 0), QSizeF(m_doc->project().size)).contains(q))
        return;
    QImage one(1, 1, QImage::Format_ARGB32_Premultiplied);
    one.fill(Qt::white);
    QPainter p(&one);
    p.translate(-std::floor(q.x()), -std::floor(q.y()));
    RenderOptions o;
    o.only = m_doc->solo;
    o.styled = false; // the color it was drawn with
    drawFrame(p, m_doc->scene(), m_doc->frame(), m_doc->project().size, o);
    p.end();
    settings.color = QColor(one.pixel(0, 0)).toRgb();
    emit colorPicked(settings.color);
}

// ------------------------------------------------------------------------------------------------------------ cutting

void Canvas::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (m_tool == Cut && m_corners)
        return finishCut();
    if (m_tool == Pose && !settings.rest && e->button() == Qt::LeftButton) { // all of a character
        const Scene& s = m_doc->scene();
        int i = boneNear(e->position());
        if (i < 0)
            i = partAt(s, m_doc->frame(), view().inverted().map(e->position()), m_doc->solo);
        if (const int base = i < 0 ? -1 : Rig::baseOf(s, i); base >= 0)
            return m_doc->select(s.parts[base].id);
    }
    mousePressEvent(e);
}

void Canvas::finishCut()
{
    const QPolygonF line = m_line;
    m_line.clear();
    m_corners = false;
    m_drag = None;
    update();
    if (line.size() < 3)
        return;
    const int f = m_doc->frame();
    Project next = m_doc->project();
    Scene& s = next.scenes[0];
    int i = m_doc->selected();
    if (i < 0)
        i = partAt(s, f, line.boundingRect().center(), m_doc->solo);
    if (i < 0)
        return emit say("Click the part you want to cut first.");
    const Part from = s.parts[i];
    if (from.kind != Part::Picture)
        return emit say("Click the picture you want to cut in the list first.");
    if (from.locked || from.hidden || !from.visible(f))
        return emit say("\"" + from.name + "\" is locked or hidden.");
    bool ok = false;
    const QTransform back = s.transform(i, f).inverted(&ok);
    Paint::CutResult r;
    if (!ok || !Paint::cut(*from.drawing(f), back.map(line), settings.cut, &r))
        return emit say("Draw around a piece of \"" + from.name + "\", not around all of it or past it.");
    Part piece = from;
    piece.id = newId();
    int n = 1;
    for (const Part& p : std::as_const(s.parts))
        n += p.name.startsWith("Piece ");
    piece.name = QString("Piece %1").arg(n);
    piece.color = partColor(int(s.parts.size()));
    piece.drawings = {r.piece};
    piece.bend = {};
    piece.role.clear();
    piece.mouth.clear();
    piece.wardrobe.clear();
    piece.rested = false;
    piece.fixed = from.fixed;
    piece.pivotSet = true;
    for (Asp::Pose& q : piece.poses) {
        q.drawing = 0;
        q.bend.clear();
        q.pin = Asp::Pose::Free;
    }
    if (settings.cutAttach && !settings.rest && !from.fixed) {
        // It lies in the space of the picture it came from, so it is where it was, and goes along from now on.
        Asp::Pose q;
        q.pos = r.joint;
        piece.poses = {q};
        piece.parent = from.id;
        piece.anchor = r.joint;
        piece.loopFrom = piece.loopTo = 0;
        piece.pivot = r.joint;
    } else {
        piece.movePivot(r.joint);
    }
    s.parts[i].replaceDrawing(s.parts[i].drawingIndex(f), r.rest);
    s.parts.insert(i, piece);
    m_doc->apply(next, "Cut Out Part");
    m_doc->select(piece.id);
    emit say(r.closed ? "Cut out, and the hole behind it is closed. Move its turning point to where it should turn."
                      : "Cut out. Its turning point is on the joint: take the Pose tool and turn it. F2 gives it a name.");
}

// ------------------------------------------------------------------------------------------------------------- tracing

bool Canvas::grabGhost(const QPointF& at)
{
    const int i = m_doc->selected(), f = m_doc->frame();
    if (i < 0 || !m_onion || m_before + m_after == 0) {
        emit say(i < 0 ? "Click a part in the timeline first." : "Turn on the faint copies of other frames first (Alt+O).");
        return false;
    }
    const Scene& s = m_doc->scene();
    const Part& p = s.parts[i];
    QList<Ghost> all = ghosts(s, s.stand(f), i, f, m_before, m_after);
    const QPointF q = view().inverted().map(at);
    std::reverse(all.begin(), all.end()); // the topmost first
    for (const Ghost& g : std::as_const(all)) {
        const DrawingPtr d = p.drawings.value(g.pose.drawing);
        if (!d)
            continue;
        const QString key = p.id + '/' + d->id;
        const QTransform to = g.to * m_traced.value(key);
        bool ok = false;
        const QPointF in = to.inverted(&ok).map(q);
        // Anywhere in its box: thin lines are hard to hit.
        if (!ok || !(drawnAt(*d, p.bend, g.pose, in) || QRectF(d->rect()).contains(in)))
            continue;
        m_ghost = key;
        m_ghostFrom = m_traced.value(key);
        m_ghostTo = to;
        m_ghostMiddle = to.map(QRectF(d->rect()).center());
        return true;
    }
    emit say("Drag one of the green or red copies.");
    return false;
}

void Canvas::moveGhost(const QPointF& at, Qt::KeyboardModifiers mods)
{
    const QTransform in = view().inverted();
    const QPointF a = in.map(m_from), b = in.map(at);
    QTransform t;
    if (mods & Qt::ShiftModifier) {
        const QPointF u = a - m_ghostMiddle, v = b - m_ghostMiddle;
        t.translate(m_ghostMiddle.x(), m_ghostMiddle.y());
        t.rotate((std::atan2(v.y(), v.x()) - std::atan2(u.y(), u.x())) * 180 / M_PI);
        t.translate(-m_ghostMiddle.x(), -m_ghostMiddle.y());
    } else {
        t = QTransform::fromTranslate(b.x() - a.x(), b.y() - a.y());
    }
    m_traced[m_ghost] = m_ghostFrom * t;
    refresh();
    emit tracedChanged();
}

void Canvas::putTracedBack()
{
    m_traced.clear();
    refresh();
    emit tracedChanged();
}

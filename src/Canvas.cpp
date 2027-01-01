#include "Canvas.h"

#include "Style.h"
#include "Rig.h"
#include "Theme.h"

#include <QDragEnterEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QUrl>

#include <algorithm>
#include <cmath>

using namespace Asp;

Canvas::Canvas(Document* doc, QWidget* parent) : QWidget(parent), m_doc(doc)
{
    setObjectName("canvas");
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
    setMinimumSize(240, 160);
    setAccessibleName("Picture");
    m_played.setMaxCost(512 * 1024); // KB
    connect(doc, &Document::changed, this, [this] {
        m_played.clear();
        if (m_fit)
            fit();
        const Part* p = m_doc->part();
        if (m_joint >= 0 && (!p || m_joint >= p->bend.points.size()))
            m_joint = -1;
        findWeight();
        refresh();
    });
    connect(doc, &Document::frameChanged, this, &Canvas::refresh);
    connect(doc, &Document::selectionChanged, this, [this] {
        m_joint = -1;
        refresh();
        findWeight();
        emit jointChanged();
    });
    settings.brush[1].kind = Paint::Brush::Pencil;
    settings.brush[1].size = 5;
    settings.brush[2].kind = Paint::Brush::Eraser;
    settings.brush[2].size = 24;
    settings.brush[2].pressureSize = false;
    setTabletTracking(true);
    m_sharpen.setSingleShot(true);
    m_sharpen.setInterval(140);
    connect(&m_sharpen, &QTimer::timeout, this, [this] {
        m_rough = false;
        refresh();
    });
}

void Canvas::refresh()
{
    m_stale = true;
    update();
}

void Canvas::setTool(Tool t)
{
    endDrag(true);
    m_line.clear();
    m_corners = false;
    m_tool = t;
    findWeight();
    updateCursor(mapFromGlobal(QCursor::pos()));
    refresh();
    emit toolChanged();
}

void Canvas::setOnion(bool on, int before, int after)
{
    m_onion = on;
    m_before = before;
    m_after = after;
    refresh();
}

void Canvas::setPlaying(bool on)
{
    endDrag(true);
    m_playing = on;
    m_played.clear();
    refresh();
}

void Canvas::setStyled(bool on)
{
    m_styled = on;
    m_played.clear();
    refresh();
}

QTransform Canvas::view() const
{
    const QSizeF s = m_doc->project().size;
    QTransform t;
    t.translate(width() / 2.0 + m_pan.x(), height() / 2.0 + m_pan.y());
    t.scale(m_zoom, m_zoom);
    t.translate(-s.width() / 2, -s.height() / 2);
    return t;
}

void Canvas::setZoom(double z, QPointF around)
{
    if (around.x() < 0)
        around = rect().center();
    z = std::clamp(z, 0.02, 64.0);
    const QPointF p = view().inverted().map(around);
    m_zoom = z;
    m_pan += around - view().map(p);
    m_fit = false;
    m_played.clear();
    refresh();
    emit zoomChanged();
}

void Canvas::fit()
{
    const QSizeF s = m_doc->project().size;
    const double z = std::clamp(std::min((width() - 24) / s.width(), (height() - 24) / s.height()), 0.02, 64.0);
    m_fit = true;
    m_pan = {};
    if (z == m_zoom)
        return;
    m_zoom = z;
    m_played.clear();
    refresh();
    emit zoomChanged();
}

void Canvas::show(const QRectF& area)
{
    if (area.isEmpty())
        return fit();
    m_zoom = std::clamp(std::min((width() - 60) / area.width(), (height() - 60) / area.height()), 0.02, 64.0);
    const QSizeF s = m_doc->project().size;
    m_pan = -(area.center() - QPointF(s.width() / 2, s.height() / 2)) * m_zoom;
    m_fit = false;
    m_played.clear();
    refresh();
    emit zoomChanged();
}

void Canvas::resizeEvent(QResizeEvent*)
{
    m_played.clear();
    m_stale = true;
    if (m_fit)
        fit();
}

bool Canvas::editable() const
{
    const Part* p = m_doc->part();
    return p && !m_playing && !p->hidden && !p->locked && p->visible(m_doc->frame()) && p->drawing(m_doc->frame()) && (p->kind != Part::Picture || !p->drawing(m_doc->frame())->empty())
        && (m_doc->solo.isEmpty() || m_doc->solo.contains(p->id));
}

QPointF Canvas::local(int i) const
{
    const QRectF r = frameRect();
    static const double x[] = {0, .5, 1, 1, 1, .5, 0, 0}, y[] = {0, 0, 0, .5, 1, 1, 1, .5};
    return {r.x() + r.width() * x[i], r.y() + r.height() * y[i]};
}

QPointF Canvas::handle(int i) const
{
    const QTransform t = m_doc->scene().transform(m_doc->selected(), m_doc->frame()) * view();
    if (i < 8)
        return t.map(local(i));
    if (i == 9)
        return t.map(m_doc->part()->pivot);
    // Above the top edge, or below when the picture hangs over: always away from its middle.
    const QPointF top = t.map(local(1)), mid = (t.map(local(0)) + t.map(local(4))) / 2;
    QLineF out(mid, top);
    if (out.length() < 0.01)
        out = QLineF(mid, mid + QPointF(0, -1));
    out.setLength(out.length() + 28);
    return out.p2();
}

int Canvas::hit(const QPointF& at) const
{
    if (!editable() || m_doc->part()->kind == Part::Bone)
        return -1;
    auto near = [&](int i, double r) { return QLineF(handle(i), at).length() <= r; };
    if (m_tool == Pivot)
        return near(9, 12) ? 9 : -1;
    if (m_tool != Pose)
        return -1;
    if (settings.turn && near(8, 11))
        return 8;
    if (settings.resize) {
        for (int i : {0, 2, 4, 6, 1, 3, 5, 7})
            if (near(i, 9))
                return i;
    }
    return -1;
}

// What sticks out over the edge shows faintly: it can be picked up again, but isn't in the finished picture.
void Canvas::paintScene(QPainter& p, const Scene& s, RenderOptions o) const
{
    const QSize size = m_doc->project().size;
    const QTransform v = view();
    const QRectF page = v.mapRect(QRectF(QPointF(0, 0), QSizeF(size)));
    if (!s.parts.isEmpty()) {
        p.save();
        QPainterPath outside;
        outside.addRect(rect());
        outside.addRect(page);
        p.setClipPath(outside);
        p.setOpacity(0.25);
        p.setTransform(v, true);
        RenderOptions f = o;
        f.background = false;
        f.styled = false;
        f.onionBefore = f.onionAfter = 0;
        drawFrame(p, s, m_doc->frame(), size, f);
        p.restore();
    }
    p.save();
    p.setClipRect(page);
    p.setTransform(v, true);
    drawFrame(p, s, m_doc->frame(), size, o);
    p.restore();
}

void Canvas::paintEvent(QPaintEvent* e)
{
    QPainter p(this);
    const auto& k = Theme::c();
    const Scene& s = m_doc->scene();
    const QSize size = m_doc->project().size;
    const QTransform v = view();
    const QRectF page = v.mapRect(QRectF(QPointF(0, 0), QSizeF(size)));
    auto sheet = [&](const QColor& c) {
        QPixmap pix(this->size() * devicePixelRatioF());
        pix.setDevicePixelRatio(devicePixelRatioF());
        pix.fill(c);
        return pix;
    };

    RenderOptions o;
    o.only = m_doc->solo;
    o.styled = styled() || (m_playing && m_styled);
    o.quick = m_playing || m_rough;
    if (m_playing) {
        const QPixmap* have = m_played.object(m_doc->frame());
        if (have)
            return p.drawPixmap(0, 0, *have);
        QPixmap pix = sheet(k.desk);
        QPainter q(&pix);
        q.setClipRect(page);
        q.setTransform(v, true);
        drawFrame(q, s, m_doc->frame(), size, o);
        q.end();
        p.drawPixmap(0, 0, pix);
        m_played.insert(m_doc->frame(), new QPixmap(pix), int(qint64(pix.width()) * pix.height() * 4 / 1024) + 1);
        return;
    }
    if (m_onion) {
        o.onionBefore = m_before;
        o.onionAfter = m_after;
        o.traced = m_traced;
    }
    if (const Part* part = m_doc->part(); part && (draws(m_tool) || m_tool == Cut || (m_tool == Bend && settings.setUp && part->bend.kind == Asp::Bend::Bones)))
        o.plain = part->id; // drawn on and cut as it is when nothing bends it
    if (m_stroke) {
        const Scene& on = m_start.scenes[0];
        if (m_below.isNull()) {
            o.middle = o.plain = m_part;
            m_below = sheet(k.desk);
            m_above = sheet(Qt::transparent);
            QPainter b(&m_below), a(&m_above);
            o.which = RenderOptions::Below;
            paintScene(b, on, o);
            o.which = RenderOptions::Above;
            paintScene(a, on, o);
        }
        p.drawPixmap(0, 0, m_below);
        p.save();
        paintStroke(p, e->rect());
        p.restore();
        p.drawPixmap(0, 0, m_above);
    } else {
        if (m_stale || m_still.size() != this->size() * devicePixelRatioF()) {
            if (o.styled && Styles::used(s)) {
                if (m_doc->previewing() && !m_rough) {
                    m_rough = o.quick = true;
                }
                if (m_rough)
                    m_sharpen.start();
            }
            m_still = sheet(k.desk);
            QPainter q(&m_still);
            paintScene(q, m_tool == Weights ? tinted() : s, o);
            m_stale = false;
        }
        p.drawPixmap(0, 0, m_still);
    }
    p.setPen(QPen(k.line, 1));
    p.drawRect(page.adjusted(-0.5, -0.5, 0.5, 0.5));

    if (s.parts.isEmpty() && !m_stroke) {
        p.setPen(s.background.lightnessF() > 0.5 ? QColor(0x55, 0x5b, 0x60) : QColor(0xdd, 0xdd, 0xdd));
        p.drawText(page, Qt::AlignCenter | Qt::TextWordWrap, draws(m_tool) ? "Draw here" : "Drop a picture here, choose Import Picture above,\nor take the brush and draw");
    }
    p.setRenderHint(QPainter::Antialiasing);
    drawChosen(p);
    drawBones(p);
    drawHandles(p);
    drawCamera(p);
    drawRig(p);
    if (m_tool == Weights)
        drawWeights(p);
    drawCursor(p);
}

void Canvas::drawHandles(QPainter& p)
{
    if (!editable() || (m_tool != Pose && m_tool != Pivot) || m_doc->part()->kind == Part::Bone)
        return;
    const QColor line("#0b8f9a");
    auto draw = [&](const QPen& pen) {
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(QPolygonF{handle(0), handle(2), handle(4), handle(6)});
        if (m_tool == Pose && settings.turn)
            p.drawLine(handle(1), handle(8));
    };
    draw(QPen(QColor(255, 255, 255, 170), 3.5)); // (visible on any picture)
    draw(QPen(line, 1.5));
    p.setPen(QPen(line, 1.5));
    p.setBrush(Qt::white);
    if (m_tool == Pose) {
        if (settings.resize)
            for (int i = 0; i < 8; ++i)
                p.drawRect(QRectF(handle(i) - QPointF(4, 4), QSizeF(8, 8)));
        if (settings.turn)
            p.drawEllipse(handle(8), 5.5, 5.5);
    }
    const QPointF c = handle(9);
    const double r = m_tool == Pivot ? 9 : 6;
    for (const QPen& pen : {QPen(QColor(255, 255, 255, 190), 4), QPen(line, 1.8)}) {
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, r, r);
        p.drawLine(c - QPointF(r + 4, 0), c + QPointF(r + 4, 0));
        p.drawLine(c - QPointF(0, r + 4), c + QPointF(0, r + 4));
    }
}

void Canvas::updateCursor(const QPointF& at)
{
    if (m_drag == Pan)
        return setCursor(Qt::ClosedHandCursor);
    if (m_tool == Hand)
        return setCursor(Qt::OpenHandCursor);
    if (m_tool == Brush || m_tool == Pencil || m_tool == Eraser)
        return setCursor(settings.brush[m_tool - Brush].size * brushScale() > 7 ? Qt::BlankCursor : Qt::CrossCursor); // (a circle shows its size)
    if (m_tool == Fill || m_tool == Pick || m_tool == Cut || m_tool == Bend || m_tool == Bone)
        return setCursor(Qt::CrossCursor);
    if (m_tool == Trace || m_tool == Camera)
        return setCursor(Qt::SizeAllCursor);
    if (m_tool == Reach || m_tool == Joint || m_tool == Weights)
        return setCursor(Qt::PointingHandCursor);
    if (m_tool == Zoom)
        return setCursor(Qt::CrossCursor);
    const int h = hit(at);
    if (h == 8)
        return setCursor(Qt::PointingHandCursor);
    if (h == 9)
        return setCursor(Qt::SizeAllCursor);
    if (h >= 0) { // the arrow that fits the direction in which this handle pulls
        const QPointF d = handle(h) - (handle(0) + handle(4)) / 2;
        const int a = (int(std::lround(std::atan2(d.y(), d.x()) / (M_PI / 4))) + 8) % 4;
        const Qt::CursorShape shape[] = {Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor};
        return setCursor(shape[a]);
    }
    setCursor(Qt::ArrowCursor);
}

void Canvas::mousePressEvent(QMouseEvent* e)
{
    if (m_drag != None)
        return;
    const QPointF at = e->position();
    m_from = m_mouse = at;
    m_moved = false;
    if (e->button() == Qt::MiddleButton || (e->button() == Qt::LeftButton && m_tool == Hand)) {
        m_drag = Pan;
        m_panFrom = m_pan;
        return updateCursor(at);
    }
    if (m_tool == Zoom && (e->button() == Qt::LeftButton || e->button() == Qt::RightButton)) {
        const bool out = e->button() == Qt::RightButton || (e->modifiers() & Qt::AltModifier);
        return setZoom(m_zoom * (out ? 1 / 1.5 : 1.5), at);
    }
    if (m_playing)
        return;
    if (m_tool == Bend)
        return pressBend(e);
    if (m_tool == Bone || m_tool == Joint)
        return pressBones(e);
    if (e->button() != Qt::LeftButton)
        return;
    if (m_tool == Pick || (draws(m_tool) && (e->modifiers() & Qt::AltModifier)))
        return pickAt(at);
    if (m_tool == Fill)
        return fillAt(at);
    if (m_tool == Brush || m_tool == Pencil || m_tool == Eraser)
        return startStroke(at, 1, false);
    if (m_tool == Cut) {
        const QPointF q = view().inverted().map(at);
        if (m_corners && m_line.size() > 2 && QLineF(view().map(m_line.first()), at).length() < 10)
            return finishCut();
        m_line.append(q);
        m_drag = CutLine;
        return update();
    }
    if (m_tool == Trace) {
        if (grabGhost(at))
            m_drag = MoveGhost;
        return;
    }
    if (m_tool == Reach) {
        startPull(at);
        return;
    }
    if (m_tool == Camera) {
        m_drag = e->modifiers() & Qt::ShiftModifier ? ZoomCamera : e->modifiers() & Qt::ControlModifier ? TurnCamera : MoveCamera;
        m_start = m_doc->project();
        return;
    }
    if (m_tool == Weights)
        return pressWeights(at);
    m_grab = hit(at);
    if (m_grab < 0) {
        if (m_tool == Pose && pressPose(at, e->modifiers()))
            return;
        const QPointF q = view().inverted().map(at);
        const int under = partAt(m_doc->scene(), m_doc->frame(), q, m_doc->solo);
        if (under >= 0)
            m_doc->select(m_doc->scene().parts[under].id);
        else if (m_tool == Pose)
            m_doc->select({});
        if (under < 0 || m_tool != Pose || !settings.move || !editable())
            return;
        const Part* part = m_doc->part();
        // Pinned: it stands on its spot, and dragging finds a new one. (A limb in one picture: only when it is held at its end.)
        const bool own = part->bend.kind == Asp::Bend::Bones && part->bend.points.size() > 1;
        if (part->pose(m_doc->frame()).pin != Asp::Pose::Free && (!own || nearJoint(at) == part->bend.points.size() - 1)) {
            startPull(at);
            return;
        }
        m_drag = settings.joint && !part->parent.isEmpty() ? Turn : Move;
    } else {
        m_drag = m_grab == 9 ? MovePivot : m_grab == 8 ? Turn : Resize;
    }
    begin(m_drag);
}

void Canvas::begin(Drag d)
{
    m_drag = d;
    m_start = m_doc->project();
    m_part = m_doc->part()->id;
}

void Canvas::mouseMoveEvent(QMouseEvent* e)
{
    const QPointF at = e->position();
    if (m_drag == Draw) {
        if (!m_pen)
            moveStroke(at, 1);
        return;
    }
    if (m_tool != Pose && m_tool != Pivot) { // the circle that shows the size of the brush, or the line of the cut
        const QRect was = cursorRect();
        m_mouse = at;
        m_corners ? update() : update(was | cursorRect());
    }
    if (m_drag == None)
        return updateCursor(at);
    if (m_drag == Pan) {
        m_pan = m_panFrom + at - m_from;
        m_fit = false;
        m_played.clear();
        return refresh();
    }
    if (!m_moved && (at - m_from).manhattanLength() < 3)
        return; // a click with a shaky hand changes nothing
    m_moved = true;
    if (m_drag == CutLine) {
        m_line.append(view().inverted().map(at));
        return update();
    }
    if (m_drag == MoveGhost)
        return moveGhost(at, e->modifiers());
    if (m_drag == BendPoint)
        return dragBend(at);
    if (m_drag == Pull)
        return dragPull(at);
    if (m_drag == MoveCamera || m_drag == ZoomCamera || m_drag == TurnCamera)
        return dragCamera(at);
    if (m_drag == NewBone || m_drag == MoveJoint || m_drag == MoveLimit || m_drag == MoveWeight)
        return dragBones(at, e->modifiers());
    dragTo(at, e->modifiers());
}

void Canvas::dragTo(const QPointF& at, Qt::KeyboardModifiers mods)
{
    Project next = m_start;
    Scene& s = next.scenes[0];
    const int i = s.indexOf(m_part), f = m_doc->frame();
    if (i < 0)
        return endDrag(false);
    // Everything in the space the part's position is counted in: that of the part it is attached to.
    const QTransform outer = s.parentTransform(i, f) * view();
    bool ok = false;
    const QTransform in = outer.inverted(&ok);
    if (!ok)
        return;
    const QPointF from = in.map(m_from), to = in.map(at);
    Part& part = s.parts[i];
    const Asp::Pose stands = s.stand(f).pose[i]; // with what helpers add to it
    if (m_drag == MovePivot) {
        const QTransform back = stands.matrix(part.pivot).inverted(&ok);
        if (!ok)
            return;
        QPointF q = back.map(to);
        if (settings.snap || (mods & Qt::ShiftModifier)) {
            const QRectF d = frameRect();
            for (int h = 0; h < 9; ++h) {
                const QPointF spot = h < 8 ? local(h) : d.center();
                if (QLineF(outer.map(stands.matrix(part.pivot).map(spot)), at).length() < 12) {
                    q = spot;
                    break;
                }
            }
        }
        part.movePivot(q);
        part.pivotSet = true;
        return m_doc->preview(next);
    }
    Asp::Pose& p = part.poseForEdit(f);
    const Asp::Pose old = p;
    if (m_drag == Move) {
        QPointF d = to - from;
        if (mods & Qt::ShiftModifier)
            (std::abs(d.x()) > std::abs(d.y()) ? d.ry() : d.rx()) = 0;
        p.pos = old.pos + d;
        if (settings.snap) {
            const QPointF mid = s.parentTransform(i, f).inverted().map(QPointF(next.size.width() / 2.0, next.size.height() / 2.0));
            Asp::Pose moved = stands;
            moved.pos += d;
            const QPointF now = moved.matrix(part.pivot).map(frameRect().center());
            const double reach = 8 / m_zoom;
            if (std::abs(now.x() - mid.x()) < reach)
                p.pos.rx() += mid.x() - now.x();
            if (std::abs(now.y() - mid.y()) < reach)
                p.pos.ry() += mid.y() - now.y();
        }
    } else if (m_drag == Turn) {
        const QPointF c = stands.pos;
        double a = std::atan2(to.y() - c.y(), to.x() - c.x()) - std::atan2(from.y() - c.y(), from.x() - c.x());
        a = std::remainder(a * 180 / M_PI, 360);
        // Past half a turn it goes on in the direction of the hand, so a part can spin around more than once.
        const double shown = m_doc->part()->pose(f).angle - old.angle;
        a += 360 * std::round((shown - a) / 360);
        p.angle = old.angle + a;
        if (mods & Qt::ShiftModifier)
            p.angle = std::round(p.angle / 15) * 15;
        p.angle = part.allowed(p.angle);
    } else if (m_drag == Resize) {
        // The opposite side stays where it is; with Alt the turning point does.
        const QPointF h = local(m_grab), a = mods & Qt::AltModifier ? part.pivot : local((m_grab + 4) % 8);
        const QPointF fixed = stands.matrix(part.pivot).map(a);
        QTransform turn; // turned and slanted, but not resized
        turn.rotate(stands.angle);
        turn.shear(std::tan(stands.slant * M_PI / 180), 0);
        const QTransform back = turn.inverted();
        const QPointF start = stands.matrix(part.pivot).map(h);
        const QPointF was = back.map(start - fixed), now = back.map(start + (to - from) - fixed);
        const bool corner = m_grab % 2 == 0;
        double kx = std::abs(was.x()) > 1e-6 && (corner || m_grab == 3 || m_grab == 7) ? now.x() / was.x() : 1;
        double ky = std::abs(was.y()) > 1e-6 && (corner || m_grab == 1 || m_grab == 5) ? now.y() / was.y() : 1;
        if (corner && settings.keepShape != bool(mods & Qt::ShiftModifier))
            kx = ky = QPointF::dotProduct(now, was) / std::max(1e-9, QPointF::dotProduct(was, was));
        auto sane = [](double was1, double k) {
            const double v = was1 * k;
            return std::abs(v) < 0.005 ? std::copysign(0.005, v) : std::clamp(v, -1000.0, 1000.0);
        };
        p.sx = sane(old.sx, kx);
        p.sy = sane(old.sy, ky);
        Asp::Pose now2 = stands;
        now2.sx = stands.sx * p.sx / old.sx;
        now2.sy = stands.sy * p.sy / old.sy;
        p.pos += fixed - now2.matrix(part.pivot).map(a);
    }
    poseChanged(next, i, f);
}

void Canvas::poseChanged(Project& next, int i, int f, bool finish, const QString& name, const QString& key)
{
    if (m_doc->inRange(f)) {
        const Part& was = (finish ? m_doc->project() : m_start).scenes[0].parts[i];
        const Asp::Pose is = next.scenes[0].parts[i].poseForEdit(f), old = was.pose(f);
        next.scenes[0].parts[i] = was;
        next.scenes[0].parts[i].changeRange(m_doc->rangeFrom(), m_doc->rangeTo(), next.scenes[0].length, old, is);
    }
    finish ? m_doc->apply(next, name, key) : m_doc->preview(next);
}

void Canvas::endDrag(bool keep)
{
    const Drag was = m_drag;
    if (was == Draw)
        return endStroke(keep);
    m_drag = None;
    if (was == CutLine) {
        if (!keep)
            m_line.clear();
        return update();
    }
    if (was == MoveGhost && !keep) {
        m_traced[m_ghost] = m_ghostFrom;
        return refresh();
    }
    if (was == None || was == Pan)
        return;
    if (!m_doc->previewing()) {
        if (!m_click.isEmpty() && keep && !m_moved)
            m_doc->select(m_click);
        m_click.clear();
        return;
    }
    m_click.clear();
    if (!keep)
        return m_doc->cancelPreview();
    const char* names[] = {"", "", "Move", "Turn", "Resize", "Move Turning Point", "", "", "", "Bend", "Pull Limb", "New Bone", "Move Joint", "Limits", "Weights", "Move Camera", "Camera Zoom", "Tilt Camera"};
    Project next = m_doc->project();
    if (settings.rest) { // the pictures hang on the bones as they lie now
        Scene& s = next.scenes[0];
        const int i = s.indexOf(m_part);
        if (was == NewBone || was == MoveJoint)
            Rig::reconnect(&s, std::max(0, Rig::baseOf(s, std::max(0, s.indexOf(m_bone)))), m_doc->frame());
        else if (i >= 0 && was <= MovePivot && s.parts[i].bend.skin())
            Rig::connect(&s, i, Rig::bonesOf(s, i), m_doc->frame());
    }
    m_doc->apply(next, names[was]);
    if (was == NewBone)
        m_doc->select(m_bone);
}

void Canvas::mouseReleaseEvent(QMouseEvent* e)
{
    if (m_pen)
        return;
    if (m_drag == CutLine && e->button() == Qt::LeftButton) {
        m_drag = None;
        // Drawn around in one go, or corner by corner
        if (m_moved && !m_corners)
            return finishCut();
        m_corners = true;
        return update();
    }
    if (e->buttons() == Qt::NoButton)
        endDrag(true);
    updateCursor(e->position());
}

void Canvas::wheelEvent(QWheelEvent* e)
{
    if (m_drag != None && m_drag != Pan)
        return;
    if (e->modifiers() & Qt::ShiftModifier) {
        m_pan += QPointF(e->angleDelta().y() + e->angleDelta().x(), 0) / 2;
        m_fit = false;
        m_played.clear();
        refresh();
    } else {
        setZoom(m_zoom * std::pow(1.0015, e->angleDelta().y()), e->position());
    }
    e->accept();
}

void Canvas::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape && m_drag != None)
        return endDrag(false);
    if (!m_line.isEmpty() && (e->key() == Qt::Key_Escape || e->key() == Qt::Key_Backspace || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)) {
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
            return finishCut();
        if (e->key() == Qt::Key_Escape)
            m_line.clear();
        else
            m_line.removeLast();
        m_corners = !m_line.isEmpty();
        return update();
    }
    if (m_tool == Bend && m_joint >= 0 && (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace))
        return removeJoint();
    QPointF d;
    switch (e->key()) {
    case Qt::Key_Left: d = {-1, 0}; break;
    case Qt::Key_Right: d = {1, 0}; break;
    case Qt::Key_Up: d = {0, -1}; break;
    case Qt::Key_Down: d = {0, 1}; break;
    default: return QWidget::keyPressEvent(e);
    }
    if (m_drag != None)
        return;
    if (e->modifiers() & Qt::ShiftModifier)
        d *= 10;
    if (m_tool == Camera)
        return nudgeCamera(d);
    if (!editable())
        return;
    Project next = m_doc->project();
    const int i = m_doc->selected(), f = m_doc->frame();
    if (next.scenes[0].parts[i].kind == Part::Bone) { // a bone stays on its joint: it turns
        if (settings.rest)
            return;
        Part& b = next.scenes[0].parts[i];
        b.poseForEdit(f).angle = b.allowed(b.poseForEdit(f).angle + d.x() + d.y());
        return poseChanged(next, i, f, true, "Turn", QString("nudge%1/%2").arg(i).arg(f));
    }
    const QTransform in = next.scenes[0].parentTransform(i, f).inverted();
    next.scenes[0].parts[i].poseForEdit(f).pos += in.map(d) - in.map(QPointF(0, 0));
    poseChanged(next, i, f, true, "Move", QString("nudge%1/%2").arg(i).arg(f));
}

void Canvas::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void Canvas::dropEvent(QDropEvent* e)
{
    QStringList files;
    for (const QUrl& u : e->mimeData()->urls())
        if (u.isLocalFile())
            files << u.toLocalFile();
    if (!files.isEmpty())
        emit filesDropped(files);
}

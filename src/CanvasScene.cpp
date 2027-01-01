// The canvas: moving the camera, and showing what was chosen in the Scene panel but can't be dragged.

#include "Canvas.h"

#include "Camera.h"
#include "Rig.h"
#include "Theme.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

using namespace Asp;

void Canvas::dragCamera(const QPointF& at)
{
    Project next = m_start;
    Asp::Camera& c = next.scenes[0].camera;
    const Asp::Camera::Key was = c.at(m_doc->frame());
    Asp::Camera::Key& k = c.keyForEdit(m_doc->frame());
    const QPointF by = at - m_from;
    if (m_drag == ZoomCamera) {
        k.zoom = std::clamp(was.zoom * std::pow(1.006, -by.y()), 0.1, 20.0);
    } else if (m_drag == TurnCamera) {
        k.angle = was.angle - by.x() / 4;
    } else { // the picture goes with the mouse, so the camera goes the other way
        bool ok = false;
        const QTransform in = (c.matrix(was, 1) * view()).inverted(&ok);
        if (ok)
            k.pos = was.pos - (in.map(at) - in.map(m_from));
    }
    m_doc->preview(next);
}

void Canvas::nudgeCamera(const QPointF& by)
{
    Project next = m_doc->project();
    next.scenes[0].camera.keyForEdit(m_doc->frame()).pos += by;
    m_doc->apply(next, "Move Camera", QString("camera-pos/%1").arg(m_doc->frame()));
}

void Canvas::drawCamera(QPainter& p)
{
    if (m_tool != Camera)
        return;
    const QRectF page = view().mapRect(QRectF(QPointF(0, 0), QSizeF(m_doc->project().size)));
    const QColor line("#0b8f9a");
    for (const QPen& pen : {QPen(QColor(255, 255, 255, 170), 4), QPen(line, 2)}) {
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRect(page);
        const double s = 12;
        p.drawLine(page.center() - QPointF(s, 0), page.center() + QPointF(s, 0));
        p.drawLine(page.center() - QPointF(0, s), page.center() + QPointF(0, s));
    }
    const Asp::Camera::Key k = m_doc->scene().camera.at(m_doc->frame());
    const QString text = QString("Camera  %1%").arg(std::lround(k.zoom * 100)) + (std::abs(k.angle) > 0.05 ? QString("  %1%2").arg(k.angle, 0, 'f', 1).arg(QChar(0x00b0)) : QString())
        + (m_doc->scene().camera.hasKey(m_doc->frame()) ? "  \u25c6" : "");
    const QRectF label(page.topLeft() + QPointF(1, 1), QSizeF(p.fontMetrics().horizontalAdvance(text) + 14, p.fontMetrics().height() + 6));
    p.fillRect(label, line);
    p.setPen(Qt::white);
    p.drawText(label, Qt::AlignCenter, text);
}

// A base has no picture of its own, and a locked part has no handles: a dashed line shows which one is meant.
void Canvas::drawChosen(QPainter& p)
{
    const int i = m_doc->selected();
    if (i < 0 || m_playing || m_tool != Pose || (editable() && !Background::is(m_doc->scene().parts[i])))
        return;
    const Scene& s = m_doc->scene();
    if (!s.parts[i].visible(m_doc->frame()))
        return;
    const Stand st = s.stand(m_doc->frame());
    QPolygonF box;
    if (s.parts[i].kind == Part::Picture) {
        if (const Drawing* d = s.parts[i].drawing(m_doc->frame()); d && !d->empty())
            box = (st.to[i] * view()).map(QPolygonF(QRectF(d->rect())));
    } else if (s.parts[i].kind == Part::Base) {
        box = (st.to[i] * view()).map(QPolygonF(Rig::box(s, st, i)));
    }
    if (box.isEmpty())
        return;
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 170), 3));
    p.drawPolygon(box);
    p.setPen(QPen(QColor("#0b8f9a"), 1.5, Qt::DashLine));
    p.drawPolygon(box);
}

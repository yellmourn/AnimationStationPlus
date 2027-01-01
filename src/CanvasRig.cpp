// Bending a part by its grid, pins or bones, and pulling a hand or foot so that the limb follows.

#include "Canvas.h"

#include "Rig.h"
#include "Theme.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

using namespace Asp;

QPointF Canvas::jointAt(int i) const
{
    const Part& p = *m_doc->part();
    const int n = m_doc->selected(), f = m_doc->frame();
    const Stand s = m_doc->scene().stand(f);
    const bool rest = settings.setUp && p.bend.kind == Asp::Bend::Bones;
    return (s.to[n] * view()).map(rest ? p.bend.points[i] : Bending::joints(p.bend, s.pose[n])[i]);
}

void Canvas::setJoint(int i)
{
    m_joint = i;
    update();
    emit jointChanged();
}

int Canvas::nearJoint(const QPointF& at) const
{
    const Part* p = m_doc->part();
    int best = -1;
    double far = 12;
    for (int i = 0; p && i < p->bend.points.size(); ++i)
        if (const double d = QLineF(jointAt(i), at).length(); d < far) {
            far = d;
            best = i;
        }
    return best;
}

void Canvas::removeJoint()
{
    const int i = m_doc->selected();
    if (i < 0 || m_joint < 0 || m_doc->part()->locked || m_doc->part()->bend.kind == Asp::Bend::Grid)
        return;
    Project next = m_doc->project();
    Part& p = next.scenes[0].parts[i];
    const int up = p.bend.kind == Asp::Bend::Bones ? p.bend.parents[m_joint] : -1;
    Bending::removePoint(&p, m_joint);
    m_joint = -1;
    m_doc->apply(next, p.bend.kind == Asp::Bend::Pins ? "Remove Pin" : "Remove Joint");
    setJoint(up);
}

void Canvas::pressBend(QMouseEvent* e)
{
    const QPointF at = e->position();
    const int f = m_doc->frame();
    if (e->button() == Qt::RightButton) {
        if (const int j = nearJoint(at); j >= 0) {
            setJoint(j);
            removeJoint();
        }
        return;
    }
    if (e->button() != Qt::LeftButton)
        return;
    int j = nearJoint(at);
    const QPointF q = view().inverted().map(at);
    if (j < 0) { // another part?
        const int under = partAt(m_doc->scene(), f, q, m_doc->solo);
        const Part* now = m_doc->part();
        const bool adding = now && now->bend.kind != Asp::Bend::None && now->bend.kind != Asp::Bend::Grid && (settings.setUp || now->bend.kind == Asp::Bend::Pins);
        if (under >= 0 && under != m_doc->selected() && !(adding && now->bend.points.size() < 2)) {
            m_doc->select(m_doc->scene().parts[under].id);
            return;
        }
    }
    if (!editable())
        return emit say(m_doc->part() ? "This part is locked, hidden or empty." : "Click the part you want to bend first.");
    const Part& p = *m_doc->part();
    const int i = m_doc->selected();
    if (p.kind != Part::Picture)
        return emit say("Bones don't bend. Choose a picture, or turn this with the Pose tool.");
    if (p.bend.skin())
        return emit say("\"" + p.name + "\" bends with the bones of its character. Turn those with the Pose tool.");
    if (p.bend.kind == Asp::Bend::None)
        return emit say("Choose at the right how to bend it: with a grid, pins or bones.");
    bool ok = false;
    const Stand s = m_doc->scene().stand(f);
    const QPointF in = s.to[i].inverted(&ok).map(q);
    if (!ok)
        return;
    begin(BendPoint);
    if (j >= 0) {
        setJoint(j);
        return;
    }
    if (p.bend.kind == Asp::Bend::Pins || (p.bend.kind == Asp::Bend::Bones && settings.setUp)) {
        // A new pin or joint, which can be dragged right away
        Part& part = m_start.scenes[0].parts[i];
        const bool pin = p.bend.kind == Asp::Bend::Pins;
        if (pin && !drawnAt(*p.drawing(f), p.bend, s.pose[i], in)) {
            m_drag = None;
            return setJoint(-1);
        }
        j = Bending::addPoint(&part, pin ? Bending::unmap(p.bend, s.pose[i], in) : in, m_joint >= 0 ? m_joint : int(p.bend.points.size()) - 1);
        m_doc->apply(m_start, pin ? "Add Pin" : "Add Joint");
        m_start = m_doc->project();
        return setJoint(j);
    }
    if (p.bend.kind == Asp::Bend::Bones) { // anywhere on a bone
        double far = 14;
        for (int k = 1; k < p.bend.points.size(); ++k) {
            const QPointF a = jointAt(p.bend.parents[k]), b = jointAt(k), d = b - a;
            const double len = QPointF::dotProduct(d, d), t = len > 0 ? std::clamp(QPointF::dotProduct(at - a, d) / len, 0.0, 1.0) : 0;
            if (const double away = QLineF(a + d * t, at).length(); away < far) {
                far = away;
                j = k;
            }
        }
        if (j > 0)
            return setJoint(j);
    }
    m_drag = None;
}

void Canvas::dragBend(const QPointF& at)
{
    Project next = m_start;
    Scene& s = next.scenes[0];
    const int i = s.indexOf(m_part), f = m_doc->frame();
    if (i < 0 || m_joint < 0 || m_joint >= s.parts[i].bend.points.size())
        return endDrag(false);
    Part& part = s.parts[i];
    bool ok = false;
    const Stand now = s.stand(f);
    const QTransform in = (now.to[i] * view()).inverted(&ok);
    if (!ok)
        return;
    const QPointF q = in.map(at);
    if (part.bend.kind == Asp::Bend::Bones && settings.setUp) {
        part.bend.points[m_joint] = q;
        return m_doc->preview(next);
    }
    if (part.bend.kind == Asp::Bend::Bones) {
        const int up = part.bend.parents[m_joint];
        if (up < 0)
            return emit say("The first joint stays where it is. Move the part with the Pose tool.");
        const QPointF joint = Bending::joints(part.bend, now.pose[i])[up], a = in.map(m_from) - joint, b = q - joint;
        double turn = std::remainder((std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x())) * 180 / M_PI, 360);
        // More than half a turn goes on in the direction of the hand.
        const double shown = m_doc->scene().parts[i].pose(f).bent(m_joint).x() - now.byHand(i).bent(m_joint).x();
        turn += 360 * std::round((shown - turn) / 360);
        const Asp::Pose hand = now.byHand(i);
        part.poseForEdit(f).bend = hand.bend;
        part.poseForEdit(f).setBent(m_joint, {hand.bent(m_joint).x() + turn, 0});
    } else {
        part.poseForEdit(f).setBent(m_joint, q - part.bend.points[m_joint] - (now.pose[i].bent(m_joint) - now.byHand(i).bent(m_joint)));
    }
    poseChanged(next, i, f);
}

bool Canvas::startPull(const QPointF& at)
{
    const int f = m_doc->frame();
    const Scene& s = m_doc->scene();
    const QPointF q = view().inverted().map(at);
    int i = partAt(s, f, q, m_doc->solo);
    int j = -1;
    if (m_doc->part() && m_doc->part()->bend.kind == Asp::Bend::Bones && !m_doc->part()->bend.skin())
        j = nearJoint(at); // (may lie beside the picture)
    if (j >= 0)
        i = m_doc->selected();
    const Stand now = s.stand(f);
    bool ok = false;
    if (const int b = boneNear(at); b >= 0)
        i = b;
    else if (i >= 0 && (s.parts[i].fixed || s.parts[i].bend.skin()))
        if (const int on = Rig::boneAt(s, i, Bending::unmap(s.parts[i].bend, now.pose[i], now.to[i].inverted(&ok).map(q))); on >= 0)
            i = on;
    if (i < 0)
        return false;
    m_doc->select(s.parts[i].id);
    if (!editable())
        return false;
    const Part& p = s.parts[i];
    if (p.kind == Part::Bone) {
        m_hold = Bending::isHand(s, i) ? p.pivot : p.tip;
        begin(Pull);
        return true;
    }
    const QPointF in = now.to[i].inverted(&ok).map(q);
    if (!ok)
        return false;
    m_hold = Bending::unmap(p.bend, now.pose[i], in);
    if (p.bend.kind == Asp::Bend::Bones && p.bend.points.size() > 1) {
        if (j < 1) { // the end of the bone that was grabbed
            const auto all = Bending::joints(p.bend, now.pose[i]);
            double far = 1e30;
            for (int k = 1; k < all.size(); ++k)
                if (const double d = QLineF(all[k], in).length(); d < far) {
                    far = d;
                    j = k;
                }
        }
        m_joint = j;
        m_hold = p.bend.points[j];
    } else if (p.parent.isEmpty()) {
        emit say("\"" + p.name + "\" isn't attached to anything and has no bones, so it only turns.");
    }
    begin(Pull);
    return true;
}

void Canvas::dragPull(const QPointF& at)
{
    Project next = m_start;
    Scene& s = next.scenes[0];
    const int i = s.indexOf(m_part), f = m_doc->frame();
    if (i < 0)
        return endDrag(false);
    Stand now = s.stand(f);
    const QTransform in = view().inverted();
    Bending::Reach r;
    r.other = settings.other;
    r.keepAngle = settings.keepAngle;
    r.keep = now.to[i];
    if (s.parts[i].bend.kind == Asp::Bend::Bones && s.parts[i].kind == Part::Picture)
        r.joint = m_joint;
    const QPointF held = now.to[i].map(Bending::map(s.parts[i].bend, now.pose[i], m_hold));
    const QPointF target = r.joint > 0 ? in.map(at) : held + in.map(at) - in.map(m_from);
    const bool pinned = now.pose[i].pin != Asp::Pose::Free;
    for (int c : Bending::reach(m_start.scenes[0], &now, i, m_hold, target, r)) {
        Asp::Pose& q = s.parts[c].poseForEdit(f);
        const Asp::Pose hand = now.byHand(c); // (the swing of an arm that walks isn't made by hand)
        q.angle = hand.angle;
        q.bend = hand.bend;
    }
    if (pinned) // it stands on a new spot from here on
        s.parts[i].poseForEdit(f).pin = Asp::Pose::PinHere;
    m_doc->preview(next);
}

void Canvas::drawRig(QPainter& p)
{
    const Part* part = m_doc->part();
    const int f = m_doc->frame();
    const QColor line("#0b8f9a"), hot("#e8a33d");
    auto stroke = [&](const QPointF& a, const QPointF& b, double w = 1.6) {
        p.setPen(QPen(QColor(255, 255, 255, 190), w + 2.2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(a, b);
        p.setPen(QPen(line, w, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(a, b);
    };
    auto dot = [&](const QPointF& a, double r, bool on) {
        p.setPen(QPen(on ? hot : line, 2));
        p.setBrush(Qt::white);
        p.drawEllipse(a, r, r);
    };
    // Feet that stand on their spot
    if (m_tool == Pose || m_tool == Reach) {
        const Stand s = m_doc->scene().stand(f);
        for (int i = 0; i < s.pose.size(); ++i) {
            const Part& q = m_doc->scene().parts[i];
            if (s.pose[i].pin == Asp::Pose::Free || q.hidden)
                continue;
            const QPointF at = (s.to[i] * view()).map(Bending::map(q.bend, s.pose[i], Bending::grip(m_doc->scene(), i)));
            p.drawPixmap(QPointF(at.x() - 9, at.y() - 18), Theme::pixmap("pin", 18, QColor("#e5484d"), devicePixelRatioF()));
        }
        if (m_tool == Reach && part && part->kind == Part::Picture && editable()) { // the limb
            const Scene& sc = m_doc->scene();
            QPointF last = (s.to[m_doc->selected()] * view()).map(part->pivot);
            p.setBrush(Qt::NoBrush);
            QList<QPointF> all{last};
            for (int i = sc.parentOf(m_doc->selected()), n = 0; i >= 0 && n < 2; i = sc.parentOf(i), ++n)
                all.append((s.to[i] * view()).map(sc.parts[i].pivot));
            for (int i = 1; i < all.size(); ++i)
                stroke(all[i - 1], all[i]);
            for (const QPointF& q : std::as_const(all))
                dot(q, 4.5, false);
        }
    }
    if ((m_tool != Bend && m_tool != Reach) || !part || !editable() || part->bend.kind == Asp::Bend::None || part->bend.skin())
        return;
    const auto& b = part->bend;
    if (m_tool == Reach && b.kind != Asp::Bend::Bones)
        return;
    p.setBrush(Qt::NoBrush);
    if (b.kind == Asp::Bend::Grid) {
        const Stand s = m_doc->scene().stand(f);
        const int n = m_doc->selected();
        const QTransform to = s.to[n] * view();
        auto curve = [&](const QPointF& a, const QPointF& z) {
            QPolygonF l;
            for (int i = 0; i <= 12; ++i)
                l.append(to.map(Bending::map(b, s.pose[n], a + (z - a) * i / 12)));
            p.setPen(QPen(QColor(255, 255, 255, 150), 3));
            p.drawPolyline(l);
            p.setPen(QPen(line, 1.2));
            p.drawPolyline(l);
        };
        for (int j = 0; j < b.rows; ++j)
            for (int i = 0; i < b.cols; ++i) {
                const QPointF a = b.points[j * b.cols + i];
                if (i + 1 < b.cols)
                    curve(a, b.points[j * b.cols + i + 1]);
                if (j + 1 < b.rows)
                    curve(a, b.points[(j + 1) * b.cols + i]);
            }
    }
    if (b.kind == Asp::Bend::Bones)
        for (int i = 1; i < b.points.size(); ++i)
            stroke(jointAt(b.parents[i]), jointAt(i), i == m_joint ? 3 : 2);
    for (int i = 0; i < b.points.size(); ++i)
        dot(jointAt(i), b.kind == Asp::Bend::Grid ? 4 : 5.5, i == m_joint);
}

bool Canvas::event(QEvent* e)
{
    // Keys that belong to what is being done here, before the menu gets them
    if (e->type() == QEvent::ShortcutOverride) {
        const int key = static_cast<QKeyEvent*>(e)->key();
        if ((m_tool == Bend && m_joint >= 0 && key == Qt::Key_Delete) || (!m_line.isEmpty() && (key == Qt::Key_Escape || key == Qt::Key_Return))) {
            e->accept();
            return true;
        }
    }
    return QWidget::event(e);
}

// The bones of a character in the picture: showing and moving them, and (in the character creator) making them, their limits and weights.

#include "Canvas.h"

#include "Camera.h"
#include "Character.h"
#include "Rig.h"
#include "Theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

using namespace Asp;

namespace {
const QColor kLine("#0b8f9a"), kHot("#e8a33d");
double distance(const QPointF& p, const QLineF& l, double* where = nullptr)
{
    const QPointF d = l.p2() - l.p1(), v = p - l.p1();
    const double n = QPointF::dotProduct(d, d), t = n > 0 ? std::clamp(QPointF::dotProduct(v, d) / n, 0.0, 1.0) : 0;
    if (where)
        *where = t;
    return std::hypot(v.x() - d.x() * t, v.y() - d.y() * t);
}
double scaleOf(const QTransform& t) { return std::sqrt(std::abs(t.determinant())); }
} // namespace

QRectF Canvas::frameRect() const
{
    const Part& p = *m_doc->part();
    if (p.kind == Part::Picture)
        return p.drawing(m_doc->frame())->rect();
    return Rig::box(m_doc->scene(), m_doc->scene().stand(m_doc->frame()), m_doc->selected());
}

QLineF Canvas::boneLine(int i) const { return view().map(Rig::line(m_doc->scene(), m_doc->scene().stand(m_doc->frame()), i)); }

QPointF Canvas::baseMark(int i) const { return (m_doc->scene().stand(m_doc->frame()).to[i] * view()).map(m_doc->scene().parts[i].pivot); }

int Canvas::boneNear(const QPointF& at, bool* tip) const
{
    if (!settings.bones)
        return -1;
    const Scene& s = m_doc->scene();
    const int f = m_doc->frame();
    const Stand st = s.stand(f);
    const QTransform v = view();
    int best = -1;
    double far = 1e30;
    for (int i = 0; i < s.parts.size(); ++i) {
        const Part& p = s.parts[i];
        if (p.kind != Part::Bone || p.hidden || p.locked || !p.visible(f) || (!m_doc->solo.isEmpty() && !m_doc->solo.contains(p.id)))
            continue;
        const QLineF l = v.map(Rig::line(s, st, i));
        // The end counts first, then the bone itself. The one that is selected already wins when two are as near.
        const double end = QLineF(at, l.p2()).length(), body = distance(at, l);
        // (a hand that is small on the screen still has a middle to drag it by)
        const double dot = settings.rest ? 9 : std::clamp(l.length() * 0.3, 3.0, 9.0);
        const double d = (end < dot ? end - 100 : body < 7 ? body : 1e30) - (i == m_doc->selected() ? 3 : 0);
        if (d < far && d < 100) {
            far = d;
            best = i;
            if (tip)
                *tip = end < dot;
        }
    }
    return best;
}

bool Canvas::pressPose(const QPointF& at, Qt::KeyboardModifiers mods)
{
    const Scene& s = m_doc->scene();
    const int f = m_doc->frame(), now = m_doc->selected();
    const Stand st = s.stand(f);
    const QPointF q = view().inverted().map(at);
    if (settings.bones)
        for (int i = 0; i < s.parts.size(); ++i) // the ring at the feet
            if (s.parts[i].kind == Part::Base && !s.parts[i].hidden && !s.parts[i].locked && !Background::is(s.parts[i]) && QLineF(baseMark(i), at).length() < 12) {
                m_doc->select(s.parts[i].id);
                if (editable() && settings.move)
                    begin(Move);
                return true;
            }
    bool tip = false;
    int b = boneNear(at, &tip);
    if (b < 0) {
        const int under = partAt(s, f, q, m_doc->solo);
        if (under < 0 || settings.rest)
            return false;
        if (now >= 0 && s.parts[now].kind == Part::Base && s.family(now).contains(under)) { // all of it is selected, so all of it goes along
            if (editable() && settings.move) {
                begin(Move);
                const Part& p = s.parts[under];
                const int on = Rig::boneAt(s, under, Bending::unmap(p.bend, st.pose[under], st.to[under].inverted().map(q)));
                m_click = on >= 0 && (p.fixed || p.bend.skin()) ? s.parts[on].id : p.id;
            }
            return true;
        }
        const Part& p = s.parts[under];
        if (!p.bend.skin() && (!p.fixed || under == now))
            return false; // (chosen in the list: then the picture itself is moved)
        b = Rig::boneAt(s, under, Bending::unmap(p.bend, st.pose[under], st.to[under].inverted().map(q)));
        if (b < 0)
            return false;
    }
    if (tip && !settings.rest) // the wrist is the end of the forearm, but it is the hand that one wants to drag
        for (int k = 0; k < s.parts.size(); ++k)
            if (s.parts[k].parent == s.parts[b].id && Rig::joined(s, k) && Bending::isHand(s, k) && !s.parts[k].hidden && !s.parts[k].locked) {
                b = k;
                tip = false;
                break;
            }
    m_doc->select(s.parts[b].id);
    if (settings.rest)
        return true;
    if (!editable()) {
        emit say("\"" + m_doc->part()->name + "\" is locked or hidden.");
        return true;
    }
    const Scene& sc = m_doc->scene();
    const bool hand = Bending::isHand(sc, b), limb = !Bending::givesWay(sc, b).isEmpty();
    bool pull = tip ? limb && !hand : hand;
    if ((mods & Qt::AltModifier) && limb)
        pull = !pull;
    if (pull || st.pose[b].pin != Asp::Pose::Free) {
        m_hold = hand ? sc.parts[b].pivot : sc.parts[b].tip;
        begin(Pull);
        return true;
    }
    const int up = sc.parentOf(b);
    const bool free = !tip && (up < 0 || sc.parts[up].kind != Part::Bone);
    if (free ? settings.move : settings.turn)
        begin(free ? Move : Turn);
    return true;
}

// ---------------------------------------------------------------------------------------------- making and moving bones

void Canvas::pressBones(QMouseEvent* e)
{
    const QPointF at = e->position();
    bool tip = false;
    const int b = boneNear(at, &tip);
    const Scene& s = m_doc->scene();
    if (e->button() == Qt::RightButton) {
        if (b >= 0) {
            Project next = m_doc->project();
            const int up = s.parentOf(b);
            const QString to = up >= 0 ? s.parts[up].id : QString();
            next.scenes[0].removePart(b);
            m_doc->apply(next, "Delete Bone");
            m_doc->select(to);
        }
        return;
    }
    if (e->button() != Qt::LeftButton || m_playing)
        return;
    const int now = m_doc->selected();
    if (m_tool == Joint) {
        if (now >= 0 && s.parts[now].kind == Part::Bone && s.parts[now].limited)
            for (int k = 0; k < 2; ++k)
                if (QLineF(limitMark(k), at).length() < 9) {
                    begin(MoveLimit);
                    m_side = k;
                    return;
                }
        if (b >= 0 && tip) {
            m_doc->select(s.parts[b].id);
            m_bone = s.parts[b].id;
            m_tip = true;
            return begin(MoveJoint);
        }
        for (int i = 0; i < s.parts.size(); ++i) // the start of a bone that doesn't grow from the tip of another one
            if (s.parts[i].kind == Part::Bone && !s.parts[i].hidden && !s.parts[i].locked && QLineF(boneLine(i).p1(), at).length() < 10) {
                m_doc->select(s.parts[i].id);
                m_bone = s.parts[i].id;
                m_tip = false;
                return begin(MoveJoint);
            }
        if (b >= 0)
            m_doc->select(s.parts[b].id);
        return;
    }
    // A new one: from the tip of another bone, or from the one that is selected
    m_bone.clear();
    m_boneFrom = view().inverted().map(at);
    int from = -1;
    if (b >= 0 && tip) {
        from = b;
        m_boneFrom = view().inverted().map(boneLine(b).p2());
    } else if (now >= 0 && s.parts[now].kind != Part::Picture) {
        from = now;
    } else {
        for (int i = 0; i < s.parts.size() && from < 0; ++i)
            if (s.parts[i].kind == Part::Base)
                from = i;
    }
    if (from < 0)
        return emit say("Bones belong to a character. Open the Character Creator to make one.");
    m_doc->select(s.parts[from].id);
    begin(NewBone);
    m_click = b >= 0 && !tip ? s.parts[b].id : s.parts[from].id; // only clicked
}

void Canvas::dragBones(const QPointF& at, Qt::KeyboardModifiers mods)
{
    Project next = m_start;
    Scene& s = next.scenes[0];
    const int f = m_doc->frame();
    const QPointF q = view().inverted().map(at);
    if (m_drag == MoveWeight) {
        const int i = s.indexOf(m_skin);
        if (i < 0 || m_weight < 0 || m_weight >= s.parts[i].bend.around.size())
            return endDrag(false);
        const int b = s.indexOf(s.parts[i].bend.drivers[m_weight]);
        const QLineF l = boneLine(b);
        const QTransform to = s.stand(f).to[i] * view();
        QPointF n(-l.dy(), l.dx());
        n /= std::max(1e-9, l.length());
        if (m_side < 2)
            n = -n;
        if (to.determinant() < 0)
            n = -n;
        const QPointF foot = m_side % 2 ? l.p2() : l.p1();
        const double wide = std::max(1.0, QPointF::dotProduct(at - foot, n) / scaleOf(to));
        Envelope& e = s.parts[i].bend.around[m_weight];
        (m_side < 2 ? e.left : e.right)[m_side % 2] = wide;
        if (settings.evenly)
            (m_side < 2 ? e.right : e.left)[m_side % 2] = wide;
        return m_doc->preview(next);
    }
    if (m_drag == NewBone) {
        const int from = s.indexOf(m_part);
        if (from < 0)
            return endDrag(false);
        if (QLineF(m_boneFrom, q).length() * m_zoom < 4)
            return;
        int n = 1;
        for (const Part& p : std::as_const(s.parts))
            n += p.kind == Part::Bone;
        const int i = Rig::addBone(&s, from, m_boneFrom, q, f, QString("Bone %1").arg(n));
        m_bone = s.parts[i].id;
        return m_doc->preview(next);
    }
    const int i = s.indexOf(m_drag == MoveLimit ? m_part : m_bone);
    if (i < 0)
        return endDrag(false);
    if (m_drag == MoveLimit) {
        Part& p = s.parts[i];
        const Stand st = s.stand(f);
        const QPointF in = st.outer[i].inverted().map(q) - st.pose[i].pos;
        const double along = std::atan2(p.tip.y() - p.pivot.y(), p.tip.x() - p.pivot.x()) * 180 / M_PI;
        const double a = std::atan2(in.y(), in.x()) * 180 / M_PI - along - p.restAngle(), was = m_side ? p.most : p.least;
        const double v = std::round(was + std::remainder(a - was, 360));
        if (m_side)
            p.most = std::clamp(v, std::max(0.0, p.least), 180.0);
        else
            p.least = std::clamp(v, -180.0, std::min(0.0, p.most));
        return m_doc->preview(next);
    }
    const QLineF was = Rig::line(s, s.stand(f), i);
    const double turned = m_tip ? QLineF(was.p1(), q).angle() - was.angle() : 0;
    const QPointF by = q - (m_tip ? was.p2() : was.p1());
    const bool all = mods & Qt::ControlModifier;
    // A hand or a foot at the end goes along as it is instead of getting longer; with Ctrl everything below does.
    QList<std::pair<QString, QLineF>> along;
    QStringList roots;
    for (int c = 0; c < s.parts.size(); ++c)
        if (s.parts[c].parent == m_bone && s.parts[c].kind == Part::Bone && (all || (m_tip && Rig::joined(s, c))))
            roots << s.parts[c].id;
    const Stand st = s.stand(f);
    for (const QString& id : std::as_const(roots)) {
        QList<int> below;
        for (int k : s.family(s.indexOf(id)))
            if (s.parts[k].kind == Part::Bone)
                below << k;
        if (all || below.size() == 1)
            for (int k : std::as_const(below))
{
                QLineF l = Rig::line(s, st, k).translated(by);
                if (!all && QLineF(was.p1(), q).length() * m_zoom > 4)
                    l.setAngle(l.angle() + turned);
                along.append({s.parts[k].id, l});
            }
    }
    Rig::setBone(&s, i, f, m_tip ? was.p1() : q, m_tip ? q : all ? was.p2() + by : was.p2());
    for (const auto& [id, l] : std::as_const(along))
        Rig::setBone(&s, s.indexOf(id), f, l.p1(), l.p2());
    m_doc->preview(next);
}

QPointF Canvas::limitMark(int which) const
{
    const Part& p = *m_doc->part();
    const int i = m_doc->selected();
    const Stand st = m_doc->scene().stand(m_doc->frame());
    const double len = std::hypot(p.tip.x() - p.pivot.x(), p.tip.y() - p.pivot.y());
    const double r = std::min(len * 0.7, 60 / std::max(1e-6, scaleOf(st.outer[i]) * m_zoom));
    const double a = std::atan2(p.tip.y() - p.pivot.y(), p.tip.x() - p.pivot.x()) + (p.restAngle() + (which ? p.most : p.least)) * M_PI / 180;
    return (st.outer[i] * view()).map(st.pose[i].pos + QPointF(std::cos(a), std::sin(a)) * r);
}

// ------------------------------------------------------------------------------------------------------------ weights

int Canvas::weightPicture() const
{
    const int i = m_skin.isEmpty() ? -1 : m_doc->scene().indexOf(m_skin);
    return i >= 0 && m_doc->scene().parts[i].bend.skin() ? i : -1;
}

void Canvas::findWeight()
{
    const QString skin = m_skin;
    const int weight = m_weight;
    const Scene& s = m_doc->scene();
    const Part* p = m_doc->part();
    if (p && p->bend.skin()) {
        if (m_skin != p->id)
            m_weight = -1;
        m_skin = p->id;
    } else if (p && p->kind == Part::Bone) {
        const int now = weightPicture();
        int on = now >= 0 && s.parts[now].bend.drivers.contains(p->id) ? now : -1;
        for (int i = 0; i < s.parts.size() && on < 0; ++i)
            if (s.parts[i].bend.drivers.contains(p->id))
                on = i;
        m_skin = on >= 0 ? s.parts[on].id : QString();
        m_weight = on >= 0 ? int(s.parts[on].bend.drivers.indexOf(p->id)) : -1;
    }
    const int i = weightPicture();
    if (i < 0) {
        m_skin.clear();
        m_weight = -1;
    } else if (const auto& d = s.parts[i].bend.drivers; m_weight < 0 || m_weight >= d.size() || d[m_weight].isEmpty()) {
        m_weight = -1;
        for (int k = int(d.size()) - 1; k >= 0 && m_weight < 0; --k) // (the last one moves the least, which is easy to see)
            if (!d[k].isEmpty())
                m_weight = k;
    }
    if (skin != m_skin || weight != m_weight)
        emit weightChanged();
}

void Canvas::setWeightBone(const QString& bone)
{
    const int i = weightPicture();
    const int k = i < 0 ? -1 : int(m_doc->scene().parts[i].bend.drivers.indexOf(bone));
    if (k < 0 || k == m_weight)
        return;
    m_weight = k;
    refresh();
    emit weightChanged();
}

QPointF Canvas::weightMark(int side) const
{
    const Scene& s = m_doc->scene();
    const Part& p = s.parts[weightPicture()];
    const int b = s.indexOf(p.bend.drivers[m_weight]);
    const QLineF l = boneLine(b);
    const QTransform to = s.stand(m_doc->frame()).to[weightPicture()] * view();
    const Envelope e = p.bend.around.value(m_weight);
    QPointF n(-l.dy(), l.dx());
    n *= (side < 2 ? -1 : 1) * (to.determinant() < 0 ? -1 : 1) * scaleOf(to) / std::max(1e-9, l.length());
    return (side % 2 ? l.p2() : l.p1()) + n * (side < 2 ? e.left : e.right)[side % 2];
}

void Canvas::pressWeights(const QPointF& at)
{
    const Scene& s = m_doc->scene();
    if (const int i = weightPicture(); i >= 0 && m_weight >= 0) {
        int best = -1;
        double far = 11;
        for (int k = 0; k < 4; ++k)
            if (const double d = QLineF(weightMark(k), at).length(); d < far) {
                far = d;
                best = k;
            }
        if (best >= 0) {
            m_start = m_doc->project();
            m_part = m_skin;
            m_side = best;
            m_drag = MoveWeight;
            return;
        }
        // Another of its bones
        int bone = -1;
        far = 12;
        for (const QString& id : s.parts[i].bend.drivers)
            if (const int b = id.isEmpty() ? -1 : s.indexOf(id); b >= 0)
                if (const double d = distance(at, boneLine(b)); d < far) {
                    far = d;
                    bone = b;
                }
        if (bone >= 0)
            return setWeightBone(s.parts[bone].id);
    }
    const int under = partAt(s, m_doc->frame(), view().inverted().map(at), m_doc->solo);
    if (under < 0)
        return;
    m_doc->select(s.parts[under].id);
    if (!m_doc->part()->bend.skin())
        emit say("All of \"" + m_doc->part()->name + "\" goes along with one bone. Tick more bones at the right, and it bends with them.");
}

Scene Canvas::tinted() const
{
    Scene s = m_doc->scene();
    const int i = weightPicture();
    if (i < 0 || m_weight < 0)
        return s;
    Part& part = s.parts[i];
    const Asp::Bend& b = part.bend;
    const Drawing& d = *part.drawing(m_doc->frame());
    QString key = d.id + QString("/%1/%2").arg(m_weight).arg(b.stiff);
    for (const QPointF& q : b.points)
        key += QString("/%1,%2").arg(q.x()).arg(q.y());
    for (const Envelope& e : b.around)
        key += QString("/%1,%2,%3,%4,%5").arg(e.left[0]).arg(e.left[1]).arg(e.right[0]).arg(e.right[1]).arg(e.only);
    if (key != m_tintKey) {
        m_tintKey = key;
        const double step = std::max(1.0, std::max(d.image.width(), d.image.height()) / 110.0);
        const auto ways = Bending::ways(d, b);
        QImage map(std::max(2, int(std::ceil(d.image.width() / step))), std::max(2, int(std::ceil(d.image.height() / step))), QImage::Format_ARGB32_Premultiplied);
        static const QGradientStops stops{{0, QColor(70, 92, 140)}, {0.02, QColor(64, 120, 190)}, {0.35, QColor(70, 180, 140)}, {0.65, QColor(240, 200, 60)}, {1, QColor(228, 70, 50)}};
        for (int y = 0; y < map.height(); ++y)
            for (int x = 0; x < map.width(); ++x) {
                const QPointF at = QPointF((x + 0.5) * d.image.width() / map.width(), (y + 0.5) * d.image.height() / map.height()) + d.at;
                const double w = std::clamp(Bending::shares(b, at, ways.get()).value(m_weight), 0.0, 1.0);
                int k = 1;
                while (k + 1 < stops.size() && stops[k].first < w)
                    ++k;
                const double t = (w - stops[k - 1].first) / (stops[k].first - stops[k - 1].first);
                const QColor &a = stops[k - 1].second, &z = stops[k].second;
                map.setPixelColor(x, y, QColor(int(a.red() + (z.red() - a.red()) * t), int(a.green() + (z.green() - a.green()) * t), int(a.blue() + (z.blue() - a.blue()) * t)));
            }
        QImage image = d.image;
        QPainter p(&image);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
        p.setOpacity(0.72);
        p.drawImage(QRectF(image.rect()), map);
        p.end();
        m_tint = Drawing::fromImage(d.name, image, d.id + "-weights", d.at);
    }
    part.drawings[part.drawingIndex(m_doc->frame())] = m_tint;
    for (int k = 0; k < s.parts.size(); ++k) // the others step back
        if (k != i)
            for (Asp::Pose& q : s.parts[k].poses)
                q.opacity *= 0.35;
    return s;
}

void Canvas::drawWeights(QPainter& p)
{
    const int i = weightPicture();
    if (i < 0 || m_weight < 0)
        return;
    const int b = m_doc->scene().indexOf(m_doc->scene().parts[i].bend.drivers[m_weight]);
    if (b < 0)
        return;
    const QLineF l = boneLine(b);
    const QPointF m[] = {weightMark(0), weightMark(1), weightMark(2), weightMark(3)};
    // Round at both ends, and as wide there as on the sides
    QPainterPath shape;
    auto end = [&](const QPointF& c, const QPointF& from, const QPointF& to, const QPointF& out) {
        for (int k = 0; k <= 16; ++k) {
            const double a = M_PI * k / 16, r1 = QLineF(c, from).length(), r2 = QLineF(c, to).length(), r = r1 + (r2 - r1) * k / 16.0;
            const QPointF u = (from - c) / std::max(1e-6, r1), q = c + (u * std::cos(a) + out * std::sin(a)) * r;
            shape.elementCount() ? shape.lineTo(q) : shape.moveTo(q);
        }
    };
    const QPointF along = (l.p2() - l.p1()) / std::max(1e-6, l.length());
    end(l.p2(), m[1], m[3], along);
    end(l.p1(), m[2], m[0], -along);
    shape.closeSubpath();
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 200), 3.6));
    p.drawPath(shape);
    p.setPen(QPen(QColor("#c22f2f"), 1.8, Qt::DashLine));
    p.drawPath(shape);
    for (const QPointF& q : m) {
        p.setPen(QPen(QColor("#c22f2f"), 2));
        p.setBrush(Qt::white);
        p.drawEllipse(q, 5.5, 5.5);
    }
}

// ------------------------------------------------------------------------------------------------------------ showing

void Canvas::drawBones(QPainter& p)
{
    if (!settings.bones || m_playing || draws(m_tool) || m_tool == Trace || m_tool == Pick)
        return;
    const Scene& s = m_doc->scene();
    const int f = m_doc->frame(), now = m_doc->selected();
    const Stand st = s.stand(f);
    const QTransform v = view();
    const bool editing = m_tool == Bone || m_tool == Joint;
    const int family = now >= 0 ? Rig::baseOf(s, now) : -1;
    const QList<int> mine = family >= 0 ? s.family(family) : QList<int>();
    const int weights = m_tool == Weights ? weightPicture() : -1;
    // How far the selected one turns
    if (now >= 0 && s.parts[now].kind == Part::Bone && s.parts[now].limited && (m_tool == Pose || m_tool == Reach || editing)) {
        const Part& b = s.parts[now];
        const QTransform to = st.outer[now] * v;
        const QPointF c = to.map(st.pose[now].pos), from = limitMark(0);
        const double len = QLineF(c, from).length() / std::max(1e-9, scaleOf(to)), along = std::atan2(b.tip.y() - b.pivot.y(), b.tip.x() - b.pivot.x());
        QPolygonF pie{c};
        for (int k = 0; k <= 48; ++k) {
            const double a = along + (b.restAngle() + b.least + (b.most - b.least) * k / 48) * M_PI / 180;
            pie.append(to.map(st.pose[now].pos + QPointF(std::cos(a), std::sin(a)) * len));
        }
        QColor soft = kHot;
        soft.setAlphaF(0.22f);
        p.setPen(QPen(kHot, 1.4));
        p.setBrush(soft);
        p.drawPolygon(pie);
        if (m_tool == Joint)
            for (int k : {0, 1}) {
                p.setPen(QPen(kHot, 2));
                p.setBrush(Qt::white);
                p.drawEllipse(limitMark(k), 5, 5);
            }
    }
    for (int i = int(s.parts.size()) - 1; i >= -1; --i) { // the selected one last, so it lies on top
        const int k = i < 0 ? now : i;
        if (k < 0 || (i >= 0 && i == now))
            continue;
        const Part& b = s.parts[k];
        if (b.kind == Part::Picture || Background::is(b) || b.hidden || !b.visible(f) || (!m_doc->solo.isEmpty() && !m_doc->solo.contains(b.id)))
            continue;
        const bool on = k == now || (weights >= 0 && s.parts[weights].bend.drivers.value(m_weight) == b.id);
        p.setOpacity(b.locked ? 0.35 : family < 0 || mine.contains(k) ? 1 : 0.55);
        if (b.kind == Part::Base) {
            const QPointF c = (st.to[k] * v).map(b.pivot);
            for (const QPen& pen : {QPen(QColor(255, 255, 255, 200), 4.5), QPen(on ? kHot : kLine, 2)}) {
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(c, 13, 5.5);
                p.drawLine(c - QPointF(5, 0), c + QPointF(5, 0));
                p.drawLine(c - QPointF(0, 3), c + QPointF(0, 3));
            }
            p.setOpacity(1);
            continue;
        }
        const QLineF l = v.map(Rig::line(s, st, k));
        const double len = std::max(0.01, l.length()), wide = std::clamp(len * 0.11, 2.5, 8.5);
        const QPointF d = (l.p2() - l.p1()) / len, n(-d.y(), d.x()), belly = l.p1() + d * std::min(len * 0.22, 18.0);
        const QPolygonF shape{l.p1(), belly + n * wide, l.p2(), belly - n * wide};
        QColor fill = on ? kHot : b.color.isValid() ? b.color : kLine;
        fill.setAlphaF(weights >= 0 && !on ? 0.35f : 0.82f);
        p.setPen(QPen(QColor(255, 255, 255, 170), 3.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(shape);
        p.setPen(QPen(on ? QColor("#8a5510") : QColor("#22343a"), 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(fill);
        p.drawPolygon(shape);
        p.setBrush(on ? kHot : fill.lighter(120));
        p.drawEllipse(l.p1(), 3.6, 3.6);
        p.setBrush(Qt::white);
        p.drawEllipse(l.p2(), editing ? 4.6 : 3.4, editing ? 4.6 : 3.4);
        p.setOpacity(1);
    }
}

#include "Camera.h"

#include <algorithm>
#include <cmath>

#include <QSet>

namespace Asp {

double Depth::speed(double d) { return d >= kFar / 10 ? 0 : std::min(kFastest, kNear / std::max(1.0, kNear + d)); }
double Depth::distance(double s) { return s < 0.0005 ? kFar : kNear / std::min(s, kFastest) - kNear; }

Camera::Key Camera::at(int f) const
{
    if (keys.isEmpty())
        return {};
    int i = 0;
    while (i + 1 < keys.size() && keys[i + 1].frame <= f)
        ++i;
    const Key& a = keys[i];
    Key k = a;
    k.frame = f;
    if (a.move == Pose::Hold || i + 1 == keys.size() || f <= a.frame)
        return k;
    const Key& b = keys[i + 1];
    double t = double(f - a.frame) / (b.frame - a.frame);
    t = a.move == Pose::EaseIn ? t * t : a.move == Pose::EaseOut ? 1 - (1 - t) * (1 - t) : a.move == Pose::EaseBoth ? t * t * (3 - 2 * t) : t;
    k.zoom = a.zoom * std::pow(b.zoom / a.zoom, t); // (looks even all the way)
    k.angle = a.angle + (b.angle - a.angle) * t;
    // What it zooms in on stays on a straight way while it gets larger
    const double along = std::abs(a.zoom - b.zoom) < 1e-9 ? t : (1 / a.zoom - 1 / k.zoom) / (1 / a.zoom - 1 / b.zoom);
    k.pos = a.pos + (b.pos - a.pos) * along;
    return k;
}

bool Camera::hasKey(int f) const
{
    return std::any_of(keys.begin(), keys.end(), [f](const Key& k) { return k.frame == f; });
}

Camera::Key& Camera::keyForEdit(int f)
{
    int i = 0;
    while (i < keys.size() && keys[i].frame < f)
        ++i;
    if (i == keys.size() || keys[i].frame != f) {
        Key k = at(f);
        k.frame = f;
        k.move = i > 0 ? keys[i - 1].move : Pose::EaseBoth;
        if (keys.isEmpty() && f > 1) { // it starts from where it was until now
            keys.append(Key());
            i = 1;
        }
        keys.insert(i, k);
    }
    return keys[i];
}

bool Camera::removeKey(int f) { return keys.removeIf([f](const Key& k) { return k.frame == f; }) > 0; }

QTransform Camera::matrix(const Key& k, double speed, double* seen) const
{
    // Going in by a zoom of 2 = half the way to what stands at distance 0. What is twice as near is reached by then.
    const double left = deep ? 1 - speed * (1 - 1 / k.zoom) : 1;
    if (seen)
        *seen = deep ? std::clamp((left - 0.08) / 0.12, 0.0, 1.0) : 1; // fades before it fills the whole picture
    const double scale = deep ? 1 / std::max(0.08, left) : k.zoom;
    QTransform t;
    t.translate(middle.x(), middle.y());
    t.rotate(-k.angle);
    t.scale(scale, scale);
    t.translate(-middle.x() - k.pos.x() * speed, -middle.y() - k.pos.y() * speed);
    return t;
}

bool Scene::moving() const
{
    return std::any_of(camera.keys.begin(), camera.keys.end(), [](const Camera::Key& k) { return k.pos != QPointF() || k.zoom != 1 || k.angle != 0; })
        || std::any_of(parts.begin(), parts.end(), [](const Part& p) { return p.drift != QPointF(); });
}

double Scene::distance(int i) const
{
    double d = 0;
    for (int guard = 0; i >= 0 && guard < 256; ++guard, i = parentOf(i))
        d += parts[i].distance;
    return d;
}

void Scene::setDistance(int i, double whole)
{
    const int up = parentOf(i);
    parts[i].distance = whole - (up < 0 ? 0 : distance(up));
}

void Scene::look(Stand* s, int frame) const
{
    const int n = int(parts.size());
    const Camera::Key k = camera.at(frame);
    QHash<QString, int> index;
    for (int i = 0; i < n; ++i)
        index.insert(parts[i].id, i);
    QList<QTransform> cam(n);
    for (int i = 0; i < n; ++i) {
        double d = 0, seen = 1;
        QPointF gone;
        for (int j = i, guard = 0; j >= 0 && guard < 256; ++guard) {
            const Part& p = parts[j];
            d += p.distance;
            QPointF by = p.drift * (frame - 1);
            const Drawing* picture = p.repeat != Part::Once && by != QPointF() && s->pose[j].drawing < p.drawings.size() ? p.drawings.value(s->pose[j].drawing).get() : nullptr;
            if (picture) { // one picture further looks the same: it stays near the frame
                const double w = picture->image.width() * (p.repeat == Part::Mirrored ? 2 : 1);
                const QPointF one = s->to[j].map(QPointF(w, 0)) - s->to[j].map(QPointF(0, 0));
                const double long2 = QPointF::dotProduct(one, one);
                if (long2 > 1e-9)
                    by -= one * std::round(QPointF::dotProduct(by, one) / long2);
            }
            gone += by;
            j = p.parent.isEmpty() ? -1 : index.value(p.parent, -1);
        }
        cam[i] = QTransform::fromTranslate(gone.x(), gone.y()) * camera.matrix(k, Depth::speed(d), &seen);
        s->pose[i].opacity *= seen;
    }
    s->cam = cam;
    place(s);
}

bool Scene::moveNextTo(int part, int other, bool before, int frame)
{
    if (part == other || family(part).contains(other))
        return false;
    if (parts[part].parent != parts[other].parent)
        attach(part, parentOf(other), frame, false);
    QSet<QString> mine, theirs{parts[other].id};
    for (int i : family(part))
        mine.insert(parts[i].id);
    if (!Background::is(parts[other])) // (one with layers in front of everybody counts as where its base is)
        for (int i : family(other))
            theirs.insert(parts[i].id);
    QList<Part> moved, rest;
    for (const Part& p : std::as_const(parts))
        (mine.contains(p.id) ? moved : rest).append(p);
    int at = -1;
    for (int i = 0; i < rest.size(); ++i)
        if (theirs.contains(rest[i].id)) {
            if (before && at < 0)
                at = i;
            else if (!before)
                at = i + 1;
        }
    parts = rest.mid(0, at) + moved + rest.mid(at);
    return true;
}

void Scene::toView(Part* p, int frame) const
{
    const Camera::Key k = camera.at(frame);
    bool ok = false;
    const QTransform back = camera.matrix(k, Depth::speed(p->distance)).inverted(&ok);
    if (!ok || back.isIdentity())
        return;
    for (Pose& q : p->poses)
        q.setMatrix(q.matrix(p->pivot) * back, p->pivot);
}

QList<double> Background::speeds(int n)
{
    QList<double> out;
    for (int i = 0; i < n; ++i) // the farther away, the smaller the steps
        out.append(n == 1 ? 0.5 : std::round(100 * std::pow(0.1, double(i) / (n - 1))) / 100);
    return out;
}

QString Background::add(Project* p, const QString& name, const QList<Layer>& layers, const QSize& size, bool locked)
{
    Scene& s = p->scenes[0];
    Part base = p->drawingPart(name, 1);
    base.kind = Part::Base;
    base.role = kRole;
    base.locked = locked;
    base.pivotSet = true;
    const QSizeF frame = p->size;
    const double k = std::max(frame.width() / std::max(1, size.width()), frame.height() / std::max(1, size.height()));
    QList<Part> front, back;
    for (const Layer& l : layers) {
        Part q;
        q.id = newId();
        q.name = l.name;
        q.color = base.color;
        q.parent = base.id;
        q.anchor = base.pivot;
        q.locked = locked;
        q.hidden = l.hidden;
        q.onion = false; // (faint copies of a whole landscape only get in the way)
        q.distance = Depth::distance(l.speed);
        q.repeat = l.repeat;
        q.drift = l.drift;
        q.drawings = {l.drawing};
        q.pivot = QRectF(l.drawing->rect()).center();
        Pose pose;
        pose.sx = pose.sy = k;
        // (the base lies exactly on the picture, so these are places in the picture)
        pose.pos = QPointF(frame.width(), frame.height()) / 2 + (q.pivot - QPointF(size.width(), size.height()) / 2) * k;
        pose.opacity = l.opacity;
        q.poses = {pose};
        (l.front ? front : back).append(q);
    }
    base.onion = false;
    s.parts = front + s.parts + back + QList<Part>{base};
    return base.id;
}

} // namespace Asp

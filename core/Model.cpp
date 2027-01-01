#include "Model.h"

#include "Bend.h"
#include "Camera.h"
#include "Character.h"
#include "Rig.h"

#include <QBuffer>
#include <QHash>
#include <QRegularExpression>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace Asp {

QString newId() { return QUuid::createUuid().toString(QUuid::Id128).left(12); }

static std::shared_ptr<Drawing> make(const QString& name, const QImage& image, const QString& id, const QPoint& at)
{
    auto d = std::make_shared<Drawing>();
    d->id = id.isEmpty() ? newId() : id;
    d->name = name;
    d->at = at;
    d->image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    d->image.setDevicePixelRatio(1);
    return d;
}

QColor partColor(int n)
{
    static const char* const colors[] = {"#e8a33d", "#5aa9e6", "#58b27a", "#a58be0", "#e57a8c", "#4fc1c0", "#c9b458", "#b98a68"};
    return QColor(colors[std::abs(n) % 8]);
}

std::shared_ptr<const Drawing> Drawing::fromImage(const QString& name, const QImage& image, const QString& id, const QPoint& at)
{
    if (image.isNull())
        return {};
    auto d = make(name, image, id, at);
    return d->image.isNull() ? nullptr : d;
}

std::shared_ptr<const Drawing> Drawing::cropped(const QString& name, const QImage& image, const QPoint& at)
{
    int x0 = image.width(), y0 = image.height(), x1 = -1, y1 = -1;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb* l = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        int a = 0, b = image.width() - 1;
        while (a <= b && !qAlpha(l[a]))
            ++a;
        if (a > b)
            continue;
        while (!qAlpha(l[b]))
            --b;
        x0 = std::min(x0, a);
        x1 = std::max(x1, b);
        y0 = std::min(y0, y);
        y1 = y;
    }
    if (x1 < 0) {
        QImage none(1, 1, QImage::Format_ARGB32_Premultiplied);
        none.fill(Qt::transparent);
        return fromImage(name, none, {}, at);
    }
    return fromImage(name, image.copy(x0, y0, x1 - x0 + 1, y1 - y0 + 1), {}, at + QPoint(x0, y0));
}

std::shared_ptr<const Drawing> Drawing::renamed(const QString& n) const
{
    auto d = make(n, image, {}, at);
    QMutexLocker l(&m_lock);
    d->m_png = m_png;
    d->m_levels = m_levels;
    return d;
}

QByteArray Drawing::png() const
{
    QMutexLocker l(&m_lock);
    if (m_png.isEmpty()) {
        QBuffer b(&m_png);
        b.open(QIODevice::WriteOnly);
        image.save(&b, "PNG", 80);
    }
    return m_png;
}

std::shared_ptr<const Drawing> Drawing::fromPng(const QString& name, const QByteArray& png, const QString& id, const QPoint& at)
{
    QImage img;
    if (!img.loadFromData(png, "PNG"))
        return {};
    auto d = make(name, img, id, at);
    d->m_png = png;
    return d;
}

QImage halved(const QImage& s)
{
    const int w = std::max(1, (s.width() + 1) / 2), h = std::max(1, (s.height() + 1) / 2);
    QImage o(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        const QRgb* a = reinterpret_cast<const QRgb*>(s.constScanLine(std::min(2 * y, s.height() - 1)));
        const QRgb* b = 2 * y + 1 < s.height() ? reinterpret_cast<const QRgb*>(s.constScanLine(2 * y + 1)) : nullptr;
        QRgb* d = reinterpret_cast<QRgb*>(o.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const int x0 = std::min(2 * x, s.width() - 1), x1 = 2 * x + 1;
            const QRgb p[4] = {a[x0], x1 < s.width() ? a[x1] : 0, b ? b[x0] : 0, b && x1 < s.width() ? b[x1] : 0};
            int r = 2, g = 2, bl = 2, al = 2;
            for (QRgb c : p) {
                r += qRed(c);
                g += qGreen(c);
                bl += qBlue(c);
                al += qAlpha(c);
            }
            d[x] = qRgba(r / 4, g / 4, bl / 4, al / 4);
        }
    }
    return o;
}

QImage Drawing::reduced(double scale, int* level) const
{
    int want = 0;
    while (scale <= 0.5 && want < 12 && (image.width() >> want) > 1 && (image.height() >> want) > 1) {
        scale *= 2;
        ++want;
    }
    *level = want;
    if (want == 0)
        return image;
    QMutexLocker l(&m_lock);
    while (m_levels.size() < want)
        m_levels.append(halved(m_levels.isEmpty() ? image : m_levels.last()));
    return m_levels[want - 1];
}

bool Pose::sameLook(const Pose& o) const
{
    return pos == o.pos && angle == o.angle && sx == o.sx && sy == o.sy && slant == o.slant && opacity == o.opacity
        && drawing == o.drawing && order == o.order && bend == o.bend;
}

void Pose::setBent(int i, const QPointF& v)
{
    if (bend.size() <= i)
        bend.resize(i + 1);
    bend[i] = v;
}

Pose Pose::between(const Pose& a, const Pose& b, double t)
{
    auto mix = [t](auto x, auto y) { return decltype(x)(x + (y - x) * t); };
    Pose p = a;
    p.pos = mix(a.pos, b.pos);
    p.angle = mix(a.angle, b.angle);
    p.sx = mix(a.sx, b.sx);
    p.sy = mix(a.sy, b.sy);
    p.slant = mix(a.slant, b.slant);
    p.opacity = mix(a.opacity, b.opacity);
    for (int i = 0; i < std::max(a.bend.size(), b.bend.size()); ++i)
        p.setBent(i, mix(a.bent(i), b.bent(i)));
    return p;
}

void Pose::setMatrix(const QTransform& t, const QPointF& pivot)
{
    pos = t.map(pivot);
    const double sign = sx < 0 ? -1 : 1; // (a mirrored part stays mirrored the same way)
    double a = std::atan2(sign * t.m12(), sign * t.m11());
    sx = sign * std::hypot(t.m11(), t.m12());
    const double c = std::cos(a), s = std::sin(a);
    const double across = t.m21() * c + t.m22() * s, down = -t.m21() * s + t.m22() * c;
    a *= 180 / M_PI;
    angle = a + 360 * std::round((angle - a) / 360); // as many turns as before
    sy = down;
    const double k = std::abs(down) > 1e-9 ? across / down : 0;
    slant = std::abs(k) < 1e-9 ? 0 : std::atan(k) * 180 / M_PI;
}

QTransform Pose::matrix(const QPointF& pivot) const
{
    QTransform t;
    t.translate(pos.x(), pos.y());
    t.rotate(angle);
    if (slant != 0)
        t.shear(std::tan(slant * M_PI / 180), 0);
    t.scale(sx, sy);
    t.translate(-pivot.x(), -pivot.y());
    return t;
}

int Part::keyIndex(int frame) const
{
    int i = 0;
    while (i + 1 < poses.size() && poses[i + 1].frame <= frame)
        ++i;
    return i;
}

Pose Part::pose(int frame) const
{
    const int f = lookFrame(frame), i = keyIndex(f);
    Pose p = poses[i];
    if (p.move != Pose::Hold && i + 1 < poses.size() && f > p.frame) {
        double t = double(f - p.frame) / (poses[i + 1].frame - p.frame);
        switch (p.move) {
        case Pose::EaseIn: t = t * t; break;
        case Pose::EaseOut: t = 1 - (1 - t) * (1 - t); break;
        case Pose::EaseBoth: t = t * t * (3 - 2 * t); break;
        default: break;
        }
        p = Pose::between(p, poses[i + 1], t);
    }
    p.drawing = drawingIndex(frame);
    return p;
}

Pose& Part::poseForEdit(int frame)
{
    const int f = lookFrame(frame), i = keyIndex(f);
    if (poses[i].frame == f)
        return poses[i];
    Pose p = pose(frame);
    p.frame = f;
    const bool before = poses[i].frame > f; // before the first pose
    if (p.pin != Pose::Free)
        p.pin = before ? Pose::Free : Pose::PinGoesOn;
    const int at = before ? i : i + 1;
    poses.insert(at, p);
    return poses[at];
}

bool Part::removePose(int frame)
{
    const int i = poseIndex(frame);
    if (!hasPose(frame) || poses.size() < 2)
        return false;
    // The spot of a pin mustn't get lost with the pose that set it.
    if (poses[i].pin == Pose::PinHere && i + 1 < poses.size() && poses[i + 1].pin == Pose::PinGoesOn)
        poses[i + 1].pin = Pose::PinHere;
    poses.removeAt(i);
    return true;
}

void Part::setDrawing(int frame, int index)
{
    const int f = drawingFrame(frame), was = drawingIndex(frame);
    int i = keyIndex(f);
    if (poses[i].frame != f) {
        Part still = *this; // the pose there as it is, whatever repeats
        still.loopTo = 0;
        still.poseForEdit(f);
        poses = still.poses;
        i = keyIndex(f);
    }
    for (; i < poses.size() && poses[i].drawing == was; ++i)
        poses[i].drawing = index;
}

void Part::replaceDrawing(int index, const DrawingPtr& d)
{
    if (index >= 0 && index < drawings.size() && d)
        drawings[index] = d;
}

void Part::removeDrawing(int index)
{
    if (drawings.size() < 2 || index < 0 || index >= drawings.size())
        return;
    drawings.removeAt(index);
    for (Pose& p : poses)
        if (p.drawing >= index && p.drawing > 0)
            --p.drawing; // frames that used it show the one before it
}

void Part::changeRange(int from, int to, int length, const Pose& was, const Pose& is)
{
    if (to < length && lookFrame(to + 1) == to + 1)
        poseForEdit(to + 1); // from there on everything stays as it was
    if (from > 1 && poses[keyIndex(from)].frame < from && poses[keyIndex(from)].move != Pose::Hold)
        poseForEdit(from - 1).move = Pose::Hold; // (or the way there would change as well)
    poseForEdit(from);
    if (to < length && poses[keyIndex(to)].move != Pose::Hold)
        poseForEdit(to).move = Pose::Hold;
    for (Pose& p : poses) {
        if (p.frame < from || p.frame > to)
            continue;
        p.pos += is.pos - was.pos;
        p.angle += is.angle - was.angle;
        p.slant += is.slant - was.slant;
        p.sx *= was.sx != 0 ? is.sx / was.sx : 1;
        p.sy *= was.sy != 0 ? is.sy / was.sy : 1;
        p.opacity = std::clamp(p.opacity + is.opacity - was.opacity, 0.0, 1.0);
        p.order += is.order - was.order;
        for (int i = 0; i < std::max(is.bend.size(), was.bend.size()); ++i)
            if (is.bent(i) != was.bent(i))
                p.setBent(i, p.bent(i) + is.bent(i) - was.bent(i));
    }
}

void Part::toFrames(int from, int to)
{
    Part still = *this;
    still.loopTo = 0;
    QList<Pose> all;
    for (int i = 0; i < poses.size(); ++i) {
        const Pose& p = poses[i];
        const int end = i + 1 < poses.size() ? poses[i + 1].frame : p.frame + 1;
        if (p.move == Pose::Hold || i + 1 == poses.size() || end <= from || p.frame > to) {
            all.append(p);
            continue;
        }
        for (int f = p.frame; f < end; ++f) {
            const bool in = f >= from && f <= to;
            if (f > p.frame && !in && f != to + 1)
                continue;
            Pose q = f == p.frame ? p : still.pose(f);
            q.frame = f;
            if (f > p.frame && q.pin == Pose::PinHere)
                q.pin = Pose::PinGoesOn;
            q.move = in ? Pose::Hold : f == p.frame ? p.move : Pose::Even;
            all.append(q);
        }
    }
    poses = all;
}

QList<Pose> Part::strip(int from, int to) const
{
    QList<Pose> out;
    for (int f = from; f <= to; ++f) {
        const bool own = hasPose(f), ends = f == to && !own && poses[poseIndex(f)].move != Pose::Hold;
        const bool turn = f > from && drawingIndex(f) != drawingIndex(f - 1);
        if (f != from && !own && !ends && !turn && !(loopAll && loopTo > 0 && f > loopTo && poses[poseIndex(f)].move != Pose::Hold))
            continue;
        Pose p = pose(f);
        p.frame = f - from;
        if (!own && p.pin == Pose::PinHere)
            p.pin = Pose::PinGoesOn;
        if (f == to)
            p.move = Pose::Hold;
        out.append(p);
    }
    if (out.first().pin == Pose::PinGoesOn)
        out.first().pin = Pose::PinHere;
    return out;
}

void Part::lay(const QList<Pose>& strip, int at, int count, int length)
{
    if (count > 1 && at + count <= length && lookFrame(at + count) == at + count)
        poseForEdit(at + count);
    if (at > 1 && poses[keyIndex(at)].frame < at && poses[keyIndex(at)].move != Pose::Hold)
        poseForEdit(at - 1).move = Pose::Hold;
    poses.removeIf([&](const Pose& p) { return p.frame >= at && p.frame < at + count; });
    for (Pose p : strip) {
        p.frame += at;
        poses.insert(std::lower_bound(poses.begin(), poses.end(), p, [](const Pose& a, const Pose& b) { return a.frame < b.frame; }), p);
    }
}

bool Part::between(int frame, double t)
{
    const int f = lookFrame(frame);
    const Pose *a = nullptr, *b = nullptr;
    for (const Pose& p : std::as_const(poses)) {
        if (p.frame < f)
            a = &p;
        else if (p.frame > f && !b)
            b = &p;
    }
    if (!a || !b)
        return false;
    Pose p = Pose::between(*a, *b, t);
    if (t > 0.5)
        p.drawing = b->drawing;
    Pose& to = poseForEdit(frame);
    p.frame = to.frame;
    p.move = to.move;
    p.pin = to.pin;
    p.order = to.order;
    to = p;
    return true;
}

int Part::usedFrom(int frame) const
{
    int i = keyIndex(drawingFrame(frame));
    while (i > 0 && poses[i - 1].drawing == poses[i].drawing)
        --i;
    return i == 0 ? 1 : poses[i].frame;
}

int Part::usedTo(int frame, int length) const
{
    int i = keyIndex(drawingFrame(frame));
    while (i + 1 < poses.size() && poses[i + 1].drawing == poses[i].drawing)
        ++i;
    return i + 1 < poses.size() ? poses[i + 1].frame - 1 : length;
}

double Part::allowed(double angle) const
{
    if (!limited)
        return angle;
    // Seen from the middle of what is allowed: past the end it stops at the nearer one
    const double mid = restAngle() + (least + most) / 2, half = std::max(0.0, (most - least) / 2), d = angle - mid;
    const double turns = 360 * std::round(d / 360);
    return mid + turns + std::clamp(d - turns, -half, half);
}

const Drawing* Part::drawing(int frame) const
{
    const int d = drawingIndex(frame);
    return d >= 0 && d < drawings.size() ? drawings[d].get() : nullptr;
}

void Part::movePivot(const QPointF& to)
{
    for (Pose& p : poses)
        p.pos = p.matrix(pivot).map(to);
    if (rested)
        rest.pos = rest.matrix(pivot).map(to);
    pivot = to;
}

int Scene::indexOf(const QString& partId) const
{
    for (int i = 0; i < parts.size(); ++i)
        if (parts[i].id == partId)
            return i;
    return -1;
}

QList<int> Scene::family(int part) const
{
    QList<int> out{part};
    for (int k = 0; k < out.size(); ++k)
        for (int i = 0; i < parts.size(); ++i)
            if (parts[i].parent == parts[out[k]].id && !out.contains(i))
                out.append(i);
    return out;
}

bool Scene::canAttach(int part, int to) const { return part >= 0 && (to < 0 || !family(part).contains(to)); }

void Scene::place(Stand* s) const
{
    const int n = int(parts.size());
    s->outer.fill({}, n);
    s->to.fill({}, n);
    const bool seen = s->cam.size() == n;
    QList<QTransform> still(seen ? n : 0); // without the camera
    QHash<QString, int> index;
    for (int i = 0; i < n; ++i)
        index.insert(parts[i].id, i);
    for (int i = 0; i < n; ++i) { // pictures that hang on several bones
        const Bend& b = parts[i].bend;
        if (!b.skin())
            continue;
        s->pose[i].bend.fill({}, b.points.size());
        for (int k = 1; k < b.drivers.size(); ++k)
            if (const int d = b.drivers[k].isEmpty() || b.drivers[k] == parts[i].parent ? -1 : index.value(b.drivers[k], -1); d >= 0)
                s->pose[i].bend[k] = {std::remainder(s->pose[d].angle - b.zero.value(k), 360.0), 0};
    }
    QList<int> state(n, 0); // 0 not yet, 1 waits for what it is attached to (twice = a circle in a damaged file), 2 done
    for (int start = 0; start < n; ++start) {
        QList<int> way{start};
        while (!way.isEmpty()) {
            const int i = way.last(), up = parts[i].parent.isEmpty() ? -1 : index.value(parts[i].parent, -1);
            if (state[i] == 2) {
                way.removeLast();
                continue;
            }
            if (up >= 0 && state[up] == 0) {
                state[i] = 1;
                way.append(up);
                continue;
            }
            if (up >= 0 && state[up] == 2) // the space of that part's drawings, so that it moves, turns and grows with it
                s->outer[i] = Bending::at(parts[up].bend, s->pose[up], parts[i].anchor) * (seen ? still[up] : s->to[up]);
            s->to[i] = s->pose[i].matrix(parts[i].pivot) * s->outer[i];
            if (seen) {
                still[i] = s->to[i];
                s->outer[i] *= s->cam[i];
                s->to[i] *= s->cam[i];
            }
            state[i] = 2;
            way.removeLast();
        }
    }
}

void Scene::limit(Stand* s) const
{
    bool any = false;
    for (int i = 0; i < parts.size(); ++i)
        if (parts[i].limited) {
            const double a = parts[i].allowed(s->pose[i].angle);
            any = any || a != s->pose[i].angle;
            s->pose[i].angle = a;
        }
    if (any)
        place(s);
}

Stand Scene::stand(int frame, bool pins, bool helping, bool camera) const
{
    if (camera) { // (last of all: pins and limbs know nothing about it)
        Stand s = stand(frame, pins, helping, false);
        if (moving())
            look(&s, frame);
        return s;
    }
    Stand s;
    s.pose.reserve(parts.size());
    for (const Part& p : parts)
        s.pose.append(p.pose(frame));
    place(&s);
    limit(&s);
    const bool helped = helping && Character::busy(*this);
    const QList<Pose> hand = s.pose;
    if (helped) {
        Character::help(*this, frame, &s);
        limit(&s);
    }
    if (!pins) {
        if (helped)
            Character::note(hand, &s);
        return s;
    }
    QList<Pose> before = s.pose;
    for (int i = 0; i < parts.size(); ++i) {
        const Part& p = parts[i];
        int k = p.poseIndex(frame);
        if (p.poses[k].pin == Pose::Free)
            continue;
        while (k > 0 && p.poses[k].pin == Pose::PinGoesOn && p.poses[k - 1].pin != Pose::Free)
            --k;
        const int from = p.poses[k].frame; // where it was put down
        if (from >= p.lookFrame(frame))
            continue;
        const Stand then = stand(from, false, helping, false);
        const QPointF hold = Bending::grip(*this, i);
        Bending::Reach r;
        r.keep = then.to[i];
        Bending::reach(*this, &s, i, hold, then.to[i].map(Bending::map(p.bend, then.pose[i], hold)), r);
    }
    if (helped) {
        // (what the pins did counts as done by hand: a limb that is pulled starts from there)
        QList<Pose> pinned = s.pose;
        Character::swing(*this, frame, &s);
        limit(&s);
        s.added.clear();
        for (int i = 0; i < parts.size(); ++i) {
            Pose a;
            a.angle = before[i].angle - hand[i].angle + s.pose[i].angle - pinned[i].angle;
            for (int k = 0; k < std::max({before[i].bend.size(), hand[i].bend.size(), s.pose[i].bend.size()}); ++k)
                a.setBent(k, before[i].bent(k) - hand[i].bent(k) + s.pose[i].bent(k) - pinned[i].bent(k));
            s.added.append(a);
        }
    }
    return s;
}

Pose Stand::byHand(int i) const
{
    Pose p = pose[i];
    if (i < added.size()) {
        p.angle -= added[i].angle;
        for (int k = 0; k < added[i].bend.size(); ++k)
            if (added[i].bend[k] != QPointF())
                p.setBent(k, p.bent(k) - added[i].bend[k]);
    }
    return p;
}

QList<int> Scene::order(const Stand& s) const
{
    QList<int> o(parts.size());
    std::iota(o.begin(), o.end(), 0);
    auto key = [&](int i) { return 2 * (i - s.pose[i].order) - (s.pose[i].order > 0 ? 1 : s.pose[i].order < 0 ? -1 : 0); };
    std::stable_sort(o.begin(), o.end(), [&](int a, int b) { return key(a) < key(b); });
    std::reverse(o.begin(), o.end());
    return o;
}

void Scene::attach(int part, int to, int frame, bool everywhere)
{
    if (!canAttach(part, to))
        return;
    const Scene was = *this;
    Part& p = parts[part];
    if (p.bend.skin()) { // it hung on several bones
        p.bend = {};
        for (Pose& q : p.poses)
            q.bend.clear();
    }
    if (to < 0 || parts[to].kind != Part::Bone)
        p.fixed = false;
    p.parent = to < 0 ? QString() : parts[to].id;
    p.anchor = {};
    // It comes to stand where that one stands, but the layers of a background keep their own distance
    if (to < 0 || Background::is(parts[Character::rootOf(*this, to)]))
        setDistance(part, was.distance(part));
    else
        p.distance = 0;
    if (to >= 0) {
        const Stand s = was.stand(frame, true, false, false);
        bool ok = false;
        const QPointF q = s.to[to].inverted(&ok).map(s.to[part].map(p.pivot));
        p.anchor = ok ? Bending::unmap(parts[to].bend, s.pose[to], q) : parts[to].pivot;
    }
    auto convert = [&](Pose& q, int f) { // where it was in the picture, seen from its new place
        bool ok = false;
        const QTransform in = stand(f, true, false, false).outer[part].inverted(&ok);
        if (ok)
            q.setMatrix(was.stand(f, true, false, false).to[part] * in, p.pivot);
    };
    QList<Pose> next;
    if (!everywhere) {
        const int current = p.poseIndex(frame);
        next = p.poses;
        for (int i = 0; i < next.size(); ++i)
            convert(next[i], i == current && next[i].move == Pose::Hold ? frame : next[i].frame);
        p.poses = next;
        return;
    }
    const Part& old = was.parts[part];
    for (int f = 1; f <= length; ++f) {
        const Pose& key = old.poses[old.poseIndex(f)];
        Pose q = old.pose(f);
        const bool own = key.frame == f;
        q.frame = f;
        q.move = Pose::Hold;
        if (!old.loopAll)
            q.drawing = key.drawing;
        if (!own && q.pin == Pose::PinHere)
            q.pin = Pose::PinGoesOn;
        if (!next.isEmpty())
            q.angle = next.last().angle; // (the number of turns)
        convert(q, f);
        if (!next.isEmpty() && !own) {
            const Pose& l = next.last();
            if (std::hypot(q.pos.x() - l.pos.x(), q.pos.y() - l.pos.y()) < 1e-6 && std::abs(q.angle - l.angle) < 1e-6 && std::abs(q.sx - l.sx) < 1e-9
                && std::abs(q.sy - l.sy) < 1e-9 && std::abs(q.slant - l.slant) < 1e-6 && q.drawing == l.drawing && q.opacity == l.opacity && q.bend == l.bend && q.order == l.order)
                continue;
        }
        next.append(q);
    }
    p.poses = next;
    if (p.loopAll)
        p.loopFrom = p.loopTo = 0; // (what repeated is written out now)
}

void Scene::removePart(int part)
{
    const QString id = parts[part].id;
    Rig::letGo(this, part);
    for (int i = 0; i < parts.size(); ++i)
        if (parts[i].parent == id)
            attach(i, parentOf(part), 1, true);
    parts.removeAt(part);
    helpers.removeIf([&](const Helper& h) { return h.root == id; });
    controls.removeIf([&](const Control& c) { return c.root == id; });
    for (Control& c : controls)
        for (Look& l : c.looks)
            l.parts.remove(id);
}

void Scene::setPin(int part, int frame, bool on)
{
    // What the pin did to the limb becomes ordinary poses in this frame, so nothing jumps.
    const Stand now = stand(frame, true, false, false), plain = stand(frame, false, false, false);
    for (int i = 0; i < parts.size(); ++i)
        if (now.pose[i].angle != plain.pose[i].angle || now.pose[i].bend != plain.pose[i].bend) {
            Pose& q = parts[i].poseForEdit(frame);
            q.angle = now.pose[i].angle;
            q.bend = now.pose[i].bend;
        }
    Part& p = parts[part];
    p.poseForEdit(frame);
    int k = p.poseIndex(frame);
    p.poses[k].pin = on ? Pose::PinHere : Pose::Free;
    for (++k; k < p.poses.size() && p.poses[k].pin != Pose::PinHere; ++k)
        p.poses[k].pin = on ? Pose::PinGoesOn : Pose::Free;
}

void Scene::insertFrames(int at, int count)
{
    const bool loopGrows = loopStop >= at && loopStop < length;
    setLength(length + count);
    if (loopGrows)
        loopStop = std::min(length, loopStop + count);
    for (SoundTrack& t : sounds)
        for (Clip& c : t.clips)
            c.start += c.start > at ? count : 0;
    for (Control& c : controls)
        for (Control::Key& q : c.keys)
            q.frame += q.frame > at ? count : 0;
    for (Camera::Key& q : camera.keys)
        q.frame += q.frame > at ? count : 0;
    for (Helper& h : helpers) {
        h.first += h.first > at ? count : 0;
        h.last += h.last && h.last >= at ? count : 0;
    }
    for (Part& p : parts) {
        for (Pose& q : p.poses)
            if (q.frame > at)
                q.frame += count;
        if (p.first > at)
            p.first += count;
        if (p.last && p.last >= at)
            p.last += count;
        if (p.loopTo) {
            p.loopFrom += p.loopFrom > at ? count : 0;
            p.loopTo += p.loopTo >= at ? count : 0;
        }
    }
}

void Scene::removeFrames(int at, int count)
{
    count = std::min({count, length - 1, length - at + 1});
    const int end = at + count; // the first frame that stays
    auto moved = [&](int f) { return f >= end ? f - count : std::min(f, at); };
    for (SoundTrack& t : sounds)
        for (Clip& c : t.clips)
            c.start = moved(c.start);
    {
        QList<Camera::Key> next;
        for (Camera::Key q : std::as_const(camera.keys)) {
            q.frame = moved(q.frame);
            if (!next.isEmpty() && next.last().frame == q.frame)
                next.removeLast();
            next.append(q);
        }
        camera.keys = next;
    }
    for (Control& c : controls) {
        QList<Control::Key> next;
        for (Control::Key q : std::as_const(c.keys)) {
            q.frame = moved(q.frame);
            if (!next.isEmpty() && next.last().frame == q.frame)
                next.removeLast();
            next.append(q);
        }
        c.keys = next;
    }
    for (Helper& h : helpers) {
        h.first = moved(h.first);
        if (h.last)
            h.last = std::max(h.first, h.last >= end ? h.last - count : std::min(h.last, std::max(1, at - 1)));
    }
    for (Part& p : parts) {
        bool gone = p.poses[p.keyIndex(at)].move != Pose::Hold; // is there anything to take over?
        for (const Pose& q : std::as_const(p.poses))
            gone = gone || (q.frame >= at && q.frame < end);
        if (gone && end <= length && p.lookFrame(end) == end)
            p.poseForEdit(end); // (it takes over from the frames that go)
        QList<Pose> next;
        for (Pose q : std::as_const(p.poses)) {
            if (q.frame >= at && q.frame < end)
                continue;
            q.frame = moved(q.frame);
            next.append(q);
        }
        if (next.isEmpty()) {
            next.append(p.poses[0]);
            next[0].frame = std::min(next[0].frame, at);
        }
        if (next[0].pin == Pose::PinGoesOn)
            next[0].pin = Pose::PinHere;
        p.poses = next;
        p.first = moved(p.first);
        if (p.last)
            p.last = std::max(p.first, p.last >= end ? p.last - count : std::min(p.last, std::max(1, at - 1)));
        if (p.loopTo) {
            const int stop = p.loopTo >= end ? p.loopTo - count : std::min(p.loopTo, at - 1);
            p.loopFrom = moved(p.loopFrom);
            p.loopTo = stop >= p.loopFrom ? stop : 0;
        }
    }
    setLength(length - count);
}

void Scene::removeDrawing(int part, int index)
{
    Part& p = parts[part];
    if (p.drawings.size() < 2 || index < 0 || index >= p.drawings.size())
        return;
    p.removeDrawing(index);
    auto moved = [index](int i, int gone) { return i == index ? gone : i > index ? i - 1 : i; };
    for (int& i : p.mouth)
        i = moved(i, -1);
    for (QList<DrawingPtr>& l : p.wardrobe)
        if (index < l.size())
            l.removeAt(index);
    for (Helper& h : helpers)
        if (h.root == p.id) {
            h.half = moved(h.half, -1);
            h.closed = moved(h.closed, -1);
        }
    for (Control& c : controls)
        for (Look& l : c.looks)
            if (auto it = l.parts.find(p.id); it != l.parts.end()) {
                it->from = moved(it->from, std::max(0, index - 1));
                it->drawing = moved(it->drawing, -1);
            }
}

int Scene::findControl(const QString& root, Control::Kind k) const
{
    for (int i = 0; i < controls.size(); ++i)
        if (controls[i].root == root && controls[i].kind == k)
            return i;
    return -1;
}

bool Scene::findClip(const QString& id, int* track, int* clip) const
{
    for (int t = 0; t < sounds.size(); ++t)
        for (int c = 0; c < sounds[t].clips.size(); ++c)
            if (sounds[t].clips[c].id == id) {
                *track = t;
                *clip = c;
                return true;
            }
    return false;
}

bool Scene::splitClip(const QString& id, int frame, const Rate& r)
{
    int t = 0, k = 0;
    if (!findClip(id, &t, &k))
        return false;
    Clip& a = sounds[t].clips[k];
    const double at = (frame - a.start) / r.fps(), all = a.lasts();
    if (at <= 0 || at >= all)
        return false;
    Clip b = a;
    b.id = newId();
    b.start = frame;
    b.skip = a.skip + at;
    b.length = all - at;
    b.fadeIn = 0;
    b.span = std::max(0, a.span - (frame - a.start));
    a.length = at;
    a.fadeOut = 0;
    a.span = std::min(a.span, frame - a.start);
    for (Part& p : parts)
        if (p.voice.split(' ').contains(id))
            p.voice += " " + b.id;
    sounds[t].clips.insert(k + 1, b);
    return true;
}

void Scene::trimClip(int t, int k, int first, int last, const Rate& r)
{
    Clip& c = sounds[t].clips[k];
    const double fps = r.fps(), end = c.sound->samples ? c.sound->seconds() : c.skip + c.lasts();
    const int end0 = c.start + c.frames(r) - 1, zero = int(std::ceil(c.start - c.skip * fps - 1e-6)); // no earlier than the sound has something
    if (first != c.start) {
        first = std::clamp(first, std::max(1, zero), end0);
        const double by = (first - c.start) / fps, all = c.lasts();
        c.skip = std::max(0.0, c.skip + by);
        c.length = std::max(1 / fps, all - by);
        c.span = std::max(0, c.span - (first - c.start));
        c.start = first;
    }
    if (last != end0) {
        c.length = std::min((std::max(last, c.start) - c.start + 1) / fps, end - c.skip);
        c.span = std::min(c.span, std::max(last, c.start) - c.start + 1);
    }
}

void Scene::removeClip(const QString& id)
{
    int t = 0, k = 0;
    if (!findClip(id, &t, &k))
        return;
    sounds[t].clips.removeAt(k);
    if (sounds[t].clips.isEmpty())
        sounds.removeAt(t);
}

void Scene::moveClip(int track, int clip, int start)
{
    Clip& c = sounds[track].clips[clip];
    const int from = c.start, by = start - from;
    if (!by || start < 1)
        return;
    c.start = start;
    for (Part& p : parts) {
        if (!p.voice.split(' ').contains(c.id))
            continue;
        // Its poses from there to the end of the clip (and the one that closes it) move along
        const int to = from + c.span;
        QList<Pose> go, stay;
        for (const Pose& q : std::as_const(p.poses))
            (q.frame >= from && q.frame <= to && !(q.frame == 1 && from == 1) ? go : stay).append(q);
        if (from == 1 && !p.poses.isEmpty() && p.poses[0].frame == 1) { // (the first pose has to stay: a closed mouth)
            Pose first = p.poses[0];
            go.prepend(first);
            stay[0].drawing = std::max(0, go.last().drawing);
        }
        for (Pose q : std::as_const(go)) {
            q.frame += by;
            if (q.frame < 1)
                continue;
            stay.removeIf([&](const Pose& o) { return o.frame == q.frame; });
            stay.append(q);
        }
        std::sort(stay.begin(), stay.end(), [](const Pose& a, const Pose& b) { return a.frame < b.frame; });
        if (!stay.isEmpty())
            p.poses = stay;
    }
}

double Scene::opacity(int part, int frame) const { return std::clamp(parts[part].pose(frame).opacity, 0.0, 1.0); }

void Scene::setLength(int frames)
{
    frames = std::clamp(frames, 1, 100000);
    const bool whole = loopStop >= length;
    length = frames;
    loopStop = whole ? frames : std::min(loopStop, frames);
    loopStart = std::clamp(loopStart, 1, loopStop);
}

QString Rate::text() const { return den == 1 ? QString::number(num) : QString::number(fps(), 'f', 3).remove(QRegularExpression("0+$")); }

Rate Rate::from(double fps)
{
    for (int n : {24, 30, 48, 60, 120})
        if (std::abs(fps - n * 1000.0 / 1001) < 0.006)
            return {n * 1000, 1001};
    fps = std::clamp(fps, 1.0, 120.0);
    if (std::abs(fps - std::round(fps)) < 0.0005)
        return {int(std::lround(fps)), 1};
    return {int(std::lround(fps * 1000)), 1000};
}

Project Project::blank(const QSize& size, const Rate& rate, int length)
{
    Project p;
    p.size = size;
    p.rate = rate;
    Scene s;
    s.id = newId();
    s.name = "Scene 1";
    s.length = s.loopStop = length;
    s.camera.middle = QPointF(size.width(), size.height()) / 2;
    p.scenes.append(s);
    return p;
}

Part Project::drawingPart(const QString& name, int detail) const
{
    detail = std::clamp(detail, 1, 8);
    Part p;
    p.id = newId();
    p.name = name;
    p.color = partColor(int(scenes[0].parts.size()));
    p.pivot = QPointF(size.width(), size.height()) * detail / 2;
    p.pivotSet = false;
    QImage none(1, 1, QImage::Format_ARGB32_Premultiplied);
    none.fill(Qt::transparent);
    p.drawings = {Drawing::cropped("1", none, p.pivot.toPoint())};
    Pose q;
    q.pos = QPointF(size.width() / 2.0, size.height() / 2.0);
    q.sx = q.sy = 1.0 / detail;
    p.poses = {q};
    return p;
}

void Project::setRate(const Rate& r, bool keepTime)
{
    const double k = r.fps() / rate.fps();
    rate = r;
    if (!keepTime)
        return;
    auto start = [k](int f) { return int(std::lround((f - 1) * k)) + 1; }; // first frame of something
    auto end = [k](int f) { return std::max(1, int(std::lround(f * k))); };
    for (Scene& s : scenes) {
        for (SoundTrack& t : s.sounds)
            for (Clip& c : t.clips) {
                c.start = start(c.start);
                c.span = end(c.span);
            }
        for (Control& c : s.controls) {
            QList<Control::Key> out;
            for (Control::Key q : std::as_const(c.keys)) {
                q.frame = start(q.frame);
                if (!out.isEmpty() && out.last().frame == q.frame)
                    out.removeLast();
                out.append(q);
            }
            c.keys = out;
        }
        QList<Camera::Key> looks;
        for (Camera::Key q : std::as_const(s.camera.keys)) {
            q.frame = start(q.frame);
            if (!looks.isEmpty() && looks.last().frame == q.frame)
                looks.removeLast();
            looks.append(q);
        }
        s.camera.keys = looks;
        for (Helper& h : s.helpers) {
            h.first = start(h.first);
            h.last = h.last ? std::max(h.first, end(h.last)) : 0;
            h.every *= k;
            h.lasts = std::max(1, int(std::lround(h.lasts * k)));
        }
        for (Part& p : s.parts) {
            QList<Pose> out;
            for (Pose q : std::as_const(p.poses)) {
                q.frame = start(q.frame);
                if (!out.isEmpty() && out.last().frame == q.frame)
                    out.last() = q; // two poses in one slow frame: the later one stays
                else
                    out.append(q);
            }
            p.poses = out;
            p.first = start(p.first);
            p.drift /= k;
            if (p.last)
                p.last = std::max(p.first, end(p.last));
            if (p.loopTo) {
                p.loopFrom = start(p.loopFrom);
                p.loopTo = std::max(p.loopFrom, end(p.loopTo));
            }
        }
        s.length = end(s.length);
        s.loopStop = std::clamp(end(s.loopStop), 1, s.length);
        s.loopStart = std::clamp(start(s.loopStart), 1, s.loopStop);
    }
}

} // namespace Asp

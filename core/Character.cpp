#include "Character.h"

#include "Bend.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>

namespace Asp {

bool Change::any() const
{
    bool bent = false;
    for (const QPointF& b : bend)
        bent = bent || std::hypot(b.x(), b.y()) > 1e-6;
    return std::hypot(pos.x(), pos.y()) > 1e-6 || std::abs(angle) > 1e-6 || std::abs(sx - 1) > 1e-9 || std::abs(sy - 1) > 1e-9 || std::abs(slant) > 1e-6
        || std::abs(opacity - 1) > 1e-9 || order || drawing >= 0 || bent || gone || !dials.isEmpty();
}

Change Change::between(const Pose& a, const Pose& b)
{
    Change c;
    c.pos = b.pos - a.pos;
    c.angle = b.angle - a.angle;
    c.sx = a.sx != 0 ? b.sx / a.sx : 1;
    c.sy = a.sy != 0 ? b.sy / a.sy : 1;
    c.slant = b.slant - a.slant;
    c.opacity = a.opacity > 0 ? b.opacity / a.opacity : 1;
    c.order = b.order - a.order;
    c.from = a.drawing;
    c.drawing = b.drawing != a.drawing ? b.drawing : -1;
    for (int i = 0; i < std::max(a.bend.size(), b.bend.size()); ++i)
        c.bend.append(b.bent(i) - a.bent(i));
    for (auto it = b.dials.begin(); it != b.dials.end(); ++it)
        if (const double d = it.value() - a.dials.value(it.key()); std::abs(d) > 1e-9)
            c.dials.insert(it.key(), d);
    for (auto it = a.dials.begin(); it != a.dials.end(); ++it)
        if (!b.dials.contains(it.key()) && std::abs(it.value()) > 1e-9)
            c.dials.insert(it.key(), -it.value());
    return c;
}

void Change::put(Pose* p, double t) const
{
    p->pos += pos * t;
    p->angle += angle * t;
    p->sx *= 1 + (sx - 1) * t;
    p->sy *= 1 + (sy - 1) * t;
    p->slant += slant * t;
    p->opacity *= 1 + (opacity - 1) * t;
    for (int i = 0; i < bend.size(); ++i)
        if (bend[i] != QPointF())
            p->setBent(i, p->bent(i) + bend[i] * t);
    for (auto it = dials.begin(); it != dials.end(); ++it)
        p->dials[it.key()] += it.value() * t;
    if (gone && t >= (atOnce ? 0.5 : 0.6))
        p->opacity = 0;
    if (t >= 0.5) {
        p->order += order;
        if (drawing >= 0 && p->drawing == from) // (another drawing chosen by hand stays)
            p->drawing = drawing;
    }
}

QPointF Control::at(int f) const
{
    if (keys.isEmpty())
        return {};
    int i = 0;
    while (i + 1 < keys.size() && keys[i + 1].frame <= f)
        ++i;
    const Key& a = keys[i];
    if (a.move == Pose::Hold || i + 1 == keys.size() || f <= a.frame)
        return a.at;
    const Key& b = keys[i + 1];
    double t = double(f - a.frame) / (b.frame - a.frame);
    t = a.move == Pose::EaseIn ? t * t : a.move == Pose::EaseOut ? 1 - (1 - t) * (1 - t) : a.move == Pose::EaseBoth ? t * t * (3 - 2 * t) : t;
    return a.at + (b.at - a.at) * t;
}

Control::Key& Control::keyForEdit(int f)
{
    int i = 0;
    while (i < keys.size() && keys[i].frame < f)
        ++i;
    if (i == keys.size() || keys[i].frame != f) {
        Key k;
        k.frame = f;
        k.at = at(f);
        if (i > 0)
            k.move = keys[i - 1].move;
        keys.insert(i, k);
    }
    return keys[i];
}

QList<double> Control::weights(const QPointF& p) const
{
    QList<double> w(looks.size(), 0.0);
    if (kind == Turn) { // left-right and up-down add up; between two views on the same side it goes from one to the other
        for (int axis = 0; axis < 2; ++axis)
            for (int side : {-1, 1}) {
                const double v = std::min(1.0, side * (axis ? p.y() : p.x()));
                if (v <= 0)
                    continue;
                QList<std::pair<double, int>> on;
                for (int i = 0; i < looks.size(); ++i) {
                    const QPointF q = looks[i].at;
                    const bool across = std::abs(q.x()) >= std::abs(q.y());
                    const double d = side * (axis ? q.y() : q.x());
                    if (across == (axis == 0) && d > 0.01)
                        on.append({d, i});
                }
                std::sort(on.begin(), on.end());
                double before = 0;
                int last = -1;
                for (const auto& [d, i] : std::as_const(on)) {
                    if (v <= d) {
                        const double t = d > before ? (v - before) / (d - before) : 1;
                        w[i] += t;
                        if (last >= 0)
                            w[last] += 1 - t;
                        last = -1;
                        break;
                    }
                    before = d;
                    last = i;
                }
                if (last >= 0)
                    w[last] += 1;
            }
        return w;
    }
    // Faces lie in a circle: the two next to the direction of the point share, more strongly the farther out it is.
    const double r = std::min(1.0, std::hypot(p.x(), p.y()));
    if (r < 1e-6 || looks.isEmpty())
        return w;
    QList<std::pair<double, int>> around;
    for (int i = 0; i < looks.size(); ++i)
        around.append({std::atan2(looks[i].at.y(), looks[i].at.x()), i});
    std::sort(around.begin(), around.end());
    const double a = std::atan2(p.y(), p.x());
    int next = 0;
    while (next < around.size() && around[next].first < a)
        ++next;
    const auto& hi = around[next % around.size()];
    const auto& lo = around[(next + around.size() - 1) % around.size()];
    auto turn = [](double v) { return v < 0 ? v + 2 * M_PI : v; };
    const double gap = lo.second == hi.second ? 2 * M_PI : turn(hi.first - lo.first), in = turn(a - lo.first);
    // (a face farther than a right angle away has nothing to say: beside the only one the face gets normal again)
    const double reach = std::min(gap, M_PI / 2);
    if (lo.second != hi.second || in < gap / 2)
        w[lo.second] += r * std::max(0.0, 1 - in / reach);
    if (lo.second != hi.second || in >= gap / 2)
        w[hi.second] += r * std::max(0.0, 1 - (gap - in) / reach);
    return w;
}

} // namespace Asp

namespace Asp::Character {
namespace {

QPointF center(const Part& p, int drawing) { return QRectF(p.drawings[std::clamp(drawing, 0, int(p.drawings.size()) - 1)]->rect()).center(); }

// Resizes around a spot of the picture instead of the turning point.
void resize(Pose* q, const QPointF& pivot, double kx, double ky, const QPointF& around)
{
    const QPointF was = q->matrix(pivot).map(around);
    q->sx *= kx;
    q->sy *= ky;
    q->pos += was - q->matrix(pivot).map(around);
}

double noise(const QString& id, int n) // always the same for the same helper
{
    quint64 h = 1469598103934665603ull + quint64(n) * 0x9E3779B97F4A7C15ull;
    for (QChar c : id)
        h = (h ^ c.unicode()) * 1099511628211ull;
    h ^= h >> 29;
    h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 32;
    return double(h % 100000) / 50000 - 1;
}

bool active(const Helper& h, int f) { return h.on && f >= h.first && (!h.last || f <= h.last); }

void blink(const Helper& h, int f, const Part& p, int own, Pose* q)
{
    const double every = std::max(4.0, h.every);
    const int lasts = std::max(1, h.lasts);
    const int near = int((f - h.first) / every);
    for (int n = std::max(0, near - 1); n <= near + 1; ++n) {
        const int at = h.first + int(std::lround((n + 0.6 + 0.3 * noise(QString("blink"), n + int(h.every))) * every)), k = f - at;
        if (k < 0 || k >= lasts)
            continue;
        const bool half = lasts >= 3 && (k == 0 || k == lasts - 1);
        if (q->drawing == h.closed || q->drawing == h.half)
            return; // closed by hand already
        const int d = half ? h.half : h.closed;
        const bool turned = q->drawing != own || q->blend > 0; // (seen from another side: the closed eye was drawn from the front)
        if (!turned && d >= 0 && d < p.drawings.size())
            q->drawing = d;
        else if (h.closed < 0 || turned)
            resize(q, p.pivot, 1, half ? 0.5 : 0.1, center(p, q->drawing));
        return;
    }
}

void breathe(const Scene& s, const Helper& h, int f, int i, Stand* st)
{
    const double w = std::sin(2 * M_PI * (f - h.first) / std::max(2.0, h.every)), k = 1 + 0.014 * h.amount * w, across = 1 + 0.006 * h.amount * w;
    const Part& p = s.parts[i];
    const QRectF box = p.drawings[std::clamp(st->pose[i].drawing, 0, int(p.drawings.size()) - 1)]->rect();
    resize(&st->pose[i], p.pivot, across, k, {box.center().x(), box.bottom()});
    for (int c = 0; c < s.parts.size(); ++c) // the head goes up and down, but doesn't grow
        if (s.parts[c].parent == p.id) {
            st->pose[c].sx /= across;
            st->pose[c].sy /= k;
        }
}

struct Gait {
    double lift, crouch, bounce, lean, lead, tail, arms, elbow, toe;
};
const Gait& gait(Helper::Style s)
{
    static const Gait all[] = {{0.10, 0.01, 0.015, 2, -0.08, 0.95, 1, 12, 24}, // normal
                               {0.22, 0.13, 0.030, 9, -0.15, 0.95, 0.8, 50, 18}, // sneak
                               {0.30, 0.00, 0.010, 0, -0.05, 0.90, 1.4, 8, 6}, // march
                               {0.05, 0.05, 0.030, 9, -0.12, 0.97, 0.5, 4, 14}, // tired
                               {0.26, 0.05, 0.020, 11, 0.28, 0.90, 1.6, 75, 38}}; // run
    return all[s];
}

double turned(const QPointF& a, const QPointF& b) { return std::remainder((std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x())) * 180 / M_PI, 360); }

struct Leg {
    int top = -1, low = -1, foot = -1;
    bool bones = false;
    int joint = 0;
    bool any() const { return top >= 0; }
};
Leg leg(const Scene& s, int root, const QString& side)
{
    Leg l;
    l.top = find(s, root, "thigh-" + side);
    l.low = find(s, root, "shin-" + side);
    l.foot = find(s, root, "foot-" + side);
    if (l.top < 0)
        l.top = l.low;
    if (l.low == l.top)
        l.low = -1;
    if (l.top >= 0) {
        const Bend& b = s.parts[l.top].bend;
        l.bones = l.low < 0 && b.kind == Bend::Bones && b.points.size() > 2;
        l.joint = 2;
    }
    return l;
}
// Hip, knee and the end that stands on the ground (the ankle, or the end of the leg), in the picture
void measure(const Scene& s, const Stand& st, const Leg& l, QPointF* hip, QPointF* knee, QPointF* end)
{
    const Part& t = s.parts[l.top];
    if (l.bones) {
        const auto j = Bending::joints(t.bend, st.pose[l.top]);
        *hip = st.to[l.top].map(j[0]);
        *knee = st.to[l.top].map(j[1]);
        *end = st.to[l.top].map(j[l.joint]);
        return;
    }
    *hip = st.to[l.top].map(t.pivot);
    const int last = l.low >= 0 ? l.low : l.top;
    *end = l.foot >= 0 ? st.to[l.foot].map(s.parts[l.foot].pivot) : st.to[last].map(farEnd(s.parts[last]));
    *knee = l.low >= 0 ? st.to[l.low].map(s.parts[l.low].pivot) : (*hip + *end) / 2;
}
double length(const QPointF& a) { return std::hypot(a.x(), a.y()); }
double mirror(const QTransform& t) { return t.determinant() < 0 ? -1 : 1; }

void putFoot(const Scene& s, Stand* st, const Leg& l, const QPointF& to, double toe, int dir)
{
    QPointF hip, knee, end;
    measure(s, *st, l, &hip, &knee, &end);
    QTransform keep;
    if (l.foot >= 0) {
        keep = st->to[l.foot];
        keep *= QTransform::fromTranslate(-end.x(), -end.y());
        QTransform r;
        r.rotate(toe);
        keep *= r;
        keep *= QTransform::fromTranslate(to.x(), to.y());
    }
    auto side = [&] { return (knee - hip).x() * (end - knee).y() - (knee - hip).y() * (end - knee).x(); };
    if (l.bones) {
        if (side() * dir <= 0) // the knee goes to the front
            st->pose[l.top].setBent(l.joint, st->pose[l.top].bent(l.joint) + QPointF(mirror(st->to[l.top]) * dir * (std::abs(st->pose[l.top].bent(l.joint).x()) * 2 + 6), 0));
        Bending::Reach r;
        r.joint = l.joint;
        Bending::reach(s, st, l.top, s.parts[l.top].bend.points[l.joint], to, r);
        if (s.parts[l.top].bend.points.size() > l.joint + 1)
            st->pose[l.top].setBent(l.joint + 1, st->pose[l.top].bent(l.joint + 1) + QPointF(toe * mirror(st->to[l.top]), 0));
        return;
    }
    if (l.low >= 0) {
        QPointF e = end;
        if (side() * dir <= 0) { // (nearly straight, bent a little to the front)
            const double a = dir * 8 * M_PI / 180;
            const QPointF d = (knee - hip) / std::max(1e-9, length(knee - hip)) * length(end - knee);
            e = knee + QPointF(d.x() * std::cos(a) - d.y() * std::sin(a), d.x() * std::sin(a) + d.y() * std::cos(a));
        }
        const QPointF k = Bending::elbow(hip, knee, e, to, false);
        st->pose[l.top].angle += turned(knee - hip, k - hip) * mirror(st->outer[l.top]);
        s.place(st);
        measure(s, *st, l, &hip, &knee, &end);
        st->pose[l.low].angle += turned(end - knee, to - knee) * mirror(st->outer[l.low]);
    } else {
        st->pose[l.top].angle += turned(end - hip, to - hip) * mirror(st->outer[l.top]);
    }
    s.place(st);
    if (l.foot >= 0) {
        bool ok = false;
        const QTransform in = st->outer[l.foot].inverted(&ok);
        if (ok) {
            Pose q = st->pose[l.foot];
            q.setMatrix(keep * in, s.parts[l.foot].pivot);
            st->pose[l.foot].angle = q.angle;
        }
        s.place(st);
    }
}

void walk(const Scene& s, const Helper& h, int f, int root, Stand* st)
{
    const int dir = h.toRight ? 1 : -1, n = steps(s, h), end = h.last ? std::min(h.last, s.length) : s.length;
    const double u = std::clamp(double(f - h.first) / std::max(1, end - h.first), 0.0, 1.0) * n, S = h.step;
    const Gait& g = gait(h.style);
    // The body: half a step while the first foot goes, whole ones in between, half a step at the end
    auto body = [&](double v) {
        if (n < 2)
            return 0.0;
        if (v < 1)
            return S / 2 * v * v;
        if (v > n - 1)
            return (n - 1) * S - S / 2 * (n - v) * (n - v);
        return (v - 0.5) * S;
    };
    const double total = (n - 1) * S, gone = body(u), shift = h.inPlace ? 0 : h.arrive ? gone - total : gone;
    Pose& b = st->pose[root];
    if (h.mirror)
        b.sx = -b.sx;
    b.pos.rx() += dir * shift;
    s.place(st);
    if (f < h.first || f > end)
        return;
    const Leg legs[] = {leg(s, root, "l"), leg(s, root, "r")};
    const double calm = std::clamp(std::min(u, n - u), 0.0, 1.0); // starts and ends standing still
    QPointF rest[2], target[2];
    double reach[2] = {0, 0}, toe[2] = {0, 0}, ahead[2] = {0, 0};
    double size = 0;
    for (int i = 0; i < 2; ++i) {
        if (!legs[i].any())
            continue;
        QPointF hip, knee;
        measure(s, *st, legs[i], &hip, &knee, &rest[i]);
        reach[i] = length(knee - hip) + length(rest[i] - knee);
        size = std::max(size, reach[i]);
    }
    for (int i = 0; i < 2; ++i) { // where this foot is: it stands, or goes from its last place to the next
        auto place = [&](int k) { return k < 0 ? 0.0 : std::min((k + 1) * S, total); }; // after step k
        double x = 0, y = 0;
        for (int k = i; k < n; k += 2) {
            const double a = k - (k == 0 ? 0 : g.lead), z = k + (k == n - 1 ? 1 : g.tail);
            if (u < a)
                break;
            const double v = std::clamp((u - a) / (z - a), 0.0, 1.0), from = place(k - 2);
            x = from + (place(k) - from) * v * v * (3 - 2 * v);
            y = std::sin(M_PI * v) * g.lift * size;
            toe[i] = v >= 1 ? 0 : dir * std::sin(M_PI * v) * (g.toe * (1 - v) * 1.6 - 0.8 * g.toe * v);
        }
        ahead[i] = S > 0 ? (x - gone) / S : 0;
        target[i] = rest[i] + QPointF(dir * (x - gone), -y); // (the body, and with it `rest`, has moved already)
    }
    b.angle += dir * g.lean * calm;
    // As low as the legs need it to reach the ground
    b.pos.ry() += size * calm * (g.crouch + g.bounce * (0.5 + 0.5 * std::cos(2 * M_PI * u)) * 2 * h.amount);
    s.place(st);
    for (int round = 0; round < 2; ++round) {
        double drop = 0;
        for (int i = 0; i < 2; ++i) {
            if (!legs[i].any())
                continue;
            QPointF hip, knee, e;
            measure(s, *st, legs[i], &hip, &knee, &e);
            const double most = reach[i] * 0.999, dx = std::min(most * 0.95, std::abs(target[i].x() - hip.x()));
            drop = std::max(drop, target[i].y() - hip.y() - std::sqrt(most * most - dx * dx));
        }
        if (drop < 0.01)
            break;
        b.pos.ry() += drop;
        s.place(st);
    }
    for (int i = 0; i < 2; ++i) {
        if (legs[i].any())
            putFoot(s, st, legs[i], target[i], toe[i], dir);
        const QString side = i ? "r" : "l";
        const int arm = find(s, root, "arm-" + side), fore = find(s, root, "forearm-" + side);
        if (arm < 0)
            continue;
        const double a = dir * h.arms * g.arms * 2 * std::clamp(legs[i].any() ? ahead[i] : (i ? 1 : -1) * std::cos(M_PI * u) * calm / 2, -0.7, 0.7);
        st->pose[arm].angle += a * mirror(st->outer[arm]);
        const double bent = -dir * g.elbow * calm * (0.6 + 0.4 * std::abs(a) / std::max(1.0, h.arms * g.arms)) * (h.arms > 0 ? 1 : 0);
        if (fore >= 0)
            st->pose[fore].angle += bent * mirror(st->outer[fore]);
        else if (const Bend& k = s.parts[arm].bend; k.kind == Bend::Bones && k.points.size() > 2)
            st->pose[arm].setBent(2, st->pose[arm].bent(2) + QPointF(bent * mirror(st->outer[arm]), 0));
    }
    s.place(st);
}

// ---- Swinging parts: each end is a weight on a spring that pulls it to where it would be at rest.
class Mix // a number that changes with anything that could move a part
{
public:
    quint64 h = 1469598103934665603ull;
    void operator()(double v)
    {
        quint64 b;
        std::memcpy(&b, &v, 8);
        h = (h ^ b) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 31;
    }
    void operator()(const QPointF& p) { (*this)(p.x()); (*this)(p.y()); }
    void operator()(const QString& s) { (*this)(double(qHash(s, 7) % (1ull << 52))); }
    void operator()(const QList<QPointF>& l) { (*this)(double(l.size())); for (const QPointF& p : l) (*this)(p); }
};
quint64 content(const Scene& s)
{
    Mix m;
    for (const Part& p : s.parts) {
        m(p.id), m(p.parent), m(p.role), m(p.anchor), m(p.pivot), m(p.loopFrom), m(p.loopTo), m(p.loopAll), m(p.bend.kind), m(p.bend.stiff), m(p.bend.points);
        for (const DrawingPtr& d : p.drawings) // (the ends of a picture count)
            m(d->at.x()), m(d->at.y()), m(d->image.width()), m(d->image.height());
        for (const Pose& q : p.poses)
            m(q.frame), m(q.pos), m(q.angle), m(q.sx), m(q.sy), m(q.slant), m(q.drawing), m(q.move), m(q.pin), m(q.bend);
    }
    for (const Control& c : s.controls) {
        m(c.root), m(c.on), m(c.kind), m(c.blend);
        for (const Control::Key& k : c.keys)
            m(k.frame), m(k.at), m(k.move);
        for (const Look& l : c.looks) {
            m(l.at);
            QStringList ids = l.parts.keys();
            ids.sort();
            for (const QString& id : std::as_const(ids)) {
                const Change& q = l.parts[id];
                m(id), m(q.pos), m(q.angle), m(q.sx), m(q.sy), m(q.slant), m(q.drawing), m(q.bend);
            }
        }
    }
    for (const Helper& h : s.helpers)
        m(h.root), m(h.kind), m(h.on), m(h.first), m(h.last), m(h.every), m(h.amount), m(h.style), m(h.step), m(h.arms), m(h.toRight), m(h.arrive), m(h.inPlace), m(h.mirror);
    m(s.length);
    return m.h;
}

struct Chain { // one swinging part
    int part = 0;
    const Helper* h = nullptr;
    QList<QPointF> at, speed, last; // ends: where they are, how fast, where they would be at rest in the frame before
};
struct Swung {
    std::mutex lock;
    QList<QList<QPointF>> angles; // [frame - 1][helper]... flattened: x = degrees, one for each end
    QList<Chain> chains;
};

QList<QPointF> ends(const Part& p, const Stand& st, int i, QList<QPointF>* from)
{
    QList<QPointF> out;
    from->clear();
    if (p.bend.kind == Bend::Bones && p.bend.points.size() > 1) {
        const auto j = Bending::joints(p.bend, st.pose[i]);
        for (int k = 1; k < j.size(); ++k) {
            out.append(st.to[i].map(j[k]));
            from->append(st.to[i].map(j[p.bend.parents[k]]));
        }
    } else {
        out.append(st.to[i].map(farEnd(p)));
        from->append(st.to[i].map(p.pivot));
    }
    return out;
}

void applySwing(const Scene& s, int i, const QList<QPointF>& angles, int first, Stand* st)
{
    const Part& p = s.parts[i];
    if (p.bend.kind == Bend::Bones && p.bend.points.size() > 1) {
        const double m = mirror(st->to[i]);
        for (int k = 1; k < p.bend.points.size(); ++k) {
            const int up = p.bend.parents[k];
            const double a = angles[first + k - 1].x() - (up > 0 ? angles[first + up - 1].x() : 0);
            st->pose[i].setBent(k, st->pose[i].bent(k) + QPointF(a * m, 0));
        }
    } else {
        st->pose[i].angle += angles[first].x() * mirror(st->outer[i]);
    }
}

Stand still(const Scene& s, int frame) // everything but the swinging
{
    Scene plain = s;
    plain.helpers.removeIf([](const Helper& h) { return h.kind == Helper::Swing; });
    return plain.stand(frame);
}

int depth(const Scene& s, int i)
{
    int d = 0;
    for (i = s.parentOf(i); i >= 0 && d < 256; i = s.parentOf(i))
        ++d;
    return d;
}

} // namespace

QPointF farEnd(const Part& p)
{
    QRectF box;
    for (const DrawingPtr& d : p.drawings)
        if (!d->empty())
            box |= QRectF(d->rect());
    QPointF best = box.center();
    double far = -1;
    for (const QPointF& q : {QPointF(box.center().x(), box.bottom()), QPointF(box.center().x(), box.top()), QPointF(box.left(), box.center().y()), QPointF(box.right(), box.center().y())})
        if (const double d = length(q - p.pivot); d > far + 1e-6) {
            far = d;
            best = q;
        }
    return best;
}

bool busy(const Scene& s)
{
    for (const Helper& h : s.helpers)
        if (h.on)
            return true;
    for (const Control& c : s.controls)
        if (c.on && !c.keys.isEmpty() && !c.looks.isEmpty())
            return true;
    return false;
}

void note(const QList<Pose>& hand, Stand* st)
{
    st->added.clear();
    for (int i = 0; i < hand.size(); ++i) {
        Pose a;
        a.angle = st->pose[i].angle - hand[i].angle;
        for (int k = 0; k < std::max(hand[i].bend.size(), st->pose[i].bend.size()); ++k)
            a.setBent(k, st->pose[i].bent(k) - hand[i].bent(k));
        st->added.append(a);
    }
}

// Views with drawings of their own: the two that count most turn into each other.
static void blend(const Control& c, const QList<double>& w, const QString& part, int own, Pose* p)
{
    QMap<int, double> much;
    double rest = 1;
    const int drawn = own;
    for (int i = 0; i < c.looks.size(); ++i) {
        if (w[i] <= 1e-6 || std::abs(c.looks[i].at.x()) < std::abs(c.looks[i].at.y())) // (up and down go on top)
            continue;
        const auto it = c.looks[i].parts.find(part);
        if (it != c.looks[i].parts.end() && it->whole >= 0 && it->from == drawn)
            own = it->whole; // (it looks the same: the front view in one picture)
        much[it != c.looks[i].parts.end() && it->drawing >= 0 && it->from == drawn ? it->drawing : drawn] += w[i];
        rest -= w[i];
    }
    much[drawn] += std::max(0.0, rest);
    if (own != drawn)
        much[own] += much.take(drawn);
    int a = -1, b = -1;
    for (auto it = much.begin(); it != much.end(); ++it)
        if (it.value() > 1e-6) {
            if (a < 0 || it.value() > much[a])
                b = a, a = it.key();
            else if (b < 0 || it.value() > much[b])
                b = it.key();
        }
    p->drawing = a;
    p->blendFrom = p->blendTo = -1;
    p->blend = 0;
    if (b >= 0) {
        p->blendFrom = std::min(a, b);
        p->blendTo = std::max(a, b);
        p->blend = much[p->blendTo] / (much[a] + much[b]);
    }
}

void help(const Scene& s, int f, Stand* st)
{
    for (const Control& c : s.controls) {
        const int root = s.indexOf(c.root);
        if (!c.on || root < 0 || c.keys.isEmpty())
            continue;
        const QPointF at = c.at(f);
        const QList<double> w = c.weights(at);
        QHash<int, int> own; // the drawing a part has without the board
        if (c.kind == Control::Turn && c.blend)
            for (const Look& l : c.looks)
                for (auto it = l.parts.begin(); it != l.parts.end(); ++it)
                    if (it->drawing >= 0)
                        if (const int k = s.indexOf(it.key()); k >= 0 && it->drawing < s.parts[k].drawings.size())
                            own.insert(k, st->pose[k].drawing);
        for (int i = 0; i < c.looks.size(); ++i)
            if (w[i] > 1e-6)
                for (auto it = c.looks[i].parts.begin(); it != c.looks[i].parts.end(); ++it)
                    if (const int k = s.indexOf(it.key()); k >= 0)
                        it->put(&st->pose[k], w[i]);
        if (c.blend) { // between two views it isn't seen in, it isn't seen either
            QHash<QString, double> gone;
            for (int i = 0; i < c.looks.size(); ++i)
                if (w[i] > 1e-6)
                    for (auto it = c.looks[i].parts.begin(); it != c.looks[i].parts.end(); ++it)
                        if (it->gone)
                            gone[it.key()] += it->atOnce && w[i] > 1e-3 ? 1 : w[i];
            for (auto it = gone.begin(); it != gone.end(); ++it)
                if (const int k = s.indexOf(it.key()); k >= 0 && it.value() >= 0.6)
                    st->pose[k].opacity = 0;
        }
        for (auto o = own.begin(); o != own.end(); ++o)
            blend(c, w, s.parts[o.key()].id, o.value(), &st->pose[o.key()]);
    }
    for (const Helper& h : s.helpers) {
        const int root = s.indexOf(h.root);
        if (root >= 0 && h.kind == Helper::Breathe && active(h, f))
            breathe(s, h, f, root, st);
        if (root >= 0 && h.kind == Helper::Blink && active(h, f))
            blink(h, f, s.parts[root], s.parts[root].drawingIndex(f), &st->pose[root]);
    }
    s.place(st);
    for (const Helper& h : s.helpers)
        if (const int root = s.indexOf(h.root); root >= 0 && h.on && h.kind == Helper::Walk)
            walk(s, h, f, root, st);
}

void swing(const Scene& s, int f, Stand* st)
{
    QList<std::pair<int, const Helper*>> all;
    for (const Helper& h : s.helpers)
        if (const int i = s.indexOf(h.root); i >= 0 && h.on && h.kind == Helper::Swing)
            all.append({i, &h});
    if (all.isEmpty())
        return;
    std::stable_sort(all.begin(), all.end(), [&](const auto& a, const auto& b) { return depth(s, a.first) < depth(s, b.first); });
    // Worked out from the first frame on and kept: the same scene always moves the same way.
    static std::mutex lock;
    static std::map<quint64, std::shared_ptr<Swung>> kept;
    static QList<quint64> order;
    std::shared_ptr<Swung> k;
    {
        const quint64 key = content(s);
        std::lock_guard<std::mutex> l(lock);
        auto& slot = kept[key];
        if (!slot)
            slot = std::make_shared<Swung>();
        k = slot;
        order.removeAll(key);
        order.append(key);
        while (order.size() > 12)
            kept.erase(order.takeFirst());
    }
    std::lock_guard<std::mutex> l(k->lock);
    if (k->chains.isEmpty())
        for (const auto& [i, h] : std::as_const(all))
            k->chains.append({i, nullptr, {}, {}, {}});
    f = std::clamp(f, 1, s.length);
    while (k->angles.size() < f) {
        const int now = int(k->angles.size()) + 1;
        Stand t = still(s, now);
        QList<QPointF> angles;
        for (int c = 0; c < all.size(); ++c) {
            const auto& [i, h] = all[c];
            Chain& chain = k->chains[c];
            QList<QPointF> from;
            const QList<QPointF> rest = ends(s.parts[i], t, i, &from);
            if (chain.at.size() != rest.size()) {
                chain.at = chain.last = rest;
                chain.speed.fill({}, rest.size());
            }
            const int first = int(angles.size());
            for (int e = 0; e < rest.size(); ++e) {
                const double w = 2 * M_PI / std::max(2.0, h->every * (1 + 0.22 * e)), damp = 2 * 0.22 * w;
                constexpr int parts = 6;
                QPointF x = chain.at[e], v = chain.speed[e];
                for (int n = 1; n <= parts; ++n) {
                    const QPointF r = chain.last[e] + (rest[e] - chain.last[e]) * n / parts;
                    v += ((r - x) * w * w - v * damp) / parts;
                    x += v / parts;
                }
                const double most = length(rest[e] - from[e]) * 1.6; // (a jump cut doesn't throw it around)
                if (const double away = length(x - rest[e]); away > most && away > 0) {
                    x = rest[e] + (x - rest[e]) * (most / away);
                    v *= 0.5;
                }
                chain.at[e] = x;
                chain.speed[e] = v;
                const QPointF arm = rest[e] - from[e];
                double a = length(arm) > 1e-6 ? turned(arm, arm + (x - rest[e])) : 0;
                a = 65 * std::tanh(a * h->amount / 65);
                angles.append({active(*h, now) ? a : 0, 0});
            }
            chain.last = rest;
            applySwing(s, i, angles, first, &t);
            s.place(&t);
        }
        k->angles.append(angles);
    }
    int first = 0;
    for (const auto& [i, h] : std::as_const(all)) {
        const Part& p = s.parts[i];
        applySwing(s, i, k->angles[f - 1], first, st);
        first += p.bend.kind == Bend::Bones && p.bend.points.size() > 1 ? int(p.bend.points.size()) - 1 : 1;
    }
    s.place(st);
}

int steps(const Scene& s, const Helper& h)
{
    const int end = h.last ? std::min(h.last, s.length) : s.length;
    return std::max(1, int(std::lround((end - h.first) / std::max(1.0, h.every))));
}
double walks(const Scene& s, const Helper& h) { return h.inPlace ? 0 : (steps(s, h) - 1) * h.step; }

double legLength(const Scene& s, int root, int frame)
{
    const Stand st = s.stand(frame, false, false);
    double out = 0;
    for (const char* side : {"l", "r"})
        if (const Leg l = leg(s, root, side); l.any()) {
            QPointF a, b, c;
            measure(s, st, l, &a, &b, &c);
            out = std::max(out, length(b - a) + length(c - b));
        }
    return out;
}

bool toPoses(Scene* s, const QString& id)
{
    Scene with = *s, without = *s;
    const auto isHelper = [&](const Helper& h) { return h.id == id; };
    const auto isControl = [&](const Control& c) { return c.id == id; };
    if (!without.helpers.removeIf(isHelper)) {
        for (Control& c : without.controls) // (the board stays, only its movement goes)
            if (c.id == id)
                c.keys.clear();
        if (std::none_of(s->controls.begin(), s->controls.end(), isControl))
            return false;
    }
    QList<QList<Pose>> next(s->parts.size());
    QList<bool> changed(s->parts.size(), false);
    for (int f = 1; f <= s->length; ++f) {
        const Stand a = with.stand(f), b = without.stand(f);
        for (int i = 0; i < s->parts.size(); ++i) {
            const Part& p = s->parts[i];
            Pose q = p.pose(f);
            const Change c = Change::between(b.pose[i], a.pose[i]);
            const bool own = p.hasPose(f) && p.lookFrame(f) == f, moves = c.any();
            changed[i] = changed[i] || moves;
            const int d = q.drawing;
            Change plain = c;
            plain.from = b.pose[i].drawing;
            plain.put(&q, 1);
            if (c.drawing < 0)
                q.drawing = d;
            else
                q.drawing = c.drawing;
            q.blend = a.pose[i].blend;
            q.blendFrom = a.pose[i].blendFrom;
            q.blendTo = a.pose[i].blendTo;
            if (q.opacity > 0 && a.pose[i].opacity == 0)
                q.opacity = 0;
            q.frame = f;
            q.move = Pose::Hold;
            if (!own && q.pin == Pose::PinHere)
                q.pin = Pose::PinGoesOn;
            if (own || next[i].isEmpty() || !q.sameLook(next[i].last()))
                next[i].append(q);
        }
    }
    for (int i = 0; i < s->parts.size(); ++i)
        if (changed[i]) {
            without.parts[i].poses = next[i];
            without.parts[i].loopFrom = without.parts[i].loopTo = 0;
            without.parts[i].loopAll = false;
        }
    *s = without;
    return true;
}

// ---- Who is who
const QList<Role>& roles()
{
    static const QList<Role> all{{"", "(nothing special)"}, {"body", "Body"}, {"head", "Head"}, {"eye-l", "Left eye"}, {"eye-r", "Right eye"}, {"eyes", "Both eyes"},
                                 {"brow-l", "Left eyebrow"}, {"brow-r", "Right eyebrow"}, {"mouth", "Mouth"}, {"nose", "Nose"}, {"hair", "Hair"}, {"ear-l", "Left ear"},
                                 {"ear-r", "Right ear"}, {"arm-l", "Left arm (whole or upper)"}, {"arm-r", "Right arm (whole or upper)"}, {"forearm-l", "Left forearm"},
                                 {"forearm-r", "Right forearm"}, {"hand-l", "Left hand"}, {"hand-r", "Right hand"}, {"thigh-l", "Left leg (whole or upper)"},
                                 {"thigh-r", "Right leg (whole or upper)"}, {"shin-l", "Left lower leg"}, {"shin-r", "Right lower leg"}, {"foot-l", "Left foot"},
                                 {"foot-r", "Right foot"}, {"tail", "Tail"}, {"clothes", "Clothes that swing"}};
    return all;
}

QString guessRole(const QString& name)
{
    QString n = name;
    n.replace(QRegularExpression("([a-z])([A-Z])"), "\\1 \\2");
    const QStringList w = n.toLower().split(QRegularExpression("[^a-z]+"), Qt::SkipEmptyParts);
    const QString all = " " + w.join(' ') + " ";
    auto has = [&](std::initializer_list<const char*> l) {
        for (const char* t : l)
            if (all.contains(QString(" %1 ").arg(t)))
                return true;
        return false;
    };
    const QString side = has({"left", "l", "far", "back"}) ? "-l" : has({"right", "r", "near", "front"}) ? "-r" : "-?";
    const bool lower = has({"lower", "low"});
    if (has({"eyebrow", "brow", "eyebrows", "brows"}))
        return "brow" + side;
    if (has({"eyes"}))
        return "eyes";
    if (has({"eye"}))
        return "eye" + side;
    if (has({"mouth", "lips"}))
        return "mouth";
    if (has({"nose"}))
        return "nose";
    if (has({"hair", "bangs", "ponytail", "braid", "pigtail"}))
        return "hair";
    if (has({"ear", "ears"}))
        return "ear" + side;
    if (has({"head", "face"}))
        return "head";
    if (has({"hand", "fist", "paw"}))
        return "hand" + side;
    if (has({"forearm"}) || (lower && has({"arm"})))
        return "forearm" + side;
    if (has({"arm", "sleeve"}))
        return "arm" + side;
    if (has({"foot", "shoe", "boot"}))
        return "foot" + side;
    if (has({"shin", "calf"}) || (lower && has({"leg"})))
        return "shin" + side;
    if (has({"leg", "thigh"}))
        return "thigh" + side;
    if (has({"tail"}))
        return "tail";
    if (has({"skirt", "cape", "scarf", "coat", "cloak", "dress", "tie"}))
        return "clothes";
    if (has({"body", "torso", "chest", "trunk"}))
        return "body";
    return {};
}

int guessRoles(Scene* s, int root)
{
    const Stand st = s->stand(1, false, false);
    int found = 0;
    QHash<QString, QList<int>> open; // without a side
    for (int i : s->family(root)) {
        Part& p = s->parts[i];
        if (!p.role.isEmpty())
            continue;
        QString r = guessRole(p.name);
        if (r.isEmpty() && i == root && s->family(root).size() > 3)
            r = "body";
        if (r.endsWith("-?")) {
            open[r.chopped(2)].append(i);
            continue;
        }
        p.role = r;
        found += !r.isEmpty();
    }
    for (auto it = open.begin(); it != open.end(); ++it) {
        auto x = [&](int i) { return st.to[i].map(center(s->parts[i], st.pose[i].drawing)).x(); };
        std::sort(it->begin(), it->end(), [&](int a, int b) { return x(a) < x(b); });
        for (int i : std::as_const(*it)) {
            const bool taken = find(*s, root, it.key() + "-l") >= 0;
            if (taken && find(*s, root, it.key() + "-r") >= 0)
                break;
            s->parts[i].role = it.key() + (taken ? "-r" : "-l");
            ++found;
        }
    }
    return found;
}

int rootOf(const Scene& s, int i)
{
    for (int guard = 0; i >= 0 && s.parentOf(i) >= 0 && guard < 256; ++guard)
        i = s.parentOf(i);
    return i;
}

int find(const Scene& s, int root, const QString& role)
{
    for (int i : s.family(root))
        if (s.parts[i].role == role)
            return i;
    return -1;
}

} // namespace Asp::Character

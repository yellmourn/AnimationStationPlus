#include "Rig.h"

#include "Bend.h"
#include "Character.h"
#include "ProjectFile.h"

#include <QLineF>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <functional>

namespace Asp::Rig {
namespace {
double length(const QPointF& v) { return std::hypot(v.x(), v.y()); }
DrawingPtr nothing()
{
    static const DrawingPtr none = [] {
        QImage i(1, 1, QImage::Format_ARGB32_Premultiplied);
        i.fill(Qt::transparent);
        return Drawing::fromImage("none", i, "none");
    }();
    return none;
}
// Its place in the picture stays although what it is attached to has changed.
void keepPlace(Scene* s, int i, int frame, const QTransform& place)
{
    bool ok = false;
    const QTransform in = s->stand(frame, false, false).outer[i].inverted(&ok);
    if (ok)
        s->parts[i].poseForEdit(frame).setMatrix(place * in, s->parts[i].pivot);
}
bool faceRole(const QString& r)
{
    for (const char* f : {"eye", "brow", "mouth", "nose", "ear", "hair"})
        if (r.startsWith(QLatin1String(f)))
            return true;
    return false;
}
QString sideOf(const QString& role) { return role.endsWith("-l") || role.endsWith("-r") ? role.right(1) : QString(); }
QString roleOf(const Part& p) { return p.role.isEmpty() ? Character::guessRole(p.name) : p.role; }
double toBone(const QPointF& p, const QLineF& l)
{
    const QPointF d = l.p2() - l.p1(), v = p - l.p1();
    const double n = QPointF::dotProduct(d, d), t = n > 0 ? std::clamp(QPointF::dotProduct(v, d) / n, 0.0, 1.0) : 0;
    return length(v - d * t);
}
bool inside(const Drawing& d, const QPointF& at)
{
    const QPoint p = QPoint(int(std::floor(at.x())), int(std::floor(at.y()))) - d.at;
    return d.image.rect().contains(p) && qAlpha(d.image.pixel(p)) > 16;
}
// The same for one bone. What lies beside it on one side (an arm along the body) does little harm: the thin places count.
double measuredOne(const Drawing& d, const QLineF& l, double spare)
{
    QList<double> all;
    const double len = l.length();
    for (double t : {0.25, 0.4, 0.55, 0.7, 0.85})
        for (int side : {-1, 1}) {
            const QPointF from = l.pointAt(t), n = QPointF(-l.dy(), l.dx()) / std::max(1e-6, len);
            double w = 0;
            while (w < len * 1.2 && inside(d, from + n * side * w))
                w += 1;
            if (w > 1)
                all.append(w);
        }
    if (all.size() < 4)
        return spare;
    std::sort(all.begin(), all.end());
    return std::max(4.0, all[all.size() / 5]);
}
// Each side of every bone: how far the picture goes there. The middle one of all of them counts, so a wide hand or a body next to it does no harm.
double measured(const Drawing& d, const QList<QLineF>& bones)
{
    QList<double> all;
    for (const QLineF& l : bones) {
        const double len = l.length();
        if (len < 1)
            continue;
        const QPointF n = QPointF(-l.dy(), l.dx()) / len;
        for (double t : {0.25, 0.4, 0.55, 0.7, 0.85})
            for (int side : {-1, 1}) {
                const QPointF from = l.pointAt(t);
                double w = 0;
                while (w < len * 0.8 && inside(d, from + n * side * w))
                    w += 1;
                if (w > 1)
                    all.append(w);
            }
    }
    return all.isEmpty() ? std::max(8.0, std::min(d.image.width(), d.image.height()) / 4.0) : std::max(4.0, Bending::median(all));
}
} // namespace

int baseOf(const Scene& s, int part)
{
    const int r = part < 0 ? -1 : Character::rootOf(s, part);
    return r >= 0 && s.parts[r].kind == Part::Base ? r : -1;
}

QLineF line(const Scene& s, const Stand& st, int i) { return {st.to[i].map(s.parts[i].pivot), st.to[i].map(s.parts[i].tip)}; }

QRectF box(const Scene& s, const Stand& st, int part)
{
    bool ok = false;
    const QTransform in = st.to[part].inverted(&ok);
    QRectF b;
    for (int i : s.family(part)) {
        const Part& p = s.parts[i];
        const QTransform t = st.to[i] * in;
        if (p.kind == Part::Bone) {
            const QPointF a = t.map(p.pivot), z = t.map(p.tip);
            b |= QRectF(a, z).normalized().adjusted(-1, -1, 1, 1);
        } else if (const Drawing* d = p.drawings.value(st.pose[i].drawing).get(); d && !d->empty()) {
            b |= t.mapRect(QRectF(d->rect()));
        }
    }
    return b.isEmpty() ? QRectF(-40, -40, 80, 80) : b;
}

QRectF seen(const Scene& s, const Stand& st, const QList<int>& parts)
{
    QRectF all;
    for (int i : parts) {
        const Part& p = s.parts[i];
        const Drawing* d = p.kind == Part::Picture ? p.drawings.value(st.pose[i].drawing).get() : nullptr;
        if (!d || d->empty())
            continue;
        const QImage& m = d->image;
        QRect in;
        for (int y = 0; y < m.height(); ++y) {
            const QRgb* l = reinterpret_cast<const QRgb*>(m.constScanLine(y));
            int a = 0, z = m.width() - 1;
            while (a <= z && qAlpha(l[a]) < 16)
                ++a;
            while (z > a && qAlpha(l[z]) < 16)
                --z;
            if (a <= z)
                in |= QRect(QPoint(a, y), QPoint(z, y));
        }
        if (!in.isEmpty())
            all |= st.to[i].mapRect(QRectF(in.translated(d->at)));
    }
    return all;
}

Part bone(const QString& name, const QPointF& tip)
{
    Part p;
    p.kind = Part::Bone;
    p.id = newId();
    p.name = name;
    p.tip = tip;
    p.onion = false;
    p.drawings = {nothing()};
    p.poses = {Pose()};
    return p;
}

int addBase(Scene* s, int root, const QString& name, const QPointF& at, int frame)
{
    Part b = bone(name, {});
    b.kind = Part::Base;
    b.color = partColor(0);
    b.poses[0].pos = at;
    int i = root < 0 ? 0 : root;
    if (root >= 0)
        for (int k : s->family(root))
            i = std::min(i, k);
    s->parts.insert(i, b);
    if (root >= 0)
        s->attach(s->indexOf(s->parts[root + 1].id), i, frame, false);
    return i;
}

bool joined(const Scene& s, int i)
{
    const int up = s.parentOf(i);
    return up >= 0 && s.parts[i].kind == Part::Bone && s.parts[up].kind == Part::Bone && length(s.parts[i].poses.first().pos - s.parts[up].tip) < 0.5;
}

int addBone(Scene* s, int parent, const QPointF& from, const QPointF& to, int frame, const QString& name)
{
    Part b = bone(name, {1, 0});
    b.color = parent >= 0 && s->parts[parent].kind == Part::Bone ? s->parts[parent].color : partColor(int(s->parts.size()));
    b.parent = parent >= 0 ? s->parts[parent].id : QString();
    b.role = Character::guessRole(name);
    if (b.role.endsWith("-?") || faceRole(b.role))
        b.role.clear();
    // In the list: below the base and the bones that are there already
    int i = 0;
    const int base = parent < 0 ? -1 : baseOf(*s, parent);
    if (base >= 0)
        i = base + 1;
    if (parent >= 0)
        i = std::max(i, parent + 1);
    while (i < s->parts.size() && s->parts[i].kind == Part::Bone && parent >= 0 && s->family(parent).contains(i))
        ++i;
    s->parts.insert(i, b);
    setBone(s, i, frame, from, to);
    return i;
}

// was = how everything stood before the first bone changed: what hangs on the bones stays there, all the way down
static void placeBone(Scene* s, int i, int frame, const QPointF& from, const QPointF& to, const Stand& was)
{
    const QString id = s->parts[i].id;
    QList<int> children, follow;
    for (int c = 0; c < s->parts.size(); ++c)
        if (s->parts[c].parent == id)
            (joined(*s, c) ? follow : children).append(c);
    Part& p = s->parts[i];
    Pose& q = p.poseForEdit(frame);
    bool ok = false;
    const QTransform in = s->stand(frame, false, false).outer[i].inverted(&ok);
    if (!ok)
        return;
    // Every bone is set up without an angle of its own: its tip tells where it goes.
    q.angle = q.slant = 0;
    q.sx = q.sy = 1;
    p.pivot = {};
    q.pos = in.map(from);
    p.tip = in.map(to) - q.pos;
    if (length(p.tip) < 1)
        p.tip = {1, 0};
    p.anchor = q.pos;
    for (int c : std::as_const(children))
        keepPlace(s, c, frame, was.to[c]);
    for (int c : std::as_const(follow)) { // only its start moves
        const QPointF end = was.to[c].map(s->parts[c].tip);
        placeBone(s, c, frame, to, end, was);
    }
    for (int c : children + follow)
        s->parts[c].anchor = s->parts[c].pose(frame).pos;
}

void setBone(Scene* s, int i, int frame, const QPointF& from, const QPointF& to) { placeBone(s, i, frame, from, to, s->stand(frame, false, false)); }

// ---- Pictures on bones
QList<int> bonesOf(const Scene& s, int i)
{
    QList<int> out;
    const Part& p = s.parts[i];
    for (const QString& id : p.bend.drivers)
        if (const int b = id.isEmpty() ? -1 : s.indexOf(id); b >= 0)
            out.append(b);
    if (out.isEmpty())
        if (const int up = s.parentOf(i); up >= 0 && s.parts[up].kind == Part::Bone)
            out.append(up);
    return out;
}

double width(const Part& p)
{
    QList<double> w;
    for (const Envelope& e : p.bend.around)
        w << e.left[0] << e.left[1] << e.right[0] << e.right[1];
    return std::max(4.0, Bending::median(w));
}

void connect(Scene* s, int picture, const QList<int>& chosen, int frame)
{
    const Stand st = s->stand(frame, false, false);
    const QTransform place = st.to[picture];
    const QString id = s->parts[picture].id;
    QHash<QString, Envelope> weights; // what was set before stays
    {
        const Bend& b = s->parts[picture].bend;
        if (b.kind == Bend::Bones && b.around.size() == b.points.size())
            for (int k = 0; k < b.drivers.size(); ++k)
                if (!b.drivers[k].isEmpty())
                    weights.insert(b.drivers[k], b.around[k]);
    }
    const double stiff = s->parts[picture].bend.skin() ? s->parts[picture].bend.stiff : 1.6;
    auto clear = [&] {
        Part& p = s->parts[picture];
        p.bend = {};
        for (Pose& q : p.poses)
            q.bend.clear();
    };
    QSet<int> set;
    for (int b : chosen)
        if (b >= 0 && s->parts[b].kind == Part::Bone)
            set.insert(b);
    if (set.size() < 2) { // one bone, or none: then it goes to the base
        if (s->parts[picture].bend.skin())
            clear();
        const int to = set.isEmpty() ? baseOf(*s, picture) : *set.begin();
        if (to == picture || (to >= 0 && !s->canAttach(picture, to)))
            return;
        s->attach(picture, to, frame, false);
        s->parts[picture].fixed = !set.isEmpty() && !faceRole(roleOf(s->parts[picture]));
        return;
    }
    // Everything between them belongs to it too
    auto way = [&](int b) {
        QList<int> up;
        for (int i = b, guard = 0; i >= 0 && guard < 256; i = s->parentOf(i), ++guard)
            up.prepend(i);
        return up;
    };
    QList<int> common = way(*set.begin());
    for (int b : std::as_const(set)) {
        const QList<int> w = way(b);
        int n = 0;
        while (n < common.size() && n < w.size() && common[n] == w[n])
            ++n;
        common.resize(n);
    }
    if (common.isEmpty())
        return; // (of two characters)
    const int top = common.last();
    for (int b : QList<int>(set.begin(), set.end()))
        for (int i = b; i != top; i = s->parentOf(i))
            set.insert(i);
    const bool onBone = s->parts[top].kind == Part::Bone;
    set.remove(top);
    bool ok = false;
    const QTransform in = place.inverted(&ok);
    if (!ok)
        return;
    clear();
    Bend b;
    b.kind = Bend::Bones;
    b.stiff = stiff;
    auto add = [&](const QPointF& at, int parent, const QString& driver, double zero) {
        b.points.append(at);
        b.parents.append(parent);
        b.drivers.append(driver);
        b.zero.append(zero);
        return int(b.points.size()) - 1;
    };
    QList<QLineF> lines;
    auto lineOf = [&](int i) { return in.map(line(*s, st, i)); };
    const std::function<void(int, int)> grow = [&](int bone, int end) { // end = the point at the tip of `bone`
        for (int c : s->family(bone)) {
            if (s->parentOf(c) != bone || !set.contains(c))
                continue;
            const QLineF l = lineOf(c);
            const int start = length(l.p1() - b.points[end]) < 0.5 ? end : add(l.p1(), end, {}, 0);
            lines.append(l);
            grow(c, add(l.p2(), start, s->parts[c].id, st.pose[c].angle));
        }
    };
    if (onBone) {
        const QLineF l = lineOf(top);
        lines.append(l);
        add(l.p1(), -1, {}, 0);
        grow(top, add(l.p2(), 0, s->parts[top].id, st.pose[top].angle)); // (the picture lies on this one, so it never turns against it)
    } else {
        add(in.map(st.to[top].map(s->parts[top].pivot)), -1, {}, 0);
        grow(top, 0);
    }
    const double w = measured(*s->parts[picture].drawings.value(st.pose[picture].drawing, s->parts[picture].drawings.first()), lines);
    // A whole figure: every bone gets its own width
    const bool figure = lines.size() > 5;
    QList<double> wide;
    double widest = w;
    const Drawing& seenNow = *s->parts[picture].drawings.value(st.pose[picture].drawing, s->parts[picture].drawings.first());
    for (int k = 0; k < b.points.size(); ++k) {
        wide.append(figure && b.parents[k] >= 0 && !b.drivers[k].isEmpty() ? measuredOne(seenNow, {b.points[b.parents[k]], b.points[k]}, w) : w);
        if (const int up = b.parents[k]; figure && up > 0 && !b.parents.contains(k)) // (a hand whose bone lies half outside of it isn't thinner than the arm)
            wide[k] = std::max(wide[k], wide[up] * 0.8);
        widest = std::max(widest, wide.last());
    }
    for (int k = 0; k < b.points.size(); ++k) {
        Envelope e;
        e.left[0] = e.left[1] = e.right[0] = e.right[1] = wide[k];
        if (figure && wide[k] < widest * 0.6 && !b.parents.contains(k)) { // the last one of an arm: the hand beyond its end belongs to it
            const QLineF l(b.points[b.parents[k]], b.points[k]);
            const QPointF u = (l.p2() - l.p1()) / std::max(1e-6, l.length());
            double run = 0;
            while (run < l.length() && inside(seenNow, l.p2() + u * run))
                run += 1;
            e.left[1] = e.right[1] = std::max(wide[k] * 2, run * 1.2);
        }
        b.around.append(weights.value(b.drivers[k].isEmpty() ? QString("-") : b.drivers[k], e));
    }
    Part& p = s->parts[picture];
    p.parent = s->parts[top].id;
    p.bend = b;
    p.fixed = true;
    keepPlace(s, s->indexOf(id), frame, place);
    s->parts[picture].anchor = s->parts[picture].pose(frame).pos;
}

void reconnect(Scene* s, int root, int frame)
{
    for (int i : s->family(root))
        if (s->parts[i].bend.skin()) {
            // (not the one it lies on, when that was only added because it lies between the others: it is found again)
            connect(s, i, bonesOf(*s, i), frame);
        }
}

void letGo(Scene* s, int part)
{
    if (s->parts[part].kind != Part::Bone)
        return;
    const QString id = s->parts[part].id;
    const int up = s->parentOf(part);
    for (int i = 0; i < s->parts.size(); ++i) {
        if (!s->parts[i].bend.drivers.contains(id))
            continue;
        // Connected as it was set up, whatever it does in the animation
        Scene still = *s;
        for (Part& p : still.parts) {
            Pose q = p.rested ? p.rest : p.poses.first();
            q.frame = 1;
            q.move = Pose::Hold;
            p.poses = {q};
        }
        QList<int> left = bonesOf(*s, i);
        left.removeAll(part);
        if (left.isEmpty() && up >= 0)
            left.append(up);
        connect(&still, i, left, 1);
        Part& p = s->parts[i];
        const Part& now = still.parts[i];
        p.parent = now.parent;
        p.anchor = now.anchor;
        p.bend = now.bend;
        p.fixed = now.fixed;
        p.rest = now.poses.first();
        for (Pose& q : p.poses) {
            q.pos = p.rest.pos;
            q.angle = p.rest.angle;
            q.sx = p.rest.sx;
            q.sy = p.rest.sy;
            q.slant = p.rest.slant;
            q.bend.clear();
        }
    }
}

int boneAt(const Scene& s, int i, const QPointF& rest)
{
    const Part& p = s.parts[i];
    if (!p.bend.skin()) {
        const int up = s.parentOf(i);
        return up >= 0 && s.parts[up].kind == Part::Bone ? up : -1;
    }
    const QList<double> w = Bending::shares(p.bend, rest, Bending::ways(*p.drawings.first(), p.bend).get());
    int best = int(std::max_element(w.begin(), w.end()) - w.begin());
    while (best > 0 && p.bend.drivers[best].isEmpty())
        best = p.bend.parents[best];
    const int b = best > 0 ? s.indexOf(p.bend.drivers[best]) : -1;
    return b >= 0 ? b : s.parentOf(i) >= 0 && s.parts[s.parentOf(i)].kind == Part::Bone ? s.parentOf(i) : -1;
}

int connectAll(Scene* s, int root, int frame)
{
    const Stand st = s->stand(frame, false, false);
    QList<int> bones, pictures;
    for (int i : s->family(root)) {
        const Part& p = s->parts[i];
        if (p.kind == Part::Bone)
            bones.append(i);
        const int up = s->parentOf(i);
        if (p.kind == Part::Picture && (up < 0 || s->parts[up].kind == Part::Base) && !p.drawings.value(st.pose[i].drawing, p.drawings.first())->empty())
            pictures.append(i);
    }
    if (bones.isEmpty())
        return 0;
    int done = 0;
    for (int i : std::as_const(pictures)) {
        const Part& p = s->parts[i];
        const QString role = roleOf(p), side = sideOf(role);
        const Drawing& d = *p.drawings.value(st.pose[i].drawing, p.drawings.first());
        QList<int> may;
        for (int b : std::as_const(bones)) {
            const QString other = sideOf(roleOf(s->parts[b]));
            if (side.isEmpty() || other.isEmpty() || side == other)
                may.append(b);
        }
        if (may.isEmpty())
            may = bones;
        if (faceRole(role)) // eyes and hair go with the head
            if (const int head = Character::find(*s, root, "head"); head >= 0 && s->parts[head].kind == Part::Bone) {
                connect(s, i, {head}, frame);
                ++done;
                continue;
            }
        // A picture of the whole figure: all bones that lie in it, also the thin ones
        {
            bool ok = false;
            const QTransform back = st.to[i].inverted(&ok);
            QList<int> within;
            int most = 0;
            for (int b : std::as_const(bones)) {
                const QLineF l = back.map(line(*s, st, b));
                int in = 0;
                for (int k = 0; k <= 20; ++k)
                    in += inside(d, l.pointAt(k / 20.0));
                most += in > 12;
                if (in > 7)
                    within.append(b);
            }
            if (ok && bones.size() > 3 && most * 10 >= bones.size() * 6) {
                connect(s, i, within, frame);
                ++done;
                continue;
            }
        }
        QHash<int, int> count;
        int all = 0;
        const int step = std::max(1, int(std::sqrt(double(d.image.width()) * d.image.height() / 1500)));
        QList<QLineF> lines;
        for (int b : std::as_const(may))
            lines.append(line(*s, st, b));
        for (int y = step / 2; y < d.image.height(); y += step)
            for (int x = step / 2; x < d.image.width(); x += step) {
                if (qAlpha(d.image.pixel(x, y)) < 32)
                    continue;
                const QPointF at = st.to[i].map(QPointF(x, y) + d.at);
                int best = 0;
                double far = 1e30;
                for (int k = 0; k < lines.size(); ++k)
                    if (const double away = toBone(at, lines[k]); away < far) {
                        far = away;
                        best = k;
                    }
                ++count[may[best]];
                ++all;
            }
        if (!all)
            continue;
        QList<int> on;
        int top = may.first();
        for (auto it = count.begin(); it != count.end(); ++it) {
            if (it.value() > count.value(top))
                top = it.key();
            if (it.value() >= all * 0.1)
                on.append(it.key());
        }
        // A forearm lies mostly on the bone of the forearm, also when its elbow reaches over the next one
        const double most = double(count.value(top)) / all;
        const bool named = !role.isEmpty() && role == roleOf(s->parts[top]);
        if (most > (named ? 0.6 : 0.8) || on.size() < 2)
            on = {top};
        connect(s, i, on, frame);
        ++done;
    }
    return done;
}

// ---- Ready skeletons
const QList<Ready>& ready()
{
    static const QList<Ready> all{{"front", "Person, from the front", "Body, head, arms and legs"},
                                  {"side", "Person, from the side", "Facing right. Knees and elbows only bend the way they do in life"},
                                  {"four", "Animal on four legs", "From the side, facing right, with a tail"},
                                  {"tail", "Tail, rope or tentacle", "Six bones in a row"}};
    return all;
}

int addReady(Scene* s, int base, const QString& id, const QRectF& w, int frame)
{
    struct B {
        const char *name, *role, *on;
        double x0, y0, x1, y1;
        double least = 0, most = 0; // limits in degrees, both 0 = none
    };
    static const QHash<QString, QList<B>> all{
        {"front",
         {{"Body", "body", "", .5, .56, .5, .30}, {"Head", "head", "Body", .5, .27, .5, .04, -50, 50},
          {"Left upper arm", "arm-l", "Body", .32, .31, .24, .43}, {"Left forearm", "forearm-l", "Left upper arm", .24, .43, .17, .54, -150, 150}, {"Left hand", "hand-l", "Left forearm", .17, .54, .13, .61, -80, 80},
          {"Right upper arm", "arm-r", "Body", .68, .31, .76, .43}, {"Right forearm", "forearm-r", "Right upper arm", .76, .43, .83, .54, -150, 150}, {"Right hand", "hand-r", "Right forearm", .83, .54, .87, .61, -80, 80},
          {"Left thigh", "thigh-l", "Body", .42, .57, .40, .75}, {"Left shin", "shin-l", "Left thigh", .40, .75, .39, .93, -150, 150}, {"Left foot", "foot-l", "Left shin", .39, .93, .33, .985, -60, 60},
          {"Right thigh", "thigh-r", "Body", .58, .57, .60, .75}, {"Right shin", "shin-r", "Right thigh", .60, .75, .61, .93, -150, 150}, {"Right foot", "foot-r", "Right shin", .61, .93, .67, .985, -60, 60}}},
        {"side",
         {{"Body", "body", "", .5, .55, .5, .29}, {"Head", "head", "Body", .5, .26, .53, .05, -50, 50},
          {"Far upper arm", "arm-l", "Body", .5, .30, .47, .43}, {"Far forearm", "forearm-l", "Far upper arm", .47, .43, .53, .55, -145, 15}, {"Far hand", "hand-l", "Far forearm", .53, .55, .57, .61, -80, 80},
          {"Near upper arm", "arm-r", "Body", .5, .30, .46, .43}, {"Near forearm", "forearm-r", "Near upper arm", .46, .43, .52, .55, -145, 15}, {"Near hand", "hand-r", "Near forearm", .52, .55, .56, .61, -80, 80},
          {"Far thigh", "thigh-l", "Body", .5, .56, .52, .75}, {"Far shin", "shin-l", "Far thigh", .52, .75, .49, .93, -10, 145}, {"Far foot", "foot-l", "Far shin", .49, .93, .62, .985, -45, 50},
          {"Near thigh", "thigh-r", "Body", .5, .56, .51, .75}, {"Near shin", "shin-r", "Near thigh", .51, .75, .48, .93, -10, 145}, {"Near foot", "foot-r", "Near shin", .48, .93, .61, .985, -45, 50}}},
        {"four",
         {{"Body", "body", "", .26, .42, .70, .42}, {"Neck", "", "Body", .70, .40, .80, .24, -50, 50}, {"Head", "head", "Neck", .80, .24, .97, .26, -50, 50},
          {"Tail", "tail", "Body", .24, .38, .12, .30}, {"Tail end", "", "Tail", .12, .30, .02, .24},
          {"Far front leg", "", "Body", .66, .50, .67, .72}, {"Far front shin", "", "Far front leg", .67, .72, .66, .92, -20, 130}, {"Far front paw", "", "Far front shin", .66, .92, .73, .98, -50, 50},
          {"Near front leg", "", "Body", .64, .50, .65, .72}, {"Near front shin", "", "Near front leg", .65, .72, .64, .92, -20, 130}, {"Near front paw", "", "Near front shin", .64, .92, .71, .98, -50, 50},
          {"Far hind leg", "", "Body", .30, .50, .33, .71}, {"Far hind shin", "", "Far hind leg", .33, .71, .27, .92, -50, 110}, {"Far hind paw", "", "Far hind shin", .27, .92, .35, .98, -50, 50},
          {"Near hind leg", "", "Body", .28, .50, .31, .71}, {"Near hind shin", "", "Near hind leg", .31, .71, .25, .92, -50, 110}, {"Near hind paw", "", "Near hind shin", .25, .92, .33, .98, -50, 50}}},
        {"tail",
         {{"Link 1", "", "", .5, .02, .5, .18}, {"Link 2", "", "Link 1", .5, .18, .5, .34}, {"Link 3", "", "Link 2", .5, .34, .5, .5}, {"Link 4", "", "Link 3", .5, .5, .5, .66},
          {"Link 5", "", "Link 4", .5, .66, .5, .82}, {"Link 6", "", "Link 5", .5, .82, .5, .98}}}};
    QHash<QString, QString> ids;
    int count = 0;
    const QString baseId = s->parts[base].id;
    for (const B& b : all.value(id)) {
        auto at = [&](double x, double y) { return QPointF(w.x() + x * w.width(), w.y() + y * w.height()); };
        const int up = s->indexOf(*b.on ? ids.value(b.on) : baseId);
        const int i = addBone(s, up, at(b.x0, b.y0), at(b.x1, b.y1), frame, b.name);
        Part& p = s->parts[i];
        p.role = b.role;
        if (b.least != b.most) {
            p.limited = true;
            p.least = b.least;
            p.most = b.most;
        }
        ids.insert(b.name, p.id);
        ++count;
    }
    return count;
}

int fromParts(Scene* s, int root, int frame)
{
    // Which parts become joints, from the top down
    struct Joint {
        QString part, bone, up; // ids; up = the bone it grows from
        QPointF from, to;
        QString name, role;
    };
    const Stand st = s->stand(frame, false, false);
    QList<Joint> all;
    QHash<QString, QString> of;
    const QString base = s->parts[root].kind == Part::Base ? s->parts[root].id : QString();
    auto isJoint = [&](int i) {
        const Part& p = s->parts[i];
        return p.kind == Part::Picture && !p.bend.skin() && !faceRole(roleOf(p));
    };
    for (int i : s->family(root)) { // (parents come before what is attached to them)
        const int up = s->parentOf(i);
        if (!isJoint(i) || (up >= 0 && s->parts[up].kind == Part::Bone) || (up >= 0 && s->parts[up].kind == Part::Picture && !of.contains(s->parts[up].id)))
            continue;
        const Part& p = s->parts[i];
        Joint j;
        j.part = p.id;
        j.bone = newId();
        j.up = up >= 0 && s->parts[up].kind == Part::Picture ? of.value(s->parts[up].id) : base;
        j.name = p.name;
        j.role = roleOf(p).endsWith("-?") ? QString() : roleOf(p);
        j.from = st.to[i].map(p.pivot);
        of.insert(p.id, j.bone);
        // To the joint of what comes next, or to the end of the picture
        QList<int> next;
        static const QHash<QString, QString> goes{{"arm", "forearm"}, {"forearm", "hand"}, {"thigh", "shin"}, {"shin", "foot"}, {"body", "head"}};
        const QString role = j.role.section('-', 0, 0), side = sideOf(j.role);
        int chosen = -1;
        for (int c = 0; c < s->parts.size(); ++c)
            if (s->parentOf(c) == i && isJoint(c)) {
                next.append(c);
                const QString r = roleOf(s->parts[c]);
                if (!goes.value(role).isEmpty() && r == goes.value(role) + (side.isEmpty() ? QString() : "-" + side))
                    chosen = c;
            }
        if (chosen < 0 && next.size() == 1)
            chosen = next.first();
        QPointF to = st.to[i].map(Character::farEnd(p));
        if (chosen >= 0)
            if (const QPointF q = st.to[chosen].map(s->parts[chosen].pivot); length(q - j.from) > 3)
                to = q;
        j.to = to;
        all.append(j);
    }
    int at = base.isEmpty() ? -1 : s->indexOf(base);
    for (const Joint& j : std::as_const(all)) {
        const int up = j.up.isEmpty() ? at : s->indexOf(j.up), i = addBone(s, up, j.from, j.to, frame, j.name);
        s->parts[i].id = j.bone;
        s->parts[i].role = j.role;
    }
    for (const Joint& j : std::as_const(all)) {
        const int i = s->indexOf(j.part), b = s->indexOf(j.bone);
        s->attach(i, b, frame, false);
        s->parts[i].fixed = true;
        s->parts[i].role.clear(); // (the bone is the arm now)
    }
    return int(all.size());
}

int mirror(Scene* s, int from, double middle, int frame)
{
    auto flip = [&](const QPointF& p) { return QPointF(2 * middle - p.x(), p.y()); };
    auto other = [](QString n) {
        static const QList<std::pair<QString, QString>> words{{"Left", "Right"}, {"left", "right"}, {"Near", "Far"}, {"near", "far"}};
        for (const auto& [a, b] : words) {
            const QRegularExpression isA("\\b" + a + "\\b"), isB("\\b" + b + "\\b");
            if (n.contains(isA))
                return n.replace(isA, b);
            if (n.contains(isB))
                return n.replace(isB, a);
        }
        if (n.endsWith(" L") || n.endsWith(" R"))
            return n.chopped(1) + (n.endsWith("L") ? "R" : "L");
        return n + " (other side)";
    };
    QList<QString> bones, pictures;
    for (int i : s->family(from))
        if (s->parts[i].kind == Part::Bone)
            bones.append(s->parts[i].id);
    for (const Part& p : std::as_const(s->parts)) // pictures that lie on these bones only
        if (p.kind == Part::Picture) {
            const int i = s->indexOf(p.id);
            const QList<int> on = bonesOf(*s, i);
            const int up = s->parentOf(i);
            if (!on.isEmpty() && std::all_of(on.begin(), on.end(), [&](int b) { return bones.contains(s->parts[b].id); }))
                pictures.append(p.id);
            else if (up >= 0 && pictures.contains(s->parts[up].id))
                pictures.append(p.id);
        }
    QHash<QString, QString> now;
    int count = 0;
    for (const QString& id : std::as_const(bones)) {
        const int i = s->indexOf(id);
        const Part b = s->parts[i];
        const QLineF l{flip(s->stand(frame, false, false).to[i].map(b.pivot)), flip(s->stand(frame, false, false).to[i].map(b.tip))};
        const int n = addBone(s, s->indexOf(now.value(b.parent, b.parent)), l.p1(), l.p2(), frame, other(b.name));
        Part& p = s->parts[n];
        p.color = b.color;
        p.role = b.role.endsWith("-l") ? b.role.chopped(1) + "r" : b.role.endsWith("-r") ? b.role.chopped(1) + "l" : b.role;
        p.limited = b.limited;
        p.least = -b.most;
        p.most = -b.least;
        p.pulls = b.pulls;
        now.insert(id, p.id);
        ++count;
    }
    for (const QString& id : std::as_const(pictures)) {
        int i = s->indexOf(id);
        Part p = s->parts[i];
        const Bend was = p.bend;
        QList<QString> on;
        for (int b : bonesOf(*s, i))
            on.append(now.value(s->parts[b].id));
        const bool fixed = p.fixed;
        QTransform to = s->stand(frame, false, false).to[i];
        to *= QTransform(-1, 0, 0, 1, 2 * middle, 0);
        p.id = newId();
        p.name = other(p.name);
        p.role = p.role.endsWith("-l") ? p.role.chopped(1) + "r" : p.role.endsWith("-r") ? p.role.chopped(1) + "l" : p.role;
        const QString up = now.value(p.parent);
        now.insert(id, p.id);
        p.parent = up;
        if (was.skin()) {
            p.bend = {};
            p.parent.clear();
        }
        s->parts.insert(i, p);
        keepPlace(s, i, frame, to);
        s->parts[i].anchor = s->parts[i].pose(frame).pos;
        if (was.skin()) {
            QList<int> l;
            for (const QString& b : std::as_const(on))
                l.append(s->indexOf(b));
            connect(s, i, l, frame);
            Bend& b = s->parts[i].bend; // weights: left becomes right, because the picture itself isn't turned over
            b.stiff = was.stiff;
            for (int k = 0; k < b.drivers.size(); ++k)
                for (int n = 0; n < was.drivers.size() && n < was.around.size() && !b.drivers[k].isEmpty(); ++n)
                    if (now.value(was.drivers[n]) == b.drivers[k])
                        b.around[k] = was.around[n];
        }
        s->parts[i].fixed = fixed;
        ++count;
    }
    return count;
}

// ---- To the character creator and back
Scene takeOut(const Scene& s, int root, int frame)
{
    Scene out;
    out.id = newId();
    out.name = s.parts[root].name;
    out.length = out.loopStop = 2; // the second frame is for trying out
    out.background = s.background;
    QList<int> all = s.family(root);
    std::sort(all.begin(), all.end());
    for (int i : std::as_const(all)) {
        Part p = s.parts[i];
        Pose q = p.rested ? p.rest : p.pose(frame);
        if (i == root && !p.rested)
            q = p.pose(frame);
        q.frame = 1;
        q.move = Pose::Hold;
        q.pin = Pose::Free;
        q.drawing = std::clamp(p.rested ? p.rest.drawing : q.drawing, 0, int(p.drawings.size()) - 1);
        if (!p.rested && !p.bend.skin() && p.bend.any()) // bones of its own stay as they are bent
            q.bend = p.pose(frame).bend;
        p.poses = {q};
        p.rested = false;
        p.first = 1;
        p.last = p.loopFrom = p.loopTo = 0;
        p.loopAll = false;
        if (i == root)
            p.parent.clear();
        out.parts.append(p);
    }
    return out;
}

void putBack(Scene* s, const Scene& before, const Scene& after)
{
    // A bone that took the place of a picture's joint takes over how it was animated.
    QHash<QString, QString> taken; // bone -> picture
    for (const Part& p : after.parts) {
        const int up = after.parentOf(int(&p - after.parts.constData())), old = before.indexOf(p.id);
        if (up < 0 || old < 0 || !p.fixed || p.bend.skin() || after.parts[up].kind != Part::Bone || before.indexOf(after.parts[up].id) >= 0 || taken.contains(after.parts[up].id))
            continue;
        const int was = before.parentOf(old);
        if (was >= 0 && before.parts[was].kind == Part::Bone)
            continue;
        const Stand st = after.stand(1, false, false);
        if (length(st.to[up].map(QPointF()) - st.to[after.indexOf(p.id)].map(p.pivot)) < 1)
            taken.insert(after.parts[up].id, p.id);
    }
    auto moved = [](Pose q, const Pose& from, const Pose& to, double scale = 1) {
        q.pos = to.pos + (q.pos - from.pos) * scale;
        q.angle += to.angle - from.angle;
        q.slant += to.slant - from.slant;
        q.sx *= from.sx != 0 ? to.sx / from.sx : 1;
        q.sy *= from.sy != 0 ? to.sy / from.sy : 1;
        q.opacity = std::clamp(from.opacity > 0 ? q.opacity * to.opacity / from.opacity : to.opacity, 0.0, 1.0);
        q.order += to.order - from.order;
        return q;
    };
    QList<Part> next;
    for (const Part& now : after.parts) {
        Part p = now;
        const Pose rest = p.poses.first();
        const QString source = taken.value(p.id, p.id);
        const int old = s->indexOf(source), then = before.indexOf(source);
        p.poses = {rest};
        p.rest = rest;
        p.rested = true;
        if (old >= 0 && then >= 0) {
            const Part& was = s->parts[old];
            const Pose from = before.parts[then].poses.first();
            p.first = was.first;
            p.last = was.last;
            p.loopFrom = was.loopFrom;
            p.loopTo = was.loopTo;
            p.loopAll = was.loopAll;
            const bool driver = taken.contains(p.id), rider = taken.values().contains(p.id);
            double scale = 1;
            if (driver) { // positions were counted in the drawing it was attached to
                const Stand a = before.stand(1, false, false), b = after.stand(1, false, false);
                const double inner = std::sqrt(std::abs(b.outer[after.indexOf(p.id)].determinant()));
                scale = inner > 1e-9 ? std::sqrt(std::abs(a.outer[then].determinant())) / inner : 1;
            }
            p.poses.clear();
            for (const Pose& q : was.poses) {
                Pose n = p.bend.skin() ? rest : moved(q, from, rest, scale);
                if (driver) {
                    n.opacity = 1;
                    n.order = n.drawing = 0;
                    n.bend.clear();
                } else {
                    n.drawing = std::clamp(q.drawing, 0, int(p.drawings.size()) - 1);
                    n.bend = p.bend.skin() ? QList<QPointF>() : q.bend;
                    if (was.bend.skin() && !p.bend.skin())
                        n = [&] { Pose m = rest; m.drawing = n.drawing; m.opacity = n.opacity; return m; }();
                }
                if (rider) { // the bone moves now; this keeps which drawing shows
                    n.pos = rest.pos;
                    n.angle = rest.angle;
                    n.sx = rest.sx;
                    n.sy = rest.sy;
                    n.slant = rest.slant;
                }
                n.frame = q.frame;
                n.move = q.move;
                n.pin = rider || p.bend.skin() ? Pose::Free : q.pin;
                if ((rider || p.bend.skin()) && !p.poses.isEmpty() && n.sameLook(p.poses.last()))
                    continue;
                p.poses.append(n);
            }
            if (driver) {
                if (!was.loopAll) // (only its drawings repeated)
                    p.loopFrom = p.loopTo = 0;
            }
        }
        next.append(p);
    }
    for (auto it = taken.begin(); it != taken.end(); ++it)
        for (Helper& h : s->helpers)
            if (h.root == it.value() && h.kind != Helper::Blink)
                h.root = it.key();
    // What was taken away
    for (const Part& p : before.parts)
        if (after.indexOf(p.id) < 0) {
            s->helpers.removeIf([&](const Helper& h) { return h.root == p.id; });
            s->controls.removeIf([&](const Control& c) { return c.root == p.id; });
            for (Control& c : s->controls)
                for (Look& l : c.looks)
                    l.parts.remove(p.id);
        }
    // The places in the list: when the order of what was there is still the same, it keeps its places between the other parts.
    auto known = [&](const QString& id) { return before.indexOf(id) >= 0; };
    QStringList was, now;
    for (const Part& p : std::as_const(s->parts))
        if (known(p.id) && after.indexOf(p.id) >= 0)
            was.append(p.id);
    for (const Part& p : std::as_const(next))
        if (known(p.id))
            now.append(p.id);
    int first = 0;
    while (first < s->parts.size() && !known(s->parts[first].id))
        ++first;
    if (first == s->parts.size())
        first = 0; // (a new character)
    if (was == now && !now.isEmpty()) {
        s->parts.removeIf([&](const Part& p) { return known(p.id) && after.indexOf(p.id) < 0; });
        int at = std::min<int>(first, int(s->parts.size()));
        for (const Part& p : std::as_const(next)) {
            const int i = s->indexOf(p.id);
            if (i >= 0) {
                s->parts[i] = p;
                at = i + 1;
            } else {
                s->parts.insert(at++, p);
            }
        }
    } else {
        s->parts.removeIf([&](const Part& p) { return known(p.id); });
        first = std::min<int>(first, int(s->parts.size()));
        for (const Part& p : std::as_const(next))
            s->parts.insert(first++, p);
    }
}

// ---- Files
QByteArray toFile(const Scene& s, int root, int frame)
{
    Scene c = takeOut(s, root, frame);
    for (Part& p : c.parts) {
        p.rest = p.poses.first();
        p.rested = true;
        p.voice.clear();
    }
    for (Control k : s.controls)
        if (c.indexOf(k.root) >= 0) {
            k.keys.clear();
            c.controls.append(k);
        }
    for (Helper h : s.helpers)
        if (c.indexOf(h.root) >= 0 && h.kind != Helper::Walk) {
            h.first = 1;
            h.last = 0;
            c.helpers.append(h);
        }
    c.outfits = s.outfits;
    c.outfit = s.outfit;
    return ProjectFile::sceneToBytes(c);
}

int fromFile(Scene* s, const QByteArray& data, const QSize& size, QString* error)
{
    Scene c;
    if (!ProjectFile::sceneFromBytes(data, &c, error))
        return -1;
    if (c.parts.isEmpty()) {
        if (error)
            *error = "There is no character in this file.";
        return -1;
    }
    QHash<QString, QString> ids;
    for (const Part& p : std::as_const(c.parts))
        ids.insert(p.id, newId());
    for (Part& p : c.parts) {
        p.id = ids.value(p.id);
        p.parent = ids.value(p.parent);
        for (QString& d : p.bend.drivers)
            d = ids.value(d);
        if (!s->outfit.isEmpty() || !s->outfits.isEmpty()) // (outfits belong to the whole scene: it wears what it has on)
            p.wardrobe.clear();
    }
    if (s->outfits.isEmpty()) {
        s->outfits = c.outfits;
        s->outfit = c.outfit;
    }
    for (Control& k : c.controls) {
        k.id = newId();
        k.root = ids.value(k.root);
        for (Look& l : k.looks) {
            QHash<QString, Change> parts;
            for (auto it = l.parts.begin(); it != l.parts.end(); ++it)
                if (ids.contains(it.key()))
                    parts.insert(ids.value(it.key()), it.value());
            l.parts = parts;
        }
    }
    for (Helper& h : c.helpers) {
        h.id = newId();
        h.root = ids.value(h.root);
    }
    int root = 0;
    while (root < c.parts.size() && !c.parts[root].parent.isEmpty())
        ++root;
    if (root == c.parts.size())
        root = 0;
    // All of it in the picture
    const Stand st = c.stand(1, false, false);
    const QRectF b = st.to[root].mapRect(box(c, st, root));
    Part& r = c.parts[root];
    const double k = std::min({1.0, size.width() * 0.95 / b.width(), size.height() * 0.95 / b.height()});
    Pose& q = r.poses.first();
    const QPointF feet(b.center().x(), b.bottom()), to(size.width() / 2.0, std::min(size.height() * 0.97, std::max(feet.y(), b.height() * k)));
    q.pos = to + (q.pos - feet) * k;
    q.sx *= k;
    q.sy *= k;
    r.rest = q;
    const QString id = r.id;
    s->parts = c.parts + s->parts;
    s->controls += c.controls;
    s->helpers += c.helpers;
    return s->indexOf(id);
}

} // namespace Asp::Rig

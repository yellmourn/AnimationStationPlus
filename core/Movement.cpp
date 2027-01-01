#include "Movement.h"

#include "Character.h"
#include "SafeFile.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace Asp::Movements {
namespace {
double height(const Scene& s, int root, int frame) // of the whole character, in the picture
{
    const Stand st = s.stand(frame, false, false, false);
    QRectF box;
    for (int i : s.family(root))
        if (const int d = st.pose[i].drawing; d >= 0 && d < s.parts[i].drawings.size() && !s.parts[i].drawings[d]->empty())
            box |= st.to[i].mapRect(QRectF(s.parts[i].drawings[d]->rect()));
    return std::max(1.0, box.height());
}
double unit(const Scene& s, int i, int frame) // a pixel of the space a part is placed in, in the picture
{
    const QTransform t = s.stand(frame, false, false, false).outer[i];
    return std::max(1e-6, std::sqrt(std::abs(t.determinant())));
}
} // namespace

QList<Movement> ready()
{
    QList<Movement> all;
    auto step = [](int f, double x, double y, double angle, double sx = 1, double sy = 1, Pose::Move m = Pose::EaseBoth) {
        Pose p;
        p.frame = f;
        p.pos = {x, y}; // in heights of the character
        p.angle = angle;
        p.sx = sx;
        p.sy = sy;
        p.move = m;
        return p;
    };
    auto add = [&](const QString& name, int length, const QList<Movement::Track>& t) {
        Movement m;
        m.name = name;
        m.length = length;
        m.tracks = t;
        all.append(m);
    };
    using P = Pose;
    add("Jump", 14, {{"self", {}, {step(0, 0, 0, 0), step(3, 0, 0, 0, 1.14, 0.80, P::EaseIn), step(5, 0, -0.18, 0, 0.90, 1.14, P::EaseOut), step(8, 0, -0.42, 0, 1, 1, P::EaseIn),
                                   step(11, 0, 0, 0, 1.18, 0.76, P::EaseOut), step(14, 0, 0, 0)}, true}});
    add("Land or get hit", 9, {{"self", {}, {step(0, 0, 0, 0, 1.28, 0.68, P::EaseOut), step(3, 0, 0, 0, 0.93, 1.10), step(6, 0, 0, 0, 1.03, 0.97), step(9, 0, 0, 0)}, true}});
    add("Surprise", 12, {{"self", {}, {step(0, 0, 0, 0), step(3, 0, 0, 0, 1.12, 0.82, P::EaseIn), step(5, 0, -0.06, 0, 0.88, 1.20, P::EaseOut), step(8, 0, -0.02, 0, 0.97, 1.04), step(12, 0, 0, 0)}, true}});
    add("Bounce along", 8, {{"self", {}, {step(0, 0, 0, 0, 1.10, 0.90, P::EaseOut), step(4, 0, -0.12, 0, 0.96, 1.05, P::EaseIn), step(8, 0, 0, 0, 1.10, 0.90)}, true}});
    add("Shake with fear", 6, {{"self", {}, {step(0, 0, 0, 0, 1, 1, P::Hold), step(1, 0.008, 0, 0.8, 1, 1, P::Hold), step(2, -0.008, 0, -0.8, 1, 1, P::Hold), step(3, 0.007, 0, 0.6, 1, 1, P::Hold), step(4, -0.007, 0, -0.6, 1, 1, P::Hold), step(5, 0.005, 0, 0, 1, 1, P::Hold), step(6, 0, 0, 0)}, false}});
    add("Nod", 10, {{"head", {}, {step(0, 0, 0, 0), step(3, 0, 0.018, 7), step(5, 0, -0.004, -2), step(8, 0, 0.012, 5), step(10, 0, 0, 0)}, false}});
    add("Shake the head", 12, {{"head", {}, {step(0, 0, 0, 0), step(2, -0.012, 0, -6), step(5, 0.012, 0, 6), step(8, -0.010, 0, -5), step(12, 0, 0, 0)}, false}});
    add("Wave, right arm", 24, {{"arm-r", {}, {step(0, 0, 0, 0), step(5, 0, 0, -105), step(20, 0, 0, -105), step(24, 0, 0, 0)}, false},
                                {"forearm-r", {}, {step(0, 0, 0, 0), step(5, 0, 0, -45), step(8, 0, 0, -10), step(11, 0, 0, -50), step(14, 0, 0, -10), step(17, 0, 0, -50), step(20, 0, 0, -25), step(24, 0, 0, 0)}, false},
                                {"head", {}, {step(0, 0, 0, 0), step(6, 0, 0, 4), step(20, 0, 0, 4), step(24, 0, 0, 0)}, false}});
    add("Wave, left arm", 24, {{"arm-l", {}, {step(0, 0, 0, 0), step(5, 0, 0, 105), step(20, 0, 0, 105), step(24, 0, 0, 0)}, false},
                               {"forearm-l", {}, {step(0, 0, 0, 0), step(5, 0, 0, 45), step(8, 0, 0, 10), step(11, 0, 0, 50), step(14, 0, 0, 10), step(17, 0, 0, 50), step(20, 0, 0, 25), step(24, 0, 0, 0)}, false},
                               {"head", {}, {step(0, 0, 0, 0), step(6, 0, 0, -4), step(20, 0, 0, -4), step(24, 0, 0, 0)}, false}});
    add("Shrug", 14, {{"arm-l", {}, {step(0, 0, 0, 0), step(4, 0, -0.012, 22), step(10, 0, -0.012, 22), step(14, 0, 0, 0)}, false}, {"arm-r", {}, {step(0, 0, 0, 0), step(4, 0, -0.012, -22), step(10, 0, -0.012, -22), step(14, 0, 0, 0)}, false},
                      {"forearm-l", {}, {step(0, 0, 0, 0), step(4, 0, 0, 60), step(10, 0, 0, 60), step(14, 0, 0, 0)}, false}, {"forearm-r", {}, {step(0, 0, 0, 0), step(4, 0, 0, -60), step(10, 0, 0, -60), step(14, 0, 0, 0)}, false},
                      {"head", {}, {step(0, 0, 0, 0), step(4, 0, 0.014, 6), step(10, 0, 0.014, 6), step(14, 0, 0, 0)}, false}});
    return all;
}

Movement take(const Scene& s, int root, int from, int to, const Rate& r, const QString& name)
{
    Movement m;
    m.name = name;
    m.length = to - from;
    m.fps = r.fps();
    m.size = height(s, root, from);
    m.own = true;
    for (int i : s.family(root)) {
        const Part& p = s.parts[i];
        const QList<Pose> strip = p.strip(from, to);
        const Pose a = strip.first();
        const double k = unit(s, i, from) / m.size;
        Movement::Track t{p.kind == Part::Base ? QString("base") : i == root && p.role.isEmpty() ? QString("body") : p.role, p.name, {}, false};
        bool any = false;
        for (Pose q : strip) {
            q.pos = (q.pos - a.pos) * k;
            q.angle -= a.angle;
            q.slant -= a.slant;
            q.sx /= a.sx != 0 ? a.sx : 1;
            q.sy /= a.sy != 0 ? a.sy : 1;
            q.opacity = a.opacity > 0 ? q.opacity / a.opacity : 1;
            q.order -= a.order;
            QList<QPointF> bend;
            for (int b = 0; b < std::max(q.bend.size(), a.bend.size()); ++b)
                bend.append(q.bent(b) - a.bent(b));
            q.bend = bend;
            q.pin = Pose::Free;
            Pose zero;
            zero.drawing = q.drawing;
            bool bent = false;
            for (const QPointF& b : std::as_const(bend))
                bent = bent || b != QPointF();
            zero.bend = q.bend;
            any = any || !q.sameLook(zero) || bent || q.drawing != a.drawing;
            t.steps.append(q);
        }
        if (any)
            m.tracks.append(t);
    }
    for (const Control& c : s.controls) {
        const int k = s.indexOf(c.root);
        if (k < 0 || !s.family(root).contains(k) || c.keys.isEmpty())
            continue;
        QList<Control::Key>& to2 = c.kind == Control::Turn ? m.turn : m.face;
        for (int f = from; f <= to; ++f) {
            const bool own = std::any_of(c.keys.begin(), c.keys.end(), [f](const Control::Key& q) { return q.frame == f; });
            if (!own && f != from && f != to)
                continue;
            Control part = c;
            Control::Key q = part.keyForEdit(f);
            q.frame = f - from;
            to2.append(q);
        }
    }
    return m;
}

int use(Scene* s, const Movement& m, int part, int frame, const Rate& r, double strength, int length, int times)
{
    if (part < 0)
        return 0;
    const int root = Character::rootOf(*s, part);
    const double stretch = length > 0 && m.length > 0 ? double(length) / m.length : r.fps() / m.fps;
    const int one = std::max(1, int(std::lround(m.length * stretch)));
    times = std::clamp(times, 1, 1000);
    if (frame + one * times > s->length)
        s->setLength(std::min(100000, frame + one * times));
    QSet<int> moved;
    for (const Movement::Track& t : m.tracks) {
        int i = t.role == "self" ? part : t.role.isEmpty() ? -1 : Character::find(*s, root, t.role);
        for (int k : s->family(root))
            if (i < 0 && !t.name.isEmpty() && s->parts[k].name.compare(t.name, Qt::CaseInsensitive) == 0)
                i = k;
        if (t.role == "base") // the whole character
            i = s->parts[root].kind == Part::Base ? root : Character::bodyOf(*s, root);
        if (i < 0 && t.role == "body")
            i = root;
        if (i < 0 || s->parts[i].locked || moved.contains(i) || t.steps.isEmpty())
            continue;
        moved.insert(i);
        const double tall = (t.role == "self" && !m.own ? height(*s, i, frame) : height(*s, root, frame)) / unit(*s, i, frame);
        Part& p = s->parts[i];
        const Pose base = p.pose(frame);
        const int bends = int(p.bend.points.size());
        QRectF box;
        if (base.drawing >= 0 && base.drawing < p.drawings.size())
            box = QRectF(p.drawings[base.drawing]->rect());
        QList<Pose> strip;
        for (int n = 0; n < times; ++n)
            for (const Pose& d : t.steps) {
                Pose q = base;
                q.frame = int(std::lround(d.frame * stretch)) + n * one;
                q.pos = base.pos + d.pos * tall * strength;
                q.angle = base.angle + d.angle * strength;
                q.slant = base.slant + d.slant * strength;
                q.sx = base.sx * std::max(0.05, 1 + (d.sx - 1) * strength);
                q.sy = base.sy * std::max(0.05, 1 + (d.sy - 1) * strength);
                q.opacity = std::clamp(base.opacity * d.opacity, 0.0, 1.0);
                q.order = base.order + d.order;
                if (d.bend.size() == bends)
                    for (int b = 0; b < bends; ++b)
                        q.setBent(b, base.bent(b) + d.bend[b] * strength);
                if (t.ground && !box.isEmpty()) {
                    const QPointF foot(box.center().x(), box.bottom());
                    Pose flat = q;
                    flat.sx = base.sx;
                    flat.sy = base.sy;
                    q.pos += flat.matrix(p.pivot).map(foot) - q.matrix(p.pivot).map(foot);
                }
                if (m.own && d.drawing >= 0 && d.drawing < p.drawings.size() && t.steps.first().drawing == base.drawing)
                    q.drawing = d.drawing;
                q.move = d.move;
                q.pin = Pose::Free;
                if (!strip.isEmpty() && strip.last().frame == q.frame)
                    strip.last() = q;
                else
                    strip.append(q);
            }
        strip.last().move = Pose::Hold;
        p.lay(strip, frame, one * times + 1, s->length);
    }
    for (auto [kind, keys] : {std::pair{Control::Turn, &m.turn}, {Control::Face, &m.face}})
        for (Control& c : s->controls) {
            const int k = s->indexOf(c.root);
            if (keys->isEmpty() || c.kind != kind || k < 0 || !s->family(root).contains(k))
                continue;
            const int end = frame + one * times;
            if (end < s->length)
                c.keyForEdit(end + 1);
            c.keys.removeIf([&](const Control::Key& q) { return q.frame >= frame && q.frame <= end; });
            for (int n = 0; n < times; ++n)
                for (Control::Key q : *keys) {
                    q.frame = frame + n * one + int(std::lround(q.frame * stretch));
                    Control::Key& to = c.keyForEdit(q.frame);
                    to = q;
                }
            moved.insert(k + 100000);
        }
    return int(moved.size());
}

// ---- Files
static QJsonArray xy(const QPointF& p) { return {p.x(), p.y()}; }
static QPointF xy(const QJsonValue& v) { return {v.toArray().at(0).toDouble(), v.toArray().at(1).toDouble()}; }

bool save(const Movement& m, const QString& folder, QString* error)
{
    QJsonArray tracks;
    for (const Movement::Track& t : m.tracks) {
        QJsonArray steps;
        for (const Pose& p : t.steps) {
            QJsonArray bend;
            for (const QPointF& b : p.bend)
                bend.append(xy(b));
            steps.append(QJsonObject{{"at", p.frame}, {"pos", xy(p.pos)}, {"angle", p.angle}, {"scale", xy(QPointF(p.sx, p.sy))}, {"slant", p.slant}, {"opacity", p.opacity},
                                     {"order", p.order}, {"drawing", p.drawing}, {"move", int(p.move)}, {"bend", bend}});
        }
        tracks.append(QJsonObject{{"role", t.role}, {"name", t.name}, {"ground", t.ground}, {"steps", steps}});
    }
    auto keys = [](const QList<Control::Key>& l) {
        QJsonArray a;
        for (const Control::Key& k : l)
            a.append(QJsonObject{{"at", k.frame}, {"point", xy(k.at)}, {"move", int(k.move)}});
        return a;
    };
    const QJsonObject o{{"program", "AnimationStationPlus"}, {"kind", "movement"}, {"format", 1}, {"name", m.name}, {"length", m.length}, {"fps", m.fps}, {"size", m.size},
                        {"tracks", tracks}, {"turn", keys(m.turn)}, {"face", keys(m.face)}};
    if (!QDir().mkpath(folder)) {
        if (error)
            *error = "The folder for movements can't be written.";
        return false;
    }
    return SafeFile::write(QDir(folder).filePath(m.name.toUtf8().toHex().left(120) + ".aspmove"), QJsonDocument(o).toJson(), error);
}

QList<Movement> own(const QString& folder, QStringList* problems)
{
    QList<Movement> all;
    for (const QString& name : QDir(folder).entryList({"*.aspmove"}, QDir::Files)) {
        QFile f(QDir(folder).filePath(name));
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        if (o["kind"] != "movement" || o["format"].toInt() > 1) {
            if (problems)
                *problems << name;
            continue;
        }
        Movement m;
        m.own = true;
        m.file = f.fileName();
        m.name = o["name"].toString();
        m.length = std::clamp(o["length"].toInt(12), 1, 100000);
        m.fps = std::clamp(o["fps"].toDouble(12), 1.0, 120.0);
        m.size = o["size"].toDouble(1);
        auto way = [](const QJsonValue& v) { return Pose::Move(std::clamp(v.toInt(), 0, 4)); };
        for (const QJsonValue& v : o["tracks"].toArray()) {
            const QJsonObject t = v.toObject();
            Movement::Track track{t["role"].toString(), t["name"].toString(), {}, t["ground"].toBool()};
            for (const QJsonValue& w : t["steps"].toArray()) {
                const QJsonObject q = w.toObject();
                Pose p;
                p.frame = std::clamp(q["at"].toInt(), 0, m.length);
                p.pos = xy(q["pos"]);
                p.angle = q["angle"].toDouble();
                p.sx = xy(q["scale"]).x();
                p.sy = xy(q["scale"]).y();
                p.slant = q["slant"].toDouble();
                p.opacity = q["opacity"].toDouble(1);
                p.order = q["order"].toInt();
                p.drawing = q["drawing"].toInt();
                p.move = way(q["move"]);
                for (const QJsonValue& b : q["bend"].toArray())
                    p.bend.append(xy(b));
                if (track.steps.isEmpty() || track.steps.last().frame < p.frame)
                    track.steps.append(p);
            }
            if (!track.steps.isEmpty())
                m.tracks.append(track);
        }
        for (auto [key, l] : {std::pair{"turn", &m.turn}, {"face", &m.face}})
            for (const QJsonValue& v : o[key].toArray()) {
                Control::Key k;
                k.frame = std::clamp(v.toObject()["at"].toInt(), 0, m.length);
                k.at = xy(v.toObject()["point"]);
                k.move = way(v.toObject()["move"]);
                l->append(k);
            }
        all.append(m);
    }
    return all;
}

} // namespace Asp::Movements

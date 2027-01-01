// Skeletons: bones of their own, limits, weights, and limbs that follow without getting longer.

#include "Check.h"

#include "Bend.h"
#include "Character.h"
#include "Movement.h"
#include "ProjectFile.h"
#include "Render.h"
#include "Rig.h"
#include "Starter.h"

#include <QLineF>
#include <QPainter>

#include <cmath>

using namespace Asp;

static Part bar(const QString& name, const QRect& r, const QColor& c)
{
    QImage i(r.size(), QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    QPainter p(&i);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(c);
    p.setPen(QPen(c.darker(160), 3));
    p.drawRoundedRect(QRectF(i.rect()).adjusted(2, 2, -2, -2), 18, 18);
    p.end();
    Part a;
    a.id = newId();
    a.name = name;
    a.drawings = {Drawing::fromImage(name, i)};
    a.pivot = QRectF(i.rect()).center();
    Asp::Pose q;
    q.pos = QRectF(r).center();
    a.poses = {q};
    return a;
}
static QPointF start(const Scene& s, int f, int i) { return s.stand(f).to[i].map(s.parts[i].pivot); }
static QPointF tip(const Scene& s, int f, int i) { return s.stand(f).to[i].map(s.parts[i].tip); }

static void arm()
{
    Project p = Project::blank({1000, 800}, {12, 1}, 24);
    Scene& s = p.scenes[0];
    s.parts.clear();
    const QString base = s.parts.value(Rig::addBase(&s, -1, "Robot", {200, 400}, 1)).id;
    auto id = [&](int i) { return s.parts[i].id; };
    const QString upper = id(Rig::addBone(&s, s.indexOf(base), {200, 300}, {350, 300}, 1, "Left upper arm"));
    const QString lower = id(Rig::addBone(&s, s.indexOf(upper), {350, 300}, {470, 300}, 1, "Left forearm"));
    const QString hand = id(Rig::addBone(&s, s.indexOf(lower), {470, 300}, {520, 300}, 1, "Left hand"));
    auto at = [&](const QString& i) { return s.indexOf(i); };
    CHECK(s.parts[at(upper)].role == "arm-l" && s.parts[at(hand)].role == "hand-l" && Rig::joined(s, at(hand)) && Rig::baseOf(s, at(hand)) == at(base));
    CHECK(Bending::isHand(s, at(hand)) && Bending::givesWay(s, at(hand)) == (QList<int>{at(lower), at(upper)}));
    auto pull = [&](const QPointF& to, bool other = false) {
        Stand st = s.stand(1);
        Bending::Reach r;
        r.keep = st.to[at(hand)];
        r.other = other;
        Bending::reach(s, &st, at(hand), {}, to, r);
        return st;
    };
    auto joint = [&](const Stand& st, const QString& i) { return st.to[at(i)].map(s.parts[at(i)].pivot); };
    auto lengths = [&](const Stand& st) {
        return std::abs(QLineF(joint(st, upper), joint(st, lower)).length() - 150) < 1e-6 && std::abs(QLineF(joint(st, lower), joint(st, hand)).length() - 120) < 1e-6;
    };
    for (const QPointF& to : {QPointF(300, 450), QPointF(150, 200), QPointF(210, 340), QPointF(430, 300)}) {
        const Stand st = pull(to);
        CHECK(lengths(st) && near(joint(st, hand), to, 0.05));
        CHECK(near(st.to[at(hand)].map(QPointF(50, 0)) - joint(st, hand), {50, 0}, 1e-6)); // the hand keeps its angle
        CHECK(near(joint(pull(to, true), hand), to, 0.05) && !near(joint(pull(to, true), lower), joint(st, lower), 5)); // the elbow on the other side
    }
    { // pulled straight out, and much too far: it stretches out, and no farther than it is long
        const Stand st = pull({2000, 300 + 1800});
        CHECK(lengths(st) && std::abs(QLineF(joint(st, upper), joint(st, hand)).length() - 270) < 0.01);
        CHECK(near(joint(st, hand), QPointF(200, 300) + QPointF(1, 1) * 270 / std::sqrt(2.0), 0.1));
    }
    // An elbow that bends one way only
    Part& e = s.parts[at(lower)];
    e.limited = true;
    e.least = -140;
    e.most = 0;
    for (const bool other : {false, true})
        for (const QPointF& to : {QPointF(300, 450), QPointF(150, 200), QPointF(330, 200)}) {
            const Stand st = pull(to, other);
            const double a = st.pose[at(lower)].angle;
            CHECK(a <= 1e-6 && a >= -140 - 1e-6 && lengths(st) && near(joint(st, hand), to, 0.5));
        }
    s.parts[at(upper)].limited = true;
    s.parts[at(upper)].least = -30;
    s.parts[at(upper)].most = 30;
    for (const QPointF& to : {QPointF(200, 700), QPointF(0, 300), QPointF(300, 320)}) {
        const Stand st = pull(to);
        CHECK(std::abs(st.pose[at(upper)].angle) <= 30 + 1e-6 && st.pose[at(lower)].angle <= 1e-6 && lengths(st));
        // No other pose within the limits gets closer
        double best = 1e9;
        for (int a = -30; a <= 30; ++a)
            for (int b = -140; b <= 0; b += 2) {
                Stand t = s.stand(1);
                t.pose[at(upper)].angle = a;
                t.pose[at(lower)].angle = b;
                s.place(&t);
                best = std::min(best, QLineF(joint(t, hand), to).length());
            }
        CHECK(QLineF(joint(st, hand), to).length() < best + 1.5);
    }
    s.parts[at(lower)].poseForEdit(5).angle = 90; // whatever is written down: it is never seen past its limit
    CHECK(s.stand(5).pose[at(lower)].angle == 0 && s.parts[at(lower)].allowed(-300) == 0 - 360 && s.parts[at(lower)].allowed(-200) == -140);
    s.parts[at(lower)].removePose(5);
    // The base takes everything along
    const QPointF h = start(s, 1, at(hand));
    s.parts[at(base)].poseForEdit(10).pos += QPointF(77, -20);
    CHECK(near(start(s, 10, at(hand)), h + QPointF(77, -20)));
    // A foot stays where it is pinned while the base moves
    s.parts[at(upper)].limited = s.parts[at(lower)].limited = false;
    s.setPin(at(hand), 1, true);
    CHECK(near(start(s, 10, at(hand)), h, 77)); // (stretched out already: it follows as far as it must)
    s.parts[at(base)].poseForEdit(10).pos = QPointF(200, 400) + QPointF(60, 30);
    CHECK(near(start(s, 10, at(hand)), h, 0.05) && !near(start(s, 10, at(lower)), start(s, 1, at(lower)), 20));
}

static void longRow()
{
    Project p = Project::blank({1000, 800}, {12, 1}, 24);
    Scene& s = p.scenes[0];
    s.parts.clear();
    const int b = Rig::addBase(&s, -1, "Snake", {500, 100}, 1);
    CHECK(Rig::addReady(&s, b, "tail", QRectF(450, 100, 100, 600), 1) == 6);
    int last = -1;
    for (int i = 0; i < s.parts.size(); ++i)
        if (s.parts[i].name == "Link 6")
            last = i;
    CHECK(last > 0 && Bending::givesWay(s, last).size() == 5 && !Bending::isHand(s, last));
    for (const QPointF& to : {QPointF(700, 400), QPointF(500, 300), QPointF(420, 150), QPointF(900, 110)}) {
        Stand st = s.stand(1);
        Bending::Reach r;
        r.keep = st.to[last];
        Bending::reach(s, &st, last, s.parts[last].tip, to, r);
        CHECK(near(st.to[last].map(s.parts[last].tip), to, 1));
        double most = 0;
        for (int i = 1; i < s.parts.size(); ++i)
            most = std::max(most, std::abs(st.pose[i].angle));
        CHECK(most < 175); // every link does its part
    }
}

static void skin(const QString& dir)
{
    Project p = Project::blank({1000, 800}, {12, 1}, 24);
    Scene& s = p.scenes[0];
    s.parts = {bar("Whole arm", {190, 270, 300, 60}, "#5aa9e6"), bar("Glove", {470, 265, 60, 70}, "#f39c3d")};
    const QString picture = s.parts[0].id, glove = s.parts[1].id;
    const int base = Rig::addBase(&s, -1, "Robot", {200, 400}, 1);
    s.attach(s.indexOf(picture), base, 1, false);
    s.attach(s.indexOf(glove), base, 1, false);
    const QString upper = s.parts[Rig::addBone(&s, base, {200, 300}, {350, 300}, 1, "Upper arm")].id;
    const QString lower = s.parts[Rig::addBone(&s, s.indexOf(upper), {350, 300}, {470, 300}, 1, "Forearm")].id;
    const QString hand = s.parts[Rig::addBone(&s, s.indexOf(lower), {470, 300}, {530, 300}, 1, "Hand")].id;
    const QImage before = renderFrame(s, 1, p.size, p.size, true);
    CHECK(Rig::connectAll(&s, s.indexOf(s.parts[base].id), 1) == 2);
    CHECK(renderFrame(s, 1, p.size, p.size, true) == before); // nothing moves when it is connected
    const int i = s.indexOf(picture), g = s.indexOf(glove);
    CHECK(Rig::bonesOf(s, i).size() == 2 && s.parts[i].bend.skin() && s.parts[i].fixed);
    CHECK(s.parts[g].parent == hand && !s.parts[g].bend.skin() && s.parts[g].fixed);
    auto spot = [&](int f, const QPointF& q) { // where a spot of the arm is
        const Stand st = s.stand(f);
        return st.to[i].map(Bending::map(s.parts[i].bend, st.pose[i], q));
    };
    s.parts[s.indexOf(lower)].poseForEdit(4).angle = 90;
    CHECK(near(spot(4, {60, 30}), spot(1, {60, 30}), 0.5) && near(spot(4, {270, 30}), {350, 410}, 1)); // the forearm goes down, the upper arm stays
    s.parts[s.indexOf(upper)].poseForEdit(8).angle = -90;
    CHECK(near(spot(8, {60, 30}), {200, 250}, 1) && near(spot(8, {270, 30}), {310, 150}, 1)); // both
    CHECK(Rig::boneAt(s, i, {60, 30}) == s.indexOf(upper) && Rig::boneAt(s, i, {270, 30}) == s.indexOf(lower) && Rig::boneAt(s, g, {5, 5}) == s.indexOf(hand));
    // Weights: a wider forearm takes more of the picture along, on that side only
    const QList<double> all = Bending::shares(s.parts[i].bend, {170, 10});
    double sum = 0;
    for (double w : all)
        sum += w;
    CHECK(std::abs(sum - 1) < 1e-9);
    const int k = int(s.parts[i].bend.drivers.indexOf(lower));
    const QPointF above(140, 8), below(140, 52);
    const double up = Bending::shares(s.parts[i].bend, above)[k], down = Bending::shares(s.parts[i].bend, below)[k];
    s.parts[i].bend.around[k].left[0] *= 3;
    CHECK(Bending::shares(s.parts[i].bend, above)[k] > up + 0.05 && Bending::shares(s.parts[i].bend, below)[k] - down < (Bending::shares(s.parts[i].bend, above)[k] - up) / 3);
    s.parts[i].bend.around[k].left[0] /= 3;
    s.parts[i].bend.around[k].only = true;
    CHECK(Bending::shares(s.parts[i].bend, {230, 200})[k] < 1e-6 && Bending::shares(s.parts[i].bend, {230, 30})[k] > 0.99); // far outside it stays
    // In the file, as it was
    Scene t;
    QString why;
    CHECK(ProjectFile::sceneFromBytes(ProjectFile::sceneToBytes(s), &t, &why));
    for (int f : {1, 4, 8})
        CHECK(renderFrame(t, f, p.size, p.size, true) == renderFrame(s, f, p.size, p.size, true));
    // Without the forearm the picture hangs on the upper arm, and the glove stays attached
    t.removePart(t.indexOf(lower));
    const int a = t.indexOf(picture);
    CHECK(!t.parts[a].bend.skin() && t.parts[a].parent == upper && t.parts[t.indexOf(hand)].parent == upper);
    CHECK(near(t.stand(8).to[a].map(QPointF(60, 30)), {200, 250}, 1));
    Q_UNUSED(dir);
}

// The practice character gets bones: it looks and moves as before.
static void fromParts(const QString& dir, const QString& shots)
{
    Project p = Project::blank({1280, 720}, {24, 1}, 48);
    Scene& s = p.scenes[0];
    s.parts.clear();
    Starter::addCharacter(&p, {640, 690}, 620);
    s.helpers.removeIf([](const Helper& h) { return h.kind == Helper::Breathe; });
    int root = Character::rootOf(s, 0);
    const int arm = Character::find(s, root, "arm-r"), fore = Character::find(s, root, "forearm-r"), body = root;
    s.parts[arm].poses[0].move = Pose::EaseBoth;
    s.parts[arm].poseForEdit(12).angle = -70;
    s.parts[fore].poseForEdit(12).angle = -40;
    s.parts[body].poseForEdit(20).pos += QPointF(40, -30);
    s.parts[body].poseForEdit(20).angle = 8;
    const Scene was = s; // (not the project: s would be part of both)
    const Scene out = Rig::takeOut(s, root, 1);
    CHECK(out.parts.size() == s.parts.size() && out.length == 2);
    Scene c = out;
    const Stand st = c.stand(1);
    root = Character::rootOf(c, 0);
    const QRectF b = st.to[root].mapRect(Rig::box(c, st, root));
    const int base = Rig::addBase(&c, root, "Hero", {b.center().x(), b.bottom()}, 1);
    const QString baseId = c.parts[base].id;
    const int bones = Rig::fromParts(&c, c.indexOf(baseId), 1);
    CHECK(bones >= 13);
    CHECK(Character::find(c, 0, "forearm-l") >= 0 && c.parts[Character::find(c, c.indexOf(baseId), "forearm-l")].kind == Part::Bone);
    Rig::putBack(&s, out, c);
    CHECK(s.indexOf(baseId) >= 0 && s.parts.size() == was.parts.size() + bones + 1);
    for (int f : {1, 6, 12, 19, 20, 40}) {
        const QImage a = renderFrame(was, f, p.size, p.size, true), z = renderFrame(s, f, p.size, p.size, true);
        int off = 0;
        for (int y = 0; y < a.height(); ++y)
            for (int x = 0; x < a.width(); ++x)
                off += std::abs(qGreen(a.pixel(x, y)) - qGreen(z.pixel(x, y))) > 40;
        if (off > 300)
            std::printf("  frame %d: %d pixels differ\n", f, off);
        CHECK(off <= 300);
        if (!shots.isEmpty())
            z.save(shots + QString("/bones-%1.png").arg(f));
    }
    // Once more through the creator without changes: nothing changes
    const Scene again = Rig::takeOut(s, s.indexOf(baseId), 20);
    const QImage before = renderFrame(s, 20, p.size, p.size, true);
    Rig::putBack(&s, again, again);
    CHECK(renderFrame(s, 20, p.size, p.size, true) == before);
    // Walking and ready movements find the bones
    const int r = Character::bodyOf(s, s.indexOf(baseId));
    CHECK(s.parts[r].kind == Part::Bone && Character::legLength(s, r, 1) > 100);
    Scene q = s;
    CHECK(Movements::use(&q, Movements::ready()[7], q.indexOf(baseId), 22, p.rate, 1, 0, 1) >= 3);
    CHECK(!(renderFrame(q, 30, p.size, p.size, true) == renderFrame(s, 30, p.size, p.size, true)));
    { // a walk on bones: feet don't slide
        Scene w = s;
        for (Part& x : w.parts)
            x.poses = {x.rested ? x.rest : x.poses.first()};
        Helper h;
        h.id = newId();
        h.root = w.parts[r].id;
        h.kind = Helper::Walk;
        h.first = 1;
        h.last = 48;
        h.every = 12;
        h.step = 110;
        w.helpers = {h};
        const int foot = Character::find(w, r, "foot-l");
        const double ground = start(w, 48, foot).y();
        int slides = 0, standing = 0;
        for (int f = 2; f <= 48; ++f) {
            const QPointF a = start(w, f - 1, foot), z = start(w, f, foot);
            if (std::abs(a.y() - ground) < 0.3 && std::abs(z.y() - ground) < 0.3) {
                ++standing;
                slides += std::abs(a.x() - z.x()) > 1.5;
            }
        }
        CHECK(slides == 0 && standing > 10);
        if (!shots.isEmpty())
            renderFrame(w, 20, p.size, p.size, true).save(shots + "/bones-walk.png");
    }
    // As a file, into another project
    const QByteArray file = Rig::toFile(s, s.indexOf(baseId), 1);
    Project n = Project::blank({800, 600}, {12, 1}, 24);
    n.scenes[0].parts.clear();
    QString why;
    const int got = Rig::fromFile(&n.scenes[0], file, n.size, &why);
    CHECK(got >= 0 && n.scenes[0].parts[got].name == "Hero" && n.scenes[0].parts.size() == s.parts.size());
    const Stand ns = n.scenes[0].stand(1);
    const QRectF nb = ns.to[got].mapRect(Rig::box(n.scenes[0], ns, got));
    CHECK(QRectF(0, 0, 800, 600).contains(nb));
    CHECK(Rig::fromFile(&n.scenes[0], file, n.size, &why) >= 0); // twice: every part has its own name
    QSet<QString> ids;
    for (const Part& x : n.scenes[0].parts)
        ids.insert(x.id);
    CHECK(ids.size() == n.scenes[0].parts.size());
    CHECK(Rig::fromFile(&n.scenes[0], "nonsense", n.size, &why) < 0 && !why.isEmpty());
    if (!shots.isEmpty())
        renderFrame(n.scenes[0], 1, n.size, n.size, true).save(shots + "/bones-other.png");
    Q_UNUSED(dir);
}

static void sides()
{
    Project p = Project::blank({1000, 800}, {12, 1}, 24);
    Scene& s = p.scenes[0];
    s.parts = {bar("Left arm", {190, 270, 300, 60}, "#5aa9e6")};
    const int base = Rig::addBase(&s, -1, "Robot", {600, 700}, 1);
    const QString baseId = s.parts[base].id, arm = s.parts[1].id;
    s.attach(1, base, 1, false);
    const QString u = s.parts[Rig::addBone(&s, base, {480, 300}, {340, 300}, 1, "Left upper arm")].id;
    Rig::addBone(&s, s.indexOf(u), {340, 300}, {200, 300}, 1, "Left forearm");
    s.parts[s.indexOf(u)].limited = true;
    s.parts[s.indexOf(u)].least = -20;
    s.parts[s.indexOf(u)].most = 90;
    Rig::connectAll(&s, s.indexOf(baseId), 1);
    CHECK(Rig::mirror(&s, s.indexOf(u), 600, 1) == 3);
    int ru = -1, rp = -1;
    for (int i = 0; i < s.parts.size(); ++i) {
        ru = s.parts[i].name == "Right upper arm" ? i : ru;
        rp = s.parts[i].name == "Right arm" ? i : rp;
    }
    CHECK(ru >= 0 && rp >= 0 && s.parts[ru].role == "arm-r" && s.parts[ru].least == -90 && s.parts[ru].most == 20);
    CHECK(near(start(s, 1, ru), {720, 300}) && near(tip(s, 1, ru), {860, 300}) && s.parts[rp].bend.skin() && Rig::bonesOf(s, rp).contains(ru));
    // Bones moved afterward: the picture stays as it is and hangs on their new places
    const QImage was = renderFrame(s, 1, p.size, p.size, true);
    Rig::setBone(&s, s.indexOf(u), 1, {480, 300}, {360, 310});
    Rig::reconnect(&s, s.indexOf(baseId), 1);
    CHECK(renderFrame(s, 1, p.size, p.size, true) == was);
    for (int i = 0; i < s.parts.size(); ++i)
        if (s.parts[i].name == "Left forearm")
            CHECK(near(start(s, 1, i), {360, 310}) && near(tip(s, 1, i), {200, 300}));
    CHECK(s.parts[s.indexOf(arm)].bend.skin());
}

void skeleton(const QString& dir, const QString& shots)
{
    arm();
    longRow();
    skin(dir);
    sides();
    fromParts(dir, shots);
}

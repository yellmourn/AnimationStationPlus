// The lessons about the Character Creator (resources/lessons/41-character-creator.json), played with the mouse.
#include "LessonPlay.h"

#include "CharacterCreator.h"
#include "Lessons.h"
#include "PartTree.h"
#include "Rig.h"

#include <QDoubleSpinBox>
#include <QLineEdit>

#include <cmath>

using namespace Asp;
using T = LessonTest;

static int boneOf(const Scene& s, const QString& role)
{
    for (int i = 0; i < s.parts.size(); ++i)
        if (s.parts[i].kind == Part::Bone && s.parts[i].role == role)
            return i;
    qFatal("a lesson wants the bone %s", qPrintable(role));
    return -1;
}
static double reach(const Scene& s, int f)
{
    const Stand st = s.stand(f);
    return QLineF(Rig::line(s, st, boneOf(s, "arm-r")).p1(), Rig::line(s, st, boneOf(s, "forearm-r")).p2()).length();
}
static void pullHand(Canvas* c, const Scene& s, const QPointF& by)
{
    const QPointF from = c->boneLine(boneOf(s, "hand-r")).pointAt(0.5);
    drag(c, from, from + by);
}

static LessonPlay bones("creator", {
    {1, [](T& t) { t.press(t.c, t.on("Head", 0.5, 0.3)); }},
    {2, [](T& t) { t.go("creator"); wait(80); CHECK(t.w.creator() && t.w.coach()->parentWidget() == t.w.creator()); }},
    {3, [](T& t) { CHECK(t.w.creator()->tree()->topLevelItemCount() == 1); }},
    {4, [](T& t) { t.click("creator", "Bones from the Parts"); }},
    {5, [](T& t) { t.click("creator", "Try It"); }},
    {6, [](T& t) { pullHand(t.w.creator()->canvas(), t.w.creator()->document()->scene(), {50, -90}); }},
    {7, [](T& t) {
         CharacterCreator* c = t.w.creator();
         pullHand(c->canvas(), c->document()->scene(), {260, 0});
         const Scene& s = c->document()->scene();
         double arm = 0;
         for (const char* role : {"arm-r", "forearm-r"})
             arm += Rig::line(s, s.stand(1), boneOf(s, role)).length();
         CHECK(std::abs(reach(s, 2) - arm) < 2);
     }},
    {8, [](T& t) { t.click("creator", "Stop Trying"); }},
    {9, [](T& t) { t.click("creator", "Done"); wait(20); CHECK(!t.w.creator() && t.w.coach()->parentWidget() == &t.w && t.w.coach()->running()); }},
    {10, [](T& t) { t.frame(24); }},
    {11, [](T& t) { pullHand(t.c, t.d->scene(), {40, -70}); CHECK(t.d->part()->pose(24).frame == 24); }},
    {12, [](T& t) {
         const Scene& s = t.d->scene();
         int base = -1;
         for (int i = 0; i < s.parts.size(); ++i)
             if (s.parts[i].kind == Part::Base)
                 base = i;
         const QPointF ring = t.at(s.stand(24).to[base].map(s.parts[base].pivot));
         t.drag(ring, ring + QPointF(40, 0));
         CHECK(t.d->part()->kind == Part::Base);
     }},
    {13, [](T& t) { const QPointF m = t.c->boneLine(boneOf(t.d->scene(), "arm-l")).pointAt(0.5); t.drag(m, m + QPointF(-30, -20)); CHECK(t.d->part()->role == "arm-l"); }},
});

static LessonPlay picture("creator-picture", {
    {1, [](T& t) { t.window({[](QWidget* q) { q->findChild<QLineEdit*>()->setText("Diver"); }}); t.go("creator"); wait(80); CHECK(t.w.creator()); }},
    {2, [](T& t) { t.w.creator()->importFiles({Lessons::folder("character") + "/Diver.png"}, false); wait(20); }},
    {3, [](T& t) { t.w.creator()->addSkeleton("front"); wait(20); }},
    {4, [](T& t) {
         // (the elbows of the drawing: 88, 288 in its own 400 x 640)
         CharacterCreator* c = t.w.creator();
         const Scene& s = c->document()->scene();
         const int i = [&] { for (int k = 0; k < s.parts.size(); ++k) if (s.parts[k].kind == Part::Picture) return k; return -1; }();
         const QRectF r = s.parts[i].drawing(1)->rect();
         const QTransform to = s.stand(1).to[i] * c->canvas()->view();
         for (double x : {88.0, 312.0}) {
             const QPointF elbow = to.map(QPointF(r.center().x() + (x - 200) / 400 * 400 * r.height() / 628, r.y() + (288 - 4) * r.height() / 628));
             const QLineF l = c->canvas()->boneLine(boneOf(c->document()->scene(), x < 200 ? "arm-l" : "arm-r"));
             CHECK(QLineF(l.p2(), elbow).length() < l.length() * 0.6); // it is near already
             drag(c->canvas(), l.p2(), elbow);
         }
     }},
    {5, [](T& t) { t.click("creator", "Connect Pictures"); }},
    {6, [](T& t) { t.click("creator", "Try It"); }},
    {7, [](T& t) { pullHand(t.w.creator()->canvas(), t.w.creator()->document()->scene(), {10, -150}); }},
    {8, [](T& t) { t.click("creator", "Stop Trying"); }},
    {9, [](T& t) { t.click("creator", "Weights"); CHECK(t.w.creator()->canvas()->weightPoint() >= 0); }},
    {10, [](T& t) { Canvas* c = t.w.creator()->canvas(); const QPointF m = c->weightMark(3); drag(c, m, m + QPointF(12, 0)); }},
    {11, [](T& t) { t.click("creator", "Move Joints"); }},
    {12, [](T& t) {
         const QRect r = t.w.spotRect("row:Right forearm");
         QWidget* in = t.w.creator()->tree()->viewport();
         t.press(in, in->mapFromGlobal(r.topLeft() + QPoint(70, r.height() / 2)));
     }},
    {13, [](T& t) { t.set("creator", "Most", 20); }},
    {14, [](T& t) { t.click("creator", "Done"); wait(20); CHECK(t.d->scene().parts.size() > 12 && !t.w.creator()); }},
});

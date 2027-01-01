// The lessons about heads that turn, played.

#include "LessonPlay.h"
#include "Lessons.h"
#include "TurnDialog.h"

using T = LessonTest;
static void play(T& t) { t.go("play"); }

static LessonPlay turnaround("turnaround", {
    {1, [](T& t) { t.press(t.c, t.on("Head", 0.5, 0.93)); }},
    {2, [](T& t) {
         t.window({[](QWidget* q) {
             auto* d = qobject_cast<TurnDialog*>(q);
             CHECK(d != nullptr);
             if (d) {
                 d->setFile(0, Lessons::folder("turnaround") + "/Halfway.psd");
                 d->setFile(1, Lessons::folder("turnaround") + "/Side.psd");
             }
         }});
         t.go("turnaround");
         CHECK(t.d->scene().controls.size() == 1 && t.d->scene().controls[0].looks.size() == 4);
     }},
    {3, [](T& t) { t.board("Turn board", {-0.9, 0}); }},
    {4, [](T& t) { t.board("Turn board", {1, 0}); }},
    {5, [](T& t) { t.frame(30); }},
    {6, [](T& t) { t.set("character", "A change takes", 12); }},
    {7, [](T& t) { t.board("Turn board", {-1, 0}); CHECK(t.d->scene().controls[0].at(18).x() > 0.9 && t.d->scene().controls[0].at(30).x() < -0.9); }},
    {8, play},
    {9, play},
});

static LessonPlay head("head-3d", {
    {1, [](T& t) { t.go("model-practice"); CHECK(t.d->part() && t.d->part()->name == "Practice Head"); }},
    {2, [](T& t) { QWidget* b = t.control("model", "Turn ball"); drag(b, {66, 66}, {5, 66}); CHECK(t.d->part()->pose(1).dials.value("turn") == -90); }},
    {3, [](T& t) { t.frame(12); }},
    {4, [](T& t) { QWidget* b = t.control("model", "Turn ball"); drag(b, {30, 66}, {110, 66}); CHECK(t.d->part()->pose(12).dials.value("turn") > 0); }},
    {5, [](T& t) { t.frames("Practice Head", 1, 12); }},
    {6, [](T& t) { t.set("pose", "To the next pose", 4); CHECK(std::abs(t.d->scene().stand(6).pose[0].dials.value("turn")) < 60); }},
    {7, play},
    {8, play},
    {9, [](T& t) { QWidget* b = t.control("model", "Where the light comes from"); drag(b, {20, 20}, {46, 26}); }},
    {10, [](T& t) { t.set("model", "Width of the lines", 12); }},
    {11, [](T& t) { t.set("model", "It moves", 1); CHECK(t.d->part()->cartoon.hold == 2); }},
});

// The lessons for stages 1 to 6, played. (New features: a file of their own, such as LessonHeadTurn.cpp.)
#include "LessonPlay.h"

#include "CharacterPanel.h"
#include "Dialogs.h"
#include "Lessons.h"
#include "SoundPanel.h"

#include <QFile>
#include <QAbstractButton>
#include <QApplication>
#include <QColorDialog>
#include <QListWidget>
#include <QComboBox>
#include <QDir>
#include <QLineEdit>
#include <QPushButton>
#include <QWheelEvent>

#include <cmath>

using T = LessonTest;

static void toggle(T& t) { t.go("play"); }

static LessonPlay look("look", {
    {2, toggle},
    {3, toggle},
    {4, [](T& t) { t.frame(5); }},
    {5, [](T& t) { t.go("next"); }},
    {6, [](T& t) { const QPointF p = t.at({400, 300}); QWheelEvent e(p, t.c->mapToGlobal(p), {}, {0, 240}, Qt::NoButton, {}, Qt::NoScrollPhase, false); QApplication::sendEvent(t.c, &e); }},
    {7, [](T& t) { t.go("tool-hand"); t.drag({300, 300}, {340, 280}); }},
    {8, [](T& t) { t.go("zoom-fit"); }},
    {9, [](T& t) { t.go("tool-pose"); }},
    {10, [](T& t) { t.move("Balloon", {60, 20}); }},
    {11, [](T& t) { t.go("undo"); }},
});

static LessonPlay animate("animate", {
    {1, [](T& t) { t.move("Balloon", t.at({160, 450}) - t.at({400, 300})); }},
    {2, [](T& t) { t.frame(12); }},
    {3, [](T& t) { t.move("Balloon", t.at({400, 150}) - t.at({160, 450})); }},
    {4, [](T& t) { t.frame(24); }},
    {5, [](T& t) { t.move("Balloon", {150, 60}); }},
    {6, toggle},
    {7, toggle},
    {8, [](T& t) { t.frames("Balloon", 1, 24); CHECK(t.d->rangeFrom() == 1 && t.d->rangeTo() == 24); }},
    {9, [](T& t) { t.set("pose", "To the next pose", 4); CHECK(std::abs(t.d->scene().parts[0].pose(6).pos.x() - 280) < 40); }},
    {10, toggle},
    {11, [](T& t) { toggle(t); drag(t.t, t.t->framePoint(0, 12), t.t->framePoint(0, 8)); }},
});

static LessonPlay pictures("pictures", {
    {1, [](T& t) { CHECK(t.w.importPictures({Lessons::folder("pictures") + "/Sky.png"}) == 1); }},
    {2, [](T& t) { t.press(t.t, t.t->switchPoint(0, 2)); }},
    {3, [](T& t) { CHECK(t.w.importPictures({Lessons::folder("pictures") + "/Balloon.png"}) == 1); }},
    {4, [](T& t) { const QPointF p = t.c->handle(4); t.drag(p, p + (t.c->handle(0) - p) * 0.4); }},
    {5, [](T& t) { t.go("rename"); auto* e = t.t->findChild<QLineEdit*>(); CHECK(e); if (e) { e->setText("My balloon"); QKeyEvent k(QEvent::KeyPress, Qt::Key_Return, {}); QApplication::sendEvent(e, &k); } }},
});

static LessonPlay save("save", {
    {1, [](T& t) {
         t.window({[&t](QWidget* q) { CHECK(qobject_cast<SaveDialog*>(q)); qobject_cast<QDialog*>(q)->reject(); }});
         t.go("save");
         QDir().mkpath(Lessons::folder() + "/../Saved");
         CHECK(t.w.saveTo(Lessons::folder() + "/../Saved/Saved.asplus"));
     }},
    {2, [](T& t) { t.move("Balloon", {30, -20}); }},
    {3, [](T& t) { t.go("save"); }},
    {4, [](T& t) {
         ExportDialog e(t.d->project(), &t.w);
         const QString gif = Lessons::folder() + "/../Saved/flight.gif";
         CHECK(!e.choice().video && runExport(t.d->project(), e.choice(), gif, &t.w) && QFile::exists(gif));
         t.w.happened("event:exported");
     }},
});

static LessonPlay timeline("timeline", {
    {1, [](T& t) { drag(t.t, QPointF(200, t.t->framePoint(1, 1).y()), QPointF(200, t.t->framePoint(0, 1).y() - 8)); }},
    {2, [](T& t) { t.go("undo"); }},
    {3, [](T& t) { t.press(t.t, t.t->switchPoint(0, 0)); }},
    {4, [](T& t) { t.press(t.t, t.t->switchPoint(0, 0)); }},
    {5, [](T& t) { const QPointF e(t.t->framePoint(0, 24).x() + t.t->frameWidth() / 2, t.t->framePoint(0, 1).y()); drag(t.t, e, e - QPointF(5 * t.t->frameWidth(), 0)); }},
    {6, [](T& t) { const QPointF e(t.t->framePoint(-1, 24).x() + t.t->frameWidth() / 2, 14); drag(t.t, e, e + QPointF(6 * t.t->frameWidth(), 0)); CHECK(t.d->scene().length == 30); }},
    {7, [](T& t) { t.set("top", "Stop", 12); }},
    {8, [](T& t) { t.window({[](QWidget* q) { for (QComboBox* b : q->findChildren<QComboBox*>()) b->setCurrentText("24"); }}); t.go("speed"); CHECK(t.d->project().rate.num == 24 && t.d->scene().length == 60); }},
});

static QPolygonF circle(const QPointF& m, double r, double flat = 1)
{
    QPolygonF l;
    for (int i = 0; i <= 24; ++i)
        l << m + QPointF(r * std::cos(i * M_PI / 12), r * flat * std::sin(i * M_PI / 12));
    return l;
}
static void attach(T& t, const QString& what, const QString& to) { drag(t.t, QPointF(200, t.t->framePoint(t.index(what), 1).y()), QPointF(200, t.t->framePoint(t.index(to), 1).y())); }
static QWidget* in(QWidget* w, const QString& text) // a button of a window
{
    for (QAbstractButton* b : w->findChildren<QAbstractButton*>())
        if (QString(b->text()).remove('&') == text)
            return b;
    CHECK(!"the window has this button");
    return nullptr;
}

// Posing

static LessonPlay turn("turn", {
    {1, [](T& t) { const QPointF m = t.c->handle(9), h = t.c->handle(8); t.drag(h, m + QPointF(m.y() - h.y(), 0)); CHECK(std::abs(t.d->part()->pose(1).angle - 90) < 2); }},
    {2, [](T& t) { const QPointF a = t.c->handle(0), h = t.c->handle(4); t.drag(h, a + (h - a) * 1.2); }},
    {3, [](T& t) { const QPointF a = t.c->handle(7), h = t.c->handle(3); t.drag(h, a + (h - a) * 1.2); CHECK(std::abs(t.d->part()->pose(1).sx - t.d->part()->pose(1).sy) > 0.05); }},
    {4, [](T& t) { t.set("pose", "Opacity", 50); }},
    {5, [](T& t) { t.go("tool-pivot"); }},
    {6, [](T& t) { const QPointF to = t.on("Balloon", 0.5, 0.9); t.drag(t.c->handle(9), to); CHECK(near(t.c->handle(9), to, 2)); }},
    {7, [](T& t) { t.go("tool-pose"); }},
    {8, [](T& t) { t.drag(t.c->handle(8), t.c->handle(8) + QPointF(-50, -60)); }},
    {9, [](T& t) { t.click("pose", "Reset Pose"); CHECK(t.d->part()->pose(1).angle == 0 && t.d->part()->pose(1).opacity == 1); }},
});

static LessonPlay between("between", {
    {1, [](T& t) { t.frame(6); }},
    {2, [](T& t) { t.set("pose", "In between", 30); CHECK(near(t.d->part()->pose(6).pos, {400, 230}, 3)); }},
    {3, [](T& t) { t.frame(1); }},
    {4, [](T& t) { t.go("copy"); }},
    {5, [](T& t) { t.frame(21); }},
    {6, [](T& t) { t.go("paste"); CHECK(near(t.d->part()->pose(21).pos, {400, 110}, 1)); }},
    {7, [](T& t) { t.go("choose-all"); }},
    {8, [](T& t) { t.set("pose", "To the next pose", 1); CHECK(near(t.d->part()->pose(16).pos, {400, 310}, 3)); }},
    {9, toggle},
    {10, [](T& t) { toggle(t); t.frame(11); }},
    {11, [](T& t) { t.go("choose-none"); t.frame(1); t.set("pose", "To the next pose", 2); CHECK(t.d->part()->poses[0].move == Asp::Pose::EaseIn && t.d->part()->pose(14).pos.y() < 470); }},
    {12, [](T& t) { t.go("to-frames"); CHECK(t.d->part()->poses.size() == 21); }},
});

static LessonPlay repeat("repeat", {
    {1, [](T& t) { t.frame(6); }},
    {2, [](T& t) { for (int i = 0; i < 3; ++i) t.go("frame-insert"); CHECK(t.d->scene().length == 27); }},
    {3, [](T& t) { t.go("frame-remove"); }},
    {4, [](T& t) { t.frames("Balloon", 1, 12); CHECK(t.d->rangeFrom() == 1 && t.d->rangeTo() == 12); }},
    {5, [](T& t) { t.window({[](QWidget*) {}}); t.go("repeat"); CHECK(t.d->scene().length >= 36); }},
    {6, toggle},
});

// Drawing

static LessonPlay draw("draw", {
    {1, [](T& t) { t.go("new-part"); CHECK(t.c->tool() == Canvas::Brush); }},
    {2, [](T& t) { t.line(circle({400, 300}, 180)); }},
    {3, [](T& t) { t.go("brush-larger"); }},
    {4, [](T& t) { t.go("tool-fill"); }},
    {5, [](T& t) { emit t.c->colorPicked(QColor("#f6d3b3")); }},
    {6, [](T& t) { t.press(t.c, t.at({400, 300})); CHECK(t.d->part()->drawings[0]->image.pixelColor(t.d->part()->drawings[0]->image.rect().center()) == QColor("#f6d3b3")); }},
    {7, [](T& t) { t.go("tool-eraser"); }},
    {8, [](T& t) { t.line({{360, 300}, {440, 300}}); }},
    {9, [](T& t) { t.go("undo"); }},
});

static LessonPlay fill("fill", {
    {1, [](T& t) { t.go("tool-fill"); }},
    {2, [](T& t) { emit t.c->colorPicked(QColor("#e8574b")); }},
    {3, [](T& t) { t.press(t.c, t.at({400, 130})); }},
    {5, [](T& t) { emit t.c->colorPicked(QColor("#9ccbd9")); }},
    {6, [](T& t) { t.press(t.c, t.at({340, 340})); const Asp::Drawing& d = *t.d->part()->drawings[0]; CHECK(d.image.pixelColor(QPoint(180, 110) - d.at) == QColor("#e8574b") && d.image.pixelColor(QPoint(120, 320) - d.at) == QColor("#9ccbd9") && qAlpha(d.image.pixel(QPoint(180, 262) - d.at)) == 0); }},
    {7, [](T& t) { t.press(t.c, t.at({400, 130}), Qt::LeftButton, Qt::AltModifier); CHECK(t.c->settings.color == QColor("#e8574b")); }},
});

static LessonPlay frames("frames", {
    {1, [](T& t) { t.go("tool-brush"); }},
    {2, [](T& t) { t.line(circle({400, 130}, 50)); }},
    {3, [](T& t) { t.click("options", "New drawing in every frame"); CHECK(t.c->settings.eachFrame); }},
    {4, [](T& t) { t.frame(2); }},
    {5, [](T& t) { t.line(circle({400, 300}, 50)); }},
    {6, [](T& t) { t.frame(3); }},
    {7, [](T& t) { t.line(circle({400, 520}, 60, 0.7)); CHECK(t.d->part()->drawings.size() == 3); }},
    {9, [](T& t) { t.click("drawings", "Repeat frames"); t.set("drawings", "Repeat to frame", 3); CHECK(t.d->part()->loopTo == 3 && t.d->part()->drawingIndex(8) == 1); }},
    {10, [](T& t) { toggle(t); t.click("options", "New drawing in every frame"); CHECK(!t.c->settings.eachFrame); }},
});

static LessonPlay trace("trace", {
    {1, [](T& t) { t.frame(2); }},
    {2, [](T& t) { t.go("drawing-new"); }},
    {3, [](T& t) { t.go("tool-trace"); }},
    {4, [](T& t) { t.drag(t.at({420, 310}), t.at({480, 250})); CHECK(t.c->traced()); }},
    {5, [](T& t) { t.go("tool-brush"); }},
    {6, [](T& t) { t.line({{380, 250}, {460, 200}, {520, 260}}); CHECK(t.d->part()->drawingIndex(2) == 1 && !t.d->part()->drawings[1]->empty()); }},
    {7, [](T& t) { t.go("tool-trace"); }},
    {8, [](T& t) { t.click("options", "Put All Back"); CHECK(!t.c->traced()); }},
});

static LessonPlay swapping("swap", {
    {1, [](T& t) { const QString f = Lessons::folder("drawings"); t.w.importDrawings({f + "/Bird 2.png", f + "/Bird 3.png"}); CHECK(t.d->part()->drawings.size() == 3); }},
    {2, [](T& t) { t.frame(2); }},
    {3, [](T& t) { auto* l = qobject_cast<QListWidget*>(t.control("drawings", "Drawings of this part")); t.press(l->viewport(), l->visualItemRect(l->item(1)).center()); }},
    {4, [](T& t) { t.frame(3); }},
    {5, [](T& t) { t.go("drawing-next"); CHECK(t.d->part()->drawingIndex(3) == 2); }},
    {6, [](T& t) { t.click("drawings", "Repeat frames"); t.set("drawings", "Repeat to frame", 3); CHECK(t.d->part()->drawingIndex(9) == 2 && t.d->part()->drawingIndex(10) == 0); }},
    {7, toggle},
});

static LessonPlay cut("cut", {
    {1, [](T& t) { t.go("tool-cut"); }},
    {2, [](T& t) {
         for (const QPointF& p : {QPointF(484, 250), QPointF(710, 235), QPointF(710, 330), QPointF(484, 365)})
             t.press(t.c, t.at(p));
         QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
         QApplication::sendEvent(t.c, &enter);
         CHECK(t.d->scene().parts.size() == 2 && !t.d->part()->parent.isEmpty());
     }},
    {3, [](T& t) { t.go("tool-pose"); }},
    {4, [](T& t) { t.frame(7); }},
    {5, [](T& t) { t.drag(t.at({650, 290}), t.at({620, 190})); CHECK(t.d->part()->pose(7).angle < -15); }},
    {6, [](T& t) { t.go("choose-all"); t.set("pose", "To the next pose", 4); }},
    {7, toggle},
});

// Figures

static LessonPlay figure("attach", {
    {1, [](T& t) { attach(t, "Arm", "Body"); CHECK(t.d->scene().parentOf(t.index("Arm")) == t.index("Body")); }},
    {2, [](T& t) { attach(t, "Hand", "Arm"); CHECK(t.d->scene().parentOf(t.index("Hand")) == t.index("Arm")); }},
    {3, [](T& t) { t.press(t.t, {200, double(t.t->framePoint(t.index("Arm"), 1).y())}); CHECK(t.d->part()->name == "Arm"); t.go("tool-pivot"); }},
    {4, [](T& t) { t.drag(t.c->handle(9), t.on("Arm", 0.2, 0.5)); }},
    {5, [](T& t) { t.go("tool-pose"); }},
    {6, [](T& t) { const QPointF hand = t.on("Hand"); t.drag(t.on("Arm", 0.45), t.on("Arm", 0.45) + QPointF(-10, -60)); CHECK(t.on("Hand").y() < hand.y() - 50); }},
    {7, [](T& t) { const QPointF hand = t.on("Hand"); t.move("Body", {30, -20}); CHECK(near(t.on("Hand"), hand + QPointF(30, -20), 2)); }},
});

static LessonPlay layers("layers", {
    {1, [](T& t) { t.window({[](QWidget* q) { in(q, "Make it fit the size of this animation"); in(q, "Import"); }}); CHECK(t.w.importPictures({Lessons::folder("layers") + "/Robot.psd"}) == 7); }},
    {2, [](T& t) { t.press(t.t, {200, double(t.t->framePoint(t.index("Eyes"), 1).y())}); }},
    {3, [](T& t) { const QString was = t.d->part()->drawing(1)->name; CHECK(was == "Open"); t.go("drawing-next"); CHECK(t.d->part()->drawing(1)->name == "Closed"); }},
    {4, [](T& t) { attach(t, "Eyes", "Head"); CHECK(t.d->scene().parentOf(t.index("Eyes")) == t.index("Head")); }},
});

static LessonPlay pull("pull", {
    {1, [](T& t) { t.go("tool-reach"); }},
    {2, [](T& t) { t.drag(t.on("Right hand"), t.on("Right hand") + QPointF(20, -90)); CHECK(std::abs(t.d->scene().parts[t.index("Right forearm")].pose(1).angle) > 5); }},
    {4, [](T& t) { t.press(t.c, t.on("Left foot", 0.5, 0.7)); }},
    {5, [](T& t) { t.go("pin"); }},
    {6, [](T& t) { t.press(t.c, t.on("Right foot", 0.5, 0.7)); }},
    {7, [](T& t) { t.go("pin"); }},
    {8, [](T& t) { t.frame(10); }},
    {9, [](T& t) { t.go("tool-pose"); }},
    {10, [](T& t) { const QPointF foot = t.on("Left foot"), knee = t.on("Left lower leg", 0.5, 0.05); t.move("Body", {0, 30}); CHECK(near(t.on("Left foot"), foot, 2) && !near(t.on("Left lower leg", 0.5, 0.05), knee, 3)); }},
});

static LessonPlay bones("bones", {
    {1, [](T& t) { t.press(t.c, t.on("Tail", 0.7)); }},
    {2, [](T& t) { t.go("tool-bend"); }},
    {3, [](T& t) { t.click("options", "Bones"); }},
    {4, [](T& t) { t.press(t.c, t.on("Tail", 0.16)); }},
    {5, [](T& t) { t.press(t.c, t.on("Tail", 0.55)); }},
    {6, [](T& t) { t.press(t.c, t.on("Tail", 0.95)); CHECK(t.d->part()->bend.points.size() == 3); }},
    {7, [](T& t) { t.click("options", "Set up"); CHECK(!t.c->settings.setUp); }},
    {8, [](T& t) { t.frame(12); }},
    {9, [](T& t) { t.drag(t.c->jointAt(2), t.c->jointAt(2) + QPointF(-40, -90)); CHECK(t.d->part()->pose(12).bent(2).x() < -20); }},
    {10, [](T& t) { t.set("options", "Soft or sharp bend", 12); }},
    {11, [](T& t) { t.go("choose-all"); t.set("pose", "To the next pose", 4); CHECK(t.d->part()->pose(6).bent(2).x() < -5); }},
});

static LessonPlay pins("pins", {
    {1, [](T& t) { t.press(t.c, t.on("Seaweed")); t.go("tool-bend"); }},
    {2, [](T& t) { t.click("options", "Pins"); }},
    {3, [](T& t) { t.press(t.c, t.at({400, 540})); }},
    {4, [](T& t) { t.press(t.c, t.at({422, 90})); CHECK(t.d->part()->bend.points.size() == 2); }},
    {5, [](T& t) { t.frame(12); }},
    {6, [](T& t) { t.drag(t.c->jointAt(1), t.c->jointAt(1) + QPointF(80, 20)); }},
});

static LessonPlay grid("grid", {
    {1, [](T& t) { t.go("tool-bend"); }},
    {2, [](T& t) { t.click("options", "Grid"); CHECK(t.d->part()->name == "Flag" && t.d->part()->bend.points.size() == 9); }},
    {3, [](T& t) { t.frame(12); }},
    {4, [](T& t) { t.drag(t.c->jointAt(1), t.c->jointAt(1) + QPointF(0, -40)); }},
    {5, [](T& t) { t.drag(t.c->jointAt(7), t.c->jointAt(7) + QPointF(0, -40)); }},
    {6, [](T& t) { t.click("options", "Straight Here"); CHECK(t.d->part()->pose(12).bend.isEmpty()); }},
});

// Characters

static LessonPlay boards("boards", {
    {1, [](T& t) { t.board("Turn board", {0.9, 0}); }},
    {2, [](T& t) { t.frame(30); }},
    {3, [](T& t) { t.board("Turn board", {0, 0}); }},
    {4, [](T& t) { t.frame(50); }},
    {5, [](T& t) { t.board("Expression board", {0, -1}); }},
    {7, [](T& t) { t.frame(1); toggle(t); }},
});

static LessonPlay expression("expression", {
    {1, [](T& t) { t.click("character", "New expression"); }},
    {2, [](T& t) { t.press(t.c, t.on("Right eyebrow", 0.5, 0.3)); }},
    {3, [](T& t) { t.drag(t.on("Right eyebrow", 0.5, 0.3), t.on("Right eyebrow", 0.5, 0.3) + QPointF(6, -25)); }},
    {4, [](T& t) { t.click("character", "Keep"); CHECK(t.d->scene().controls[1].looks.size() == 6); }},
    {5, [](T& t) { const auto& l = t.d->scene().controls[1].looks.last(); t.board("Expression board", l.at); }},
});

static LessonPlay walk("walk", {
    {1, [](T& t) { t.frame(80); }},
    {2, [](T& t) { t.go("walk"); CHECK(t.d->scene().helpers.size() == 1 && t.d->scene().helpers[0].last == 80); }},
    {3, [](T& t) { t.go("first"); CHECK(t.at({0, 0}).x() > t.on("Body").x()); toggle(t); }},
    {4, [](T& t) { toggle(t); t.set("character", "Way of walking", 2); }},
    {5, [](T& t) { t.go("blink"); }},
    {6, [](T& t) { t.go("breathe"); }},
    {7, [](T& t) { t.frame(80); t.press(t.c, t.on("Ponytail", 0.55, 0.3)); }},
    {8, [](T& t) { t.go("swing"); CHECK(t.d->scene().helpers.size() == 5); }},
    {10, [](T& t) { t.click("character", "Turn it into ordinary poses"); CHECK(t.d->scene().helpers.size() < 5); }},
});

static LessonPlay movements("movements", {
    {1, [](T& t) { t.frame(10); }},
    {2, [](T& t) { t.window({[](QWidget* q) { auto* m = qobject_cast<MovementDialog*>(q); CHECK(m && m->choose("Wave, right arm")); in(q, "Use It from This Frame On"); }}); t.go("movements"); CHECK(std::abs(t.d->scene().parts[t.index("Right arm")].pose(20).angle) > 60); }},
    {3, toggle},
    {4, toggle},
});

static LessonPlay outfit("outfit", {
    {1, [](T& t) { t.press(t.c, t.on("Body", 0.5, 0.4)); }},
    {2, [](T& t) { t.window({[](QWidget* q) { in(q, "Make Outfit"); }}); t.click("character", "New outfit"); CHECK(t.d->scene().outfits.size() == 2); }},
    {3, [](T& t) { t.window({[](QWidget*) {}, [](QWidget* q) { if (auto* c = qobject_cast<QColorDialog*>(q)) c->setCurrentColor(QColor("#7e6bc4")); }}); t.click("character", "Swap a color"); }},
    {4, [](T& t) { t.set("character", "Outfit", 0); CHECK(t.d->scene().outfit == "Standard"); }},
});

static LessonPlay roles("roles", {
    {1, [](T& t) { t.window({[](QWidget* q) { CHECK(qobject_cast<RolesDialog*>(q)); }}); t.go("roles"); }},
    {2, [](T& t) { t.go("blink"); CHECK(t.d->scene().helpers.size() == 1 && t.d->scene().helpers[0].closed == 1); }},
    {3, toggle},
});

// Sound

static void hear(T& t, const QString& name) { CHECK(t.w.importSounds({Lessons::folder("sounds") + "/" + name + ".mp3"}) == 1); }

static LessonPlay sounds("sound", {
    {1, [](T& t) { hear(t, "Music"); }},
    {2, [](T& t) { t.set("sound", "Volume", 60); }},
    {3, [](T& t) { t.set("sound", "Gets quieter at the end", 1); }},
    {4, [](T& t) { t.frame(40); }},
    {5, [](T& t) { hear(t, "Boing"); CHECK(t.d->scene().sounds.size() == 2); }},
    {6, [](T& t) { drag(t.t, t.t->soundPoint(1, 44), t.t->soundPoint(1, 54)); CHECK(t.d->scene().sounds[1].clips[0].start == 50); }},
    {7, toggle},
    {8, [](T& t) { toggle(t); t.press(t.t, t.t->soundPoint(0, 20)); }},
    {9, [](T& t) { t.go("sound-length"); CHECK(t.d->scene().length > 200); }},
    {10, [](T& t) { t.frame(20); t.go("sound-split"); CHECK(t.d->scene().sounds[0].clips.size() == 2); }},
});

static LessonPlay record("record", {
    {1, [](T& t) { t.window({[](QWidget* q) { in(q, "Record"); in(q, "Use It"); qobject_cast<QDialog*>(q)->reject(); }}); t.go("sound-record"); }},
});

static LessonPlay lips("lips", {
    {1, toggle},
    {2, [](T& t) { toggle(t); t.window({[](QWidget* q) { in(q, "Make It Speak"); CHECK(qobject_cast<LipsDialog*>(q)); }}); t.go("lips"); }},
    {3, toggle},
    {4, [](T& t) { toggle(t); t.frame(20); }},
    {5, [](T& t) {
         const int was = t.d->scene().parts[t.index("Mouth")].drawingIndex(20);
         for (const char* name : {"Wide", "Round"}) // (one of them isn't there yet)
             if (t.d->scene().parts[t.index("Mouth")].drawingIndex(20) == was)
                 t.click("sound", name);
     }},
});

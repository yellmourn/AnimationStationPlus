// The lessons for stages 1 to 6, played. (New features: a file of their own, such as LessonHeadTurn.cpp.)
#include "LessonPlay.h"

#include "Dialogs.h"
#include "Lessons.h"

#include <QFile>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QLineEdit>
#include <QPushButton>
#include <QWheelEvent>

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
    {8, [](T& t) { t.frames("Balloon", 1, 24); }},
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

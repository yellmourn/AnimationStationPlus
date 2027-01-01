// The lessons about the Scene panel, the camera and backgrounds, played.
#include "LessonPlay.h"

#include "BackgroundDialog.h"
#include "Lessons.h"
#include "ScenePanel.h"

#include <QCheckBox>
#include <QDir>

using T = LessonTest;

static void row(T& t, const QString& name, int which = -1)
{
    ScenePanel* p = t.w.scenePanel();
    t.press(p->list(), p->point(t.d->scene().parts[t.index(name)].id, which));
}
static void toggle(T& t) { t.go("play"); }

static LessonPlay list("scene-list", {
    {2, [](T& t) {
         ScenePanel* p = t.w.scenePanel();
         const QPointF name = p->point(t.d->scene().parts[t.index("Body")].id);
         const int before = int(p->rows().size());
         for (int x = 1; x < name.x() && p->rows().size() == before; x += 4) // (wherever the arrow is)
             if (!QRect(p->point(t.d->scene().parts[t.index("Body")].id, ScenePanel::Eye) - QPoint(11, 11), QSize(22, 22)).contains(x, int(name.y())))
                 t.press(p->list(), {double(x), name.y()});
         CHECK(p->rows().size() > before);
     }},
    {3, [](T& t) { row(t, "Head"); }},
    {4, [](T& t) { t.press(t.c, t.on("Left hand")); }},
    {5, [](T& t) { row(t, "Left arm", ScenePanel::Lock); }},
    {6, [](T& t) { const QPointF was = t.on("Left hand"); t.drag(was, was + QPointF(50, 30)); CHECK(QLineF(was, t.on("Left hand")).length() < 0.01); }},
    {7, [](T& t) { row(t, "Left arm", ScenePanel::Lock); }},
    {8, [](T& t) { row(t, "Meadow", ScenePanel::Eye); }},
    {9, [](T& t) { row(t, "Meadow", ScenePanel::Eye); }},
    {10, [](T& t) { t.w.scenePanel()->search("hills"); CHECK(t.w.scenePanel()->rows().size() == 2); t.w.scenePanel()->search(""); }},
});

static LessonPlay parallax("parallax", {
    {1, [](T& t) { t.go("tool-camera"); }},
    {2, [](T& t) { t.frame(30); }},
    {3, [](T& t) { const QPointF m = t.at({640, 360}); t.drag(m, m - QPointF(160, 0)); CHECK(t.d->scene().camera.at(30).pos.x() > 50); }},
    {4, toggle},
    {5, toggle},
    {6, [](T& t) { t.frame(48); }},
    {7, [](T& t) { const QPointF m = t.at({640, 360}); t.drag(m, m - QPointF(0, 60), Qt::ShiftModifier); CHECK(t.d->scene().camera.at(48).zoom > 1.1); }},
    {8, [](T& t) { t.select("Hills"); }},
    {9, [](T& t) { row(t, "Hills", ScenePanel::Lock); }},
    {10, [](T& t) { t.set("scene", "Speed in percent", 90); }},
    {11, toggle},
    {12, [](T& t) { toggle(t); t.go("camera-right"); }},
});

static LessonPlay background("background", {
    {2, [](T& t) {
         const QDir from(Lessons::folder("background"));
         QStringList files;
         for (const QString& f : from.entryList({"*.png"}, QDir::Files, QDir::Name))
             files << from.filePath(f);
         CHECK(files.size() == 5);
         t.window({[files](QWidget* q) { auto* b = qobject_cast<BackgroundDialog*>(q); CHECK(b); if (b) b->addFiles(files); }});
         t.go("background-new");
         CHECK(t.index("1 Grass") < t.index("5 Sky") && t.index("Body") < t.index("1 Grass"));
     }},
    {4, [](T& t) { t.go("camera-right"); }},
    {5, toggle},
    {6, toggle},
});

#include "LessonPlay.h"

#include "ScenePanel.h"
#include "StylePanel.h"

#include <QComboBox>
#include <QListWidget>

using T = LessonTest;

static void look(T& t, const QString& name)
{
    ScenePanel* p = t.w.scenePanel();
    t.press(p->list(), p->point(t.d->scene().parts[t.index(name)].id, ScenePanel::Look));
}
static void pick(T& t, const QString& name)
{
    auto* l = qobject_cast<QListWidget*>(t.control("style", "Styles"));
    const auto found = l ? l->findItems(name, Qt::MatchExactly) : QList<QListWidgetItem*>();
    CHECK(found.size() == 1);
    if (found.size() == 1)
        l->setCurrentItem(found.first());
}
static void choose(T& t, const QString& words, const QString& name)
{
    auto* b = qobject_cast<QComboBox*>(t.control("style", words));
    CHECK(b && b->findText(name) >= 0);
    if (b)
        b->setCurrentIndex(b->findText(name));
}

static LessonPlay whole("style", {
    {2, [](T& t) { pick(t, "Cel shading"); CHECK(t.d->scene().style.id == "cel"); }},
    {3, [](T& t) { pick(t, "Anime series"); CHECK(t.d->scene().style.id == "anime"); }},
    {4, [](T& t) { choose(t, "Time of day", "Sunset"); CHECK(t.d->scene().style.time == "sunset"); }},
    {5, [](T& t) { QWidget* w = t.control("style", "Where the light comes from"); CHECK(w); if (w) drag(w, {55, 32}, {32, 9}); CHECK(t.d->scene().style.ownLight && std::abs(t.d->scene().style.angle - 90) < 5); }},
    {6, [](T& t) { t.set("style", "Shadows", 150); CHECK(t.d->scene().style.shadow == 1.5); }},
    {7, [](T& t) { t.go("play"); }},
    {8, [](T& t) { t.go("play"); }},
    {9, [](T& t) { t.go("style-show"); CHECK(!t.c->styled()); }},
    {10, [](T& t) { t.go("style-show"); CHECK(t.c->styled()); }},
});

static LessonPlay out("stand-out", {
    {2, [](T& t) { look(t, "Balloon"); CHECK(t.d->scene().parts[t.index("Balloon")].style == "none"); }},
    {3, [](T& t) { look(t, "Balloon"); CHECK(t.d->scene().parts[t.index("Balloon")].style.isEmpty()); }},
    {4, [](T& t) { t.select("Girl"); }},
    {5, [](T& t) { choose(t, "Style of this part", "Pencil drawing"); CHECK(t.d->scene().parts[t.index("Girl")].style == "pencil"); }},
    {7, [](T& t) { choose(t, "Style of this part", "Like the scene"); CHECK(t.d->scene().parts[t.index("Girl")].style.isEmpty()); }},
    {8, [](T& t) { t.set("style", "Shadow on this part", 60); CHECK(t.d->scene().parts[t.index("Girl")].shade > 0.5); }},
});

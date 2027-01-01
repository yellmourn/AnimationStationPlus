// Scene styles: what they do to a picture, what is kept, how long they take.

#include "Check.h"
#include "MainWindow.h"
#include "ProjectFile.h"
#include "Render.h"
#include "ScenePanel.h"
#include "Starter.h"
#include "Style.h"
#include "StylePanel.h"
#include "Theme.h"

#include <QAction>
#include <QElapsedTimer>
#include <QLabel>
#include <QListWidget>
#include <QPainter>

#include <cmath>
#include <cstdio>

using namespace Asp;

#define CHECK_MSG(x, m) check((x), qPrintable(QString(#x " (%1)").arg(m)), __LINE__)

static double different(const QImage& a, const QImage& b) // mean, 0 to 255
{
    if (a.size() != b.size())
        return 255;
    double sum = 0;
    for (int y = 0; y < a.height(); y += 2)
        for (int x = 0; x < a.width(); x += 2) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            sum += std::abs(qRed(p) - qRed(q)) + std::abs(qGreen(p) - qGreen(q)) + std::abs(qBlue(p) - qBlue(q));
        }
    return sum / 3 / ((a.width() + 1) / 2 * ((a.height() + 1) / 2));
}

static void pictures(const Project& p, const QString& shots)
{
    Project q = p;
    Scene& s = q.scenes[0];
    renderFrame(s, 1, q.size, q.size, true).save(shots + "/style-0.png");
    QElapsedTimer t;
    for (const Styles::Kind& k : Styles::all()) {
        s.style.id = k.id;
        Styles::forget();
        t.start();
        QImage i = renderFrame(s, 1, q.size, q.size, true);
        const qint64 first = t.restart();
        renderFrame(s, 2, q.size, q.size, true);
        std::printf("  %-12s first %lld ms, next %lld ms\n", k.id, first, t.elapsed());
        i.save(shots + QString("/style-%1.png").arg(k.id));
    }
    for (const Styles::Time& d : Styles::times())
        for (const char* id : {"anime-film", "silhouette", "tv"}) {
            s.style.id = id;
            s.style.time = d.id;
            renderFrame(s, 1, q.size, q.size / 2, true).save(shots + QString("/time-%1-%2.png").arg(id, d.id));
        }
}

static void engine(const Project& park)
{
    Project p = park;
    Scene& s = p.scenes[0];
    const QSize small(640, 360);
    auto at = [&](const Scene& scene, int frame = 1, bool background = true) { return renderFrame(scene, frame, p.size, small, background); };
    auto named = [&](const char* n) {
        for (int i = 0; i < s.parts.size(); ++i)
            if (s.parts[i].name == n)
                return i;
        return -1;
    };
    // Without a style nothing changes, whatever the settings say
    CHECK(!Styles::used(s));
    const QImage plain = at(s);
    s.style.time = "night";
    s.style.shadow = 2;
    CHECK(!Styles::used(s) && at(s) == plain);
    s.style = {};
    // Every style changes the picture, each in its own way, and always gives the same picture
    QList<QImage> all;
    for (const Styles::Kind& k : Styles::all()) {
        CHECK(Styles::find(k.id) && k.name[0] && k.note[0]);
        s.style.id = k.id;
        const QImage once = at(s), again = at(s);
        Styles::forget();
        CHECK_MSG(once == again && at(s) == once, k.id);
        CHECK_MSG(different(once, plain) > 2, k.id);
        for (const QImage& o : std::as_const(all))
            CHECK_MSG(different(once, o) > 1.5, k.id);
        all.append(once);
    }
    // See-through stays see-through where there is nothing (a picture without a background)
    Project lone = p;
    Scene& l = lone.scenes[0];
    const int ball = named("Balloon");
    l.parts = {l.parts[ball]};
    l.style.id = "anime";
    l.style.ground = false;
    const QImage clear = renderFrame(l, 1, lone.size, small, false);
    CHECK(qAlpha(clear.pixel(5, 5)) == 0 && qAlpha(clear.pixel(5, 355)) == 0);
    // Left out: the balloon looks as it was drawn, the rest doesn't
    s.style.id = "noir";
    const Part& b = s.parts[ball];
    const QPointF middle = s.transform(ball, 1).map(b.drawings[0]->rect().center());
    auto color = [&](const QImage& i, QPointF off = {}) { return i.pixelColor(((middle + off) * small.width() / p.size.width()).toPoint()); };
    CHECK(color(at(s)).hsvSaturation() < 30);
    s.parts[ball].style = "none";
    CHECK(Styles::of(s, ball).isEmpty());
    {
        const QColor a = color(at(s)), o = color(plain);
        CHECK(std::abs(a.red() - o.red()) + std::abs(a.green() - o.green()) + std::abs(a.blue() - o.blue()) < 12);
    }
    // A style for one figure counts for all of it, a branch can go its own way, and it works in a scene without one
    s.style.id.clear();
    s.parts[ball].style.clear();
    const int girl = named("Girl");
    s.parts[girl].style = "pencil";
    CHECK(Styles::used(s));
    for (int i : s.family(girl))
        CHECK(Styles::of(s, i) == "pencil");
    CHECK(Styles::of(s, ball).isEmpty());
    const int child = s.family(girl).last();
    s.parts[child].style = "scene";
    CHECK(Styles::of(s, child).isEmpty());
    s.style.id = "cel";
    CHECK(Styles::of(s, child) == "cel" && Styles::of(s, girl) == "pencil");
    s.parts[girl].style = s.parts[child].style = QString();
    // More or less shadow, for the scene and for a figure
    auto light = [](const QImage& i) {
        double sum = 0;
        for (int y = 0; y < i.height(); y += 3)
            for (int x = 0; x < i.width(); x += 3)
                sum += qGray(i.pixel(x, y));
        return sum;
    };
    s.style.ground = false;
    const double usual = light(at(s));
    s.parts[girl].shade = 1;
    const double dark = light(at(s));
    CHECK(Styles::shadeOf(s, child) == 1);
    s.parts[girl].shade = -1;
    CHECK(dark < usual && light(at(s)) > usual);
    s.parts[girl].shade = 0;
    s.style.shadow = 0;
    CHECK(light(at(s)) > usual);
    s.style.shadow = 1;
    // The light goes to the other side with its direction
    s.style.ownLight = true;
    s.style.angle = 0;
    const int off = int(b.drawings[0]->rect().width() * s.transform(ball, 1).m11() * 0.36);
    const QPointF up(0, -b.drawings[0]->rect().height() * s.transform(ball, 1).m11() * 0.22); // (the balloon, not its string)
    const double right = color(at(s), up + QPointF(off, 0)).lightnessF() - color(at(s), up - QPointF(off * .5, 0)).lightnessF();
    s.style.angle = 180;
    const double left = color(at(s), up + QPointF(off, 0)).lightnessF() - color(at(s), up - QPointF(off * .5, 0)).lightnessF();
    CHECK_MSG(right > left, QString("%1 %2").arg(right).arg(left));
    // The quick picture (playing, dragging) shows the same thing
    {
        RenderOptions o;
        o.quick = true;
        QImage q(1280, 720, QImage::Format_ARGB32_Premultiplied), f = q;
        for (QImage* i : {&q, &f}) {
            QPainter g(i);
            g.scale(1280.0 / p.size.width(), 720.0 / p.size.height());
            o.quick = i == &q;
            drawFrame(g, s, 1, p.size, o);
        }
        CHECK_MSG(different(q, f) < 4, QString::number(different(q, f)));
    }
    // In the file
    s.style = {"anime", "sunset", true, 77, 1.5, 0.5, 0.25, 2, 0, false};
    s.parts[ball].style = "none";
    s.parts[girl].style = "manga";
    s.parts[girl].shade = -0.4;
    s.parts[child].shape = Part::ShapeFlat;
    Scene back;
    QString why;
    CHECK(ProjectFile::sceneFromBytes(ProjectFile::sceneToBytes(s), &back, &why));
    CHECK(back.style == s.style && back.parts[ball].style == "none" && back.parts[girl].style == "manga" && std::abs(back.parts[girl].shade + 0.4) < 1e-6 && back.parts[child].shape == Part::ShapeFlat);
    s.style.id.clear(); // only single parts have one: time and light are kept
    CHECK(ProjectFile::sceneFromBytes(ProjectFile::sceneToBytes(s), &back, &why) && back.style == s.style);
    s.style = {};
    CHECK(ProjectFile::sceneFromBytes(ProjectFile::sceneToBytes(s), &back, &why) && back.style == SceneStyle());
    // Made by a newer version: an unknown style is no style
    s.style.id = "not-yet";
    for (Part& q : s.parts)
        q.style.clear();
    CHECK(!Styles::used(s) && at(s) == plain);
}

static void window(const Project& park, const QString& dir, const QString& shots)
{
    Theme::set(true);
    MainWindow w(dir + "/StyleRecovery");
    w.setWindowState(Qt::WindowNoState);
    w.resize(1600, 980);
    w.show();
    Document* d = w.document();
    d->reset(park, {}, true);
    w.command("zoom-fit")->trigger();
    w.command("style-panel")->trigger();
    auto* panel = w.findChild<StylePanel*>();
    ScenePanel* list = w.scenePanel();
    CHECK(panel && list && panel->isVisible());
    CHECK(panel->list()->count() == Styles::all().size() + 1);
    CHECK(!w.command("style-leave")->isEnabled());
    auto see = [&] { return w.canvas()->grab().toImage(); };
    wait(300);
    const QImage plain = see();
    panel->choose("cel");
    wait(300);
    const QImage cel = see();
    CHECK(d->undoName() == "Scene Style" && different(cel, plain) > 2);
    // While drawing your own colors show; afterwards the style again
    w.command("tool-fill")->trigger();
    wait(50);
    CHECK(!w.canvas()->styled());
    w.command("tool-pose")->trigger();
    wait(50);
    CHECK(w.canvas()->styled() && different(see(), cel) < 1);
    w.command("style-show")->trigger();
    wait(50);
    CHECK(different(see(), plain) < different(see(), cel));
    w.command("style-show")->trigger();
    // The switch in the list: the whole figure, back again, and one part alone
    auto id = [&](const char* name) {
        for (const Part& p : d->scene().parts)
            if (p.name == name)
                return p.id;
        return QString();
    };
    auto style = [&](const QString& part) { return Styles::of(d->scene(), d->scene().indexOf(part)); };
    const QString girl = id("Girl");
    list->toggleLook(girl);
    CHECK(d->undoName() == "Leave Out of the Style");
    const int first = d->scene().indexOf(girl);
    for (int i : d->scene().family(first))
        CHECK(Styles::of(d->scene(), i).isEmpty());
    const QString child = d->scene().parts[d->scene().family(first).last()].id;
    list->toggleLook(child);
    CHECK(style(child) == "cel" && style(girl).isEmpty());
    list->toggleLook(child);
    CHECK(style(child).isEmpty());
    list->toggleLook(girl);
    CHECK(style(girl) == "cel" && style(child) == "cel");
    d->select(girl);
    w.command("style-leave")->trigger();
    CHECK(style(girl).isEmpty());
    d->undo();
    CHECK(style(girl) == "cel");
    panel->choosePart(girl, "manga");
    CHECK(style(child) == "manga" && d->undoName() == "Style of Part");
    panel->choosePart(girl, {});
    d->select(d->scene().parts.first().id);
    // The small pictures: this scene in every style
    w.command("style-panel")->trigger();
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < 15000 && (t.elapsed() < 900 || panel->painting()))
        wait(50);
    CHECK(!panel->painting());
    const QImage a = panel->list()->item(0)->icon().pixmap(124, 70).toImage(), b = panel->list()->item(6)->icon().pixmap(124, 70).toImage();
    CHECK(different(a, b) > 2);
    if (!shots.isEmpty())
        w.grab().save(shots + "/style-window.png");
    w.resize(1366, 768);
    wait(200);
    if (!shots.isEmpty())
        w.grab().save(shots + "/style-window-small.png");
    for (QWidget* k : panel->findChildren<QWidget*>())
        if (k->isVisible() && qobject_cast<QLabel*>(k) == nullptr && k->parentWidget() == panel)
            CHECK(k->geometry().right() <= panel->width());
    d->reset(park, {}, true);
}

void style(const QString& dir, const QString& shots)
{
    Project p = Project::blank({1920, 1080}, {24, 1}, 48);
    p.scenes[0].parts.clear();
    Starter::addPark(&p);
    if (!shots.isEmpty() && qEnvironmentVariableIsSet("ASP_STYLE_PICTURES")) // every style at full size, with timings
        pictures(p, shots);
    engine(p);
    window(p, dir, shots);
}

// The camera, backgrounds in layers, and the list of everything in the scene.

#include "Check.h"

#include "BackgroundDialog.h"
#include "Camera.h"
#include "Character.h"
#include "MainWindow.h"
#include "ProjectFile.h"
#include "Render.h"
#include "ScenePanel.h"
#include "Starter.h"
#include "Theme.h"
#include "Timeline.h"

#include <QAction>
#include <QCheckBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFile>
#include <QPainter>
#include <QSlider>

#include <cmath>

using namespace Asp;

static Part square(const QString& name, QPointF at, const QColor& c, int size = 40)
{
    QImage i(size, size, QImage::Format_ARGB32_Premultiplied);
    i.fill(c);
    Part p;
    p.id = newId();
    p.name = name;
    p.drawings = {Drawing::fromImage(name, i)};
    p.pivot = {size / 2.0, size / 2.0};
    Asp::Pose q;
    q.pos = at;
    p.poses = {q};
    return p;
}
static QPointF where(const Scene& s, int part, int frame) { return s.transform(part, frame).map(s.parts[part].pivot); }

static void camera()
{
    for (double v : {0.0, 0.1, 0.5, 1.0, 1.7, 4.0})
        CHECK(std::abs(Depth::speed(Depth::distance(v)) - v) < 1e-6);
    CHECK(Depth::distance(1) == 0);
    Project p = Project::blank({800, 600}, {24, 1}, 48);
    Scene& s = p.scenes[0];
    s.parts = {square("near", {400, 300}, Qt::red), square("half", {400, 300}, Qt::green), square("sky", {400, 300}, Qt::blue), square("on near", {400, 300}, Qt::black, 10)};
    s.attach(3, 0, 1, true);
    s.setDistance(1, Depth::distance(0.5));
    s.setDistance(2, Depth::distance(0));
    CHECK(!s.moving() && s.stand(5).cam.isEmpty());
    // To the right: near things pass by, the sky stays
    s.camera.keys = {{1, {0, 0}, 1, 0, Asp::Pose::Even}, {41, {200, 0}, 1, 0, Asp::Pose::Hold}};
    CHECK(near(where(s, 0, 21), {300, 300}) && near(where(s, 1, 21), {350, 300}) && near(where(s, 2, 21), {400, 300}) && near(where(s, 3, 21), {300, 300}));
    CHECK(near(where(s, 0, 48), {200, 300}) && near(where(s, 0, 1), {400, 300}));
    // Into the picture by 2: twice as large at distance 0, half as far away it is less, and the sky not at all
    s.camera.keys = {{1, {100, 0}, 2, 0, Asp::Pose::Hold}};
    auto size = [&](int i) { return std::hypot(s.transform(i, 1).m11(), s.transform(i, 1).m12()); };
    CHECK(std::abs(size(0) - 2) < 1e-9 && std::abs(size(1) - 4.0 / 3) < 1e-9 && std::abs(size(2) - 1) < 1e-9 && near(where(s, 0, 1), {200, 300}));
    s.camera.deep = false;
    CHECK(std::abs(size(1) - 2) < 1e-9 && std::abs(size(2) - 2) < 1e-9);
    s.camera.deep = true;
    s.setDistance(1, Depth::distance(2)); // as near as the camera got: it has gone past it
    CHECK(s.stand(1).pose[1].opacity == 0);
    s.camera.keys = {{1, {0, 0}, 1, 90, Asp::Pose::Hold}};
    CHECK(near(s.transform(0, 1).map(QPointF(20, -80)), {300, 300})); // the camera tilts to the right, the picture to the left
    // Where something is put stays what is seen, also under a camera that moved
    s.camera.keys = {{1, {150, 40}, 1.6, 12, Asp::Pose::Hold}};
    Part fresh = square("new", {400, 300}, Qt::cyan);
    s.toView(&fresh, 1);
    s.parts.prepend(fresh);
    CHECK(near(where(s, 0, 1), {400, 300}) && std::abs(size(0) - 1) < 1e-9);
    // Poses don't know about the camera: a pinned foot stays on the ground that passes by
    Scene g = Project::blank({800, 600}, {24, 1}, 24).scenes[0];
    g.parts = {square("foot", {400, 420}, Qt::red), square("leg", {400, 360}, Qt::green), square("ground", {400, 500}, Qt::blue)};
    g.attach(0, 1, 1, true);
    g.setPin(0, 1, true);
    g.camera.keys = {{1, {0, 0}, 1, 0, Asp::Pose::Even}, {21, {100, 0}, 1, 0, Asp::Pose::Hold}};
    CHECK(near(where(g, 0, 11) - where(g, 2, 11), where(g, 0, 1) - where(g, 2, 1), 0.01));
    // Keys: frames in between, other speeds, in the file
    s.camera.keys.clear();
    s.camera.keyForEdit(10).pos = {50, 0};
    CHECK(s.camera.keys.size() == 2 && s.camera.keys[0].frame == 1 && s.camera.keys[0].pos == QPointF());
    s.insertFrames(5, 4);
    CHECK(s.camera.hasKey(14) && !s.camera.hasKey(10));
    s.removeFrames(3, 4);
    CHECK(s.camera.hasKey(10));
    Project twice = p;
    twice.setRate({48, 1}, true);
    CHECK(twice.scenes[0].camera.hasKey(19));
    s.camera.keys[1].zoom = 1.5;
    s.camera.keys[1].angle = -4;
    s.camera.deep = false;
    s.parts[1].repeat = Part::Mirrored;
    s.parts[1].drift = {-0.5, 0.25};
    Scene back;
    QString why;
    CHECK(ProjectFile::sceneFromBytes(ProjectFile::sceneToBytes(s), &back, &why));
    CHECK(back.camera.keys == s.camera.keys && !back.camera.deep && back.parts[1].repeat == Part::Mirrored && back.parts[1].drift == s.parts[1].drift && back.parts[2].distance == s.parts[2].distance);
}

static void endless()
{
    // Two colors side by side, over and over, and mirrored
    Project p = Project::blank({400, 100}, {10, 1}, 200);
    Scene& s = p.scenes[0];
    Part a = square("stripes", {200, 50}, Qt::red, 100);
    QImage i = a.drawings[0]->image;
    QPainter(&i).fillRect(50, 0, 50, 100, Qt::blue);
    a.drawings = {Drawing::fromImage("stripes", i)}; // from 150 to 250
    s.parts = {a};
    auto at = [&](int x, int frame = 1) { return renderFrame(s, frame, p.size, p.size, true).pixel(x, 50); };
    const QRgb red = qRgb(255, 0, 0), blue = qRgb(0, 0, 255), white = qRgb(255, 255, 255);
    CHECK(at(20) == white && at(170) == red && at(230) == blue && at(380) == white);
    s.parts[0].repeat = Part::Again;
    CHECK(at(20) == blue && at(70) == red && at(270) == red && at(330) == blue && at(380) == red);
    s.parts[0].repeat = Part::Mirrored;
    CHECK(at(70) == blue && at(130) == red && at(270) == blue && at(330) == red);
    CHECK(partAt(s, 1, {10, 50}) == 0 && partAt(s, 1, {390, 50}) == 0);
    // It covers everything up to the edges
    for (Part::Repeat r : {Part::Again, Part::Mirrored})
        for (int y : {0, 99}) {
            s.parts[0].repeat = r;
            const QImage f = renderFrame(s, 1, p.size, p.size, true);
            CHECK(f.pixel(20, y) != white && qAlpha(f.pixel(20, y)) == 255 && (f.pixel(20, y) == blue || f.pixel(20, y) == red));
        }
    // By itself to the left, without an end, and never far away
    s.parts[0].repeat = Part::Again;
    s.parts[0].drift = {-10, 0};
    CHECK(at(170, 1) == red && at(170, 6) == blue && at(170, 11) == red && at(170, 191) == red);
    CHECK(std::abs(where(s, 0, 197).x() - 200) <= 50.01);
    // No thin lines where the picture ends above
    Project m = Project::blank({1280, 720}, {24, 1}, 48);
    Starter::addBackground(&m, true);
    Scene& t = m.scenes[0];
    CHECK(t.parts.size() == 8 && Background::is(t.parts.last()) && t.parts.first().name == "Front bushes" && t.parts.first().locked);
    for (Part& q : t.parts)
        q.hidden = q.name != "Mountains";
    t.background = Qt::white;
    for (const Camera::Key& k : {Camera::Key{1, {37.3, 11.7}, 1, 0}, Camera::Key{1, {300, 0}, 1.3, 3}, Camera::Key{1, {-900, 20}, 0.7, 0}}) {
        t.camera.keys = {k};
        const QImage f = renderFrame(t, 1, m.size, {640, 360}, true);
        int lines = 0;
        for (int y = 0; y < 90; ++y)
            for (int x = 0; x < f.width(); ++x)
                lines += f.pixel(x, y) != white;
        CHECK(lines == 0);
    }
}

static void order()
{
    Project p = Project::blank({800, 600}, {24, 1}, 24);
    Scene& s = p.scenes[0];
    s.parts = {square("a", {100, 100}, Qt::red), square("b", {200, 100}, Qt::red), square("c", {300, 100}, Qt::red), square("d", {400, 100}, Qt::red)};
    auto names = [&] {
        QString n;
        for (const Part& q : s.parts)
            n += q.name;
        return n;
    };
    s.attach(0, 2, 1, true); // a on c
    CHECK(s.moveNextTo(s.indexOf(s.parts[3].id), 1, true, 1) && names() == "adbc");
    CHECK(s.moveNextTo(3, 1, true, 1) && names() == "acdb"); // c takes a along
    CHECK(!s.moveNextTo(1, 0, true, 1));                      // not next to its own branch
    const QPointF was = where(s, 2, 1);
    CHECK(s.moveNextTo(2, 0, false, 1) && names() == "adcb" && s.parts[1].parent == s.parts[2].id && near(where(s, 1, 1), was));
}

static void panel(const QString& dir, const QString& shots)
{
    Theme::set(true);
    MainWindow w(dir + "/SceneRecovery");
    w.setWindowState(Qt::WindowNoState);
    w.resize(1600, 980);
    w.show();
    wait(200);
    Document* d = w.document();
    Canvas* c = w.canvas();
    ScenePanel* list = w.scenePanel();
    auto shoot = [&](const QString& name) {
        wait(60);
        if (!shots.isEmpty())
            w.grab().save(shots + "/scene-" + name + ".png");
    };
    auto click = [&](const QString& id, int which = -1, Qt::MouseButton b = Qt::LeftButton, Qt::KeyboardModifiers m = {}) {
        const QPointF at = list->point(id, which);
        mouse(list->list(), QEvent::MouseButtonPress, at, b, m);
        mouse(list->list(), QEvent::MouseButtonRelease, at, b, m);
        wait(1);
    };
    auto id = [&](const QString& name) {
        for (const Part& p : d->scene().parts)
            if (p.name == name)
                return p.id;
        return QString();
    };
    auto part = [&](const QString& name) { return d->scene().parts[d->scene().indexOf(id(name))]; };
    d->reset(Project::blank({1280, 720}, {24, 1}, 72), {}, true);
    w.command("character-new")->trigger();
    w.command("background-practice")->trigger();
    CHECK(list->rows().size() == 3 && list->rows()[0] == "Camera" && list->rows()[2] == "Meadow");
    shoot("1-closed");
    const int chosen = d->selected();
    click(id("Body"), ScenePanel::Arrow); // the arrow opens and closes, and selects nothing
    CHECK(list->rows().size() > 3 && d->selected() == chosen);
    click(id("Body"), ScenePanel::Arrow);
    CHECK(list->rows().size() == 3);
    // A click in the picture finds it in the list, a click in the list chooses it in the picture
    w.command("tool-pose")->trigger();
    const QPointF hand = (d->scene().transform(d->scene().indexOf(id("Left hand")), 1) * c->view()).map(QRectF(part("Left hand").drawing(1)->rect()).center());
    mouse(c, QEvent::MouseButtonPress, hand);
    mouse(c, QEvent::MouseButtonRelease, hand);
    CHECK(d->part() && d->part()->name == "Left hand");
    CHECK(list->rows().join('|').contains("  Left arm|    Left forearm|      Left hand"));
    click(id("Head"));
    CHECK(d->part() && d->part()->name == "Head");
    shoot("2-open");
    // Locked: the picture doesn't take it any more, the list still does
    const QString arm = id("Left arm");
    click(arm, ScenePanel::Lock);
    CHECK(part("Left arm").locked && part("Left hand").locked && !part("Head").locked && d->part()->name == "Head");
    mouse(c, QEvent::MouseButtonPress, hand);
    mouse(c, QEvent::MouseButtonRelease, hand);
    CHECK(!d->part() || d->part()->name != "Left hand");
    click(id("Left hand"));
    CHECK(d->part()->name == "Left hand");
    const QPointF pos = d->part()->pose(1).pos;
    drag(c, hand, hand + QPointF(60, 0));
    CHECK(near(part("Left hand").pose(1).pos, pos) && !d->previewing());
    click(arm, ScenePanel::Lock);
    CHECK(!part("Left hand").locked);
    click(id("Left forearm"), ScenePanel::Lock, Qt::LeftButton, Qt::AltModifier);
    CHECK(part("Left forearm").locked && !part("Left hand").locked);
    w.command("undo")->trigger();
    // The eye
    click(id("Left arm"), ScenePanel::Eye);
    CHECK(part("Left arm").hidden && part("Left hand").hidden);
    w.command("show-all")->trigger();
    CHECK(!part("Left hand").hidden);
    // Search and the buttons above
    list->search("bush");
    CHECK(list->rows() == QStringList({"Meadow", "  Front bushes"}));
    shoot("3-search");
    list->search("");
    list->show(ScenePanel::Character, false);
    CHECK(list->rows().filter("Body").isEmpty() && !list->rows().filter("Meadow").isEmpty());
    list->show(ScenePanel::Character, true);
    // On another branch, and another order
    CHECK(!list->moveTo(id("Trees"), id("Hills"), ScenePanel::After)); // locked
    w.command("unlock-all")->trigger();
    CHECK(list->moveTo(id("Trees"), id("Hills"), ScenePanel::After));
    CHECK(d->scene().indexOf(id("Trees")) == d->scene().indexOf(id("Hills")) + 1);
    w.command("undo")->trigger();
    CHECK(!list->moveTo(id("Body"), id("Head"), ScenePanel::On)); // not in a circle
    // How fast a layer passes
    d->select(id("Hills"));
    auto* speed = list->findChildren<QDoubleSpinBox*>().value(0);
    CHECK(speed && speed->accessibleName() == "Speed in percent" && std::abs(speed->value() - 35) < 0.6);
    speed->setValue(50);
    CHECK(std::abs(Depth::speed(d->scene().distance(d->selected())) - 0.5) < 1e-6);
    d->select(id("Head"));
    CHECK(!speed->isEnabled()); // goes along with the body
    // The camera: chosen in the list, moved in the picture
    click(Document::kCamera);
    CHECK(d->cameraSelected() && c->tool() == Canvas::Camera && !d->part());
    CHECK(w.findChild<CameraPanel*>() && w.findChild<CameraPanel*>()->isVisible());
    d->setFrame(49);
    const QPointF mid = c->rect().center();
    drag(c, mid, mid - QPointF(300, 0) * c->zoom());
    CHECK(d->scene().camera.keys.size() == 2 && near(d->scene().camera.at(49).pos, {300, 0}, 2) && near(d->scene().camera.at(1).pos, {0, 0}));
    drag(c, mid, mid - QPointF(0, 60), Qt::ShiftModifier);
    CHECK(d->scene().camera.at(49).zoom > 1.3);
    shoot("4-camera");
    d->setFrame(25);
    shoot("5-camera-between");
    // Its row in the timeline
    Timeline* t = w.timeline();
    drag(t, t->cameraPoint(49), t->cameraPoint(55));
    CHECK(d->scene().camera.hasKey(55) && !d->scene().camera.hasKey(49));
    w.command("delete")->trigger();
    CHECK(d->scene().camera.keys.size() == 1 && d->scene().parts.size() > 20);
    w.command("camera-right")->trigger();
    CHECK(d->scene().camera.keys.size() == 2 && d->scene().camera.at(72).pos.x() > 700);
    // A part that is dragged under a moved camera stays under the mouse
    w.command("tool-pose")->trigger();
    CHECK(!d->cameraSelected());
    d->setFrame(20);
    d->select(id("Body"));
    auto belly = [&] { return (d->scene().transform(d->selected(), 20) * c->view()).map(QRectF(d->part()->drawing(20)->rect()).center()); };
    const QPointF from = belly();
    drag(c, from, from + QPointF(70, -20));
    CHECK(near(belly(), from + QPointF(70, -20), 1.5));
    // Saved and opened again: the same picture
    QDir().mkpath(dir + "/Park");
    const QImage before = renderFrame(d->scene(), 40, {1280, 720}, {640, 360}, true);
    CHECK(w.saveTo(dir + "/Park/Park.asplus"));
    w.openFile(dir + "/Park/Park.asplus");
    CHECK(renderFrame(d->scene(), 40, {1280, 720}, {640, 360}, true) == before);
    w.command("theme")->trigger();
    d->select(id("Trees"));
    shoot("6-light");
    w.command("theme")->trigger();

    for (const QSize& size : {QSize(1366, 690), QSize(1600, 980)}) { // on a small screen it stands behind the pose
        w.resize(size);
        wait(30);
        w.arrange(false);
        wait(60);
        CHECK(w.width() <= size.width() && w.height() <= size.height());
        w.findChild<QDockWidget*>("scene")->raise();
        shoot(QString("8-%1").arg(size.width()));
    }

    // At every width the panel finds its height and stays at it (it once went back and forth forever)
    struct Count : QObject {
        int n = 0;
        bool eventFilter(QObject*, QEvent* e) override
        {
            n += e->type() == QEvent::Resize;
            return false;
        }
    } count;
    d->select(d->scene().parts.last().id);
    QWidget* area = list->parentWidget()->parentWidget();
    auto* dock = w.findChild<QDockWidget*>("scene");
    dock->setFloating(true);
    list->installEventFilter(&count);
    int most = 0;
    for (int high : {300, 700})
        for (int wide = 190; wide <= 420; wide += 6) {
            dock->resize(wide, high);
            wait(3);
            count.n = 0;
            wait(8);
            most = std::max(most, count.n);
        }
    if (most > 4)
        std::printf("  resized %d times, area %d\n", most, area->width());
    CHECK(most <= 4);
    list->removeEventFilter(&count);
    dock->setFloating(false);

    // A background from pictures
    QStringList files;
    for (const auto& [name, size, color] : {std::tuple{"bush", QSize(300, 200), QColor(Qt::darkGreen)}, {"hills", QSize(1600, 400), QColor(Qt::green)}, {"sky", QSize(1280, 720), QColor(Qt::cyan)}}) {
        QImage i(size, QImage::Format_ARGB32_Premultiplied);
        i.fill(color);
        files << dir + "/" + name + ".png";
        i.save(files.last());
    }
    d->reset(Project::blank({1280, 720}, {24, 1}, 24), {}, true);
    BackgroundDialog b(d->project(), &w);
    b.addFiles(files);
    b.show();
    wait(150);
    if (!shots.isEmpty())
        b.grab().save(shots + "/scene-7-new-background.png");
    Project p = d->project();
    b.put(&p);
    const Scene& s = p.scenes[0];
    CHECK(s.parts.size() == 4 && s.parts[0].name == "bush" && std::abs(Depth::speed(s.distance(0)) - 1) < 1e-6 && std::abs(Depth::speed(s.distance(2)) - 0.1) < 1e-6);
    const QImage all = renderFrame(s, 1, p.size, p.size, true);
    CHECK(all.pixelColor(640, 700) == QColor(Qt::darkGreen) && all.pixelColor(20, 700) == QColor(Qt::green) && all.pixelColor(640, 50) == QColor(Qt::cyan));
    b.close();
    // And from the layers of one file
    QFile f(dir + "/Layers.psd");
    CHECK(f.open(QIODevice::WriteOnly) && f.write(layeredFile()) > 0);
    f.close();
    BackgroundDialog l(d->project(), &w);
    l.addFiles({f.fileName()});
    p = d->project();
    l.put(&p);
    CHECK(l.count() > 1 && p.scenes[0].parts.size() == l.count() + 1 && p.scenes[0].parts.last().name == "Layers");
    d->reset(d->project(), {}, true);
    w.close();
}

void scene(const QString& dir, const QString& shots)
{
    camera();
    endless();
    order();
    panel(dir, shots);
}

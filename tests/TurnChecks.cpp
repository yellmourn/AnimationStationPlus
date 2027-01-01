// Heads that turn: drawings that become each other, views from several sides, 3D models.

#include "Check.h"

#include "Character.h"
#include "MainWindow.h"
#include "ModelPanel.h"
#include "Morph.h"
#include "ProjectFile.h"
#include "Render.h"
#include "Solid.h"
#include "Starter.h"
#include "StarterViews.h"
#include "TurnDialog.h"
#include "Turnaround.h"
#include "Zip.h"

#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QPainter>
#include <QPushButton>
#include <QSlider>

#include <cmath>

using namespace Asp;

static QImage sheet(const QList<QImage>& all, int across)
{
    const QSize one = all[0].size();
    QImage s(one.width() * across, one.height() * int((all.size() + across - 1) / across), QImage::Format_ARGB32_Premultiplied);
    s.fill(Qt::white);
    QPainter p(&s);
    for (int i = 0; i < all.size(); ++i)
        p.drawImage(i % across * one.width(), i / across * one.height(), all[i]);
    return s;
}

static void blends(const QString& shots)
{
    Project p = Project::blank({1000, 900}, {24, 1}, 48);
    p.scenes[0].parts.clear();
    Starter::addCharacter(&p, {480, 1700}, 1650);
    Scene& s = p.scenes[0];
    s.helpers.clear();
    const int turn = s.controls[0].kind == Control::Turn ? 0 : 1;
    CHECK(s.controls[turn].looks.size() == 6 && s.controls[turn].blend);
    s.controls[turn].keys = {{1, {0, 0}, Pose::Even}, {41, {-1, 0}, Pose::Hold}};
    QList<QImage> all;
    for (int f = 1; f <= 41; f += 4)
        all.append(renderFrame(s, f, p.size, p.size / 2, true));
    s.controls[turn].keys = {{1, {1, 0}, Pose::Hold}};
    all.append(renderFrame(s, 1, p.size, p.size / 2, true));
    if (!shots.isEmpty())
        sheet(all, 4).save(shots + "/turn-drawings.png");
}

static void models(const QString& shots)
{
    QElapsedTimer t;
    t.start();
    const SolidPtr head = Solid::practice();
    CHECK(head != nullptr);
    if (!head)
        return;
    std::printf("  practice head: %d ms, %d triangles\n", int(t.restart()), int(head->materialOf.size()));
    CHECK(head->jointCalled("Head") == 1 && head->materials.size() == 4);
    Project p = Project::blank({600, 600}, {24, 1}, 48);
    Scene& s = p.scenes[0];
    s.parts = {Toon::part(head, "Head")};
    s.parts[0].poses[0].pos = {300, 300};
    s.parts[0].poses[0].sx = s.parts[0].poses[0].sy = 0.6;
    QList<QImage> all;
    for (int a : {0, 30, 60, 90, 180, -45, 400}) {
        s.parts[0].poses[0].dials = {{"turn", a == 400 ? 0 : a}, {"tip", a == 400 ? 25 : 0}};
        t.restart();
        all.append(renderFrame(s, 1, p.size, p.size, true));
        std::printf("  %d ms\n", int(t.elapsed()));
    }
    s.parts[0].poses[0].dials = {{"joint:Head:turn", 50}, {"joint:Head:roll", 15}};
    all.append(renderFrame(s, 1, p.size, p.size, true));
    if (!shots.isEmpty())
        sheet(all, 4).save(shots + "/turn-model.png");
}

// Views from picture files, as a person brings them in
static void turnaround(const QString& dir, const QString& shots)
{
    for (bool side : {false, true}) {
        if (const QString to = qEnvironmentVariable("ASP_HEADS"); !to.isEmpty()) { // layers for tools/practice_files.py
            int n = 10;
            const QString in = to + (side ? "/side" : "/halfway");
            QDir().mkpath(in);
            for (const auto& q : Starter::view(side))
                if (!q.gone)
                    q.image.save(QString("%1/%2 %3.png").arg(in).arg(n++).arg(q.name));
        }
        QImage flat(760, 520, QImage::Format_ARGB32_Premultiplied); // the whole head as one picture, twice as large and aside
        flat.fill(Qt::transparent);
        QPainter g(&flat);
        const auto v = Starter::view(side);
        for (int i = int(v.size()) - 1; i >= 0; --i)
            if (!v[i].gone)
                g.drawImage(v[i].at, v[i].image);
        g.end();
        flat.scaled(1520, 1040, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).save(dir + (side ? "/side.png" : "/halfway.png"));
    }
    MainWindow w(dir + "/turn-recovery");
    w.resize(1366, 768);
    w.show();
    wait(60);
    Document* d = w.document();
    auto fresh = [&] {
        Project p = Project::blank({1000, 900}, {24, 1}, 48);
        Starter::addCharacter(&p, {480, 1700}, 1650);
        p.scenes[0].controls.clear();
        p.scenes[0].helpers.clear();
        d->reset(p, {}, true);
        const int head = Character::find(d->scene(), Character::rootOf(d->scene(), 0), "head");
        d->select(d->scene().parts[head].id);
        return d->scene().parts[head].id;
    };
    const QString files = QString(ASP_SOURCE) + "/resources/lessons/files/turnaround";
    QList<QImage> all;
    for (bool layered : {true, false}) {
        const QString head = fresh();
        const QStringList from = layered ? QStringList{files + "/Halfway.psd", files + "/Side.psd"} : QStringList{dir + "/halfway.png", dir + "/side.png"};
        QStringList notes;
        QString why;
        CHECK(w.turnaround(head, from, true, true, &notes, &why));
        CHECK(layered == notes.isEmpty()); // (the large one had to be fitted)
        for (const QString& n : notes + QStringList(why))
            if (layered && !n.isEmpty())
                std::printf("  %s\n", qPrintable(n));
        const Scene& s = d->scene();
        const int c = s.findControl(head, Control::Turn);
        CHECK(c >= 0 && s.controls[c].looks.size() == 4 && s.controls[c].blend && d->undoName() == "Turnaround");
        if (c < 0)
            continue;
        // Again: takes the place of the first ones
        CHECK(w.turnaround(head, from, true, true, &notes, &why) && d->scene().controls[c].looks.size() == 4);
        Scene t = d->scene();
        for (QPointF at : {QPointF(0, 0), QPointF(-0.25, 0), QPointF(-0.75, 0), QPointF(-1, 0), QPointF(0.5, 0), QPointF(1, 0)}) {
            t.controls[c].keys = {{1, at, Pose::Hold}};
            all.append(renderFrame(t, 1, {1000, 900}, {500, 450}, true));
        }
        // Left and right are mirrored: the same width of hair on both sides
        const Stand l = [&] { t.controls[c].keys = {{1, {-1, 0}, Pose::Hold}}; return t.stand(1); }();
        const Stand r = [&] { t.controls[c].keys = {{1, {1, 0}, Pose::Hold}}; return t.stand(1); }();
        const int h = t.indexOf(head);
        CHECK(l.pose[h].drawing != r.pose[h].drawing && t.parts[h].drawings[l.pose[h].drawing]->image.size() == t.parts[h].drawings[r.pose[h].drawing]->image.size());
        // Saving and opening keeps all of it
        Project p = d->project();
        QString e;
        CHECK(ProjectFile::save(p, dir + "/turned.asplus", &e));
        Project back;
        CHECK(ProjectFile::load(dir + "/turned.asplus", &back, &e));
        Scene b = back.scenes[0];
        b.controls[c].keys = {{1, {-0.75, 0}, Pose::Hold}};
        t.controls[c].keys = b.controls[c].keys;
        CHECK(b.controls[c].blend && renderFrame(b, 1, p.size, p.size / 4, true) == renderFrame(t, 1, p.size, p.size / 4, true));
        // As ordinary poses it looks the same
        Scene poses = t;
        poses.controls[c].keys = {{1, {0, 0}, Pose::Even}, {9, {-1, 0}, Pose::Hold}};
        const QImage before = renderFrame(poses, 4, p.size, p.size / 4, true);
        CHECK(Character::toPoses(&poses, poses.controls[c].id) && poses.controls[c].keys.isEmpty());
        CHECK(renderFrame(poses, 4, p.size, p.size / 4, true) == before);
    }
    if (!shots.isEmpty())
        sheet(all, 6).save(shots + "/turn-files.png");
    // What doesn't work is told, and nothing changes
    const QString head = fresh();
    QStringList notes;
    QString why;
    CHECK(!w.turnaround(head, {"", ""}, true, true, &notes, &why) && !why.isEmpty());
    CHECK(!w.turnaround(head, {dir + "/none.png", ""}, true, true, &notes, &why) && why.contains("none.png"));
    CHECK(!d->dirty());
    {
        TurnDialog t(d->scene(), d->selected(), dir);
        CHECK(t.part() == head && t.toTheLeft() && t.bothSides() && !t.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
        t.setFile(0, files + "/Halfway.psd");
        t.setFile(1, dir + "/side.png");
        CHECK(t.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
        t.show();
        wait(30);
        if (!shots.isEmpty())
            t.grab().save(shots + "/turn-window.png");
    }

    // 3D: from the menu to the finished look
    w.command("model-practice")->trigger();
    const Part* m = d->part();
    CHECK(m && m->solid && d->undoName() == "Add 3D Model" && w.command("drawing-new")->isEnabled() == false);
    auto* panel = w.findChild<ModelPanel*>();
    auto named = [&](const QString& n) -> QWidget* {
        for (QWidget* q : panel->findChildren<QWidget*>())
            if (q->accessibleName() == n)
                return q;
        CHECK(!"no such control");
        return nullptr;
    };
    wait(60);
    QWidget* ball = named("Turn ball");
    drag(ball, {66, 66}, {66 + 61, 66});
    CHECK(d->part()->pose(1).dials.value("turn") == 90 && d->undoName() == "Turn Model");
    d->undo();
    CHECK(d->part()->pose(1).dials.value("turn") == 0); // the whole drag is one step
    d->redo();
    qobject_cast<QDoubleSpinBox*>(named("Tip"))->setValue(20);
    CHECK(d->part()->pose(1).dials.value("tip") == 20);
    auto* what = qobject_cast<QComboBox*>(named("What turns"));
    CHECK(what->findText("Head") > 0);
    what->setCurrentText("Head");
    emit what->activated(what->currentIndex());
    qobject_cast<QDoubleSpinBox*>(named("Turn"))->setValue(30);
    CHECK(d->part()->pose(1).dials.value("joint:Head:turn") == 30 && d->part()->pose(1).dials.value("turn") == 90);
    drag(named("Where the light comes from"), {32, 32}, {50, 32});
    CHECK(d->part()->cartoon.lightX > 0.5 && d->undoName() == "Look of 3D Model");
    qobject_cast<QSlider*>(named("Width of the lines"))->setValue(0);
    CHECK(d->part()->cartoon.line == 0);
    qobject_cast<QSlider*>(named("Width of the lines"))->setValue(10);
    if (!shots.isEmpty())
        w.grab().save(shots + "/turn-3d-panel.png");
    if (!shots.isEmpty())
        panel->grab().save(shots + "/turn-3d-only.png");
    // You can't draw on it
    const int drawings = int(d->part()->drawings.size()), state = d->stateId();
    w.command("tool-brush")->trigger();
    drag(w.canvas(), QPointF(w.canvas()->width(), w.canvas()->height()) / 2, QPointF(w.canvas()->width(), w.canvas()->height()) / 2 + QPointF(40, 10));
    CHECK(d->stateId() == state && d->part()->drawings.size() == drawings);
    w.command("tool-pose")->trigger();
    // On the board
    Scene s = d->scene();
    QString e;
    CHECK(Character::makeTurn(&s, d->selected(), 1, &e));
    const int c = s.findControl(d->part()->id, Control::Turn);
    s.controls[c].keys = {{1, {-1, 0}, Pose::Hold}};
    CHECK(std::abs(s.stand(1).pose[d->selected()].dials.value("turn")) < 1e-6); // 90 and the -90 of the board
}

// Files as other programs write them, without one of theirs in here
static void readers(const QString& dir, const QString& shots)
{
    QFile obj(dir + "/box.obj"), mtl(dir + "/box.mtl");
    CHECK(obj.open(QIODevice::WriteOnly) && mtl.open(QIODevice::WriteOnly));
    mtl.write("newmtl red\nKd 0.9 0.1 0.1\nnewmtl blue\nKd 0.1 0.1 0.9\n");
    obj.write("mtllib box.mtl\no Box\nv -1 -1 1\nv 1 -1 1\nv 1 1 1\nv -1 1 1\nv -1 -1 -1\nv 1 -1 -1\nv 1 1 -1\nv -1 1 -1\n"
              "usemtl red\nf 1 2 3 4\nusemtl blue\nf 2 6 7 3\nf 6 5 8 7\nf 5 1 4 8\nf 4 3 7 8\nf 5 6 2 1\n");
    obj.close();
    mtl.close();
    QString why;
    const SolidPtr box = Solid::fromFile(dir + "/box.obj", &why);
    CHECK(box && box->materialOf.size() == 12 && std::abs(box->reach - std::sqrt(3.0)) < 0.01);
    if (box) {
        Cartoon flat;
        flat.shade = false;
        const QImage front = Toon::draw(box, {}, flat, 200), right = Toon::draw(box, {{"turn", -90}}, flat, 200);
        const QColor a = front.pixelColor(100, 100), b = right.pixelColor(100, 100);
        CHECK(a.red() > 200 && a.blue() < 60 && b.blue() > 200 && b.red() < 60); // red in front, blue at the side
        CHECK(front.pixelColor(2, 2).alpha() == 0 && front.pixelColor(100, 100).alpha() == 255);
        // Kept in the project with what belongs to it
        const SolidPtr again = Solid::fromKept(box->file, box->id, box->name, &why);
        CHECK(again && Toon::draw(again, {}, flat, 200) == front);
    }
    // glTF with an expression, as text with everything inside
    auto f32 = [](std::initializer_list<float> v) { return QByteArray(reinterpret_cast<const char*>(v.begin()), qsizetype(v.size() * 4)); };
    const QByteArray bin = f32({-1, -1, 0, 1, -1, 0, 0, 1, 0}) + f32({0, 0, 0, 0, 0, 0, 0, 2, 0});
    const QByteArray gltf = R"({"asset":{"version":"2.0"},"nodes":[{"name":"Top","mesh":0,"scale":[2,2,2]}],"meshes":[{"extras":{"targetNames":["Tall"]},"primitives":[{"attributes":{"POSITION":0},"targets":[{"POSITION":1}]}]}],
"buffers":[{"byteLength":72,"uri":"data:application/octet-stream;base64,)" + bin.toBase64() + R"("}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36}],
"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"}]})";
    const SolidPtr tri = Solid::read("tri.gltf", gltf, {}, &why);
    CHECK(tri && tri->faces.size() == 1 && tri->faces[0].name == "Tall" && tri->jointCalled("Top") == 0 && std::abs(tri->middle.y()) < 1e-5);
    if (tri) {
        auto high = [&](double much) { // rows with something in them
            const QImage i = Toon::draw(tri, {{"face:Tall", much}}, {}, 200);
            int n = 0;
            for (int y = 0; y < 200; ++y)
                for (int x = 0; x < 200; ++x)
                    if (qAlpha(i.pixel(x, y)) > 128) {
                        ++n;
                        break;
                    }
            return n;
        };
        CHECK(high(0.5) > high(0) + 5);
    }
    // Damaged and unknown files do no harm
    CHECK(!Solid::read("x.glb", "glTF", {}, &why) && !why.isEmpty());
    CHECK(!Solid::read("x.abc", "hello", {}, &why) && why.contains(".glb"));
    CHECK(!Solid::read("x.fbx", "hello", {}, &why) && !why.isEmpty());
    CHECK(!Solid::read("x.gltf", QByteArray(gltf).replace("\"count\":3", "\"count\":300"), {}, &why) && !why.isEmpty());
    const SolidPtr head = Solid::practice();
    Zip::Entries kept;
    CHECK(Zip::unpack(head->file, &kept, &why) && !kept.isEmpty());
    for (int n : {0, 11, 19, 40, 3000, 200000})
        Solid::read("x.glb", kept[0].second.left(n), {}, &why);
    for (int i = 0; i < 300; ++i) { // one wrong letter at a time
        QByteArray b = gltf;
        b[(i * 37) % b.size()] = char('0' + i % 10);
        Solid::read("x.gltf", b, {}, &why);
    }

    // In a project: saved, opened, and moving every other frame only
    Project p = Project::blank({300, 300}, {24, 1}, 24);
    Scene& s = p.scenes[0];
    s.parts = {Toon::part(head, "Head"), Toon::part(head, "Twin")};
    for (Part& q : s.parts) {
        q.poses[0].pos = {150, 150};
        q.poses[0].sx = q.poses[0].sy = 0.25;
    }
    s.parts[0].cartoon.hold = 2;
    s.parts[0].cartoon.ink = QColor();
    s.parts[0].cartoon.round = 0.5;
    s.parts[0].poses[0].move = Pose::Even;
    Pose q = s.parts[0].poses[0];
    q.frame = 13;
    q.dials["turn"] = 120;
    q.move = Pose::Hold;
    s.parts[0].poses.append(q);
    s.parts[1].poses[0].pos = {60, 60};
    CHECK(s.stand(7).pose[0].dials.value("turn") == 60 && s.stand(8).pose[0].dials.value("turn") == 60 && s.stand(9).pose[0].dials.value("turn") == 80);
    CHECK(ProjectFile::save(p, dir + "/models.asplus", &why));
    Project back;
    CHECK(ProjectFile::load(dir + "/models.asplus", &back, &why));
    if (back.scenes.size() == 1 && back.scenes[0].parts.size() == 2) {
        const Scene& b = back.scenes[0];
        CHECK(b.parts[0].solid && b.parts[0].solid == b.parts[1].solid && b.parts[0].cartoon == s.parts[0].cartoon);
        CHECK(renderFrame(b, 8, p.size, p.size, true) == renderFrame(s, 8, p.size, p.size, true));
    }
    CHECK(partAt(s, 1, {150, 130}) == 0 && partAt(s, 1, {20, 285}) == -1);

    if (const QString own = qEnvironmentVariable("ASP_MODELS"); !own.isEmpty()) { // real ones, to look at
        QList<QImage> all;
        for (const QFileInfo& i : QDir(own).entryInfoList({"*.glb", "*.vrm", "*.fbx", "*.obj", "*.gltf"}, QDir::Files)) {
            QElapsedTimer t;
            t.start();
            const SolidPtr m = Solid::fromFile(i.absoluteFilePath(), &why);
            const int took = int(t.restart());
            std::printf("  %s: %s, %d ms", qPrintable(i.fileName()), m ? "read" : qPrintable(why), took);
            if (!m) {
                std::printf("\n");
                continue;
            }
            QMap<QString, double> dials = m->start;
            for (double a : {0.0, 45.0, 90.0}) {
                dials["turn"] = a;
                all.append(Toon::draw(m, dials, {}, 400));
            }
            dials["turn"] = 0;
            if (const auto j = Toon::jointsToTurn(*m); !j.isEmpty())
                dials["joint:" + j[0].first + ":turn"] = 50;
            if (!m->faces.isEmpty())
                dials["face:" + m->faces[0].name] = 1;
            all.append(Toon::draw(m, dials, {}, 400));
            std::printf(", %d triangles, %d joints, %d faces, %d ms for 4 pictures\n", int(m->materialOf.size()), int(m->joints.size()), int(m->faces.size()), int(t.elapsed()));
        }
        if (!all.isEmpty() && !shots.isEmpty())
            sheet(all, 8).save(shots + "/turn-own-models.png");
    }
}

void turning(const QString& dir, const QString& shots)
{
    blends(shots);
    models(shots);
    readers(dir, shots);
    turnaround(dir, shots);
}

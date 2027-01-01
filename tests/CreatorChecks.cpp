// The Character Creator and bones in the window, used like a person would: with the mouse.

#include "Bend.h"
#include "Character.h"
#include "CharacterCreator.h"
#include "Check.h"
#include "MainWindow.h"
#include "PartTree.h"
#include "Render.h"
#include "Rig.h"
#include "Starter.h"
#include "Theme.h"
#include "Timeline.h"

#include <QAction>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>

#include <cmath>

using namespace Asp;

static int named(const Scene& s, const QString& name, Part::Kind kind)
{
    for (int i = 0; i < s.parts.size(); ++i)
        if (s.parts[i].name == name && s.parts[i].kind == kind)
            return i;
    return -1;
}
static QLineF bone(const Scene& s, int f, int i) { return Rig::line(s, s.stand(f), i); }
static double far(const QImage& a, const QImage& b)
{
    double d = 0;
    for (int y = 0; y < a.height(); y += 3)
        for (int x = 0; x < a.width(); x += 3) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            d += std::abs(qRed(p) - qRed(q)) + std::abs(qGreen(p) - qGreen(q)) + std::abs(qBlue(p) - qBlue(q));
        }
    return d * 9 / (a.width() * a.height() * 3);
}

void creator(const QString& dir, const QString& shots)
{
    auto shot = [&](QWidget* w, const QString& name) {
        wait(60);
        if (!shots.isEmpty()) {
            QPixmap p(w->size() * 2);
            p.setDevicePixelRatio(2);
            w->render(&p);
            p.save(shots + "/7-" + name + ".png");
        }
    };
    QSettings().clear();
    Theme::set(true);
    MainWindow w(dir + "/creator-recovery");
    w.resize(1366, 728);
    w.show();
    wait(50);
    Document* doc = w.document();
    Project p = Project::blank({960, 720}, {24, 1}, 48);
    Starter::addCharacter(&p, {480, 690}, 640);
    doc->reset(p, {}, true);

    // ---- A character of attached parts gets bones
    doc->select(p.scenes[0].parts[named(p.scenes[0], "Left hand", Part::Picture) >= 0 ? named(p.scenes[0], "Left hand", Part::Picture) : 0].id);
    CHECK(!w.selectedCharacter().isEmpty());
    Project work = doc->project();
    const QString base = w.startCharacter(&work, "Robin", {});
    const Scene before = Rig::takeOut(work.scenes[0], work.scenes[0].indexOf(base), 1);
    CharacterCreator c(work, before, &w);
    c.show();
    wait(80);
    CHECK(c.size().width() <= 1366 && c.size().height() <= 768);
    CHECK(c.minimumSizeHint().width() <= 1346 && c.minimumSizeHint().height() <= 700);
    // (asked for every time: a reference goes stale with every change)
    struct Live {
        Document* d;
        const Scene* operator->() const { return &d->scene(); }
        operator const Scene&() const { return d->scene(); }
    };
    const Live s{c.document()};
    CHECK(c.tree()->topLevelItemCount() == 1 && c.tree()->topLevelItem(0)->text(0) == "Robin" && c.tree()->topLevelItem(0)->childCount() >= 1);
    shot(&c, "creator-start");
    const QImage straight = renderFrame(s, 1, {960, 720}, {960, 720}, true);
    c.command("from-parts")->trigger();
    int bones = 0;
    for (const Part& q : s->parts)
        bones += q.kind == Part::Bone;
    CHECK(bones >= 12);
    CHECK(far(straight, renderFrame(s, 1, {960, 720}, {960, 720}, true)) < 0.2); // nothing moved
    QString hand, forearm, arm;
    for (const Part& q : s->parts)
        if (q.kind == Part::Bone) {
            if (q.role == "hand-r") hand = q.id;
            if (q.role == "forearm-r") forearm = q.id;
            if (q.role == "arm-r") arm = q.id;
        }
    CHECK(!forearm.isEmpty() && !arm.isEmpty());
    const QString end = hand.isEmpty() ? forearm : hand;
    shot(&c, "creator-bones");

    // Try It: dragging a hand takes the arm along, never farther than its bones reach, and all goes back
    Canvas* v = c.canvas();
    c.command("try")->setChecked(true);
    CHECK(c.document()->frame() == 2 && !v->settings.rest);
    auto grip = [&] { const QLineF l = v->boneLine(s->indexOf(end)); return hand.isEmpty() ? l.p2() : l.pointAt(0.5); };
    const double upper = bone(s, 2, s->indexOf(arm)).length(), lower = bone(s, 2, s->indexOf(forearm)).length();
    QPointF from = grip();
    drag(v, from, from + QPointF(60, -120));
    CHECK(c.document()->part()->id == end);
    CHECK(QLineF(grip(), from + QPointF(60, -120)).length() < 25 || std::abs(QLineF(bone(s, 2, s->indexOf(arm)).p1(), bone(s, 2, s->indexOf(forearm)).p2()).length() - upper - lower) < 1);
    CHECK(s->parts[s->indexOf(arm)].poses.size() == 2);
    shot(&c, "creator-try");
    from = grip();
    drag(v, from, from + QPointF(400, 0));
    CHECK(std::abs(QLineF(bone(s, 2, s->indexOf(arm)).p1(), bone(s, 2, s->indexOf(forearm)).p2()).length() - upper - lower) < 1); // straight, not longer
    CHECK(std::abs(bone(s, 2, s->indexOf(arm)).length() - upper) < 0.01);
    c.command("try")->setChecked(false);
    CHECK(c.document()->frame() == 1 && s->parts[s->indexOf(arm)].poses.size() == 1);
    CHECK(far(straight, renderFrame(s, 1, {960, 720}, {960, 720}, true)) < 0.2);

    // A joint is moved, a limit is set with the arc
    c.command("tool-joint")->trigger();
    const QPointF elbow = v->boneLine(s->indexOf(arm)).p2();
    drag(v, elbow, elbow + QPointF(6, 4));
    CHECK(QLineF(v->boneLine(s->indexOf(arm)).p2(), elbow + QPointF(6, 4)).length() < 3 && QLineF(v->boneLine(s->indexOf(forearm)).p1(), v->boneLine(s->indexOf(arm)).p2()).length() < 0.5);
    CHECK(renderFrame(s, 1, {960, 720}, {960, 720}, true) == straight); // no picture moves, down to the hand
    c.document()->undo();
    c.document()->select(forearm);
    {
        Project n = c.document()->project();
        Part& q = n.scenes[0].parts[n.scenes[0].indexOf(forearm)];
        q.limited = true;
        q.least = -40;
        q.most = 90;
        c.document()->apply(n, "Limits");
    }
    const QPointF mark = v->limitMark(1), at0 = v->boneLine(s->indexOf(forearm)).p1(), d = mark - at0;
    drag(v, mark, at0 + QPointF(d.x() * std::cos(-0.5) - d.y() * std::sin(-0.5), d.x() * std::sin(-0.5) + d.y() * std::cos(-0.5)));
    CHECK(std::abs(c.document()->part()->most - 61) < 4);
    shot(&c, "creator-limits");
    CHECK(c.document()->part()->least == -40);

    // Back into the animation
    w.finishCharacter(work, before, c.result(), base);
    c.hide();
    CHECK(doc->undoName() == "Character Creator" && doc->part()->kind == Part::Base && doc->part()->name == "Robin");
    CHECK(far(renderFrame(p.scenes[0], 1, {960, 720}, {960, 720}, true), renderFrame(doc->scene(), 1, {960, 720}, {960, 720}, true)) < 0.2);
    Canvas* m = w.canvas();
    w.command("tool-pose")->trigger();
    wait(20);
    shot(&w, "main-base");

    // Base selected: a drag in the character moves all of it, a click takes a branch
    const Stand st = doc->scene().stand(1);
    int chest = -1;
    for (int i = 0; i < doc->scene().parts.size(); ++i)
        if (doc->scene().parts[i].kind == Part::Bone && doc->scene().parts[i].role == "body")
            chest = i;
    CHECK(chest >= 0);
    const QPointF middle = m->boneLine(chest).pointAt(0.55) + QPointF(14, 0);
    const QPointF head0 = bone(doc->scene(), 1, doc->scene().indexOf(end)).p1();
    drag(m, middle, middle + QPointF(40, 0));
    CHECK(doc->part()->kind == Part::Base && near(bone(doc->scene(), 1, doc->scene().indexOf(end)).p1(), head0 + QPointF(40 / m->zoom(), 0), 3));
    doc->undo();
    mouse(m, QEvent::MouseButtonPress, middle);
    mouse(m, QEvent::MouseButtonRelease, middle);
    CHECK(doc->part()->kind == Part::Bone && doc->part()->role == "body");
    mouse(m, QEvent::MouseButtonDblClick, middle);
    mouse(m, QEvent::MouseButtonRelease, middle);
    CHECK(doc->part()->kind == Part::Base);
    // One branch: only it moves
    doc->setFrame(10);
    const QLineF body = bone(doc->scene(), 10, chest);
    const QPointF g = hand.isEmpty() ? m->boneLine(doc->scene().indexOf(end)).p2() : m->boneLine(doc->scene().indexOf(end)).pointAt(0.5);
    drag(m, g, g + QPointF(20, -60));
    CHECK(doc->part()->id == end && near(bone(doc->scene(), 10, chest).p2(), body.p2()) && near(bone(doc->scene(), 1, doc->scene().indexOf(end)).p1(), head0));
    shot(&w, "main-hand");
    // Drawing on a bone is refused, a bone has no size to change
    w.command("tool-brush")->trigger();
    const int steps = doc->stateId();
    drag(m, {300, 200}, {340, 240});
    CHECK(doc->stateId() == steps);
    w.command("tool-pose")->trigger();
    w.command("pose-reset")->trigger();
    CHECK(std::abs(doc->part()->pose(10).angle - doc->part()->rest.angle) < 1e-9);
    // The timeline folds it
    Timeline* t = w.timeline();
    doc->select(base);
    wait(5);
    t->fold(base, true);
    CHECK(t->framePoint(doc->scene().indexOf(arm), 1).isNull() && !t->framePoint(doc->scene().indexOf(base), 1).isNull());
    doc->select(arm);
    wait(5);
    CHECK(!t->framePoint(doc->scene().indexOf(arm), 1).isNull());
    shot(&w, "main-folded");
    t->fold(base, false);
    // Copied, with pictures on the copied bones
    doc->select(base);
    const int count = int(doc->scene().parts.size());
    w.command("duplicate")->trigger();
    CHECK(doc->scene().parts.size() == count * 2 && doc->scene().family(doc->selected()).size() == count);
    w.command("delete")->trigger();
    CHECK(doc->scene().parts.size() == count);
    // As a file, and into another project
    doc->select(base);
    CHECK(w.saveCharacter(dir + "/robin.aspchar"));
    const QImage looks = renderFrame(doc->scene(), 1, {960, 720}, {960, 720}, true);
    doc->reset(Project::blank({960, 720}, {12, 1}, 24), {}, true);
    CHECK(w.addCharacter(dir + "/robin.aspchar"));
    CHECK(doc->scene().parts.size() == count && doc->part()->kind == Part::Base && doc->part()->name == "Robin");
    CHECK(renderFrame(doc->scene(), 1, {960, 720}, {960, 720}, true).isNull() == looks.isNull());

    // ---- One flat picture that bends with a ready skeleton
    Project flat = Project::blank({960, 720}, {24, 1}, 24);
    Starter::addCharacter(&flat, {480, 690}, 640);
    for (Part& q : flat.scenes[0].parts) {
        if (q.role == "arm-l" || q.role == "arm-r")
            q.poses[0].angle += q.role == "arm-l" ? 50 : -50;
        if (q.role == "thigh-l" || q.role == "thigh-r")
            q.poses[0].angle += q.role == "thigh-l" ? 14 : -14;
    }
    flat.scenes[0].helpers.clear();
    const QImage one = renderFrame(flat.scenes[0], 1, {960, 720}, {960, 720}, false);
    one.save(dir + "/one.png");
    Project empty = Project::blank({960, 720}, {24, 1}, 24);
    doc->reset(empty, {}, true);
    work = doc->project();
    const QString b2 = w.startCharacter(&work, "Flat", {});
    const Scene before2 = Rig::takeOut(work.scenes[0], work.scenes[0].indexOf(b2), 1);
    CharacterCreator f(work, before2, &w);
    f.show();
    f.importFiles({dir + "/one.png"}, false);
    const Live z{f.document()};
    CHECK(z->parts.size() == 2 && z->parentOf(named(z, "one", Part::Picture)) == named(z, "Flat", Part::Base));
    f.addSkeleton("front");
    wait(20);
    CHECK(f.canvas()->tool() == Canvas::Joint);
    // Its joints go where those of the picture are
    const Stand real = flat.scenes[0].stand(1);
    auto joint = [&](const char* role, bool tip) -> QPointF {
        for (int i = 0; i < flat.scenes[0].parts.size(); ++i)
            if (flat.scenes[0].parts[i].role == role)
                return real.to[i].map(tip ? Character::farEnd(flat.scenes[0].parts[i]) : flat.scenes[0].parts[i].pivot);
        return {};
    };
    const QTransform toWindow = f.canvas()->view();
    for (const char* side : {"l", "r"}) {
        const QString e = QString("-") + side;
        for (auto [name, next] : {std::pair{"arm", "forearm"}, {"forearm", "hand"}, {"thigh", "shin"}, {"shin", "foot"}}) {
            const QPointF to = joint((next + e).toUtf8(), false);
            if (to.isNull())
                continue;
            const Scene frozen = z;
            for (const Part& q : frozen.parts)
                if (q.kind == Part::Bone && q.role == name + e) {
                    const QLineF l = f.canvas()->boneLine(z->indexOf(q.id));
                    if (!Rig::joined(z, z->indexOf(q.id)))
                        drag(f.canvas(), l.p1(), toWindow.map(joint((name + e).toUtf8(), false)));
                    drag(f.canvas(), l.p2(), toWindow.map(to));
                    break;
                }
        }
    }
    shot(&f, "creator-joints");
    f.command("connect")->trigger();
    const int pic = named(z, "one", Part::Picture);
    CHECK(z->parts[pic].bend.skin() && Rig::bonesOf(z, pic).size() >= 9);
    f.document()->select(z->parts[pic].id);
    f.command("tool-pose")->trigger();
    shot(&f, "creator-picture");
    f.command("tool-weights")->trigger();
    CHECK(f.canvas()->weightPicture() == pic && f.canvas()->weightPoint() > 0);
    QString fore;
    for (const Part& q : z->parts)
        if (q.kind == Part::Bone && q.role == "forearm-r")
            fore = q.id;
    f.canvas()->setWeightBone(fore);
    shot(&f, "creator-weights");
    { // the hair that hangs near the arm stays with the head, the hand goes with the arm
        const Part& q = z->parts[pic];
        const Stand now = z->stand(1);
        const auto ways = Bending::ways(*q.drawings.first(), q.bend);
        CHECK(ways != nullptr);
        QPointF tail;
        for (int i = 0; i < flat.scenes[0].parts.size(); ++i)
            if (flat.scenes[0].parts[i].name == "Ponytail")
                tail = real.to[i].map(Character::farEnd(flat.scenes[0].parts[i]));
        const int at = f.canvas()->weightPoint();
        CHECK(!tail.isNull() && Bending::shares(q.bend, now.to[pic].inverted().map(tail), ways.get()).value(at) < 0.02);
        const auto wrist = Bending::shares(q.bend, now.to[pic].inverted().map(joint("hand-r", false)), ways.get());
        double arm = wrist.value(at); // right at the joint the forearm and the hand share it
        for (int k = 0; k < q.bend.parents.size(); ++k)
            arm += q.bend.parents[k] == at ? wrist.value(k) : 0;
        if (arm <= 0.9)
            printf("the wrist goes %.2f with the hand, %.2f with the arm\n", wrist.value(at), arm);
        CHECK(arm > 0.9);
    }
    const auto wide = z->parts[pic].bend.around[f.canvas()->weightPoint()];
    const QPointF h = f.canvas()->weightMark(3), foot = f.canvas()->boneLine(z->indexOf(fore)).p2();
    f.canvas()->settings.evenly = false;
    drag(f.canvas(), h, foot + (h - foot) * 2);
    const auto now = z->parts[named(z, "one", Part::Picture)].bend.around[f.canvas()->weightPoint()];
    CHECK(std::abs(now.right[1] - wide.right[1] * 2) < wide.right[1] * 0.1 + 1 && now.left[1] == wide.left[1]);
    f.document()->undo();
    // Tried out: the picture bends with the hand
    f.command("try")->setChecked(true);
    f.command("tool-pose")->trigger();
    QPointF a = f.canvas()->boneLine(z->indexOf(fore)).p2();
    drag(f.canvas(), a, a + QPointF(10, -150));
    CHECK(far(one, renderFrame(z, 2, {960, 720}, {960, 720}, false)) > 1);
    shot(&f, "creator-bent");
    f.command("tool-weights")->trigger();
    shot(&f, "creator-bent-weights");
    f.command("try")->setChecked(false);
    // Typing a tick off in the list, and a picture dropped on a bone
    f.command("tool-pose")->trigger();
    f.document()->select(z->parts[named(z, "one", Part::Picture)].id);
    wait(5);
    auto* list = f.findChild<QListWidget*>();
    const int had = int(Rig::bonesOf(z, named(z, "one", Part::Picture)).size());
    for (int r = 0; r < list->count(); ++r)
        if (list->item(r)->data(Qt::UserRole) == fore) {
            CHECK(list->item(r)->checkState() == Qt::Checked);
            QString handOf;
            for (const Part& q : z->parts)
                if (q.parent == fore && q.kind == Part::Bone)
                    handOf = q.id;
            for (int k = 0; k < list->count(); ++k) // (with the hand still ticked, the forearm between them stays)
                if (list->item(k)->data(Qt::UserRole) == handOf && list->item(k)->checkState() == Qt::Checked) {
                    list->item(k)->setCheckState(Qt::Unchecked);
                    wait(10);
                    break;
                }
            break;
        }
    for (int r = 0; r < list->count(); ++r)
        if (list->item(r)->data(Qt::UserRole) == fore) {
            list->item(r)->setCheckState(Qt::Unchecked);
            break;
        }
    wait(10);
    CHECK(Rig::bonesOf(z, named(z, "one", Part::Picture)).size() < had);
    emit f.tree()->dropped(QString(z->parts[named(z, "one", Part::Picture)].id), fore, false);
    CHECK(Rig::bonesOf(z, named(z, "one", Part::Picture)) == QList<int>{z->indexOf(fore)});
    emit f.tree()->renamed(b2, "Renamed");
    CHECK(f.result().name == "Renamed");
    // Draw one bone from the end of another, take it away again
    f.command("tool-bone")->trigger();
    const int before3 = int(z->parts.size());
    a = f.canvas()->boneLine(z->indexOf(fore)).p2();
    f.document()->select(fore);
    drag(f.canvas(), a, a + QPointF(50, 30));
    CHECK(z->parts.size() == before3 + 1 && f.document()->part()->kind == Part::Bone && f.document()->part()->parent == fore && Rig::joined(z, f.document()->selected()));
    const QPointF on = f.canvas()->boneLine(f.document()->selected()).pointAt(0.5);
    mouse(f.canvas(), QEvent::MouseButtonPress, on, Qt::RightButton);
    mouse(f.canvas(), QEvent::MouseButtonRelease, on, Qt::RightButton);
    CHECK(z->parts.size() == before3);
    w.finishCharacter(work, before2, f.result(), b2);
    CHECK(doc->part()->name == "Renamed" && doc->scene().parts.size() == z->parts.size());
}

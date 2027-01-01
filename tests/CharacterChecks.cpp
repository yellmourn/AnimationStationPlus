// Turning, faces, walking and everything else a character does by itself.

#include "Check.h"

#include "Character.h"
#include "Lips.h"
#include "Movement.h"
#include "ProjectFile.h"
#include "Render.h"
#include "Starter.h"

#include <QDir>
#include <QPainter>

#include <cmath>

using namespace Asp;

static Project someone(int length = 48)
{
    Project p = Project::blank({1280, 720}, {24, 1}, length);
    p.scenes[0].parts.clear();
    Starter::addCharacter(&p, {640, 690}, 620);
    return p;
}
static QImage picture(const Project& p, int frame) { return renderFrame(p.scenes[0], frame, p.size, p.size, true); }
static double differs(const QImage& a, const QImage& b) // share of the pixels that changed
{
    int n = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const QRgb s = a.pixel(x, y), t = b.pixel(x, y);
            n += std::abs(qRed(s) - qRed(t)) + std::abs(qGreen(s) - qGreen(t)) + std::abs(qBlue(s) - qBlue(t)) > 24;
        }
    return double(n) / (a.width() * a.height());
}
static void sheet(const QString& file, const QList<QImage>& all, int across, const QRect& cut)
{
    const double k = std::min(1.0, 480.0 / cut.width());
    const QSize one(int(cut.width() * k), int(cut.height() * k));
    QImage s(one.width() * across, one.height() * int((all.size() + across - 1) / across), QImage::Format_ARGB32_Premultiplied);
    s.fill(Qt::white);
    QPainter p(&s);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    for (int i = 0; i < all.size(); ++i)
        p.drawImage(QRect(QPoint(i % across * one.width(), i / across * one.height()), one), all[i], cut);
    p.end();
    s.save(file);
}
static bool sameStand(const Scene& a, const Scene& b, int from, int to, double by)
{
    for (int f = from; f <= to; ++f) {
        const Stand s = a.stand(f), t = b.stand(f);
        for (int i = 0; i < a.parts.size(); ++i) {
            const QPointF far = Character::farEnd(a.parts[i]);
            if (!near(s.to[i].map(a.parts[i].pivot), t.to[i].map(a.parts[i].pivot), by) || !near(s.to[i].map(far), t.to[i].map(far), by) || s.pose[i].drawing != t.pose[i].drawing) {
                std::printf("  frame %d: %s\n", f, qPrintable(a.parts[i].name));
                return false;
            }
        }
    }
    return true;
}

static void boards(const QString& shots)
{
    Project p = someone();
    Scene& s = p.scenes[0];
    const int root = Character::rootOf(s, s.parts.size() - 1);
    CHECK(s.parts[root].role == "body" && s.controls.size() == 2);
    for (const Helper& h : s.helpers)
        CHECK(s.indexOf(h.root) >= 0);
    s.helpers.clear();
    const int turn = s.controls[0].kind == Control::Turn ? 0 : 1, face = 1 - turn;
    const QImage plain = picture(p, 1);
    QList<QImage> all{plain};
    for (const Look& l : s.controls[turn].looks) {
        s.controls[turn].keys = {{1, l.at, Pose::Hold}};
        all.append(picture(p, 1));
        CHECK(differs(plain, all.last()) > 0.005);
    }
    s.controls[turn].keys.clear();
    for (const Look& l : s.controls[face].looks) {
        s.controls[face].keys = {{1, l.at, Pose::Hold}};
        all.append(picture(p, 1));
        CHECK(differs(plain, all.last()) > 0.0005);
    }
    if (!shots.isEmpty())
        sheet(shots + "/looks.png", all, 5, QRect(430, 30, 420, 340));
    // On its way from one face to the other, and hand-made poses stay as they are
    Control& c = s.controls[face];
    c.keys = {{1, {0, 0}, Pose::Even}, {11, c.looks[0].at, Pose::Hold}};
    CHECK(near(c.at(6), c.looks[0].at / 2));
    c.on = false;
    CHECK(differs(plain, picture(p, 11)) == 0);
    c.on = true;
    // Made by hand: posed while looking, kept as a view, and the pose itself goes back
    c.keys.clear();
    const Scene before = s;
    const int head = Character::find(s, root, "head");
    s.parts[head].poseForEdit(1).angle = 20;
    CHECK(Character::keepLook(&s, face, before, 1, "Tilted", Character::freeSpot(s.controls[face])));
    CHECK(s.parts[head].pose(1).angle == 0 && s.controls[face].looks.last().name == "Tilted");
    s.controls[face].keys = {{1, s.controls[face].looks.last().at, Pose::Hold}};
    CHECK(std::abs(s.stand(1).pose[head].angle - 20) < 1e-6);
    // As ordinary poses it looks the same
    s.controls[face].keys = {{1, {0, 0}, Pose::EaseBoth}, {20, s.controls[face].looks[0].at, Pose::Hold}};
    const Scene with = s;
    CHECK(Character::toPoses(&s, s.controls[face].id) && s.controls[face].keys.isEmpty() && s.controls.size() == 2); // (the board stays)
    CHECK(sameStand(with, s, 1, 30, 0.6));
}

static void walking(const QString& shots)
{
    for (const Helper::Style style : {Helper::Normal, Helper::Sneak, Helper::March, Helper::Tired, Helper::Run}) {
        Project p = someone(72);
        Scene& s = p.scenes[0];
        s.helpers.clear();
        const int root = Character::rootOf(s, 0), foot[] = {Character::find(s, root, "foot-l"), Character::find(s, root, "foot-r")};
        Helper h;
        h.id = newId();
        h.root = s.parts[root].id;
        h.kind = Helper::Walk;
        h.style = style;
        h.first = 1;
        h.last = 60;
        h.every = style == Helper::Run ? 8 : 12;
        h.step = 110;
        const Stand still = s.stand(1);
        s.helpers = {h};
        CHECK(Character::steps(s, h) >= 4);
        // It ends where the character stands
        CHECK(near(s.stand(72).to[root].map(s.parts[root].pivot), still.to[root].map(s.parts[root].pivot), 0.5));
        CHECK(s.stand(1).to[root].map(s.parts[root].pivot).x() < still.to[root].map(s.parts[root].pivot).x() - 300);
        // A foot either stands still or is in the air, and never goes below the ground
        const double ground = still.to[foot[0]].map(s.parts[foot[0]].pivot).y();
        int slides = 0, below = 0, standing = 0;
        QPointF last[2];
        for (int f = 1; f <= 60; ++f) {
            const Stand st = s.stand(f);
            for (int i = 0; i < 2; ++i) {
                const QPointF at = st.to[foot[i]].map(s.parts[foot[i]].pivot);
                below += at.y() > ground + 1.5;
                if (f > 1 && std::abs(at.y() - ground) < 0.3 && std::abs(last[i].y() - ground) < 0.3) {
                    ++standing;
                    slides += std::abs(at.x() - last[i].x()) > 1.5;
                }
                last[i] = at;
            }
        }
        if (slides || below || standing < 20)
            std::printf("  style %d: slides %d, below %d, standing %d\n", style, slides, below, standing);
        CHECK(slides == 0 && below == 0 && standing >= 20);
        if (!shots.isEmpty()) {
            QList<QImage> all;
            for (int f = 1; f <= 60; f += style == Helper::Run ? 4 : 5)
                all.append(picture(p, f));
            sheet(shots + QString("/walk-%1.png").arg(int(style)), all, 4, QRect(0, 0, 1280, 720));
        }
        const Scene with = s;
        CHECK(Character::toPoses(&s, h.id) && s.helpers.isEmpty() && sameStand(with, s, 1, 72, 1.5));
    }
}

static void byThemselves(const QString& dir)
{
    Project p = someone(240);
    Scene& s = p.scenes[0];
    const int root = Character::rootOf(s, 0), head = Character::find(s, root, "head"), eye[] = {Character::find(s, root, "eye-l"), Character::find(s, root, "eye-r")};
    int closed = 0, apart = 0, blinks = 0, was = 0;
    for (int f = 1; f <= 240; ++f) {
        const Stand st = s.stand(f);
        const int a = st.pose[eye[0]].drawing, b = st.pose[eye[1]].drawing;
        apart += a != b;
        closed += a == 2;
        blinks += a == 2 && was != 2;
        was = a;
    }
    CHECK(blinks >= 2 && blinks <= 5 && apart == 0 && closed < 20);
    // Hair swings after a jerk, comes to rest, and is the same whatever frame was looked at before
    int tail = -1;
    for (int i = 0; i < s.parts.size(); ++i)
        if (s.parts[i].name == "Ponytail")
            tail = i;
    s.parts[head].poseForEdit(30).angle = 25;
    const Scene again = s;
    const double late = s.stand(200).pose[tail].bent(2).x(), just = s.stand(33).pose[tail].bent(2).x(), calm = s.stand(29).pose[tail].bent(2).x();
    CHECK(std::abs(just - calm) > 2 && std::abs(late - s.stand(199).pose[tail].bent(2).x()) < 0.05);
    Project other = p;
    other.scenes[0].name = "x";
    CHECK(again.stand(33).pose[tail].bent(2).x() == just && other.scenes[0].stand(33).pose[tail].bent(2).x() == just);
    // Everything is in the file
    QString why;
    Character::addOutfit(&s, "Winter", {root});
    CHECK(Character::recolor(&s.parts[root], QColor("#f2b441"), QColor("#4c9f70"), 0.3) == 1);
    const QImage winter = picture(p, 50);
    QDir().mkpath(dir + "/who");
    CHECK(ProjectFile::save(p, dir + "/who/who.asplus", &why));
    Project q;
    CHECK(ProjectFile::load(dir + "/who/who.asplus", &q, &why));
    CHECK(q.scenes[0].helpers.size() == s.helpers.size() && q.scenes[0].controls.size() == s.controls.size() && q.scenes[0].outfit == "Winter");
    CHECK(differs(winter, picture(q, 50)) == 0);
    Character::wear(&q.scenes[0], "Standard");
    CHECK(differs(winter, picture(q, 50)) > 0.01);
    Character::wear(&q.scenes[0], "Winter");
    CHECK(differs(winter, picture(q, 50)) == 0);
    Character::removeOutfit(&q.scenes[0], "Winter");
    CHECK(q.scenes[0].outfits.isEmpty() && differs(winter, picture(q, 50)) > 0.01);
    for (const Helper& h : QList<Helper>(s.helpers)) { // all of it can become poses, one after the other
        const Scene with = s;
        CHECK(Character::toPoses(&s, h.id));
        CHECK(sameStand(with, s, 1, 60, 1.0));
    }
    CHECK(s.helpers.isEmpty());
}

static void movements(const QString& dir, const QString& shots)
{
    const QList<Movement> all = Movements::ready();
    CHECK(all.size() >= 10);
    for (const Movement& m : all) {
        Project p = someone(60);
        Scene& s = p.scenes[0];
        s.helpers.clear();
        const int root = Character::rootOf(s, 0);
        const QImage still = picture(p, 1);
        const int moved = Movements::use(&s, m, root, 10, p.rate, 1, 0, 1);
        CHECK(moved > 0);
        QList<QImage> row;
        double most = 0;
        for (int f = 10; f <= 46; f += 3) {
            row.append(picture(p, f));
            most = std::max(most, differs(still, row.last()));
        }
        if (most < 0.002)
            std::printf("  %s: nothing to see\n", qPrintable(m.name));
        CHECK(most >= 0.002);
        CHECK(differs(still, picture(p, 9)) == 0);
        if (!shots.isEmpty())
            sheet(shots + "/move-" + m.name.toLower().replace(' ', '-') + ".png", row, 4, QRect(240, 0, 800, 720));
    }
    // One of your own: taken from one character, used on a smaller one
    Project p = someone(40);
    Scene& s = p.scenes[0];
    const int root = Character::rootOf(s, 0), arm = Character::find(s, root, "arm-r");
    for (Pose::Move mv : {Pose::Even})
        s.parts[arm].poses[0].move = mv;
    s.parts[arm].poseForEdit(11).angle = -90;
    s.parts[root].poses[0].move = Pose::Even;
    s.parts[root].poseForEdit(11).pos += QPointF(0, -100);
    Movement m = Movements::take(s, root, 1, 11, p.rate, "Hello there");
    QString why;
    CHECK(!m.tracks.isEmpty() && Movements::save(m, dir + "/moves", &why));
    const QList<Movement> own = Movements::own(dir + "/moves");
    CHECK(own.size() == 1 && own[0].name == "Hello there" && own[0].own);
    Project q = Project::blank({1280, 720}, {24, 1}, 40);
    q.scenes[0].parts.clear();
    Starter::addCharacter(&q, {640, 690}, 310);
    const int r2 = Character::rootOf(q.scenes[0], 0), a2 = Character::find(q.scenes[0], r2, "arm-r");
    const double y = q.scenes[0].parts[r2].pose(5).pos.y();
    if (!own.isEmpty())
        Movements::use(&q.scenes[0], own[0], r2, 5, q.rate, 1, 0, 1);
    CHECK(std::abs(q.scenes[0].parts[a2].pose(15).angle + 90) < 1 && std::abs(q.scenes[0].parts[r2].pose(15).pos.y() - (y - 50)) < 1.5);
}

void character(const QString& dir, const QString& shots)
{
    boards(shots);
    walking(shots);
    byThemselves(dir);
    movements(dir, shots);
}

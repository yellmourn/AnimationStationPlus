// Heads that turn: drawings that become each other, views from several sides, 3D models.

#include "Check.h"

#include "Character.h"
#include "Morph.h"
#include "ProjectFile.h"
#include "Render.h"
#include "Solid.h"
#include "Starter.h"
#include "StarterViews.h"
#include "Turnaround.h"

#include <QElapsedTimer>
#include <QPainter>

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

void turning(const QString& dir, const QString& shots)
{
    blends(shots);
    models(shots);
}

// What the lessons are practiced on. Our own artwork: resources/lessons/art, and the practice character of Starter.h.
#include "Character.h"
#include "Lessons.h"
#include "Lips.h"
#include "Starter.h"

#include <initializer_list>

using namespace Asp;
using Lessons::part;
using Lessons::picture;

namespace {
Part sky()
{
    Part p = part("Sky", {picture("files/pictures/Sky.svg", "Sky")}, {400, 300});
    p.locked = true; // (clicks go through it)
    return p;
}
Part balloon(const QPointF& at)
{
    return part("Balloon", {picture("files/pictures/Balloon.svg", "Balloon")}, {100, 145}, at - QPointF(70, 101.5), 0.7);
}
Pose at(Pose p, int frame, const QPointF& to, double angle, Pose::Move move)
{
    p.frame = frame;
    p.pos = to;
    p.angle = angle;
    p.move = move;
    return p;
}

// The robot of the layered practice file. joined = its arm and hand are in place too.
void robot(Project& p, bool joined)
{
    const char* const file = "art/robot.svg";
    const double k = 0.85;
    const QPointF to(60, 36);
    auto one = [&](const QString& name, const QStringList& ids, const QPointF& pivot) {
        QList<DrawingPtr> d;
        for (const QString& id : ids)
            d.append(picture(file, id, id == "Eyes open" ? "Open" : id == "Eyes closed" ? "Closed" : id));
        return part(name, d, pivot, to, k);
    };
    Scene& s = p.scenes[0];
    s.parts = {one("Hand", {"Hand"}, joined ? QPointF(548, 342) : QPointF(604, 342)), one("Arm", {"Arm"}, joined ? QPointF(468, 342) : QPointF(504, 342)),
               one("Eyes", {"Eyes open", "Eyes closed"}, {350, 162}), one("Head", {"Head"}, {350, 280}), one("Body", {"Body"}, {350, 480}),
               one("Left arm", {"Left arm"}, {236, 338}), one("Legs", {"Legs"}, {350, 490})};
    auto attach = [&](int i, int on) { s.attach(i, on, 1, true); };
    attach(2, 3);
    attach(3, 4);
    attach(5, 4);
    attach(6, 4);
    if (joined) {
        attach(1, 4);
        attach(0, 1);
    }
}

// quiet = nothing set up yet: no boards, nothing that moves by itself
int actor(Project& p, bool quiet, int length)
{
    p = Project::blank({1280, 720}, {24, 1}, length);
    Scene& s = p.scenes[0];
    s.background = QColor("#cfe6ee");
    const QString id = Starter::addCharacter(&p, {640, 690}, 620);
    if (quiet) {
        s.controls.clear();
        s.helpers.clear();
    }
    return s.indexOf(id);
}
void hear(Project& p, const QString& file, SoundTrack::Kind kind, int start)
{
    const QString folder = Lessons::folder("sounds");
    QString why;
    const SoundPtr sound = folder.isEmpty() ? nullptr : Sound::fromFile(folder + "/" + file + ".mp3", &why);
    if (!sound)
        return;
    Clip c;
    c.id = newId();
    c.sound = sound;
    c.start = start;
    p.scenes[0].sounds.append({newId(), file, kind, false, {c}});
}
} // namespace

static LessonScene blank("blank", [](Project&) {});
static LessonScene still("balloon", [](Project& p) { p.scenes[0].parts = {balloon({400, 300}), sky()}; });
static LessonScene flying("flying", [](Project& p) {
    Part b = balloon({150, 440});
    const Pose q = b.poses[0];
    b.poses = {at(q, 1, {150, 440}, -6, Pose::EaseBoth), at(q, 12, {400, 190}, 5, Pose::EaseBoth), at(q, 24, {660, 380}, -4, Pose::Hold)};
    p.scenes[0].parts = {b, sky()};
});
static LessonScene falling("ball", [](Project& p) {
    Part b = part("Ball", {picture("art/ball.svg", "Ball")}, {70, 70}, {330, 30});
    const Pose q = b.poses[0];
    b.poses = {at(q, 1, {400, 110}, 0, Pose::Hold), at(q, 11, {400, 510}, 0, Pose::Hold)};
    p.scenes[0].parts = {b, sky()};
});
static LessonScene loose("robot", [](Project& p) { robot(p, false); });
static LessonScene joined("robot-joined", [](Project& p) { robot(p, true); });
static LessonScene flat("penguin", [](Project& p) { p.scenes[0].parts = {part("Penguin", {picture("art/penguin.svg", "Penguin")}, {292, 556}, {90, 0})}; });
static LessonScene line("rocket", [](Project& p) { p.scenes[0].parts = {part("Rocket", {picture("art/rocket.svg", "Rocket")}, {180, 280}, {220, 20})}; });
static LessonScene flap("bird", [](Project& p) { p.scenes[0].parts = {part("Bird", {picture("files/drawings/Bird 1.svg", "Bird", "Bird 1")}, {130, 120}, {270, 180})}; });
static LessonScene tail("cat", [](Project& p) {
    p.scenes[0].parts = {part("Cat", {picture("art/cat.svg", "Cat")}, {316, 480}, {40, 60}), part("Tail", {picture("art/cat.svg", "Tail")}, {420, 410}, {40, 60})};
    p.scenes[0].attach(1, 0, 1, true);
});
static LessonScene wind("flag", [](Project& p) {
    p.scenes[0].parts = {part("Flag", {picture("art/flag.svg", "Flag")}, {116, 196}, {70, 20}), part("Pole", {picture("art/flag.svg", "Pole")}, {106, 540}, {70, 20})};
});
static LessonScene sea("seaweed", [](Project& p) {
    p.scenes[0].background = QColor("#9fd4e3");
    p.scenes[0].parts = {part("Seaweed", {picture("art/seaweed.svg", "Seaweed")}, {150, 500}, {250, 50})};
});
static LessonScene character("character", [](Project& p) { actor(p, false, 96); });
static LessonScene quiet("character-quiet", [](Project& p) { actor(p, true, 96); });
static LessonScene voice("character-voice", [](Project& p) {
    actor(p, false, 72);
    hear(p, "Voice", SoundTrack::Voice, 6);
});
static LessonScene music("character-music", [](Project& p) {
    actor(p, false, 96);
    hear(p, "Music", SoundTrack::Music, 1);
});
static LessonScene front("character-front", [](Project& p) { // without the views it has from the side
    actor(p, true, 48);
    Scene& s = p.scenes[0];
    for (int i = 0; i < s.parts.size(); ++i)
        for (int d = int(s.parts[i].drawings.size()) - 1; d > 0; --d)
            if (QStringList{"Half left", "Left", "Half right", "Right"}.contains(s.parts[i].drawings[d]->name))
                s.removeDrawing(i, d);
});

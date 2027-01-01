// What the lessons about styles are practiced on.
#include "Lessons.h"
#include "Starter.h"

using namespace Asp;

static LessonScene park("park", [](Project& p) {
    p = Project::blank({1280, 720}, {12, 1}, 24);
    p.scenes[0].parts.clear();
    Starter::addPark(&p);
    for (Part& q : p.scenes[0].parts)
        if (q.name == "Balloon" && !q.poses.isEmpty()) { // it floats, so there is something to play
            Pose a = q.poses[0], b = a, c = a;
            a.move = b.move = Pose::EaseBoth;
            b.frame = 12;
            b.angle += 12;
            c.frame = 24;
            q.poses = {a, b, c};
        }
});
static LessonScene night("park-night", [](Project& p) {
    p = Lessons::practice("park");
    p.scenes[0].style.id = "cel";
    p.scenes[0].style.time = "night";
});

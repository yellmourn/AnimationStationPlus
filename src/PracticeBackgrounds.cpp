// What the lessons about scenes and backgrounds are practiced on.
#include "Lessons.h"
#include "Starter.h"

using namespace Asp;

// Someone to walk past it all, standing still
static void actor(Project& p)
{
    p = Project::blank({1280, 720}, {24, 1}, 48);
    p.scenes[0].background = QColor("#cfe6ee");
    Starter::addCharacter(&p, {640, 660}, 430);
    p.scenes[0].controls.clear();
    p.scenes[0].helpers.clear();
}

static LessonScene alone("actor", [](Project& p) { actor(p); });
static LessonScene meadow("meadow", [](Project& p) {
    actor(p);
    Starter::addBackground(&p, true);
});

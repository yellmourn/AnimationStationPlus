#include "LessonPlay.h"

#include "LessonCoach.h"

static LessonPlay homeScreen("home", {
    {1, [](LessonTest& t) { t.go("home"); CHECK(t.w.atHome()); wait(400); CHECK(t.w.coach()->geometry().left() > t.w.width() / 2); }},
    {4, [](LessonTest& t) { t.click("home", "Back to"); CHECK(!t.w.atHome()); }},
});

#pragma once

#include "Model.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

// Help > Lessons: short lessons with something to practice on. The words are in resources/lessons/*.json, one file for each
// heading of the list; LessonCoach shows them step by step on top of the program. How to add one: "Lessons" in CLAUDE.md.
//
// A step is [text, spot, done]. The signs for spot and done that exist are listed in LessonCoach.h.
struct LessonStep {
    QString text, spot, done;
};

struct Lesson {
    QString id, title, group, about;
    QString scene; // what to practice on, see LessonScene
    QString files; // practice files it needs besides: a folder in resources/lessons/files
    int minutes = 0;
    QList<LessonStep> steps;
};

namespace Lessons {
const QList<Lesson>& all();
const Lesson* find(const QString& id);

Asp::Project practice(const QString& scene); // blank when there is none with that name
QStringList scenes();

// A picture of ours: a file in resources/lessons, or one group (id) of it. Everything in one file shares one space, so the pieces
// of a figure already stand in their places.
Asp::DrawingPtr picture(const QString& file, const QString& id, const QString& name = {});
// A part with that picture, turning around `pivot` (in the space of the file) and standing where it stands there, moved by `to`.
Asp::Part part(const QString& name, const QList<Asp::DrawingPtr>& drawings, const QPointF& pivot, const QPointF& to = {}, double scale = 1);
// Writes the practice files into a folder in the program's own data (pictures as PNG) and tells which. No set = the folder with
// all of them. Empty when that isn't possible.
QString folder(const QString& set = {});
QStringList fileSets();

bool isDone(const QString& id);
void setDone(const QString& id);
} // namespace Lessons

// Something to practice on. Anywhere in src:
//     static LessonScene bridge("bridge", [](Asp::Project& p) { ... });   // p comes blank: 800 x 600, 12 a second, 24 frames
struct LessonScene {
    LessonScene(const char* name, const std::function<void(Asp::Project&)>& make);
};

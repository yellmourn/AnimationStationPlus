#pragma once

#include "Check.h"
#include "MainWindow.h"
#include "Timeline.h"

#include <QAction>
#include <QMap>

// Plays the lessons the way a person would, which finds wrong words and steps that can't be done. Every lesson needs one, anywhere in
// tests:
//     static LessonPlay walk("walk", {{2, [](LessonTest& t) { t.go("walk"); }}, ...});   // steps count from 1
// Every step with a sign for "done" has to be played; the others can be.
struct LessonTest {
    MainWindow& w;
    Document* d;
    Canvas* c;
    Timeline* t;

    void go(const char* command) { w.command(command)->trigger(); }
    void frame(int f) { press(t, t->framePoint(-1, f)); }
    void select(const QString& part) { d->select(d->scene().parts[index(part)].id); }
    int index(const QString& part) const;
    QPointF at(const QPointF& picture) const { return c->view().map(picture); }  // from the picture to the canvas
    QPointF on(const QString& part, double x = 0.5, double y = 0.5) const;       // a spot of a part (0 to 1 across its drawing), on the canvas
    void press(QWidget* in, const QPointF& at, Qt::MouseButton b = Qt::LeftButton, Qt::KeyboardModifiers m = {});
    void drag(const QPointF& from, const QPointF& to, Qt::KeyboardModifiers m = {}) { ::drag(c, from, to, m); } // on the canvas
    void move(const QString& part, const QPointF& by) { drag(on(part), on(part) + by); }
    void line(const QPolygonF& picture);                                         // drawn in one go
    void frames(const QString& part, int from, int to);                          // chooses them with Shift
    QWidget* control(const QString& panel, const QString& words) const;          // as in "control:<panel>/<words>"
    void click(const QString& panel, const QString& button);
    void set(const QString& panel, const QString& words, double value);          // a number, a slider, or the line of a list (from 0)
    void board(const QString& name, const QPointF& to);                          // "Turn board", "Expression board"; -1 to 1 each way
    // For the windows that open next, one after the other: what to do in them. They are closed with OK afterwards unless they were already.
    void window(const QList<std::function<void(QWidget*)>>& todo);
};

struct LessonPlay {
    LessonPlay(const char* lesson, const QMap<int, std::function<void(LessonTest&)>>& steps);
};

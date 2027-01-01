#pragma once

#include "Lessons.h"

#include <QColor>
#include <QPointF>
#include <QPointer>
#include <QRect>
#include <QTimer>
#include <QWidget>

#include <functional>

class QLabel;
class QPushButton;

// Shows a lesson step by step: a small card on top of the picture, and a ring around the thing a step talks about. It looks a few
// times a second whether the step is done and goes on by itself.
//
// In a text:  {menu:walk}  = Character > Walk by Itself     {keys:walk} = its shortcut     {tool:tool-bend} = Bend (D)
//             *Keep*       = the name of something on the screen, in bold. The checks look whether it exists.
// Spot:       canvas, tools, timeline, panel:<id>, part:<name> (in the picture), row:<name of a part or sound> (in the timeline),
//             item:<name of a part, or Camera> (its row in the Scene panel), frame:<number> (its column), tool:<command>, menu:<command>, command:<command> (its button, or else its menu),
//             control:<panel>/<words on it, or its accessible name>; panels: options, pose, timeline, scene, drawings, color, character, sound,
//             creator (the Character Creator, which also answers part, row and canvas while it is open), top = the bar with the buttons, home = the home screen
// Done:       change (any undo step), change:<name of the step>|<another>, undo, frame, frame:<number>, tool:<command>,
//             select, select:<part>, clip[:<row>] (a sound is selected), range (frames are chosen), playing, stopped, zoom, view, color,
//             command:<id> (it was used), event:<name> (see MainWindow::happened: saved, opened, exported,
//             creator, trying, tried, home, home-left); empty = only Next goes on
class LessonCoach : public QWidget
{
    Q_OBJECT
public:
    struct State { // what the program looks like right now
        int change = 0;
        QString step;           // name of the last undo step
        bool redo = false, range = false, playing = false;
        int frame = 1;
        QString tool, part, clip;
        double zoom = 0;
        QPointF pan;
        QColor color;
        QHash<QString, int> happened;
    };
    struct Host {
        std::function<State()> state;
        std::function<QRect(const QString& spot)> rect;  // on the screen; empty = not there now
        std::function<void(const QString& spot)> open;   // brings its panel to the front
        std::function<void(const QString& spot)> show;   // takes the tool, opens the menu
        std::function<QString(const QString& kind, const QString& what)> word;
        std::function<QString()> back;                   // the project that was open before the lesson ("" = none)
    };
    LessonCoach(QWidget* window, const Host& host);
    ~LessonCoach() override;

    void start(const Lesson& lesson);
    void moveTo(QWidget* window); // the step goes on in another window that opened on top, and back again
    void stop();
    bool running() const { return isVisibleTo(parentWidget()); }
    int step() const { return m_step; }
    bool done() const { return m_done; }
    const Lesson& lesson() const { return m_lesson; }
    void go(int step);
    void look(); // is the step done? (runs on a timer)
    QString text(const QString& raw) const;
    static bool isDone(const QString& done, const State& before, const State& now);

signals:
    void finished(const QString& id);
    void stopped();
    void anotherWanted();
    void backWanted();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;

private:
    void place(bool choose = false);
    void placeRing();
    Host m_host;
    Lesson m_lesson;
    int m_step = 0, m_corner = 0;
    bool m_done = false, m_moved = false;
    QPoint m_grab;
    State m_before, m_at;
    QLabel *m_title, *m_count, *m_text, *m_ok;
    QPushButton *m_back, *m_show, *m_next, *m_project;
    QPointer<QWidget> m_ring;
    QTimer m_timer, m_advance;
};

// The main window: backgrounds, the camera, and the Scene panel.

#include "MainWindow.h"

#include "BackgroundDialog.h"
#include "Camera.h"
#include "ScenePanel.h"
#include "Starter.h"
#include "Style.h"
#include "StylePanel.h"
#include "Timeline.h"

#include <QAction>
#include <QActionGroup>
#include <QDockWidget>
#include <QMenu>

using namespace Asp;

void MainWindow::makeSceneActions()
{
    add("background-new", "New &Background…", "landscape", {QKeySequence("Ctrl+B")}, [this] {
        BackgroundDialog d(m_doc->project(), this);
        if (d.exec() != QDialog::Accepted || !d.count())
            return;
        QString id;
        editScene("New Background", [&](Project& p) {
            id = d.put(&p);
            return true;
        });
        m_doc->select(id);
        say("Now move the camera (M), and the layers pass at their own speeds.");
    });
    add("background-practice", "&Practice Background", "landscape", {}, [this] {
        QString id;
        editScene("Practice Background", [&](Project& p) {
            id = Starter::addBackground(&p, true);
            return !id.isEmpty();
        });
        m_doc->select(id);
        say("Seven layers, from the sky to the bushes in front. Press M and drag to move the camera past them.");
    });
    for (const auto& [id, text, move] : {std::tuple{"camera-left", "Camera Moves to the &Left", CameraPanel::PanLeft}, {"camera-right", "Camera Moves to the &Right", CameraPanel::PanRight},
                                         {"camera-in", "Camera Goes &In", CameraPanel::GoIn}, {"camera-out", "Camera Goes &Out", CameraPanel::GoOut}})
        add(id, text, {}, {}, [this, m = move] {
            m_actions.value("tool-camera")->trigger();
            m_camera->ready(m);
            say("Press the space bar to watch it. The squares in the camera's row can be dragged.");
        });
    add("lock-others", "Loc&k Everything Else", "lock", {}, [this] {
        const int i = m_doc->selected();
        editScene("Lock Everything Else", [i](Project& p) {
            Scene& s = p.scenes[0];
            const QList<int> mine = i >= 0 ? s.family(i) : QList<int>();
            for (int k = 0; k < s.parts.size(); ++k)
                s.parts[k].locked = s.parts[k].locked || !mine.contains(k);
            return !s.parts.isEmpty();
        });
    });
    for (const auto& [id, text, which] : {std::tuple{"unlock-all", "&Unlock Everything", &Part::locked}, {"show-all", "&Show Everything", &Part::hidden}})
        add(id, text, {}, {}, [this, name = QString(text).remove('&'), w = which] {
            editScene(name, [w](Project& p) {
                bool any = false;
                for (Part& q : p.scenes[0].parts) {
                    any = any || q.*w;
                    q.*w = false;
                }
                return any;
            });
        });
}

void MainWindow::connectScene()
{
    connect(m_scene, &ScenePanel::say, this, &MainWindow::say);
    connect(m_scene, &ScenePanel::soundWanted, this, [this] { raise("sound"); });
    auto camera = [this] {
        if (m_canvas->tool() != Canvas::Camera)
            m_actions.value("tool-camera")->trigger();
    };
    connect(m_scene, &ScenePanel::cameraWanted, this, camera);
    connect(m_timeline, &Timeline::cameraWanted, this, camera);
    // The camera is chosen as long as its tool is, and the other way around
    connect(m_canvas, &Canvas::toolChanged, this, [this] {
        const auto t = m_canvas->tool();
        if (t == Canvas::Camera)
            m_doc->select(Document::kCamera);
        else if (m_doc->cameraSelected() && t != Canvas::Hand && t != Canvas::Zoom)
            m_doc->select({});
    });
    connect(m_doc, &Document::selectionChanged, this, [this] {
        if (m_canvas->tool() == Canvas::Camera && !m_doc->cameraSelected())
            m_actions.value("tool-pose")->trigger();
    });
    connect(m_scene, &ScenePanel::menuWanted, this, [this](const QPoint& at) {
        QMenu m(this);
        for (const char* id : {"duplicate", "delete", "-", "attach", "detach", "-", "lock-others", "unlock-all", "show-all", "-", "style-leave", "-", "background-new", "background-practice"}) {
            if (QString(id) == "-")
                m.addSeparator();
            else if (QString(id) == "attach")
                m.addMenu(m_attach);
            else
                m.addAction(m_actions.value(id));
        }
        m.exec(at);
    });
}

void MainWindow::makeStyleActions()
{
    add("style-panel", "Scene St&yle…", "style", {QKeySequence("Ctrl+Shift+Y")}, [this] { raise("style"); });
    QAction* show = add("style-show", "Show the &Style", "style", {QKeySequence("Y")}, {});
    show->setCheckable(true);
    show->setChecked(true);
    connect(show, &QAction::toggled, this, [this](bool on) {
        m_canvas->setStyled(on);
        say(on ? "The picture shows the style of the scene." : "The picture shows your drawings without the style. What you save still has it.");
    });
    add("style-leave", "Leave Out of the St&yle", "style-off", {}, [this] {
        if (const Part* p = m_doc->part())
            m_scene->toggleLook(p->id);
    });
    add("style-park", "P&ractice Scene for Styles", "landscape", {}, [this] {
        if (!maybeSave())
            return;
        Project p = Project::blank({1920, 1080}, {24, 1}, 96);
        p.name = "Park";
        p.scenes[0].parts.clear();
        Starter::addPark(&p);
        m_recovery->clear();
        m_doc->reset(p, {}, true);
        m_canvas->fit();
        raise("style");
        say("Choose a style on the right. The balloon, the children and the park can each have their own.");
    });
}

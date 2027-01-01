// Help > Lessons: what the lessons can see of the window and point at.
#include "MainWindow.h"

#include "CharacterCreator.h"
#include "HomePage.h"
#include "Lessons.h"
#include "LessonCoach.h"
#include "LessonsDialog.h"
#include "PartTree.h"
#include "ProjectFile.h"
#include "Rig.h"
#include "ScenePanel.h"
#include "Timeline.h"

#include <QAbstractButton>
#include <QActionGroup>
#include <QDockWidget>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPointer>
#include <QScrollArea>
#include <QSettings>
#include <QToolButton>

using namespace Asp;

namespace {
QRect onScreen(const QWidget* w) { return w && w->isVisible() && !w->visibleRegion().isEmpty() ? QRect(w->mapToGlobal(QPoint()), w->size()) : QRect(); }

QString plain(QString t)
{
    t.replace("&&", QChar(1)).remove('&').replace(QChar(1), '&');
    return t.remove("…");
}

// The menus a command sits in, outermost first
QList<QMenu*> menusOf(QAction* a, const QMenuBar* bar)
{
    QList<QMenu*> out;
    for (int depth = 0; a && depth < 5; ++depth) {
        QMenu* in = nullptr;
        for (QObject* o : a->associatedObjects()) {
            if (o == bar)
                return out;
            auto* m = qobject_cast<QMenu*>(o);
            if (m && !in && m->menuAction()->associatedObjects().size() > 0) // (not the ones that only open with the right button)
                in = m;
        }
        if (!in)
            return {};
        out.prepend(in);
        a = in->menuAction();
    }
    return {};
}

QToolButton* buttonOf(QWidget* in, QAction* a)
{
    for (QToolButton* b : in->findChildren<QToolButton*>())
        if (a && b->defaultAction() == a && !onScreen(b).isEmpty())
            return b;
    for (QToolButton* b : in->findChildren<QToolButton*>()) // in a panel that is behind another one
        if (a && b->defaultAction() == a && b->isVisibleTo(b->parentWidget()))
            return b;
    return nullptr;
}

QWidget* controlIn(QWidget* panel, const QString& words)
{
    if (!panel)
        return nullptr;
    for (bool seen : {true, false})
        for (bool whole : {true, false})
            for (QWidget* w : panel->findChildren<QWidget*>()) {
                if (seen ? !w->isVisible() : !w->isVisibleTo(panel))
                    continue;
                QStringList names{w->accessibleName()};
                if (auto* b = qobject_cast<QAbstractButton*>(w))
                    names << plain(b->text()) << plain(b->toolTip());
                for (const QString& n : std::as_const(names))
                    if (!n.isEmpty() && (whole ? n == words : n.startsWith(words)))
                        return w;
            }
    return nullptr;
}
} // namespace

void MainWindow::happened(const QString& what) { ++m_happened[what]; }

void MainWindow::showLessons()
{
    m_actions.value("play")->setChecked(false);
    LessonsDialog d(this);
    if (d.exec() == QDialog::Accepted && d.chosen())
        startLesson(d.chosen()->id);
}

QDockWidget* MainWindow::panel(const QString& id) const
{
    for (QDockWidget* d : m_docks)
        if (d->objectName() == id)
            return d;
    return nullptr;
}

QRect MainWindow::spotRect(const QString& spot) const
{
    const QString kind = spot.section(':', 0, 0), what = spot.section(':', 1);
    Document* const doc = m_creator ? m_creator->document() : m_doc; // (it is on top of everything while it is open)
    Canvas* const canvas = m_creator ? m_creator->canvas() : m_canvas;
    const Scene& s = doc->scene();
    auto part = [&] {
        for (int i = 0; i < s.parts.size(); ++i)
            if (s.parts[i].name == what && (kind != "part" || s.parts[i].kind == Part::Picture)) // (a bone and its picture often share a name)
                return i;
        return -1;
    };
    auto menu = [&]() -> QRect {
        const auto menus = menusOf(command(what), menuBar());
        if (menus.isEmpty())
            return {};
        const QRect r = menuBar()->actionGeometry(menus.first()->menuAction());
        return {menuBar()->mapToGlobal(r.topLeft()), r.size()};
    };
    if (kind == "canvas")
        return onScreen(canvas);
    if (kind == "aside") { // where the card of a lesson can go without covering the picture
        if (!m_creator || !canvas->isVisible())
            return {};
        const QPoint corner = canvas->mapToGlobal(QPoint(0, canvas->height()));
        return QRect(QPoint(m_creator->mapToGlobal(QPoint(6, 0)).x(), m_creator->mapToGlobal(QPoint()).y()), QPoint(corner.x(), corner.y()));
    }
    if (kind == "tools")
        return onScreen(m_toolColumn);
    if (kind == "timeline" || (kind == "panel" && what == "timeline"))
        return onScreen(m_timeline);
    if (kind == "panel" && what == "home")
        return onScreen(m_home);
    if (kind == "panel")
        return panel(what) && !onScreen(panel(what)).isEmpty() ? QRect(panel(what)->widget()->mapToGlobal(QPoint()), panel(what)->widget()->size()) : QRect(); // (a scroll area never shows itself)
    if (kind == "menu")
        return menu();
    if (kind == "tool" || kind == "command") {
        const QToolButton* b = buttonOf(kind == "tool" ? m_toolColumn : const_cast<MainWindow*>(this), command(what));
        return b ? onScreen(b) : menu();
    }
    if (kind == "control") {
        const QString in = what.section('/', 0, 0);
        return onScreen(controlIn(in == "creator" ? static_cast<QWidget*>(m_creator) : in == "home" ? m_home : in == "top" ? findChild<QWidget*>("main-bar") : panel(in), what.section('/', 1)));
    }
    if (kind == "part") {
        const int i = part();
        if (i < 0 || !s.parts[i].visible(doc->frame()) || onScreen(canvas).isEmpty())
            return {};
        const Stand stand = s.stand(doc->frame());
        const QRectF r = (stand.to[i] * canvas->view()).mapRect(QRectF(s.parts[i].drawing(doc->frame())->rect()));
        const QRect seen = r.toAlignedRect() & canvas->rect();
        return seen.isEmpty() ? QRect() : QRect(canvas->mapToGlobal(seen.topLeft()), seen.size());
    }
    if (kind == "row" && m_creator) {
        const QRect r = m_creator->tree()->rowOf(what);
        return r.isEmpty() ? QRect() : QRect(m_creator->tree()->viewport()->mapToGlobal(r.topLeft()), r.size());
    }
    if (kind == "item") { // closed branches: the whole list
        const QString id = what == "Camera" ? QString(Document::kCamera) : part() >= 0 ? s.parts[part()].id : QString();
        const QRect list = onScreen(m_scene->list());
        const QPoint at = m_scene->point(id);
        const QRect r = QRect(m_scene->list()->mapToGlobal(QPoint(0, at.y() - 12)), QSize(list.width(), 24)) & list;
        return at.isNull() || r.isEmpty() ? list : r;
    }
    if (kind == "row" || kind == "frame") {
        QPoint at;
        QSize size(m_timeline->frameWidth(), 26);
        if (kind == "frame") {
            at = m_timeline->framePoint(-1, what.toInt());
            at = {at.x() - size.width() / 2, 0};
        } else {
            at = part() >= 0 ? m_timeline->framePoint(part(), 1) : QPoint();
            for (int t = 0; at.isNull() && t < s.sounds.size(); ++t)
                if (s.sounds[t].name == what)
                    at = m_timeline->soundPoint(t, 1);
            if (at.isNull())
                return {};
            at = {2, at.y() - 12};
            size = {m_timeline->width() - 24, 25};
        }
        const QRect seen = QRect(at, size) & m_timeline->rect();
        if (kind == "frame" && seen.isEmpty()) // further on than what the timeline shows: it can be typed
            return spotRect("control:top/Frame");
        return onScreen(m_timeline).isEmpty() || seen.isEmpty() ? QRect() : QRect(m_timeline->mapToGlobal(seen.topLeft()), seen.size());
    }
    return {};
}

LessonCoach::Host MainWindow::lessonHost()
{
    LessonCoach::Host h;
    h.state = [this] {
        LessonCoach::State s;
        const Document* doc = m_creator ? m_creator->document() : m_doc;
        s.change = doc->stateId();
        s.step = doc->undoName();
        s.redo = !doc->redoName().isEmpty();
        s.range = m_doc->rangeFrom() > 0;
        s.playing = m_play.isActive();
        s.frame = m_doc->frame();
        s.tool = m_creator ? m_creator->toolName() : m_tools->checkedAction() ? m_tools->checkedAction()->objectName() : QString();
        s.part = doc->part() ? doc->part()->name : QString();
        int row = 0, clip = 0;
        if (m_doc->scene().findClip(m_doc->clip(), &row, &clip))
            s.clip = m_doc->scene().sounds[row].name;
        s.zoom = m_canvas->zoom();
        s.pan = m_canvas->view().map(QPointF());
        s.color = m_canvas->settings.color;
        s.happened = m_happened;
        return s;
    };
    h.rect = [this](const QString& spot) { return spotRect(spot); };
    h.open = [this](const QString& spot) {
        if (atHome()) // (its panels come back together)
            return;
        const QString kind = spot.section(':', 0, 0), what = spot.section(':', 1);
        QDockWidget* d = nullptr;
        QWidget* to = nullptr;
        if (kind == "panel" || kind == "control") {
            d = panel(what.section('/', 0, 0));
            to = kind == "control" ? controlIn(d, what.section('/', 1)) : nullptr;
        } else if (kind == "item") {
            d = panel("scene");
        } else if (kind == "timeline" || kind == "row" || kind == "frame") {
            d = panel("timeline");
        } else if (kind == "command") {
            to = buttonOf(this, command(what));
            for (QDockWidget* k : m_docks)
                if (to && k->isAncestorOf(to))
                    d = k;
        }
        if (!d)
            return;
        d->show();
        d->raise();
        for (QWidget* w = to ? to->parentWidget() : nullptr; w && w != d; w = w->parentWidget())
            if (auto* area = qobject_cast<QScrollArea*>(w))
                QTimer::singleShot(0, to, [area, to] { area->ensureWidgetVisible(to, 20, 20); });
    };
    h.show = [this](const QString& spot) {
        const QString what = spot.section(':', 1);
        if (spot.startsWith("tool:"))
            return command(what) ? command(what)->trigger() : void();
        const auto menus = menusOf(command(what), menuBar());
        if (menus.isEmpty())
            return;
        menuBar()->setActiveAction(menus.first()->menuAction());
        for (int i = 0; i < menus.size(); ++i) { // one level after the other, once the one before is open
            const QPointer<QMenu> m = menus[i];
            const QPointer<QAction> next = i + 1 < menus.size() ? menus[i + 1]->menuAction() : command(what);
            QTimer::singleShot(60 + i * 260, this, [m, next] {
                if (m && m->isVisible() && next)
                    m->setActiveAction(next);
            });
        }
    };
    h.word = [this](const QString& kind, const QString& what) -> QString {
        QAction* a = command(what);
        if (!a) {
            qWarning("a lesson names the command \"%s\", which doesn't exist", qPrintable(what));
            return what;
        }
        const QString key = a->shortcut().toString(QKeySequence::NativeText);
        if (kind == "keys")
            return key;
        if (kind == "tool")
            return plain(a->text()).section(':', 0, 0) + " (" + key + ")";
        QStringList names;
        for (const QMenu* m : menusOf(a, menuBar()))
            names << plain(m->title());
        return (names << (what == "undo" || what == "redo" ? plain(a->text()).section(' ', 0, 0) : plain(a->text()))).join(" > ");
    };
    h.back = [this] { return QFileInfo::exists(m_beforeLesson) && m_beforeLesson != m_doc->file() ? QFileInfo(m_beforeLesson).completeBaseName() : QString(); };
    return h;
}

void MainWindow::lessonFiles(const QString& set)
{
    QSettings s;
    for (auto it = m_lessonDirs.cbegin(); it != m_lessonDirs.cend(); ++it) // back to where the person was
        if (s.value(it.key()).toString() == m_lessonFolder)
            it.value().isValid() ? s.setValue(it.key(), it.value()) : s.remove(it.key());
    m_lessonDirs.clear();
    m_lessonFolder.clear();
    if (set.isEmpty())
        return;
    m_lessonFolder = Lessons::folder(set);
    if (m_lessonFolder.isEmpty()) {
        QMessageBox::information(this, "Lessons", "The practice files could not be written. You can still do this lesson with files of your own.");
        return;
    }
    for (const char* key : {"paths/pictures", "paths/sounds"}) {
        m_lessonDirs.insert(key, s.value(key));
        s.setValue(key, m_lessonFolder);
    }
}

bool MainWindow::startLesson(const QString& id)
{
    const Lesson* l = Lessons::find(id);
    if (!l || !maybeSave())
        return false;
    if (m_coach)
        m_coach->stop();
    showHome(false);
    if (!m_doc->file().isEmpty())
        m_beforeLesson = m_doc->file();
    waitForAutosave();
    m_recovery->clear();
    Project p = Lessons::practice(l->scene);
    p.name = l->title;
    m_doc->reset(p, {}, true);
    m_canvas->fit();
    m_actions.value("tool-pose")->trigger();
    m_actions.value("family")->setChecked(false);
    m_actions.value("loop")->setChecked(true);
    lessonFiles(l->files);
    if (!m_coach) {
        m_coach = new LessonCoach(this, lessonHost());
        connect(m_coach, &LessonCoach::anotherWanted, this, &MainWindow::showLessons);
        connect(m_coach, &LessonCoach::backWanted, this, [this] {
            if (maybeSave())
                open(m_beforeLesson);
        });
        connect(m_coach, &LessonCoach::stopped, this, [this] { lessonFiles({}); });
    }
    m_coach->start(*l);
    return true;
}

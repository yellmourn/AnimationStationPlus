// Every lesson, played step by step.
#include "LessonPlay.h"

#include "LessonCoach.h"
#include "Lessons.h"
#include "LessonsDialog.h"
#include "Render.h"
#include "Theme.h"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QRegularExpression>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>

using namespace Asp;

static QMap<QString, QMap<int, std::function<void(LessonTest&)>>>& plays()
{
    static QMap<QString, QMap<int, std::function<void(LessonTest&)>>> p;
    return p;
}
LessonPlay::LessonPlay(const char* lesson, const QMap<int, std::function<void(LessonTest&)>>& steps) { plays().insert(lesson, steps); }

static void must(bool ok, const QString& what)
{
    check(ok, qPrintable(what), 0);
}

int LessonTest::index(const QString& part) const
{
    for (int i = 0; i < d->scene().parts.size(); ++i)
        if (d->scene().parts[i].name == part)
            return i;
    qFatal("a lesson wants the part %s", qPrintable(part));
    return -1;
}
QPointF LessonTest::on(const QString& part, double x, double y) const
{
    const int i = index(part);
    const QRectF r = d->scene().parts[i].drawing(d->frame())->rect();
    return (d->scene().stand(d->frame()).to[i] * c->view()).map(QPointF(r.x() + r.width() * x, r.y() + r.height() * y));
}
void LessonTest::press(QWidget* in, const QPointF& at, Qt::MouseButton b, Qt::KeyboardModifiers m)
{
    mouse(in, QEvent::MouseButtonPress, at, b, m);
    mouse(in, QEvent::MouseButtonRelease, at, b, m);
}
void LessonTest::line(const QPolygonF& l)
{
    mouse(c, QEvent::MouseButtonPress, at(l.first()));
    for (int i = 1; i < l.size(); ++i)
        for (int k = 1; k <= 4; ++k)
            mouse(c, QEvent::MouseMove, at(l[i - 1] + (l[i] - l[i - 1]) * k / 4));
    mouse(c, QEvent::MouseButtonRelease, at(l.last()));
}
void LessonTest::frames(const QString& part, int from, int to) { ::drag(t, t->framePoint(index(part), from), t->framePoint(index(part), to), Qt::ShiftModifier); }
QWidget* LessonTest::control(const QString& panel, const QString& words) const
{
    const QRect r = w.spotRect("control:" + panel + "/" + words);
    QWidget* found = nullptr;
    if (!r.isEmpty())
        for (QWidget* q : w.findChildren<QWidget*>())
            if (q->isVisible() && QRect(q->mapToGlobal(QPoint()), q->size()) == r && (qobject_cast<QAbstractButton*>(q) || !q->accessibleName().isEmpty()))
                found = q;
    must(found, "there is a \"" + words + "\" in " + panel);
    return found;
}
void LessonTest::click(const QString& panel, const QString& button)
{
    if (auto* b = qobject_cast<QAbstractButton*>(control(panel, button)))
        b->click();
}
void LessonTest::set(const QString& panel, const QString& words, double value)
{
    QWidget* q = control(panel, words);
    if (auto* l = qobject_cast<QComboBox*>(q)) {
        l->setCurrentIndex(int(value));
        emit l->activated(int(value));
    } else if (auto* s = qobject_cast<QAbstractSlider*>(q)) {
        s->setValue(int(value));
    } else if (auto* n = qobject_cast<QSpinBox*>(q)) {
        n->setValue(int(value));
    } else if (auto* f = qobject_cast<QDoubleSpinBox*>(q)) {
        f->setValue(value);
    }
}
void LessonTest::board(const QString& name, const QPointF& p)
{
    QWidget* b = control("character", name);
    if (!b)
        return;
    const QPointF half(b->width() / 2.0, b->height() / 2.0), to = half + QPointF(p.x() * (half.x() - 20), p.y() * (half.y() - 20));
    mouse(b, QEvent::MouseButtonPress, half);
    mouse(b, QEvent::MouseMove, (half + to) / 2);
    mouse(b, QEvent::MouseMove, to);
    mouse(b, QEvent::MouseButtonRelease, to);
}
void LessonTest::window(const QList<std::function<void(QWidget*)>>& todo)
{
    // (each one waits for a window the one before didn't have)
    struct Watch : QObject {
        QList<std::function<void(QWidget*)>> todo;
        QPointer<QWidget> last;
        void timerEvent(QTimerEvent*) override
        {
            QWidget* now = QApplication::activeModalWidget();
            if (!now || now == last)
                return;
            last = now;
            const auto f = todo.takeFirst();
            const bool end = todo.isEmpty();
            if (end)
                deleteLater();
            QPointer<QWidget> still = now;
            f(now);
            if (auto* g = qobject_cast<QDialog*>(still.data()); g && g->isVisible())
                g->accept();
        }
    };
    auto* watch = new Watch;
    watch->todo = todo;
    watch->startTimer(20);
}

void lessons(const QString& shots)
{
    Theme::set(true);
    // Names in *stars* have to be somewhere in the program
    QString source;
    for (const char* dir : {"/src", "/core"})
        for (const QFileInfo& i : QDir(QString(ASP_SOURCE) + dir).entryInfoList({"*.cpp"}, QDir::Files))
            if (QFile f(i.filePath()); f.open(QIODevice::ReadOnly))
                source += QString::fromUtf8(f.readAll());
    CHECK(!source.isEmpty());
    source.remove('&').remove("…").replace("\\\"", "'");
    QSet<QString> ids;
    QTemporaryDir dir;
    const QStringList only = qEnvironmentVariable("ASP_LESSON").split(',', Qt::SkipEmptyParts); // one alone: ASP_ONLY=lessons ASP_LESSON=walk
    QSettings().remove("brush/color"); // (not one that a lesson picks)
    MainWindow w(dir.path() + "/recovery");
    w.setWindowState(Qt::WindowNoState);
    w.resize(qEnvironmentVariableIsSet("ASP_SMALL") ? QSize(1366, 690) : QSize(1600, 980));
    if (const QStringList size = qEnvironmentVariable("ASP_WINDOW").split('x'); size.size() == 2) // what a small screen leaves: 1028x749
        w.resize(size[0].toInt(), size[1].toInt());
    w.show();
    wait(200);
    for (const QString& s : Lessons::scenes()) {
        const Project project = Lessons::practice(s);
        for (const Part& p : project.scenes[0].parts) {
            must(p.kind != Part::Picture || (p.drawings.size() > 0 && std::all_of(p.drawings.begin(), p.drawings.end(), [](const DrawingPtr& d) { return d && !d->empty(); })), "the scene " + s + " has pictures");
            source += "\"" + p.name + "\"";
            for (const DrawingPtr& d : p.drawings)
                source += d ? "\"" + d->name + "\"" : QString();
        }
    }
    for (const QString& s : Lessons::fileSets())
        for (const QFileInfo& i : QDir(Lessons::folder(s)).entryInfoList(QDir::Files))
            source += "\"" + i.completeBaseName() + "\"";
    for (const Lesson& l : Lessons::all())
        source += "\"" + l.title + "\"";
    for (const Lesson& l : Lessons::all()) {
        must(!l.id.isEmpty() && !ids.contains(l.id) && !l.title.isEmpty() && !l.about.isEmpty() && !l.group.isEmpty() && l.minutes > 0 && l.steps.size() > 1, "the lesson " + l.id + " is complete");
        must(!l.title.contains(QRegularExpression("[<>:\"/\\\\|?*.]")), "\"" + l.title + "\" can be the name of a file");
        must(l.scene.isEmpty() || Lessons::scenes().contains(l.scene), "the scene " + l.scene + " exists");
        must(l.files.isEmpty() || Lessons::fileSets().contains(l.files), "the files " + l.files + " exist");
        must(plays().contains(l.id), "the lesson " + l.id + " is played");
        ids.insert(l.id);
        static const QRegularExpression star("\\*([^*]+)\\*"), word("\\{(\\w+):([^}]*)\\}");
        for (const LessonStep& s : l.steps) {
            for (auto it = star.globalMatch(s.text); it.hasNext();) {
                const QString name = it.next().captured(1);
                must(source.contains("\"" + name), l.id + ": \"" + name + "\" is somewhere in the program");
            }
            for (auto it = word.globalMatch(s.text); it.hasNext();) {
                const auto m = it.next();
                must(QStringList{"menu", "keys", "tool"}.contains(m.captured(1)) && w.command(m.captured(2)), l.id + ": " + m.captured() + " exists");
                must(m.captured(1) != "keys" || (w.command(m.captured(2)) && !w.command(m.captured(2))->shortcut().isEmpty()), l.id + ": " + m.captured() + " has a key");
            }
        }
        if (!plays().contains(l.id) || (!only.isEmpty() && !only.contains(l.id)))
            continue;
        QSettings().setValue("paths/pictures", "/somewhere");
        w.document()->reset(w.document()->project(), {}, true);
        CHECK(w.startLesson(l.id));
        wait(30);
        LessonCoach* coach = w.coach();
        LessonTest t{w, w.document(), w.canvas(), w.timeline()};
        must(l.scene == "blank" || !t.d->scene().parts.isEmpty(), l.id + " has something to practice on");
        for (int i = 0; i < l.steps.size(); ++i) {
            const LessonStep& s = l.steps[i];
            const QString where = QString("%1, step %2").arg(l.id).arg(i + 1);
            if (!coach->running() || coach->step() != i)
                coach->go(i);
            wait(15);
            must(s.spot.isEmpty() || !w.spotRect(s.spot).isEmpty(), where + ": there is a " + s.spot);
            must(coach->parentWidget()->rect().contains(coach->geometry()), where + ": the card is inside the window");
            if (!shots.isEmpty()) {
                coach->look();
                QDir().mkpath(shots + "/lessons");
                coach->window()->grab().save(QString("%1/lessons/%2-%3.png").arg(shots, l.id).arg(i + 1, 2, 10, QChar('0')));
            }
            const auto play = plays()[l.id].value(i + 1);
            coach->look();
            must(!coach->done(), where + ": isn't done before anything was done");
            if (play)
                play(t);
            else
                must(s.done.isEmpty(), where + " is played");
            wait(15);
            coach->look();
            must(s.done.isEmpty() || coach->done(), where + ": \"" + s.done + "\" is noticed (the last undo step is \"" + t.d->undoName() + "\")");
            coach->go(i + 1);
        }
        must(Lessons::isDone(l.id), l.id + " has its tick");
        w.command("play")->setChecked(false);
        coach->stop();
        CHECK(QSettings().value("paths/pictures").toString() == "/somewhere");
    }
    for (const QString& id : plays().keys())
        must(ids.contains(id), "there is a lesson " + id);
    w.document()->reset(w.document()->project(), {}, true);
    LessonsDialog list(&w);
    list.show();
    wait(60);
    CHECK(list.chosen());
    if (!shots.isEmpty())
        list.grab().save(shots + "/lessons-list.png");
    w.close();
}

// The home screen: what it shows, what works there, and that the editor comes back as it was.
#include "Check.h"
#include "HomePage.h"
#include "MainWindow.h"
#include "ProjectFile.h"
#include "Starter.h"
#include "Theme.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QToolBar>
#include <QToolButton>

using namespace Asp;

void home(const QString& dir, const QString& shots)
{
    Theme::set(true);
    QSettings().remove("recent");
    QSettings().remove("recentTimes");
    QSettings().remove("window");
    // Three projects, one of them from before projects had a picture with them
    QStringList files;
    {
        MainWindow w(dir + "/HomeRecovery");
        w.show();
        CHECK(!w.atHome());
        const QColor colors[] = {"#8fc7e8", "#f2c879", "#a9d8a0"};
        const char* const names[] = {"Beach day", "Night & fog", "Waving"};
        for (int i = 0; i < 3; ++i) {
            Project p = Project::blank({1280, 720}, {24, 1}, 48);
            p.scenes[0].background = colors[i];
            Starter::addCharacter(&p, {300.0 + 300 * i, 690}, 640);
            w.document()->reset(p, {}, true);
            const QString d = dir + "/Home/" + names[i];
            QDir().mkpath(d);
            files << d + "/" + names[i] + ".asplus";
            CHECK(w.saveTo(files.last()));
            const QImage img(d + "/" + ProjectFile::kPreview);
            CHECK(img.size() == QSize(480, 270) && img.pixelColor(2, 2) == colors[i]);
            wait(5);
        }
        CHECK(QFile::remove(QFileInfo(files[0]).absolutePath() + "/" + ProjectFile::kPreview));
        w.close();
    }
    QSettings().remove("window"); // as on the very first start

    MainWindow w(dir + "/HomeRecovery");
    HomePage* h = w.home();
    Document* d = w.document();
    auto* list = h->findChild<QListWidget*>("homeList");
    auto shoot = [&](const char* name) {
        wait(80);
        if (!shots.isEmpty())
            w.grab().save(shots + "/home-" + name + ".png");
    };
    auto button = [&](const QString& text) {
        for (QPushButton* b : h->findChildren<QPushButton*>())
            if (b->text() == text)
                return b;
        return static_cast<QPushButton*>(nullptr);
    };
    auto panels = [&] {
        int n = 0;
        for (const QDockWidget* k : w.findChildren<QDockWidget*>())
            n += !k->isHidden();
        return n;
    };
    w.showHome(true);
    w.setWindowState(Qt::WindowNoState);
    w.resize(1440, 860);
    w.show();
    wait(300);
    CHECK(w.atHome() && h->isVisible() && panels() == 0 && !w.findChild<QToolBar*>()->isVisible());
    CHECK(list->count() == 3 && list->item(0)->text() == "Waving" && list->item(2)->text() == "Beach day");
    for (int i = 0; i < 100 && list->item(2)->data(Qt::UserRole + 1).value<QImage>().isNull(); ++i)
        wait(20);
    for (int i = 0; i < 3; ++i)
        CHECK(!list->item(i)->data(Qt::UserRole + 1).value<QImage>().isNull()); // (the old one is drawn from its first frame)
    CHECK(!button("Back to Untitled") || button("Back to Untitled")->isHidden()); // nothing to go back to yet
    CHECK(button("Lessons")->isHidden() == !w.command("lessons"));
    shoot("dark");
    // Only what makes sense here can be used, also by its keys
    for (const char* id : {"new", "open", "home", "theme", "about", "exit"})
        CHECK(w.command(id)->isEnabled());
    for (const char* id : {"save", "import", "export", "play", "delete", "duplicate", "new-part", "tool-brush", "undo", "next"})
        CHECK(!w.command(id)->isEnabled());
    w.command("theme")->trigger();
    shoot("light");
    w.command("theme")->trigger();
    auto* find = h->findChild<QLineEdit*>();
    find->setText("fog");
    CHECK(list->count() == 1);
    find->setText("xyz");
    CHECK(list->count() == 0);
    find->clear();
    for (QToolButton* b : h->findChildren<QToolButton*>())
        if (b->toolTip() == "Show a list")
            b->click();
    shoot("list");
    CHECK(QSettings().value("home/rows").toBool());
    for (QToolButton* b : h->findChildren<QToolButton*>())
        if (b->toolTip() == "Show pictures")
            b->click();
    w.setMinimumSize(0, 0);
    w.resize(1366, 700);
    wait(50);
    CHECK(w.width() <= 1366 && w.height() <= 700);
    w.resize(1440, 860);
    wait(50);

    // A click opens a project, and the editor is complete
    const QPointF at = list->visualItemRect(list->item(0)).center();
    mouse(list->viewport(), QEvent::MouseButtonPress, at);
    mouse(list->viewport(), QEvent::MouseButtonRelease, at);
    wait(200);
    CHECK(!w.atHome() && d->file() == files[2] && panels() == 8 && w.findChild<QToolBar*>()->isVisible());
    CHECK(w.command("save")->isEnabled() && w.command("import")->isEnabled() && !w.command("undo")->isEnabled());
    CHECK(w.windowTitle().startsWith("Waving"));
    shoot("editor");
    // The bar keeps its last button in a narrow window
    auto* bar = w.findChild<QToolBar*>("main-bar");
    const QList<QAction*> whole = bar->actions();
    for (int width : {1200, 1028, 1100, 1028}) {
        w.resize(width, 700);
        wait(60);
        CHECK(!w.spotRect("control:top/Save GIF or Video").isEmpty() && !w.spotRect("control:top/Stop").isEmpty());
    }
    shoot("narrow");
    w.resize(1440, 860);
    wait(80);
    CHECK(!w.spotRect("control:top/Save GIF or Video").isEmpty() && (w.width() < 1400 || bar->actions() == whole));

    // There and back: panels stand as before, also closed ones; nothing was changed
    QDockWidget* color = nullptr;
    for (QDockWidget* k : w.findChildren<QDockWidget*>())
        if (k->objectName() == "color")
            color = k;
    color->hide();
    w.resizeDocks({w.findChild<QDockWidget*>("timeline")}, {300}, Qt::Vertical);
    wait(50);
    const QSize canvas = w.canvas()->size();
    const int state = d->stateId();
    w.command("play")->trigger();
    w.command("home")->trigger();
    wait(80);
    CHECK(w.atHome() && !w.command("play")->isChecked() && button("Back to Waving") && !button("Back to Waving")->isHidden());
    h->setLessons(true); // (also as long as there are none yet: for the picture)
    shoot("back");
    QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(h, &esc);
    wait(150);
    CHECK(!w.atHome() && color->isHidden() && panels() == 7 && d->stateId() == state);
    CHECK(std::abs(w.canvas()->height() - canvas.height()) <= 2 && std::abs(w.canvas()->width() - canvas.width()) <= 2);

    // Taking one off the list leaves its files alone
    w.showHome(true);
    list->setCurrentRow(1);
    QKeyEvent del(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    QApplication::sendEvent(list, &del);
    CHECK(list->count() == 2 && QFile::exists(files[1]) && !QSettings().value("recent").toStringList().contains(files[1]));
    // Whatever happens to the document brings the editor back
    d->reset(Project::blank({800, 600}, {12, 1}, 24), {}, true);
    CHECK(!w.atHome());
    // Closed at home: the panels are remembered as they were, not as hidden
    w.showHome(true);
    w.close();
    MainWindow again(dir + "/HomeRecovery2");
    again.show();
    wait(100);
    int open = 0;
    for (const QDockWidget* k : again.findChildren<QDockWidget*>())
        open += !k->isHidden();
    CHECK(open == 7);
    again.close();
    // An empty list
    QSettings().remove("recent");
    QSettings().remove("window");
    MainWindow first(dir + "/HomeRecovery3");
    first.showHome(true);
    first.setWindowState(Qt::WindowNoState);
    first.resize(1100, 700);
    first.show();
    wait(80);
    if (!shots.isEmpty())
        first.grab().save(shots + "/home-empty.png");
    CHECK(first.home()->findChild<QListWidget*>("homeList")->isHidden());
    first.close();
    QSettings().remove("window");
}

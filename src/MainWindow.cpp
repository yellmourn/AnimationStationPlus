#include "MainWindow.h"

#include "Character.h"
#include "CharacterPanel.h"
#include "CharacterCreator.h"
#include "Dialogs.h"
#include "HomePage.h"
#include "Import.h"
#include "Lips.h"
#include "Panels.h"
#include "ProjectFile.h"
#include "Render.h"
#include "Rig.h"
#include "ScenePanel.h"
#include "SafeFile.h"
#include "SoundPanel.h"
#include "Starter.h"
#include "Theme.h"
#include "Timeline.h"

#include <QActionGroup>
#include <QBuffer>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QColorDialog>
#include <QColorSpace>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QImageReader>
#include <QInputDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QThread>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Asp;

namespace {
constexpr int kLayoutVersion = 4; // raise it when panels change: saved arrangements from before are then left alone
const QStringList kSounds{"wav", "mp3", "ogg", "oga", "opus", "flac", "m4a", "aac", "wma", "aif", "aiff", "mp4", "mov", "mkv", "webm", "avi"};
bool isSound(const QString& file) { return kSounds.contains(QFileInfo(file).suffix().toLower()); }
const char* const kPictures = "Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.psd *.psb)";

// The head of a panel, looking like a tab. Presses go through to the panel, so it can be dragged by it.
class PanelHead : public QWidget
{
public:
    PanelHead(QDockWidget* d) : QWidget(d)
    {
        setObjectName("header");
        setAttribute(Qt::WA_StyledBackground);
        auto* tab = m_tab = new QWidget;
        tab->setObjectName("tab");
        tab->setAttribute(Qt::WA_StyledBackground);
        auto* close = new QToolButton;
        close->setIcon(Theme::icon("close"));
        close->setIconSize({10, 10});
        close->setToolTip("Close this panel. The Windows menu brings it back.");
        close->setFocusPolicy(Qt::NoFocus);
        connect(close, &QToolButton::clicked, d, &QDockWidget::close);
        connect(Theme::notifier(), &Theme::Notifier::changed, close, [close] { close->setIcon(Theme::icon("close")); });
        auto* in = new QHBoxLayout(tab);
        in->setContentsMargins(12, 1, 4, 1);
        in->setSpacing(8);
        m_name = new QLabel(d->windowTitle());
        in->addWidget(m_name);
        in->addWidget(close);
        auto* l = new QHBoxLayout(this);
        l->setContentsMargins(0, 0, 0, 0);
        l->addStretch();
        l->insertWidget(0, tab);
    }
    // Behind other panels its name already stands on the tabs: only a bar to drag it by and the cross stay.
    void setTabbed(bool on)
    {
        m_name->setVisible(!on);
        m_tab->setObjectName(on ? "" : "tab");
        m_tab->layout()->setContentsMargins(on ? 4 : 12, on ? 0 : 1, 4, on ? 0 : 1);
        auto* l = static_cast<QHBoxLayout*>(layout());
        l->setStretch(0, 0);
        l->removeWidget(m_tab);
        l->insertWidget(on ? 1 : 0, m_tab);
        setStyleSheet(on ? "#header { background: palette(window); }" : "");
        m_tab->style()->unpolish(m_tab);
        m_tab->style()->polish(m_tab);
    }

private:
    QWidget* m_tab;
    QLabel* m_name;
};

// Panels scroll when there isn't room for all of them: the window has to fit on small screens.
QScrollArea* scrolled(QWidget* w)
{
    auto* s = new QScrollArea;
    s->setFrameShape(QFrame::NoFrame);
    s->setWidgetResizable(true);
    s->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    s->setMinimumHeight(70);
    s->setWidget(w);
    s->setMinimumWidth(std::min(300, w->minimumSizeHint().width() + 16));
    return s;
}

QLabel* muted(const QString& t)
{
    auto* l = new QLabel(t);
    l->setProperty("muted", true);
    l->setWordWrap(true);
    return l;
}

QString settingsDir(const QSettings& s, const QString& key, QStandardPaths::StandardLocation spare)
{
    const QString d = s.value(key).toString();
    return !d.isEmpty() && QDir(d).exists() ? d : QStandardPaths::writableLocation(spare);
}
} // namespace

MainWindow::MainWindow(const QString& recoveryRoot) : m_doc(new Document(this)), m_recoveryRoot(recoveryRoot)
{
    setObjectName("main");
    setAcceptDrops(true);
    setDockOptions(AnimatedDocks | AllowNestedDocks | AllowTabbedDocks);
    setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
    QImageReader::setAllocationLimit(2048);
    m_canvas = new Canvas(m_doc);
    m_timeline = new Timeline(m_doc);
    {
        QSettings s;
        for (int i = 0; i < 3; ++i) {
            auto& b = m_canvas->settings.brush[i];
            const QString k = QString("brush/%1/").arg(i);
            b.size = s.value(k + "size", b.size).toDouble();
            b.opacity = s.value(k + "opacity", b.opacity).toDouble();
            b.hardness = s.value(k + "hardness", b.hardness).toDouble();
            b.smooth = s.value(k + "smooth", b.smooth).toInt();
            b.pressureSize = s.value(k + "pressureSize", b.pressureSize).toBool();
            b.pressureOpacity = s.value(k + "pressureOpacity", b.pressureOpacity).toBool();
        }
        m_canvas->settings.detail = s.value("brush/detail", 2).toInt();
    }
    makeActions();
    makeToolBar();
    makePanels();
    makeMenus();
    defaultLayout();

    connect(m_doc, &Document::changed, this, [this] { showHome(false); });
    connect(m_doc, &Document::changed, this, &MainWindow::refreshState);
    connect(m_doc, &Document::stateChanged, this, &MainWindow::refreshState);
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::refreshState);
    // What was said belongs to what was done before
    connect(m_doc, &Document::frameChanged, this, [this] { m_said.clear(); });
    connect(m_doc, &Document::selectionChanged, this, [this] { m_said.clear(); });
    connect(m_doc, &Document::frameChanged, this, &MainWindow::refreshFrame);
    connect(m_canvas, &Canvas::zoomChanged, this, &MainWindow::refreshFrame);
    connect(m_canvas, &Canvas::toolChanged, this, &MainWindow::refreshFrame);
    connect(m_canvas, &Canvas::filesDropped, this, [this](const QStringList& f) { f.size() == 1 ? openFile(f[0]) : void(importPictures(f)); });
    connect(m_canvas, &Canvas::say, this, &MainWindow::say);
    connect(m_timeline, &Timeline::say, this, &MainWindow::say);
    connect(m_canvas, &Canvas::colorPicked, this, &MainWindow::setColor);
    connect(m_canvas, &Canvas::jointChanged, this, &MainWindow::refreshRig);
    connect(m_doc, &Document::rangeChanged, this, &MainWindow::refreshFrame);
    connect(m_canvas, &Canvas::toolChanged, this, [this] { say({}); });
    m_sayTimer.setSingleShot(true);
    connect(&m_sayTimer, &QTimer::timeout, this, [this] { say({}); });
    connect(m_timeline, &Timeline::filesDropped, this, [this](const QStringList& f) { importPictures(f); });
    connect(m_timeline, &Timeline::onionChanged, this, [this](int b, int a) {
        m_canvas->setOnion(m_onion, b, a);
        QSettings().setValue("view/onionBefore", b);
        QSettings().setValue("view/onionAfter", a);
    });
    connect(m_timeline, &Timeline::frameWidthChanged, m_width, &QSlider::setValue);
    connect(m_timeline, &Timeline::menuWanted, this, [this](const QPoint& at, bool) { m_poseMenu->popup(at); });
    connect(m_timeline, &Timeline::soundWanted, this, [this] { raise("sound"); });
    connect(m_timeline, &Timeline::boardWanted, this, [this] { raise("character"); });
    connectScene();
    connect(m_character, &CharacterPanel::say, this, &MainWindow::say);
    connect(m_doc, &Document::frameChanged, this, &MainWindow::hearFrame);
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, [this] {
        if (m_play.isActive())
            startSound();
    });
    connect(m_doc, &Document::changed, this, [this] { // a volume, a mute... is heard right away
        if (!m_play.isActive())
            return;
        const auto& now = m_doc->scene().sounds;
        bool same = now.size() == m_playing.size();
        for (int i = 0; same && i < now.size(); ++i)
            same = now[i].muted == m_playing[i].muted && now[i].clips == m_playing[i].clips;
        if (!same)
            m_again.start(120);
    });
    connect(Theme::notifier(), &Theme::Notifier::changed, this, &MainWindow::refreshIcons);
    connect(&m_play, &QTimer::timeout, this, &MainWindow::playTick);
    m_play.setTimerType(Qt::PreciseTimer);

    QSettings s;
    m_timeline->setOnion(true, s.value("view/onionBefore", 4).toInt(), s.value("view/onionAfter", 2).toInt());
    m_canvas->setOnion(true, m_timeline->onionBefore(), m_timeline->onionAfter());
    setColor(QColor(s.value("brush/color", "#20262b").toString()));
    resize(1440, 900);
    if (s.contains("window/geometry"))
        restoreGeometry(s.value("window/geometry").toByteArray());
    else
        setWindowState(Qt::WindowMaximized);
    if (s.contains("window/layout"))
        restoreState(s.value("window/layout").toByteArray(), kLayoutVersion);

    m_recovery = std::make_unique<Recovery>(recoveryRoot);
    connect(&m_autosave, &QTimer::timeout, this, &MainWindow::autosaveNow);
    const int each = qEnvironmentVariableIntValue("ASP_AUTOSAVE_SECONDS"); // (for the checks)
    m_autosave.start((each > 0 ? each : 60) * 1000);
    m_canvas->setTool(Canvas::Pose);
    refreshIcons();
    refreshState();
}

MainWindow::~MainWindow()
{
    waitForAutosave();
    // (the panels go before the document does)
    m_doc->disconnect(this);
    m_canvas->disconnect(this);
}

QAction* MainWindow::add(const QString& id, const QString& text, const QString& icon, const QList<QKeySequence>& keys, const std::function<void()>& run)
{
    auto* a = new QAction(text, this);
    a->setObjectName(id);
    a->setShortcuts(keys);
    QString tip = text;
    tip.remove('&').remove("…");
    if (!keys.isEmpty())
        tip += "  (" + keys[0].toString(QKeySequence::NativeText) + ")";
    a->setToolTip(tip);
    if (!icon.isEmpty())
        m_icons.append({a, icon});
    if (run)
        connect(a, &QAction::triggered, this, run);
    connect(a, &QAction::triggered, this, [this, id] { happened("command:" + id); });
    addAction(a);
    m_actions.insert(id, a);
    return a;
}

void MainWindow::editScene(const QString& name, const std::function<bool(Project&)>& change, const QString& key)
{
    Project next = m_doc->project();
    if (change(next))
        m_doc->apply(next, name, key);
}

void MainWindow::editPose(const QString& name, const QString& key, const std::function<void(Asp::Pose&)>& change)
{
    const Part* p = m_doc->part();
    if (!p || p->locked)
        return;
    const int i = m_doc->selected(), f = m_doc->frame();
    editScene(name, [&](Project& n) {
        Part& to = n.scenes[0].parts[i];
        const Part before = to;
        change(to.poseForEdit(f));
        if (m_doc->inRange(f)) { // in every chosen frame
            const Asp::Pose is = to.poseForEdit(f);
            to = before;
            to.changeRange(m_doc->rangeFrom(), m_doc->rangeTo(), n.scenes[0].length, before.pose(f), is);
        }
        return true;
    }, key.isEmpty() ? key : QString("%1/%2/%3").arg(key).arg(i).arg(f));
}

void MainWindow::makeActions()
{
    // File
    add("new", "&New…", "new", {QKeySequence("Ctrl+N")}, [this] {
        if (!maybeSave())
            return;
        NewDialog d(this);
        if (d.exec() == QDialog::Accepted) {
            m_recovery->clear();
            m_doc->reset(d.project(), {}, true);
            m_canvas->fit();
        }
    });
    add("open", "&Open…", "open", {QKeySequence("Ctrl+O")}, [this] {
        QSettings s;
        const QString f = QFileDialog::getOpenFileName(this, "Open Project", settingsDir(s, "paths/projects", QStandardPaths::DocumentsLocation),
                                                       "AnimationStationPlus projects (*.asplus)");
        if (!f.isEmpty() && maybeSave())
            open(f);
    });
    add("home", "&Home Screen", "home", {}, [this] { showHome(!atHome()); });
    add("save", "&Save", "save", {QKeySequence("Ctrl+S")}, [this] { save(); });
    add("save-as", "Save &As…", {}, {QKeySequence("Ctrl+Shift+S")}, [this] { saveAs(); });
    add("import", "&Import Picture…", "import", {QKeySequence("Ctrl+I")}, [this] {
        QSettings s;
        const QStringList f = QFileDialog::getOpenFileNames(this, "Import Picture", settingsDir(s, "paths/pictures", QStandardPaths::PicturesLocation), kPictures);
        if (f.isEmpty())
            return;
        s.setValue("paths/pictures", QFileInfo(f[0]).absolutePath());
        importPictures(f);
    });
    add("export", "Save &GIF or Video…", {}, {QKeySequence("Ctrl+E")}, [this] { exportFile(); });
    add("exit", "E&xit", {}, {}, [this] { close(); });
    // Edit. (Not QKeySequence::Undo: on Windows it also holds Alt+Backspace.)
    add("undo", "&Undo", "undo", {QKeySequence("Ctrl+Z")}, [this] { m_doc->undo(); });
    add("redo", "&Redo", "redo", {QKeySequence("Ctrl+Y"), QKeySequence("Ctrl+Shift+Z")}, [this] { m_doc->redo(); });
    // View
    add("zoom-in", "Zoom &In", {}, {QKeySequence("Ctrl++"), QKeySequence("Ctrl+=")}, [this] { m_canvas->setZoom(m_canvas->zoom() * 1.25); });
    add("zoom-out", "Zoom &Out", {}, {QKeySequence("Ctrl+-")}, [this] { m_canvas->setZoom(m_canvas->zoom() / 1.25); });
    add("zoom-fit", "&Fit in Window", {}, {QKeySequence("Ctrl+0")}, [this] { m_canvas->fit(); });
    add("zoom-100", "&100%", {}, {QKeySequence("Ctrl+1")}, [this] { m_canvas->setZoom(1 / devicePixelRatioF()); });
    auto* onion = add("onion", "Faint &Copies of Other Frames", "onion", {QKeySequence("Alt+O")}, {});
    onion->setCheckable(true);
    onion->setChecked(true);
    connect(onion, &QAction::toggled, this, [this](bool on) {
        m_onion = on;
        m_canvas->setOnion(on, m_timeline->onionBefore(), m_timeline->onionAfter());
        m_timeline->setOnion(on, m_timeline->onionBefore(), m_timeline->onionAfter());
    });
    add("theme", "&Dark or Light", "light", {}, [] {
        Theme::set(!Theme::dark());
        QSettings().setValue("view/dark", Theme::dark());
    });
    auto* intro = add("intro", "&Loading Animation at Start", {}, {}, {});
    intro->setCheckable(true);
    intro->setChecked(QSettings().value("view/intro", true).toBool());
    connect(intro, &QAction::toggled, this, [](bool on) { QSettings().setValue("view/intro", on); });
    // Play
    auto* play = add("play", "&Play", "play", {QKeySequence("Space")}, {});
    play->setCheckable(true);
    connect(play, &QAction::toggled, this, &MainWindow::setPlaying);
    auto* loop = add("loop", "&Loop", "loop", {QKeySequence("Ctrl+L")}, {});
    loop->setCheckable(true);
    loop->setChecked(true);
    connect(loop, &QAction::toggled, this, [this] {
        if (m_play.isActive())
            startSound();
    });
    add("first", "&First Frame", "first", {QKeySequence("Home")}, [this] { m_doc->setFrame(m_doc->scene().loopStart == m_doc->frame() ? 1 : m_doc->scene().loopStart); });
    add("last", "&Last Frame", "last", {QKeySequence("End")}, [this] { m_doc->setFrame(m_doc->scene().loopStop == m_doc->frame() ? m_doc->scene().length : m_doc->scene().loopStop); });
    add("prev", "&Previous Frame", "prev", {QKeySequence(",")}, [this] { m_doc->setFrame(m_doc->frame() - 1); });
    add("next", "&Next Frame", "next", {QKeySequence(".")}, [this] { m_doc->setFrame(m_doc->frame() + 1); });
    add("loop-start", "Loop &Starts Here", {}, {}, [this] {
        editScene("Loop Start", [this](Project& p) {
            Scene& s = p.scenes[0];
            s.loopStart = m_doc->frame();
            if (s.loopStop < s.loopStart)
                s.loopStop = s.length;
            return true;
        });
    });
    add("loop-stop", "Loop S&tops Here", {}, {}, [this] {
        editScene("Loop Stop", [this](Project& p) {
            Scene& s = p.scenes[0];
            s.loopStop = m_doc->frame();
            if (s.loopStart > s.loopStop)
                s.loopStart = 1;
            return true;
        });
    });
    add("loop-all", "Loop the &Whole Animation", {}, {}, [this] {
        editScene("Loop", [](Project& p) {
            p.scenes[0].loopStart = 1;
            p.scenes[0].loopStop = p.scenes[0].length;
            return true;
        });
    });
    // Part
    add("rename", "&Rename", {}, {QKeySequence("F2")}, [this] { m_timeline->renamePart(m_doc->selected()); });
    add("duplicate", "&Duplicate", {}, {QKeySequence("Ctrl+D")}, [this] {
        const int i = m_doc->selected();
        if (i < 0)
            return;
        // With everything attached to it, in the same order
        const Scene& s = m_doc->scene();
        QList<int> all = s.family(i);
        std::sort(all.begin(), all.end());
        QHash<QString, QString> ids;
        for (int k : all)
            ids.insert(s.parts[k].id, newId());
        QList<Part> copies;
        for (int k : all) {
            Part copy = s.parts[k];
            copy.id = ids.value(copy.id);
            copy.parent = ids.value(copy.parent, copy.parent);
            for (QString& b : copy.bend.drivers)
                b = ids.value(b, b);
            copy.name += " copy";
            copies.append(copy);
        }
        const int at = all.first();
        editScene("Duplicate Part", [&](Project& p) {
            for (int k = int(copies.size()) - 1; k >= 0; --k)
                p.scenes[0].parts.insert(at, copies[k]);
            return true;
        });
        m_doc->select(ids.value(s.parts[i].id, copies.first().id));
    });
    add("delete", "D&elete Part", "minus", {QKeySequence("Delete")}, [this] {
        if (m_doc->sound())
            return m_actions.value("sound-delete")->trigger();
        if (m_doc->cameraSelected())
            return m_camera->remove();
        const int i = m_doc->selected();
        if (i < 0 || m_doc->part()->locked)
            return;
        const bool all = m_doc->part()->kind == Part::Base; // (without its base a character would fall apart)
        editScene(all ? "Delete Character" : "Delete Part", [&](Project& p) {
            Scene& s = p.scenes[0];
            QStringList ids;
            for (int k : s.family(i))
                ids.prepend(s.parts[k].id);
            if (!all)
                ids = {s.parts[i].id};
            for (const QString& id : std::as_const(ids))
                s.removePart(s.indexOf(id));
            return true;
        });
        const auto& parts = m_doc->scene().parts;
        if (!parts.isEmpty())
            m_doc->select(parts[std::min<int>(i, int(parts.size()) - 1)].id);
    });
    auto shift = [this](int by) {
        const int i = m_doc->selected(), to = i + by;
        if (i >= 0 && to >= 0 && to < m_doc->scene().parts.size())
            editScene("Change Order", [&](Project& p) {
                p.scenes[0].parts.move(i, to);
                return true;
            });
    };
    add("forward", "Bring &Forward", {}, {QKeySequence("Ctrl+]")}, [shift] { shift(-1); });
    add("backward", "Send &Backward", {}, {QKeySequence("Ctrl+[")}, [shift] { shift(1); });
    // Animation
    add("pose-add", "&Add Pose Here", "key", {QKeySequence("F6")}, [this] {
        if (m_doc->cameraSelected())
            return editScene("Add Camera Position", [this](Project& p) {
                p.scenes[0].camera.keyForEdit(m_doc->frame());
                return true;
            });
        editPose("Add Pose", {}, [](Asp::Pose&) {});
    });
    add("pose-remove", "&Remove Pose", {}, {QKeySequence("Shift+F6")}, [this] {
        if (m_doc->cameraSelected())
            return m_camera->remove();
        const int i = m_doc->selected();
        if (i >= 0 && !m_doc->part()->locked)
            editScene("Remove Pose", [&](Project& p) { return p.scenes[0].parts[i].removePose(m_doc->frame()); });
    });
    add("pose-reset", "Re&set Pose", {}, {}, [this] {
        const QSize s = m_doc->project().size;
        const Part* part = m_doc->part();
        // An attached part goes back to its joint, a drawing back to its own size.
        const QPointF home = part && !part->parent.isEmpty() ? part->anchor : QPointF(s.width() / 2.0, s.height() / 2.0);
        const Asp::Pose first = part ? part->poses.first() : Asp::Pose();
        if (part && part->rested) // how it was set up in the character creator
            return editPose("Reset Pose", {}, [rest = part->rest](Asp::Pose& p) {
                const Asp::Pose was = p;
                p = rest;
                p.frame = was.frame;
                p.move = was.move;
                p.pin = was.pin;
                p.drawing = was.drawing;
            });
        const bool own = part && (!part->parent.isEmpty() || !part->pivotSet || part->drawings.size() > 1 || part->name.startsWith("Drawing "));
        editPose("Reset Pose", {}, [&](Asp::Pose& p) {
            p.pos = home;
            p.angle = p.slant = 0;
            p.sx = own ? std::abs(first.sx) : 1;
            p.sy = own ? std::abs(first.sy) : 1;
            p.opacity = 1;
            p.bend.clear();
        });
    });
    add("pose-prev", "&Previous Pose", "key-prev", {QKeySequence("Shift+,"), QKeySequence("<")}, [this] { jumpPose(-1); });
    add("pose-next", "&Next Pose", "key-next", {QKeySequence("Shift+."), QKeySequence(">")}, [this] { jumpPose(1); });
    add("length", "&Length…", {}, {}, [this] {
        bool ok = false;
        const int n = QInputDialog::getInt(this, "Length", "Number of frames", m_doc->scene().length, 1, 100000, 1, &ok);
        if (ok && n != m_doc->scene().length)
            editScene("Length of Animation", [n](Project& p) {
                p.scenes[0].setLength(n);
                return true;
            });
    });
    add("speed", "&Speed…", {}, {}, [this] {
        SpeedDialog d(m_doc->project().rate, this);
        if (d.exec() == QDialog::Accepted && !(d.rate() == m_doc->project().rate))
            editScene("Speed", [&](Project& p) {
                p.setRate(d.rate(), d.keepTime());
                return true;
            });
    });
    add("size", "Picture Si&ze…", {}, {}, [this] {
        SizeDialog d(m_doc->project().size, this);
        if (d.exec() != QDialog::Accepted || d.size() == m_doc->project().size)
            return;
        editScene("Picture Size", [&](Project& p) {
            const QPointF by((d.size().width() - p.size.width()) / 2.0, (d.size().height() - p.size.height()) / 2.0);
            for (Part& part : p.scenes[0].parts)
                if (part.parent.isEmpty())
                    for (Asp::Pose& q : part.poses)
                        q.pos += by;
            p.size = d.size();
            p.scenes[0].camera.middle = QPointF(p.size.width(), p.size.height()) / 2;
            return true;
        });
        m_canvas->fit();
    });
    add("background", "&Background Color…", {}, {}, [this] {
        const QColor c = QColorDialog::getColor(m_doc->scene().background, this, "Background Color");
        if (c.isValid() && c != m_doc->scene().background)
            editScene("Background Color", [c](Project& p) {
                p.scenes[0].background = c;
                return true;
            });
    });
    add("lessons", "&Lessons…", {}, {QKeySequence("F1")}, [this] { showLessons(); });
    add("about", "&About AnimationStationPlus", {}, {}, [this] { AboutDialog(this).exec(); });

    makeCharacterActions();
    makeSoundActions();
    makeSceneActions();
    m_tools = new QActionGroup(this);
    const struct {
        const char *id, *name, *icon, *key;
        Canvas::Tool tool;
    } tools[] = {{"tool-pose", "Pose: move, turn and resize a part", "pose", "V", Canvas::Pose},
                 {"tool-pivot", "Turning point: the spot a part turns around", "pivot", "P", Canvas::Pivot},
                 {"tool-reach", "Pull: drag a hand or foot and the limb follows", "reach", "R", Canvas::Reach},
                 {"tool-camera", "Camera: move, zoom and tilt what the picture shows", "camera", "M", Canvas::Camera},
                 {"tool-bend", "Bend: grid, pins or bones", "bend", "D", Canvas::Bend},
                 {"tool-cut", "Cut out: draw around a piece to make it a part of its own", "cut", "C", Canvas::Cut},
                 {"tool-brush", "Brush", "brush", "B", Canvas::Brush},
                 {"tool-pencil", "Pencil", "pencil", "N", Canvas::Pencil},
                 {"tool-eraser", "Eraser", "eraser", "E", Canvas::Eraser},
                 {"tool-fill", "Fill an area with color", "fill", "F", Canvas::Fill},
                 {"tool-pick", "Pick a color from the picture", "pick", "I", Canvas::Pick},
                 {"tool-trace", "Shift and trace: move a faint copy aside to trace it", "trace", "T", Canvas::Trace},
                 {"tool-hand", "Hand: move the view", "hand", "H", Canvas::Hand},
                 {"tool-zoom", "Zoom: click to come closer, right-click to go back", "zoom", "Z", Canvas::Zoom}};
    for (const auto& t : tools) {
        const auto which = t.tool;
        auto* a = add(t.id, t.name, t.icon, {QKeySequence(t.key)}, [this, which] {
            m_canvas->setTool(which);
            m_options->setCurrentIndex(which == Canvas::Camera ? m_options->count() - 1 : which); // (the bone tools between them are in the Character Creator only)
            if (which != Canvas::Pose && which != Canvas::Pivot && which != Canvas::Hand && which != Canvas::Zoom && which != Canvas::Reach)
                raise("options"); // it has settings that are needed
        });
        a->setCheckable(true);
        m_tools->addAction(a);
    }
    m_actions["tool-pose"]->setChecked(true);
}

void MainWindow::makeCharacterActions()
{
    // Parts
    add("new-part", "&New Drawing", "page", {QKeySequence("Ctrl+Shift+N")}, [this] {
        int n = 1;
        for (const Part& p : m_doc->scene().parts)
            n += p.name.startsWith("Drawing ");
        Part fresh = m_doc->project().drawingPart(QString("Drawing %1").arg(n), m_canvas->settings.detail);
        m_doc->scene().toView(&fresh, m_doc->frame());
        editScene("New Drawing", [&](Project& p) {
            p.scenes[0].parts.prepend(fresh);
            return true;
        });
        m_doc->select(fresh.id);
        if (!Canvas::draws(m_canvas->tool()))
            m_actions.value("tool-brush")->trigger();
    });
    add("import-drawings", "Import Pictures as &Drawings of This Part…", {}, {}, [this] {
        QSettings s;
        const QStringList f = QFileDialog::getOpenFileNames(this, "Import Drawings", settingsDir(s, "paths/pictures", QStandardPaths::PicturesLocation), "Pictures (*.png *.jpg *.jpeg *.webp *.bmp)");
        if (!f.isEmpty())
            importDrawings(f);
    });
    add("detach", "D&etach", {}, {}, [this] {
        const int i = m_doc->selected();
        if (i >= 0 && !m_doc->part()->locked)
            editScene("Detach Part", [&](Project& p) {
                p.scenes[0].attach(i, -1, m_doc->frame(), true);
                return true;
            });
    });
    add("select-up", "Go to the Part It Is Attached &To", {}, {QKeySequence("Ctrl+Up")}, [this] {
        if (const int i = m_doc->selected(); i >= 0 && m_doc->scene().parentOf(i) >= 0)
            m_doc->select(m_doc->scene().parts[m_doc->scene().parentOf(i)].id);
    });
    add("select-down", "Go to a Part Attached to T&his One", {}, {QKeySequence("Ctrl+Down")}, [this] {
        if (const Part* now = m_doc->part())
            for (const Part& p : m_doc->scene().parts)
                if (p.parent == now->id)
                    return m_doc->select(p.id);
    });
    add("front-here", "In F&ront from This Frame On", {}, {QKeySequence("Ctrl+Shift+]")}, [this] { editPose("In Front", {}, [](Asp::Pose& p) { ++p.order; }); });
    add("behind-here", "Behi&nd from This Frame On", {}, {QKeySequence("Ctrl+Shift+[")}, [this] { editPose("Behind", {}, [](Asp::Pose& p) { --p.order; }); });
    // Drawings
    add("drawing-new", "&New Drawing in This Frame", "page", {QKeySequence("F7")}, [this] { newDrawing(false); });
    add("drawing-copy", "&Copy of the Drawing in This Frame", "copy", {QKeySequence("Shift+F7")}, [this] { newDrawing(true); });
    add("drawing-rename", "&Rename Drawing…", {}, {}, [this] {
        const Part* p = m_doc->part();
        if (!p)
            return;
        const int i = m_doc->selected(), d = p->drawingIndex(m_doc->frame());
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Rename Drawing", "Name", QLineEdit::Normal, p->drawings[d]->name, &ok).trimmed();
        if (ok && !name.isEmpty())
            editScene("Rename Drawing", [&](Project& n) {
                n.scenes[0].parts[i].replaceDrawing(d, p->drawings[d]->renamed(name));
                return true;
            });
    });
    add("drawing-delete", "&Delete Drawing", "minus", {}, [this] {
        const int i = m_doc->selected();
        if (i >= 0 && !m_doc->part()->locked && m_doc->part()->drawings.size() > 1)
            editScene("Delete Drawing", [&](Project& p) {
                p.scenes[0].removeDrawing(i, p.scenes[0].parts[i].drawingIndex(m_doc->frame()));
                return true;
            });
    });
    auto swap = [this](int by) {
        const Part* p = m_doc->part();
        if (!p || p->locked || p->drawings.size() < 2)
            return;
        const int i = m_doc->selected(), n = int(p->drawings.size()), d = (p->drawingIndex(m_doc->frame()) + by + n) % n;
        editScene("Swap Drawing", [&](Project& q) {
            q.scenes[0].parts[i].setDrawing(m_doc->frame(), d);
            return true;
        });
    };
    add("drawing-prev", "&Previous Drawing", {}, {QKeySequence("PgUp")}, [swap] { swap(-1); });
    add("drawing-next", "N&ext Drawing", {}, {QKeySequence("PgDown")}, [swap] { swap(1); });
    add("brush-smaller", "&Smaller Brush", {}, {QKeySequence("[")}, [this] { m_canvas->changeBrushSize(1 / 1.15); });
    add("brush-larger", "&Larger Brush", {}, {QKeySequence("]")}, [this] { m_canvas->changeBrushSize(1.15); });
    // Poses
    add("copy", "&Copy Pose", "copy", {QKeySequence("Ctrl+C")}, [this] {
        const int from = m_doc->rangeFrom() ? m_doc->rangeFrom() : m_doc->frame(), to = m_doc->rangeFrom() ? m_doc->rangeTo() : from;
        m_copied.clear();
        m_copiedLength = to - from + 1;
        for (int i : chosen())
            m_copied.append({m_doc->scene().parts[i].id, m_doc->scene().parts[i].strip(from, to)});
        if (!m_copied.isEmpty())
            say(m_copiedLength > 1 ? QString("Copied frames %1 to %2. Go to another frame and paste them.").arg(from).arg(to) : QString("Pose copied. Go to another frame and paste it."));
        refreshState();
    });
    add("paste", "&Paste Pose", {}, {QKeySequence("Ctrl+V")}, [this] {
        const int f = m_doc->frame();
        editScene(m_copiedLength > 1 ? "Paste Frames" : "Paste Pose", [&](Project& p) {
            Scene& s = p.scenes[0];
            bool any = false;
            if (m_copiedLength > 1 && f + m_copiedLength - 1 > s.length)
                s.setLength(f + m_copiedLength - 1);
            for (const Copied& c : std::as_const(m_copied)) {
                int i = s.indexOf(c.id);
                QList<Asp::Pose> strip = c.poses;
                if (m_copied.size() == 1 && m_doc->selected() >= 0 && i != m_doc->selected()) { // on another part: only how it stands
                    i = m_doc->selected();
                    for (Asp::Pose& q : strip) {
                        q.drawing = s.parts[i].drawingIndex(f);
                        q.bend.clear();
                        q.pin = Asp::Pose::Free;
                    }
                }
                if (i < 0 || s.parts[i].locked)
                    continue;
                for (Asp::Pose& q : strip)
                    q.drawing = std::clamp(q.drawing, 0, int(s.parts[i].drawings.size()) - 1);
                if (m_copiedLength == 1) {
                    Asp::Pose& q = s.parts[i].poseForEdit(f);
                    const auto way = q.move;
                    const int at = q.frame;
                    q = strip.first();
                    q.frame = at;
                    q.move = way;
                } else {
                    s.parts[i].lay(strip, f, m_copiedLength, s.length);
                }
                any = true;
            }
            return any;
        });
    });
    add("repeat", "Repeat &Chosen Frames…", {}, {}, [this] {
        const int from = m_doc->rangeFrom(), to = m_doc->rangeTo(), n = to - from + 1;
        if (!from)
            return;
        bool ok = false;
        const int times = QInputDialog::getInt(this, "Repeat Frames", QString("Frames %1 to %2, how many more times?").arg(from).arg(to), 2, 1, 1000, 1, &ok);
        if (!ok)
            return;
        editScene("Repeat Frames", [&](Project& p) {
            Scene& s = p.scenes[0];
            s.setLength(std::max(s.length, std::min(100000, to + n * times)));
            for (int i : chosen())
                if (!s.parts[i].locked) {
                    const auto strip = s.parts[i].strip(from, to);
                    for (int k = 1; k <= times && to + n * k <= s.length; ++k)
                        s.parts[i].lay(strip, from + n * k, n, s.length);
                }
            return true;
        });
    });
    add("to-frames", "Turn Smooth Movement into &Frames", {}, {}, [this] {
        const int from = m_doc->rangeFrom() ? m_doc->rangeFrom() : 1, to = m_doc->rangeFrom() ? m_doc->rangeTo() : m_doc->scene().length;
        editScene("Turn into Frames", [&](Project& p) {
            for (int i : chosen())
                if (!p.scenes[0].parts[i].locked)
                    p.scenes[0].parts[i].toFrames(from, to);
            return true;
        });
        say("Every frame has a pose of its own now, so you can correct each one by hand.");
    });
    add("choose-all", "Choose &All Frames", {}, {QKeySequence("Ctrl+A")}, [this] { m_doc->setRange(1, m_doc->scene().length); });
    add("choose-none", "Choose N&o Frames", {}, {QKeySequence("Ctrl+Shift+A")}, [this] { m_doc->setRange(0, 0); });
    add("frame-insert", "&Insert a Frame", {}, {QKeySequence("F5")}, [this] {
        editScene("Insert Frame", [&](Project& p) {
            p.scenes[0].insertFrames(m_doc->frame(), 1);
            return true;
        });
    });
    add("frame-remove", "Take &Out This Frame", {}, {QKeySequence("Shift+F5")}, [this] {
        const int from = m_doc->rangeFrom() ? m_doc->rangeFrom() : m_doc->frame(), n = m_doc->rangeFrom() ? m_doc->rangeTo() - from + 1 : 1;
        if (m_doc->scene().length <= n)
            return;
        editScene("Take Out Frames", [&](Project& p) {
            p.scenes[0].removeFrames(from, n);
            return true;
        });
        m_doc->setRange(0, 0);
    });
    add("pin", "&Pin to This Spot", "pin", {QKeySequence("K")}, [this] {
        const int i = m_doc->selected();
        if (i < 0 || m_doc->part()->locked)
            return;
        const bool on = m_doc->part()->pose(m_doc->frame()).pin == Asp::Pose::Free;
        editScene(on ? "Pin" : "Take Pin Out", [&](Project& p) {
            p.scenes[0].setPin(i, m_doc->frame(), on);
            return true;
        });
        say(on ? "Pinned: it stays on this spot while you move the body." : "The pin is out from this frame on.");
    });
    auto* family = add("family", "Include What Is &Attached", "link", {}, {});
    family->setCheckable(true);
    family->setToolTip("Copy, paste, add poses and in-between for everything attached to this part too");
    family->setChecked(QSettings().value("view/family", false).toBool());
    connect(family, &QAction::toggled, this, [](bool on) { QSettings().setValue("view/family", on); });
}

QString MainWindow::selectedCharacter() const
{
    const Scene& s = m_doc->scene();
    const int i = m_doc->selected(), r = i < 0 ? -1 : Character::rootOf(s, i);
    if (r < 0 || s.parts[r].role == "background" || (s.parts[r].kind != Part::Base && s.family(r).size() < 2))
        return {};
    return s.parts[r].id;
}

QString MainWindow::startCharacter(Project* work, const QString& name, const QStringList& pictures) const
{
    Scene& s = work->scenes[0];
    const int f = m_doc->frame(), root = pictures.isEmpty() ? s.indexOf(selectedCharacter()) : -1;
    if (root >= 0 && s.parts[root].kind == Part::Base)
        return s.parts[root].id;
    const Stand st = s.stand(f, true, true, false);
    QRectF all;
    if (root >= 0)
        all = Rig::seen(s, st, s.family(root));
    for (const QString& id : pictures)
        if (const int i = s.indexOf(id); i >= 0)
            all |= Rig::seen(s, st, {i});
    // In the middle of the body, not of the hair that hangs to one side
    const double middle = root >= 0 ? st.to[root].map(s.parts[root].pivot).x() : all.center().x();
    const QPointF feet = all.isEmpty() ? QPointF(work->size.width() / 2.0, work->size.height() * 0.95) : QPointF(middle, all.bottom());
    int first = root;
    for (const QString& id : pictures) // where the front one of them is in the list
        if (const int i = s.indexOf(id); i >= 0 && (first < 0 || i < first))
            first = i;
    int b = Rig::addBase(&s, root, name, feet, f);
    if (root < 0 && first > b)
        s.parts.move(b, first), b = first;
    const QString id = s.parts[b].id;
    for (const QString& p : pictures)
        if (const int i = s.indexOf(p); i >= 0)
            s.attach(i, s.indexOf(id), f, false);
    return id;
}

void MainWindow::finishCharacter(Project work, const Scene& before, const Scene& after, const QString& base)
{
    Rig::putBack(&work.scenes[0], before, after);
    m_doc->apply(work, "Character Creator");
    m_doc->select(base);
}

void MainWindow::openCreator()
{
    m_actions.value("play")->setChecked(false);
    Project work = m_doc->project();
    const Scene& s = m_doc->scene();
    const int root = s.indexOf(selectedCharacter());
    QString name = root >= 0 ? s.parts[root].name : QString();
    QStringList pictures;
    if (root < 0) {
        NewCharacterDialog d(s, m_doc->selected(), m_doc->frame(), this);
        if (d.exec() != QDialog::Accepted)
            return;
        name = d.name();
        pictures = d.pictures();
    } else if (s.parts[root].kind != Part::Base && s.parts[root].role == "body") {
        name = "Character";
    }
    const QString base = startCharacter(&work, name, pictures);
    const int b = work.scenes[0].indexOf(base);
    const Scene before = Rig::takeOut(work.scenes[0], b, m_doc->frame());
    const bool had = root >= 0 && s.parts[root].kind == Part::Base;
    m_creator = new CharacterCreator(work, before, this);
    m_creator->setModal(true);
    connect(m_creator, &CharacterCreator::trying, this, [this](bool on) { happened(on ? "event:trying" : "event:tried"); });
    connect(m_creator, &QDialog::finished, this, [this, work, before, base, had](int answer) {
        CharacterCreator* d = m_creator;
        m_creator = nullptr;
        if (m_coach) // (before it goes: the card of a lesson may be in it)
            m_coach->moveTo(this);
        d->deleteLater();
        if (answer != QDialog::Accepted || (!d->changed() && had))
            return;
        finishCharacter(work, before, d->result(), base);
        say("Done. Drag its bones to move it. The ring at its feet, or a double-click, takes the whole character.");
    });
    m_creator->show();
    if (m_coach)
        m_coach->moveTo(m_creator);
    happened("event:creator");
}

bool MainWindow::saveCharacter(const QString& file)
{
    Project work = m_doc->project(); // (a base comes along, also when it has none here)
    const int root = m_doc->scene().indexOf(selectedCharacter());
    if (root < 0)
        return false;
    const QString name = m_doc->scene().parts[root].role == "body" ? QFileInfo(file).completeBaseName() : m_doc->scene().parts[root].name;
    const int b = work.scenes[0].indexOf(startCharacter(&work, name, {}));
    QString why;
    if (!SafeFile::write(file, Rig::toFile(work.scenes[0], b, m_doc->frame()), &why)) {
        QMessageBox::warning(this, "Save Character", "It could not be saved.\n\n" + why);
        return false;
    }
    say("Saved. Add it to any project with Character > Add Character from a File.");
    return true;
}

bool MainWindow::addCharacter(const QString& file)
{
    QFile f(file);
    QString why = f.open(QIODevice::ReadOnly) ? QString() : f.errorString(), id;
    if (why.isEmpty()) {
        Project next = m_doc->project();
        if (const int i = Rig::fromFile(&next.scenes[0], f.readAll(), next.size, &why); i >= 0) {
            next.scenes[0].toView(&next.scenes[0].parts[i], m_doc->frame());
            id = next.scenes[0].parts[i].id;
            m_doc->apply(next, "Add Character");
            m_doc->select(id);
            say("\"" + next.scenes[0].parts[i].name + "\" is in the picture.");
            return true;
        }
    }
    QMessageBox::warning(this, "Add Character", "\"" + QFileInfo(file).fileName() + "\" could not be opened.\n\n" + why);
    return false;
}

void MainWindow::raise(const char* id)
{
    for (QDockWidget* d : m_docks)
        if (d->objectName() == id && !d->isHidden())
            d->raise();
}

int MainWindow::newMouth(Scene* s) const
{
    const int f = m_doc->frame();
    Part m = Starter::mouth("Mouth");
    m.color = partColor(int(s->parts.size()));
    int head = m_doc->selected();
    if (head >= 0)
        if (const int h = Character::find(*s, Character::rootOf(*s, head), "head"); h >= 0)
            head = h;
    const int look = head >= 0 ? Character::pictureOf(*s, head) : -1; // the picture of the head, which may lie on a bone
    const QString on = head >= 0 ? s->parts[head].id : QString();
    const QSize size = m_doc->project().size;
    Asp::Pose& q = m.poses[0];
    q.pos = {size.width() / 2.0, size.height() / 2.0};
    q.sx = q.sy = size.height() / 900.0;
    if (look >= 0 && s->parts[look].drawing(f) && !s->parts[look].drawing(f)->empty()) { // in the lower half of the face, as wide as a mouth is
        const QRectF box = s->parts[look].drawing(f)->rect();
        const QTransform to = s->stand(f, true, true, false).to[look];
        q.pos = to.map(QPointF(box.center().x(), box.top() + box.height() * 0.74));
        q.sx = q.sy = QLineF(to.map(box.topLeft()), to.map(box.topRight())).length() * 0.3 / 100;
    }
    const int at = std::max(0, look);
    s->parts.insert(at, m);
    if (head >= 0)
        s->attach(at, s->indexOf(on), f, true);
    return at;
}

void MainWindow::makeSoundActions()
{
    add("sound-import", "Add So&und…", "sound", {QKeySequence("Ctrl+Shift+I")}, [this] {
        QSettings s;
        const QStringList f = QFileDialog::getOpenFileNames(this, "Add Sound", settingsDir(s, "paths/sounds", QStandardPaths::MusicLocation), "Sounds and videos (*." + kSounds.join(" *.") + ")");
        if (f.isEmpty())
            return;
        s.setValue("paths/sounds", QFileInfo(f[0]).absolutePath());
        importSounds(f);
    });
    add("sound-record", "&Record Voice…", "mic", {}, [this] {
        m_actions.value("play")->setChecked(false);
        const int at = m_doc->frame();
        RecordDialog d(m_doc->project().rate, this);
        connect(&d, &RecordDialog::play, this, [this, at](bool on) {
            m_actions.value("play")->setChecked(false);
            m_doc->setFrame(at);
            m_actions.value("play")->setChecked(on);
        });
        if (d.exec() == QDialog::Accepted && d.sound())
            addSound(d.sound(), SoundTrack::Voice, at);
    });
    add("sound-split", "S&plit Here", "cut", {}, [this] {
        const QString id = m_doc->clip();
        bool done = false;
        editScene("Split Sound", [&](Project& p) { return done = p.scenes[0].splitClip(id, m_doc->frame(), p.rate); });
        if (!done)
            say("Go to a frame inside the sound first: it is split where that frame begins.");
    });
    add("sound-delete", "&Delete Sound", "minus", {}, [this] {
        const QString id = m_doc->clip();
        editScene("Delete Sound", [&](Project& p) {
            p.scenes[0].removeClip(id);
            return true;
        });
        m_doc->selectClip({});
    });
    add("sound-length", "Make the Animation as &Long as This Sound", "last", {}, [this] {
        if (const Clip* c = m_doc->sound()) {
            const int end = c->start + c->frames(m_doc->project().rate) - 1;
            editScene("Length of Animation", [&](Project& p) {
                p.scenes[0].setLength(std::clamp(end, 1, 100000));
                return true;
            });
        }
    });
    m_actions.value("sound-record")->setIconText("Record Voice");
    m_actions.value("sound-import")->setIconText("Add Sound");
    m_actions.value("sound-split")->setIconText("Split");
    m_actions.value("sound-delete")->setIconText("Delete");
    m_actions.value("sound-length")->setIconText("Fit Length");
    auto* scrub = add("sound-scrub", "&Hear Sound When Going Through Frames", {}, {}, {});
    scrub->setCheckable(true);
    scrub->setChecked(QSettings().value("view/scrub", true).toBool());
    connect(scrub, &QAction::toggled, this, [](bool on) { QSettings().setValue("view/scrub", on); });
    add("lips", "Make the &Mouth Speak…", "mouth", {}, [this] {
        m_actions.value("play")->setChecked(false);
        LipsDialog d(*m_doc, this);
        if (!d.clip().isEmpty() && d.exec() == QDialog::Accepted)
            speak(d.clip(), d.mouth(), d.shapes(), d.english(), d.words());
    });
    m_actions.value("lips")->setIconText("Make the Mouth Speak");
    add("mouth-new", "New &Mouth", "plus", {}, [this] {
        QString id;
        editScene("New Mouth", [&](Project& p) {
            id = p.scenes[0].parts[newMouth(&p.scenes[0])].id;
            return true;
        });
        m_doc->select(id);
        say("A mouth with nine shapes. Put it where it belongs, or draw your own over it.");
    });
    // Characters
    add("creator", "Character &Creator…", "tree", {QKeySequence("Ctrl+K")}, [this] { openCreator(); });
    m_actions.value("creator")->setToolTip("Put a character together from pictures and bones, or change the one that is selected");
    add("character-save", "Save Character to a &File…", {}, {}, [this] {
        const int i = m_doc->scene().indexOf(selectedCharacter());
        if (i < 0)
            return say("Click a character first.");
        QSettings s;
        QString f = QFileDialog::getSaveFileName(this, "Save Character", settingsDir(s, "paths/characters", QStandardPaths::DocumentsLocation) + "/" + m_doc->scene().parts[i].name + ".aspchar", "Characters (*.aspchar)");
        if (f.isEmpty())
            return;
        if (QFileInfo(f).suffix().isEmpty())
            f += ".aspchar";
        s.setValue("paths/characters", QFileInfo(f).absolutePath());
        saveCharacter(f);
    });
    add("character-open", "A&dd Character from a File…", "file-in", {}, [this] {
        QSettings s;
        const QString f = QFileDialog::getOpenFileName(this, "Add Character", settingsDir(s, "paths/characters", QStandardPaths::DocumentsLocation), "Characters (*.aspchar)");
        if (f.isEmpty())
            return;
        s.setValue("paths/characters", QFileInfo(f).absolutePath());
        addCharacter(f);
    });
    auto* bones = add("bones", "Show &Bones", "bone", {QKeySequence("Alt+B")}, {});
    bones->setCheckable(true);
    bones->setChecked(QSettings().value("view/bones", true).toBool());
    m_canvas->settings.bones = bones->isChecked();
    connect(bones, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue("view/bones", on);
        m_canvas->settings.bones = on;
        m_canvas->refresh();
    });
    add("character-new", "&Practice Character", "person", {}, [this] {
        QString id;
        editScene("Practice Character", [&](Project& p) {
            id = Starter::addCharacter(&p, {p.size.width() / 2.0, p.size.height() * 0.95}, p.size.height() * 0.85);
            p.scenes[0].toView(&p.scenes[0].parts[p.scenes[0].indexOf(id)], m_doc->frame());
            return true;
        });
        m_doc->select(id);
        raise("character");
        say("Ready to walk, turn, smile and speak. Drag the points on the boards at the right.");
    });
    m_actions.value("character-new")->setIconText("Practice Character");
    add("roles", "&Who Is Who…", "person", {}, [this] {
        const int i = m_doc->selected();
        if (i < 0)
            return;
        RolesDialog d(m_doc->scene(), Character::rootOf(m_doc->scene(), i), this);
        if (d.exec() != QDialog::Accepted)
            return;
        const auto roles = d.roles();
        editScene("Who Is Who", [&](Project& p) {
            for (Part& q : p.scenes[0].parts)
                if (roles.contains(q.id))
                    q.role = roles.value(q.id);
            return true;
        });
    });
    for (auto [id, text, kind] : {std::tuple{"walk", "W&alk by Itself", Helper::Walk}, {"blink", "&Blink by Itself", Helper::Blink}, {"breathe", "Br&eathe by Itself", Helper::Breathe},
                                  {"swing", "&Swing This Part by Itself", Helper::Swing}})
        add(id, text, {}, {}, [this, k = kind] {
            raise("character");
            m_character->addHelper(k);
        });
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/Movements";
    add("movements", "&Ready Movements…", "walk", {QKeySequence("Ctrl+M")}, [this, folder] {
        m_actions.value("play")->setChecked(false);
        if (!m_doc->part())
            return;
        MovementDialog d(*m_doc, folder, this);
        if (d.exec() != QDialog::Accepted)
            return;
        const Movement m = d.movement();
        editScene(m.name, [&](Project& p) { return Movements::use(&p.scenes[0], m, m_doc->selected(), m_doc->frame(), p.rate, d.strength(), d.length(), d.times()) > 0; });
    });
    m_actions.value("roles")->setToolTip("Who is who: tell which part is the head, which the left arm...");
    m_actions.value("movements")->setIconText("Movements");
    add("movement-save", "Sa&ve Movement for Other Characters…", {}, {}, [this, folder] {
        const int i = m_doc->selected(), from = m_doc->rangeFrom(), to = m_doc->rangeTo();
        if (i < 0)
            return;
        if (to <= from)
            return say("Hold Shift and drag over the frames of the movement in the timeline first.");
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Save Movement", QString("Name of the movement in frames %1 to %2").arg(from).arg(to), QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok || name.isEmpty())
            return;
        const Movement m = Movements::take(m_doc->scene(), Character::rootOf(m_doc->scene(), i), from, to, m_doc->project().rate, name);
        QString why;
        if (m.tracks.isEmpty() && m.turn.isEmpty() && m.face.isEmpty())
            return say("Nothing moves in these frames. Movements that run by themselves have to be turned into poses first.");
        if (!Movements::save(m, folder, &why))
            QMessageBox::warning(this, "Save Movement", "It could not be saved.\n\n" + why);
        else
            say("Saved. \"" + name + "\" is now in Ready Movements, for every character.");
    });
}

int MainWindow::importSounds(const QStringList& files)
{
    QList<SoundPtr> all;
    QStringList problems;
    if (!runWork(this, files.size() == 1 ? "Reading the sound" : "Reading the sounds", [&](const std::function<bool(double)>& go) {
            for (int i = 0; i < files.size() && go(double(i) / files.size()); ++i) {
                QString why;
                if (const SoundPtr s = Sound::fromFile(files[i], &why))
                    all.append(s);
                else
                    problems << QFileInfo(files[i]).fileName() + ": " + why;
            }
        }))
        return 0;
    for (const SoundPtr& s : std::as_const(all)) {
        const QString n = s->name.toLower();
        const bool voice = n.contains("voice") || n.contains("dialog") || n.contains("speech") || n.contains("line") || n.contains("record");
        const bool music = n.contains("music") || n.contains("song") || n.contains("theme");
        addSound(s, voice ? SoundTrack::Voice : music || s->seconds() > 20 ? SoundTrack::Music : SoundTrack::Effect, m_doc->frame());
    }
    if (!problems.isEmpty())
        QMessageBox::warning(this, "Add Sound", "This could not be opened:\n\n" + problems.join('\n'));
    return int(all.size());
}

void MainWindow::addSound(const SoundPtr& sound, SoundTrack::Kind kind, int frame)
{
    const char* const names[] = {"Music", "Voice", "Effect"};
    Clip c;
    c.id = newId();
    c.sound = sound;
    c.start = frame;
    editScene(QString("Add ") + names[kind], [&](Project& p) {
        Scene& s = p.scenes[0];
        const int end = frame + c.frames(p.rate);
        int row = -1, same = 0;
        for (int t = 0; t < s.sounds.size(); ++t) { // a row of its kind with room for it
            if (s.sounds[t].kind != kind)
                continue;
            ++same;
            const auto& clips = s.sounds[t].clips;
            if (row < 0 && std::none_of(clips.begin(), clips.end(), [&](const Clip& o) { return o.start < end && o.start + o.frames(p.rate) > frame; }))
                row = t;
        }
        if (row < 0) {
            s.sounds.append({newId(), same ? QString("%1 %2").arg(names[kind]).arg(same + 1) : QString(names[kind]), kind, false, {}});
            row = int(s.sounds.size()) - 1;
        }
        auto& clips = s.sounds[row].clips;
        clips.insert(std::lower_bound(clips.begin(), clips.end(), c, [](const Clip& a, const Clip& b) { return a.start < b.start; }), c);
        return true;
    });
    m_doc->selectClip(c.id);
    raise("sound");
    if (frame + c.frames(m_doc->project().rate) - 1 > m_doc->scene().length)
        say("It is longer than the animation. The blue-green line at the end of the timeline can be dragged, or press the last button in the Sound panel.");
}

bool MainWindow::speak(const QString& id, const QString& mouth, const QList<int>& shapes, bool english, const QString& words)
{
    int t = 0, k = 0;
    if (!m_doc->scene().findClip(id, &t, &k))
        return false;
    const Clip clip = m_doc->scene().sounds[t].clips[k];
    QList<Cue> cues;
    QString why;
    bool ok = false;
    if (!runWork(this, "Listening to the voice", [&](const std::function<bool(double)>& go) { ok = Lips::listen(clip, english, words, &cues, &why, go); }))
        return false;
    if (!ok) {
        QMessageBox::warning(this, "Make the Mouth Speak", why);
        return false;
    }
    QString part;
    editScene("Make the Mouth Speak", [&](Project& p) {
        Scene& s = p.scenes[0];
        int i = mouth.isEmpty() ? newMouth(&s) : s.indexOf(mouth);
        if (i < 0)
            return false;
        if (!mouth.isEmpty())
            s.parts[i].mouth = shapes;
        if (s.parts[i].role.isEmpty())
            s.parts[i].role = "mouth";
        s.sounds[t].kind = SoundTrack::Voice;
        Lips::write(&s, i, clip, cues, p.rate);
        part = s.parts[i].id;
        return true;
    });
    if (part.isEmpty())
        return false;
    m_doc->select(part);
    m_doc->selectClip(id);
    say((why.isEmpty() ? QString() : why + " ") + "The mouth speaks. Play it, and correct single shapes with the nine pictures in the Sound panel.");
    return true;
}

QList<int> MainWindow::chosen() const
{
    const int i = m_doc->selected();
    if (i < 0)
        return {};
    return m_actions.value("family")->isChecked() ? m_doc->scene().family(i) : QList<int>{i};
}

void MainWindow::newDrawing(bool copy)
{
    const Part* now = m_doc->part();
    if (!now) {
        if (!copy)
            m_actions.value("new-part")->trigger();
        return;
    }
    if (now->locked)
        return;
    const int i = m_doc->selected(), f = m_doc->frame();
    editScene(copy ? "Copy Drawing" : "New Drawing", [&](Project& n) {
        Part& p = n.scenes[0].parts[i];
        const Drawing& old = *p.drawings[p.drawingIndex(f)];
        const QString name = QString::number(p.drawings.size() + 1);
        QImage none(1, 1, QImage::Format_ARGB32_Premultiplied);
        none.fill(Qt::transparent);
        p.drawings.append(copy ? old.renamed(name) : Drawing::fromImage(name, none, {}, p.pivot.toPoint()));
        // Only from here to the next pose: a new drawing doesn't take over frames that were posed by hand later.
        p.setDrawing(f, int(p.drawings.size()) - 1);
        return true;
    });
    if (!copy && !Canvas::draws(m_canvas->tool()))
        m_actions.value("tool-brush")->trigger();
}

void MainWindow::between(int percent)
{
    const int f = m_doc->frame();
    editScene("In-between Pose", [&](Project& p) {
        bool any = false;
        for (int i : chosen())
            if (!p.scenes[0].parts[i].locked)
                any = p.scenes[0].parts[i].between(f, percent / 100.0) || any;
        return any;
    }, QString("between%1/%2").arg(m_doc->selected()).arg(f));
}

void MainWindow::setColor(const QColor& c)
{
    m_canvas->settings.color = c;
    if (m_color)
        m_color->setColor(c);
    for (Swatches* s : findChildren<Swatches*>())
        s->setCurrent(c);
    QSettings().setValue("brush/color", c.name());
}

void MainWindow::say(const QString& t)
{
    m_said = t;
    if (t.isEmpty())
        m_sayTimer.stop();
    else
        m_sayTimer.start(9000);
    refreshFrame();
}

void MainWindow::makeMenus()
{
    auto fill = [this](QMenu* m, const QStringList& ids) {
        for (const QString& id : ids)
            id == "-" ? void(m->addSeparator()) : m->addAction(m_actions.value(id));
        return m;
    };
    QMenu* file = menuBar()->addMenu("&File");
    fill(file, {"home", "-", "new", "open"});
    m_recent = file->addMenu("Open &Recent");
    connect(m_recent, &QMenu::aboutToShow, this, [this] {
        m_recent->clear();
        for (const QString& f : QSettings().value("recent").toStringList().mid(0, 10))
            if (QFileInfo::exists(f))
                connect(m_recent->addAction(QFileInfo(f).completeBaseName().replace("&", "&&")), &QAction::triggered, this, [this, f] {
                    if (maybeSave())
                        open(f);
                });
        if (m_recent->isEmpty())
            m_recent->addAction("No projects yet")->setEnabled(false);
    });
    fill(file, {"-", "save", "save-as", "-", "import", "sound-import", "export", "-", "exit"});
    fill(menuBar()->addMenu("&Edit"), {"undo", "redo", "-", "copy", "paste", "-", "choose-all", "choose-none", "-", "duplicate", "delete"});
    fill(menuBar()->addMenu("&View"), {"zoom-in", "zoom-out", "zoom-fit", "zoom-100", "-", "onion", "bones", "-", "theme", "intro"});
    fill(menuBar()->addMenu("&Play"), {"play", "loop", "sound-scrub", "-", "first", "prev", "next", "last", "-", "loop-start", "loop-stop", "loop-all"});
    m_attach = new QMenu("&Attach To", this);
    connect(m_attach, &QMenu::aboutToShow, this, [this] {
        m_attach->clear();
        const int i = m_doc->selected();
        const Scene& s = m_doc->scene();
        for (int k = 0; i >= 0 && k < s.parts.size(); ++k)
            if (k != i && s.canAttach(i, k)) {
                auto* a = m_attach->addAction(QString(s.parts[k].name).replace("&", "&&"));
                a->setCheckable(true);
                a->setChecked(s.parentOf(i) == k);
                connect(a, &QAction::triggered, this, [this, i, k] {
                    editScene("Attach Part", [&](Project& p) {
                        p.scenes[0].attach(i, k, m_doc->frame(), false);
                        return true;
                    });
                });
            }
        if (m_attach->isEmpty())
            m_attach->addAction("There is no other part")->setEnabled(false);
    });
    fill(menuBar()->addMenu("&Scene"), {"background-new", "background-practice", "-", "tool-camera", "camera-left", "camera-right", "camera-in", "camera-out", "-", "lock-others", "unlock-all", "show-all"});
    QMenu* part = menuBar()->addMenu("P&art");
    fill(part, {"new-part", "import", "-", "rename", "duplicate", "delete", "-"});
    part->addMenu(m_attach);
    fill(part, {"detach", "select-up", "select-down", "-", "pin", "-", "forward", "backward", "front-here", "behind-here"});
    fill(menuBar()->addMenu("&Drawing"), {"drawing-new", "drawing-copy", "import-drawings", "-", "drawing-prev", "drawing-next", "-", "drawing-rename", "drawing-delete", "-", "brush-smaller", "brush-larger"});
    QMenu* animation = menuBar()->addMenu("A&nimation");
    fill(animation, {"pose-add", "pose-remove", "pose-reset", "family", "-", "pose-prev", "pose-next", "-", "to-frames", "repeat", "frame-insert", "frame-remove", "-", "length", "speed", "size", "background"});
    fill(menuBar()->addMenu("&Character"), {"creator", "-", "character-new", "character-open", "character-save", "-", "mouth-new", "roles", "-", "walk", "blink", "breathe", "swing", "-", "movements", "movement-save"});
    fill(menuBar()->addMenu("&Sound"), {"sound-import", "sound-record", "-", "lips", "-", "sound-split", "sound-delete", "sound-length"});
    QMenu* windows = menuBar()->addMenu("&Windows");
    for (QDockWidget* d : m_docks)
        windows->addAction(d->toggleViewAction());
    windows->addSeparator();
    windows->addMenu(m_layouts);
    fill(menuBar()->addMenu("&Help"), {"lessons", "-", "about"});
    m_poseMenu = new QMenu(this);
    fill(m_poseMenu, {"pose-add", "pose-remove", "copy", "paste", "-", "repeat", "to-frames", "frame-insert", "frame-remove", "-", "drawing-new", "drawing-copy", "-"});
    m_poseMenu->addMenu(m_attach);
    fill(m_poseMenu, {"detach", "pin", "creator", "rename", "duplicate", "delete", "-", "loop-start", "loop-stop", "loop-all"});
}

void MainWindow::makeToolBar()
{
    auto* t = new QToolBar("Main");
    t->setObjectName("main-bar");
    t->setMovable(false);
    t->setIconSize({18, 18});
    t->toggleViewAction()->setVisible(false);
    setContextMenuPolicy(Qt::PreventContextMenu);
    addToolBar(Qt::TopToolBarArea, t);
    auto use = [&](const QStringList& ids) {
        for (const QString& id : ids)
            t->addAction(m_actions.value(id));
        t->addSeparator();
    };
    use({"home"});
    use({"new", "open", "save"});
    use({"undo", "redo"});
    auto* import = m_import = new QToolButton;
    import->setDefaultAction(m_actions.value("import"));
    import->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    t->addWidget(import);
    m_actions.value("import")->setIconText("Import Picture");
    t->addSeparator();
    for (const char* id : {"first", "prev", "play", "next", "last", "loop"})
        t->addAction(m_actions.value(id));
    auto number = [&](const QString& name, const QString& tip) {
        auto* l = new QLabel(" " + name + " ");
        l->setProperty("muted", true);
        t->addWidget(l);
        auto* s = new QSpinBox;
        s->setRange(1, 100000);
        s->setButtonSymbols(QAbstractSpinBox::NoButtons);
        s->setAlignment(Qt::AlignCenter);
        s->setFixedWidth(58);
        s->setKeyboardTracking(false);
        s->setToolTip(tip);
        s->setAccessibleName(name);
        t->addWidget(s);
        return s;
    };
    m_frame = number("Frame", "The frame you are looking at");
    m_start = number("Start", "Play from this frame");
    m_stop = number("Stop", "Play until this frame");
    connect(m_frame, &QSpinBox::valueChanged, this, [this](int f) {
        if (!m_filling)
            m_doc->setFrame(f);
    });
    connect(m_start, &QSpinBox::valueChanged, this, [this](int f) {
        if (!m_filling)
            editScene("Loop Start", [f](Project& p) {
                p.scenes[0].loopStart = std::min(f, p.scenes[0].loopStop);
                return true;
            }, "loop-start");
    });
    connect(m_stop, &QSpinBox::valueChanged, this, [this](int f) {
        if (!m_filling)
            editScene("Loop Stop", [f](Project& p) {
                p.scenes[0].loopStop = std::max(f, p.scenes[0].loopStart);
                return true;
            }, "loop-stop");
    });
    m_speed = new QToolButton;
    m_speed->setToolTip("Speed: frames per second");
    connect(m_speed, &QToolButton::clicked, m_actions.value("speed"), &QAction::trigger);
    t->addWidget(m_speed);
    t->addSeparator();
    t->addAction(m_actions.value("onion"));
    auto* gap = new QWidget;
    gap->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    t->addWidget(gap);
    m_layouts = new QMenu("&Layout", this);
    connect(m_layouts, &QMenu::aboutToShow, this, &MainWindow::fillLayouts);
    auto* layout = new QToolButton;
    layout->setText(QString("Layout  ") + QChar(0x25be));
    layout->setToolTip("Arrangements of the panels");
    layout->setMenu(m_layouts);
    layout->setPopupMode(QToolButton::InstantPopup);
    t->addWidget(layout);
    t->addAction(m_actions.value("theme"));
    auto* out = new QPushButton("Save GIF or Video");
    out->setProperty("primary", true);
    out->setFocusPolicy(Qt::TabFocus);
    connect(out, &QPushButton::clicked, m_actions.value("export"), &QAction::trigger);
    t->addWidget(out);
}

QWidget* MainWindow::makeTools()
{
    auto* w = new QWidget;
    w->setObjectName("panel");
    w->setAttribute(Qt::WA_StyledBackground);
    w->setFixedWidth(46);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(5, 6, 5, 6);
    v->setSpacing(3);
    for (QAction* a : m_tools->actions()) {
        if (a == m_actions.value("tool-brush") || a == m_actions.value("tool-hand")) { // posing, drawing, looking
            auto* line = new QFrame;
            line->setObjectName("toolLine");
            line->setFixedHeight(1);
            v->addWidget(line);
        }
        auto* b = new QToolButton;
        b->setDefaultAction(a);
        b->setIconSize({20, 20});
        b->setFixedWidth(36);
        b->setMinimumHeight(24); // (all of them fit on the screen of a small laptop)
        b->setMaximumHeight(32);
        b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        v->addWidget(b);
    }
    v->addStretch();
    return w;
}

QWidget* MainWindow::makeToolOptions()
{
    m_options = new QStackedWidget;
    auto page = [this](const QString& title, const QList<QWidget*>& items) {
        auto* w = new QWidget;
        auto* v = new QVBoxLayout(w);
        v->setContentsMargins(12, 10, 12, 10);
        auto* t = new QLabel("<b>" + title + "</b>");
        v->addWidget(t);
        for (QWidget* i : items)
            v->addWidget(i);
        v->addStretch();
        m_options->addWidget(w);
    };
    auto check = [](const QString& t, bool* value) {
        auto* c = new QCheckBox(t);
        c->setChecked(*value);
        QObject::connect(c, &QCheckBox::toggled, c, [value](bool on) { *value = on; });
        return c;
    };
    auto* handles = new QWidget;
    auto* h = new QHBoxLayout(handles);
    h->setContentsMargins(0, 0, 0, 0);
    const struct {
        const char *icon, *tip;
        bool* value;
    } kinds[] = {{"move", "Drag the part to move it", &m_canvas->settings.move}, {"turn", "Show the round handle that turns the part", &m_canvas->settings.turn},
                 {"resize", "Show the square handles that resize the part", &m_canvas->settings.resize}};
    for (const auto& k : kinds) {
        auto* a = new QAction(k.tip, this);
        a->setCheckable(true);
        a->setChecked(true);
        m_icons.append({a, k.icon});
        bool* value = k.value;
        connect(a, &QAction::toggled, this, [this, value](bool on) {
            *value = on;
            m_canvas->update();
        });
        auto* b = new QToolButton;
        b->setDefaultAction(a);
        b->setIconSize({18, 18});
        h->addWidget(b);
    }
    h->addWidget(muted("Move, turn, resize"), 1);
    page("Pose", {handles, check("Keep proportions when resizing", &m_canvas->settings.keepShape), check("Snap to the middle of the picture", &m_canvas->settings.snap),
                  muted("Shift: straight lines, steps of 15°.  Alt: resize around the turning point.")});
    auto* joint = check("Attached parts turn around their joint", &m_canvas->settings.joint);
    joint->setToolTip("Dragging an arm turns it. Without this, dragging moves it away from the body.");
    static_cast<QVBoxLayout*>(m_options->widget(0)->layout())->insertWidget(4, joint);
    auto* center = new QPushButton("Put It in the Middle");
    connect(center, &QPushButton::clicked, this, [this] {
        const int i = m_doc->selected();
        if (i < 0 || m_doc->part()->locked || !m_doc->part()->drawing(m_doc->frame()))
            return;
        const QPointF mid = QRectF(m_doc->part()->drawing(m_doc->frame())->rect()).center();
        editScene("Move Turning Point", [&](Project& p) {
            p.scenes[0].parts[i].movePivot(mid);
            return true;
        });
    });
    page("Turning Point", {muted("Drag the cross to the spot the part turns around, such as a shoulder. It counts for every frame, and the part itself stays where it is."), center});
    auto zoomButtons = [this] {
        auto* w = new QWidget;
        auto* l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        for (auto [text, id] : {std::pair{"Fit", "zoom-fit"}, {"100%", "zoom-100"}}) {
            auto* b = new QPushButton(text);
            connect(b, &QPushButton::clicked, m_actions.value(id), &QAction::trigger);
            l->addWidget(b);
        }
        l->addStretch();
        return w;
    };
    page("Hand", {muted("Drag to move your view. The middle mouse button does this with every tool."), zoomButtons()});
    page("Zoom", {muted("Click to come closer, right-click to go back. The mouse wheel does this with every tool."), zoomButtons()});
    // (in the order of Canvas::Tool)
    for (int i = 0; i < 3; ++i)
        m_options->addWidget(drawPage(i));
    auto& set = m_canvas->settings;
    auto swatches = [this] {
        auto* s = new Swatches(m_doc, false);
        connect(s, &Swatches::picked, this, &MainWindow::setColor);
        return s;
    };
    auto* gap = new QComboBox;
    gap->addItem("Leave gaps open", 0);
    gap->addItem("Close small gaps", 4);
    gap->addItem("Close medium gaps", 10);
    gap->addItem("Close large gaps", 24);
    gap->setAccessibleName("Gaps in the outline");
    connect(gap, &QComboBox::currentIndexChanged, this, [this, gap] { m_canvas->settings.fill.gap = gap->currentData().toInt(); });
    gap->setCurrentIndex(1);
    page("Fill", {swatches(), gap, muted("Click inside an outline of the selected part. Alt picks a color from the picture.")});
    page("Pick a Color", {swatches(), muted("Click anywhere in the picture to draw with that color.")});
    auto* hole = new QComboBox;
    hole->addItem("Hole behind it: decide by itself", int(Paint::Cut::Auto));
    hole->addItem("Hole behind it: close", int(Paint::Cut::Close));
    hole->addItem("Hole behind it: leave empty", int(Paint::Cut::Leave));
    hole->setAccessibleName("Hole behind the piece");
    hole->setToolTip("A piece from the middle of the picture leaves a hole. Closing it fills it with the colors around.");
    connect(hole, &QComboBox::currentIndexChanged, this, [this, hole] { m_canvas->settings.cut.hole = Paint::Cut::Hole(hole->currentData().toInt()); });
    page("Cut Out", {check("Round ends at the joint, so no gap opens", &set.cut.overlap), check("Stays attached to where it was cut from", &set.cutAttach), hole,
                     muted("Draw around a piece in one go, or click corner by corner. Enter closes the line, Esc starts over.")});
    auto* back = new QPushButton("Put All Back");
    back->setEnabled(false);
    connect(back, &QPushButton::clicked, m_canvas, &Canvas::putTracedBack);
    connect(m_canvas, &Canvas::tracedChanged, back, [this, back] { back->setEnabled(m_canvas->traced()); });
    page("Shift and Trace", {muted("Drag a green or red copy out of the way or on top of your drawing, then draw over it. Shift turns it. The real drawing doesn't change."), back});

    // Bend
    m_bendNone = new QWidget;
    auto* kinds2 = new QVBoxLayout(m_bendNone);
    kinds2->setContentsMargins(0, 0, 0, 0);
    const struct {
        const char *text, *icon, *tip;
        Asp::Bend::Kind kind;
    } ways[] = {{"Bones: click joints onto the picture", "bones", "For arms, legs and tails", Asp::Bend::Bones},
                {"Pins: hold some spots, drag others", "pin", "For hair, clothes and soft things", Asp::Bend::Pins},
                {"Grid: pull the picture into shape", "grid", "For faces, squashing and flags", Asp::Bend::Grid}};
    for (const auto& w : ways) {
        auto* b = new QPushButton(w.text);
        auto* a = new QAction(this);
        m_icons.append({a, w.icon});
        connect(a, &QAction::changed, b, [a, b] { b->setIcon(a->icon()); });
        b->setToolTip(w.tip);
        b->setStyleSheet("text-align: left;");
        const auto kind = w.kind;
        connect(b, &QPushButton::clicked, this, [this, kind] { setBend(kind); });
        kinds2->addWidget(b);
    }
    m_bendSome = new QWidget;
    auto* some = new QVBoxLayout(m_bendSome);
    some->setContentsMargins(0, 0, 0, 0);
    m_bendText = muted("");
    m_setUp = new QCheckBox("Set up: place and move joints");
    connect(m_setUp, &QCheckBox::toggled, this, [this](bool on) {
        m_canvas->settings.setUp = on;
        m_canvas->refresh();
        refreshRig();
    });
    m_stiff = new QSlider(Qt::Horizontal);
    m_stiff->setRange(10, 30);
    m_stiff->setAccessibleName("Soft or sharp bend");
    m_stiff->setToolTip("Left: like rubber. Right: a sharp bend at the joint.");
    connect(m_stiff, &QSlider::valueChanged, this, [this](int v) {
        const int i = m_doc->selected();
        if (!m_filling && i >= 0 && !m_doc->part()->locked)
            editScene("Soft or Sharp Bend", [&](Project& p) {
                p.scenes[0].parts[i].bend.stiff = v / 10.0;
                return true;
            }, "stiff");
    });
    auto* off = new QPushButton("Stop Bending");
    connect(off, &QPushButton::clicked, this, [this] { setBend(Asp::Bend::None); });
    auto* straight = new QPushButton("Straight Here");
    straight->setToolTip("Takes the bend out in this frame");
    connect(straight, &QPushButton::clicked, this, [this] { editPose("Straighten", {}, [](Asp::Pose& p) { p.bend.clear(); }); });
    auto* both = new QHBoxLayout;
    both->addWidget(straight);
    both->addWidget(off);
    for (QWidget* i : std::initializer_list<QWidget*>{m_setUp, m_stiff, m_bendText})
        some->addWidget(i);
    some->addLayout(both);
    page("Bend", {m_bendNone, m_bendSome});
    auto* pin = new QToolButton;
    pin->setDefaultAction(m_actions.value("pin"));
    pin->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    page("Pull", {check("The hand or foot keeps its angle", &set.keepAngle), check("Bend to the other side", &set.other), pin,
                  muted("Drag a hand or foot and the arm or leg follows. A pinned foot stays on its spot while you move the body.")});
    m_options->addWidget(m_camera = new CameraPanel(m_doc));
    for (int i = 0; i < m_options->count(); ++i) {
        QWidget* w = m_options->widget(i);
        m_options->removeWidget(w);
        m_options->insertWidget(i, scrolled(w));
    }
    m_options->setCurrentIndex(0);
    return m_options;
}

QWidget* MainWindow::drawPage(int which)
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(12, 10, 12, 10);
    v->setSpacing(6);
    const char* names[] = {"Brush", "Pencil", "Eraser"};
    v->addWidget(new QLabel(QString("<b>%1</b>").arg(names[which])));
    if (which < 2) {
        auto* s = new Swatches(m_doc, false);
        connect(s, &Swatches::picked, this, &MainWindow::setColor);
        v->addWidget(s);
    }
    auto* g = new QGridLayout;
    g->setVerticalSpacing(5);
    v->addLayout(g);
    auto& b = m_canvas->settings.brush[which];
    const QString key = QString("brush/%1/").arg(which);
    auto row = [&](const QString& name, int min, int max, int value, const QString& unit, const std::function<void(int)>& set) {
        const int r = g->rowCount();
        g->addWidget(new QLabel(name), r, 0);
        auto* s = new QSlider(Qt::Horizontal);
        auto* n = new QSpinBox;
        // Sizes: fine steps for thin lines, large ones for thick lines
        const bool curved = max > 200;
        auto out = [=](int t) { return curved ? int(std::lround(min + (max - min) * std::pow(t / 1000.0, 2.2))) : t; };
        auto in = [=](int x) { return curved ? int(std::lround(1000 * std::pow(double(x - min) / (max - min), 1 / 2.2))) : x; };
        s->setRange(curved ? 0 : min, curved ? 1000 : max);
        s->setAccessibleName(name);
        n->setRange(min, max);
        n->setSuffix(unit);
        n->setButtonSymbols(QAbstractSpinBox::NoButtons);
        n->setFixedWidth(58);
        n->setAccessibleName(name);
        n->setValue(value);
        s->setValue(in(value));
        connect(s, &QSlider::valueChanged, n, [n, out](int t) { n->setValue(out(t)); });
        connect(n, &QSpinBox::valueChanged, this, [this, s, in, set](int x) {
            const QSignalBlocker quiet(s);
            s->setValue(in(x));
            set(x);
            m_canvas->update();
        });
        g->addWidget(s, r, 1);
        g->addWidget(n, r, 2);
        return n;
    };
    auto* size = row("Size", 1, 500, int(std::lround(b.size)), "", [&b, key](int x) {
        b.size = x;
        QSettings().setValue(key + "size", x);
    });
    connect(m_canvas, &Canvas::brushSizeChanged, size, [size, &b] { size->setValue(int(std::lround(b.size))); });
    row("Strength", 1, 100, int(std::lround(b.opacity * 100)), "%", [&b, key](int x) {
        b.opacity = x / 100.0;
        QSettings().setValue(key + "opacity", b.opacity);
    });
    if (which != 1)
        row("Hardness", 0, 100, int(std::lround(b.hardness * 100)), "%", [&b, key](int x) {
            b.hardness = x / 100.0;
            QSettings().setValue(key + "hardness", b.hardness);
        });
    row("Calm lines", 0, 10, b.smooth, "", [&b, key](int x) {
        b.smooth = x;
        QSettings().setValue(key + "smooth", x);
    });
    auto* pressure = new QHBoxLayout;
    auto* l = new QLabel("Pen pressure:");
    pressure->addWidget(l);
    for (auto [text, value, name] : {std::tuple{"size", &b.pressureSize, "pressureSize"}, {"strength", &b.pressureOpacity, "pressureOpacity"}}) {
        auto* c = new QCheckBox(text);
        c->setChecked(*value);
        connect(c, &QCheckBox::toggled, this, [v = value, k = key + name](bool on) {
            *v = on;
            QSettings().setValue(k, on);
        });
        pressure->addWidget(c);
    }
    pressure->addStretch();
    v->addLayout(pressure);
    if (which < 2) {
        auto* each = new QCheckBox("New drawing in every frame I draw in");
        each->setToolTip("For drawing frame by frame. Without this, you change the drawing that this frame shows.");
        connect(each, &QCheckBox::toggled, this, [this, each](bool on) {
            m_canvas->settings.eachFrame = on;
            for (QCheckBox* c : m_options->findChildren<QCheckBox*>("each"))
                c->setChecked(on);
        });
        each->setObjectName("each");
        v->addWidget(each);
        auto* detail = new QComboBox;
        detail->setObjectName("detail");
        detail->setAccessibleName("Detail of new drawings");
        detail->setToolTip("How many pixels a new drawing has. More stays sharp when you make it larger or save in 4K, but needs more memory.");
        detail->addItem("New drawings: as fine as the picture", 1);
        detail->addItem("New drawings: 2 times finer", 2);
        detail->addItem("New drawings: 4 times finer", 4);
        detail->setCurrentIndex(std::max(0, detail->findData(m_canvas->settings.detail)));
        detail->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        connect(detail, &QComboBox::currentIndexChanged, this, [this](int i) {
            const int d = i == 0 ? 1 : i == 1 ? 2 : 4;
            m_canvas->settings.detail = d;
            QSettings().setValue("brush/detail", d);
            for (QComboBox* c : m_options->findChildren<QComboBox*>("detail"))
                c->setCurrentIndex(i);
        });
        v->addWidget(detail);
    }
    v->addStretch();
    return w;
}

void MainWindow::setBend(Asp::Bend::Kind kind)
{
    const Part* now = m_doc->part();
    const int i = m_doc->selected();
    if (!now || now->locked || !now->drawing(m_doc->frame()) || now->drawing(m_doc->frame())->empty())
        return say(now ? "This part is locked or empty." : "Click the part you want to bend first.");
    const QRectF box = now->drawing(m_doc->frame())->rect();
    editScene(kind == Asp::Bend::None ? "Stop Bending" : "Bend", [&](Project& p) {
        Part& part = p.scenes[0].parts[i];
        for (Asp::Pose& q : part.poses)
            q.bend.clear();
        part.bend = kind == Asp::Bend::Grid ? Bending::grid(box, 3, 3) : Asp::Bend{};
        part.bend.kind = kind;
        return true;
    });
    m_canvas->settings.setUp = kind == Asp::Bend::Bones;
    m_canvas->setJoint(-1);
    m_canvas->refresh();
    refreshRig();
}

void MainWindow::refreshRig()
{
    if (!m_bendNone)
        return;
    const Part* p = m_doc->part();
    const auto kind = p ? p->bend.kind : Asp::Bend::None;
    m_bendNone->setVisible(kind == Asp::Bend::None);
    m_bendSome->setVisible(kind != Asp::Bend::None);
    m_bendNone->setEnabled(p && !p->locked);
    m_bendSome->setEnabled(p && !p->locked);
    const bool bones = kind == Asp::Bend::Bones;
    if (bones && p->bend.points.size() < 2)
        m_canvas->settings.setUp = true;
    m_setUp->setVisible(bones);
    m_stiff->setVisible(bones);
    m_filling = true;
    m_setUp->setChecked(m_canvas->settings.setUp);
    m_setUp->setEnabled(bones && p->bend.points.size() >= 2);
    if (bones)
        m_stiff->setValue(int(std::lround(p->bend.stiff * 10)));
    m_filling = false;
    m_bendText->setText(bones && m_canvas->settings.setUp
                            ? "Click the joints one after another, such as shoulder, elbow, wrist. A new one grows from the orange one. Right-click takes a joint away. Untick the box when you are done."
                        : bones ? "Drag a joint to turn the bone before it. The Pull tool (R) moves the whole limb."
                        : kind == Asp::Bend::Pins ? "Click to put a pin in, drag pins to bend. Pins you don't move hold the picture in place. Right-click takes one out."
                                                 : "Drag the points. The picture follows smoothly.");
}

QWidget* MainWindow::makePose()
{
    auto* w = new QWidget;
    auto* g = new QGridLayout(w);
    g->setContentsMargins(12, 10, 12, 10);
    g->setVerticalSpacing(4);
    m_poseTitle = new QLabel;
    g->addWidget(m_poseTitle, 0, 0, 1, 3);
    auto number = [](const QString& prefix, const QString& suffix, double range, const QString& name) {
        auto* s = new QDoubleSpinBox;
        s->setRange(-range, range);
        s->setDecimals(1);
        s->setPrefix(prefix);
        s->setSuffix(suffix);
        s->setKeyboardTracking(false);
        s->setAlignment(Qt::AlignRight);
        s->setAccessibleName(name);
        s->setMinimumWidth(92);
        return s;
    };
    m_x = number("X  ", "", 1e6, "Position across");
    m_y = number("Y  ", "", 1e6, "Position down");
    m_w = number("W  ", "%", 1e5, "Width");
    m_hgt = number("H  ", "%", 1e5, "Height");
    m_angle = number("", QString(QChar(0x00b0)), 1e6, "Angle");
    m_px = number("X  ", "%", 1e5, "Turning point across");
    m_py = number("Y  ", "%", 1e5, "Turning point down");
    m_slant = number("", QString(QChar(0x00b0)), 89, "Slant");
    m_opacity = number("", "%", 100, "Opacity");
    m_opacity->setRange(0, 100);
    m_opacity->setDecimals(0);
    m_order = number("", "", 500, "Places in front");
    m_order->setDecimals(0);
    m_order->setToolTip("So many places nearer to the viewer than in the timeline, from this frame on. Negative: farther back.");
    int row = 1;
    for (auto [name, a, b] : {std::tuple{"Position", m_x, m_y}, {"Size", m_w, m_hgt}, {"Angle, slant", m_angle, m_slant}, {"Opacity, front", m_opacity, m_order}, {"Turning point", m_px, m_py}}) {
        g->addWidget(new QLabel(name), row, 0);
        g->addWidget(a, row, 1);
        if (b)
            g->addWidget(b, row, 2);
        ++row;
    }
    m_parent = new QComboBox;
    m_parent->setAccessibleName("Attached to");
    m_parent->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    g->addWidget(new QLabel("Attached to"), row, 0);
    g->addWidget(m_parent, row++, 1, 1, 2);
    connect(m_parent, &QComboBox::activated, this, [this] {
        const int i = m_doc->selected(), to = m_doc->scene().indexOf(m_parent->currentData().toString());
        if (i < 0 || m_doc->part()->locked || to == m_doc->scene().parentOf(i))
            return;
        editScene(to < 0 ? "Detach Part" : "Attach Part", [&](Project& p) {
            p.scenes[0].attach(i, to, m_doc->frame(), to < 0);
            return true;
        });
    });
    m_way = new QComboBox;
    m_way->addItems({"Hold until the next pose", "Move there evenly", "Start slowly", "End slowly", "Start and end slowly"});
    m_way->setAccessibleName("To the next pose");
    m_way->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    g->addWidget(new QLabel("To next pose"), row, 0);
    g->addWidget(m_way, row++, 1, 1, 2);
    connect(m_way, &QComboBox::activated, this, [this](int way) {
        const int from = m_doc->rangeFrom() ? m_doc->rangeFrom() : m_doc->frame(), to = m_doc->rangeFrom() ? m_doc->rangeTo() : from;
        editScene("Way to Next Pose", [&](Project& p) {
            for (int i : chosen()) {
                Part& part = p.scenes[0].parts[i];
                if (part.locked)
                    continue;
                part.poses[part.poseIndex(from)].move = Asp::Pose::Move(way);
                for (Asp::Pose& q : part.poses)
                    if (q.frame >= from && q.frame <= to)
                        q.move = Asp::Pose::Move(way);
            }
            return !chosen().isEmpty();
        });
    });
    m_between = new QSlider(Qt::Horizontal);
    m_between->setRange(0, 100);
    m_between->setValue(50);
    m_between->setAccessibleName("In between");
    m_between->setToolTip("Makes a pose in this frame between the one before and the one after. Left: more like the one before.");
    g->addWidget(new QLabel("In between"), row, 0);
    g->addWidget(m_between, row++, 1, 1, 2);
    connect(m_between, &QSlider::valueChanged, this, [this](int v) {
        if (!m_filling)
            between(v);
    });
    connect(m_between, &QSlider::sliderPressed, this, [this] { between(m_between->value()); });
    auto* checks = new QHBoxLayout;
    auto* family = new QCheckBox("With what is attached");
    QAction* fa = m_actions.value("family");
    family->setToolTip(fa->toolTip());
    family->setChecked(fa->isChecked());
    connect(family, &QCheckBox::toggled, fa, &QAction::setChecked);
    connect(fa, &QAction::toggled, family, &QCheckBox::setChecked);
    m_pinned = new QCheckBox("Pinned");
    m_pinned->setToolTip("Stays on its spot in the picture while the body moves, such as a foot on the ground (K)");
    connect(m_pinned, &QCheckBox::clicked, m_actions.value("pin"), &QAction::trigger);
    checks->addWidget(family);
    checks->addWidget(m_pinned);
    checks->addStretch();
    g->addLayout(checks, row++, 0, 1, 3);
    m_rangeText = muted("");
    g->addWidget(m_rangeText, row++, 0, 1, 3);
    auto* buttons = new QHBoxLayout;
    for (auto [text, id] : {std::pair{"Reset Pose", "pose-reset"}, {"Remove Pose", "pose-remove"}}) {
        auto* b = new QPushButton(text);
        QAction* a = m_actions.value(id);
        connect(b, &QPushButton::clicked, a, &QAction::trigger);
        connect(a, &QAction::changed, b, [a, b] { b->setEnabled(a->isEnabled()); });
        buttons->addWidget(b);
    }
    buttons->addStretch();
    g->addLayout(buttons, row, 0, 1, 3);
    g->setRowStretch(row + 1, 1);
    g->setColumnStretch(1, 1);
    g->setColumnStretch(2, 1);
    auto on = [this](QDoubleSpinBox* s, const QString& name, const std::function<void(Asp::Pose&, double)>& change) {
        connect(s, &QDoubleSpinBox::valueChanged, this, [=](double v) {
            if (!m_filling)
                editPose(name, s->accessibleName(), [&](Asp::Pose& p) { change(p, v); });
        });
    };
    on(m_x, "Move", [](Asp::Pose& p, double v) { p.pos.setX(v); });
    on(m_y, "Move", [](Asp::Pose& p, double v) { p.pos.setY(v); });
    on(m_angle, "Turn", [](Asp::Pose& p, double v) { p.angle = v; });
    on(m_slant, "Slant", [](Asp::Pose& p, double v) { p.slant = v; });
    on(m_opacity, "Opacity", [](Asp::Pose& p, double v) { p.opacity = v / 100; });
    on(m_order, "In Front or Behind", [](Asp::Pose& p, double v) { p.order = int(v); });
    auto sized = [this](double& a, double& b, double v) {
        v = std::abs(v) < 0.5 ? std::copysign(0.5, v) : v;
        if (m_canvas->settings.keepShape && a != 0)
            b *= v / 100 / a;
        a = v / 100;
    };
    on(m_w, "Resize", [sized](Asp::Pose& p, double v) { sized(p.sx, p.sy, v); });
    on(m_hgt, "Resize", [sized](Asp::Pose& p, double v) { sized(p.sy, p.sx, v); });
    for (QDoubleSpinBox* s : {m_px, m_py})
        connect(s, &QDoubleSpinBox::valueChanged, this, [this, s](double v) {
            const Part* p = m_doc->part();
            if (m_filling || !p || p->locked || !p->drawing(m_doc->frame()))
                return;
            const QRectF box = p->drawing(m_doc->frame())->rect();
            QPointF to = p->pivot;
            s == m_px ? to.setX(box.x() + box.width() * v / 100) : to.setY(box.y() + box.height() * v / 100);
            const int i = m_doc->selected();
            editScene("Move Turning Point", [&](Project& n) {
                n.scenes[0].parts[i].movePivot(to);
                n.scenes[0].parts[i].pivotSet = true;
                return true;
            }, "pivot" + s->accessibleName());
        });
    return scrolled(w);
}

QWidget* MainWindow::makeTimeline()
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto* bar = new QWidget;
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(6, 2, 10, 2);
    h->setSpacing(3);
    auto* plus = new QToolButton;
    auto* fresh = new QAction("Import a picture as a new part", this);
    m_icons.append({fresh, "plus"});
    connect(fresh, &QAction::triggered, m_actions.value("import"), &QAction::trigger);
    plus->setDefaultAction(fresh);
    h->addWidget(plus);
    auto* draw = new QToolButton;
    draw->setDefaultAction(m_actions.value("new-part"));
    h->addWidget(draw);
    for (const char* id : {"delete", "", "pose-prev", "pose-add", "pose-next"}) {
        if (!*id) {
            h->addSpacing(14);
            continue;
        }
        auto* b = new QToolButton;
        b->setDefaultAction(m_actions.value(id));
        h->addWidget(b);
    }
    h->addStretch();
    m_lengthText = muted("");
    m_lengthText->setWordWrap(false);
    h->addWidget(m_lengthText);
    h->addSpacing(16);
    auto* z = muted("Zoom");
    z->setWordWrap(false);
    h->addWidget(z);
    m_width = new QSlider(Qt::Horizontal);
    m_width->setRange(4, 60);
    m_width->setValue(m_timeline->frameWidth());
    m_width->setFixedWidth(120);
    m_width->setAccessibleName("Zoom of the timeline");
    connect(m_width, &QSlider::valueChanged, m_timeline, &Timeline::setFrameWidth);
    h->addWidget(m_width);
    v->addWidget(bar);
    v->addWidget(m_timeline, 1);
    return w;
}

QDockWidget* MainWindow::dock(const QString& id, const QString& title, QWidget* inside)
{
    auto* d = new QDockWidget(title, this);
    d->setObjectName(id);
    inside->setObjectName("panel");
    inside->setAttribute(Qt::WA_StyledBackground);
    d->setWidget(inside);
    auto* head = new PanelHead(d);
    d->setTitleBarWidget(head);
    auto look = [this, d, head] { QTimer::singleShot(0, head, [this, d, head] { head->setTabbed(!d->isFloating() && !tabifiedDockWidgets(d).isEmpty()); }); };
    connect(d, &QDockWidget::visibilityChanged, head, look);
    connect(d, &QDockWidget::dockLocationChanged, head, look);
    connect(d, &QDockWidget::topLevelChanged, head, look);
    m_docks.append(d);
    return d;
}

void MainWindow::makePanels()
{
    auto* middle = new QWidget;
    auto* row = new QHBoxLayout(middle);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(2);
    row->addWidget(m_toolColumn = makeTools());
    auto* right = new QVBoxLayout;
    right->setSpacing(0);
    right->addWidget(m_canvas, 1);
    auto* bar = new QWidget;
    bar->setObjectName("panel");
    bar->setAttribute(Qt::WA_StyledBackground);
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(10, 3, 10, 3);
    m_zoomText = new QLabel;
    m_zoomText->setMinimumWidth(48);
    m_where = new QLabel;
    m_hint = new QLabel;
    m_hint->setProperty("muted", true);
    m_hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_hint->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    h->addWidget(m_zoomText);
    h->addSpacing(10);
    h->addWidget(m_where);
    h->addWidget(m_hint, 1);
    right->addWidget(bar);
    row->addLayout(right, 1);
    m_home = new HomePage;
    connect(m_home, &HomePage::newWanted, m_actions.value("new"), &QAction::trigger);
    connect(m_home, &HomePage::openWanted, m_actions.value("open"), &QAction::trigger);
    connect(m_home, &HomePage::lessonsWanted, this, [this] {
        if (QAction* a = m_actions.value("lessons"))
            a->trigger();
    });
    connect(m_home, &HomePage::backWanted, this, [this] { showHome(false); });
    connect(m_home, &HomePage::projectWanted, this, &MainWindow::openFile);
    connect(m_home, &HomePage::filesDropped, this, [this](const QStringList& f) { f.size() == 1 ? openFile(f[0]) : void(importPictures(f)); });
    connect(m_home, &HomePage::forgetWanted, this, &MainWindow::forget);
    connect(m_home, &HomePage::forgetAllWanted, this, [this] {
        if (QMessageBox::question(this, "Recent Projects", "Empty the list of recent projects?\n\nThe projects themselves stay where they are.") == QMessageBox::Yes)
            forget({});
    });
    m_middle = new QStackedWidget;
    m_middle->addWidget(middle);
    m_middle->addWidget(m_home);
    setCentralWidget(m_middle);
    dock("options", "Tool Options", makeToolOptions());
    dock("pose", "Pose", makePose());
    dock("timeline", "Timeline", makeTimeline());
    m_drawings = new DrawingsPanel(m_doc, {m_actions.value("drawing-new"), m_actions.value("drawing-copy"), m_actions.value("drawing-delete")});
    dock("drawings", "Drawings", scrolled(m_drawings));
    m_color = new ColorPanel(m_doc);
    connect(m_color, &ColorPanel::changed, this, &MainWindow::setColor);
    dock("color", "Color", scrolled(m_color));
    auto command = [this](const QString& id) { return m_actions.value(id); };
    m_character = new CharacterPanel(m_doc, command);
    dock("character", "Character", scrolled(m_character));
    m_sound = new SoundPanel(m_doc, command);
    dock("sound", "Sound", scrolled(m_sound));
    m_scene = new ScenePanel(m_doc, command);
    dock("scene", "Scene", scrolled(m_scene));
}

void MainWindow::layout(bool drawing)
{
    setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
    setCorner(Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
    QDockWidget *options = m_docks[0], *pose = m_docks[1], *time = m_docks[2], *drawings = m_docks[3], *color = m_docks[4], *character = m_docks[5], *sound = m_docks[6], *scene = m_docks[7];
    for (QDockWidget* d : m_docks) {
        d->setFloating(false);
        removeDockWidget(d);
    }
    addDockWidget(Qt::RightDockWidgetArea, options);
    addDockWidget(Qt::RightDockWidgetArea, pose);
    addDockWidget(Qt::BottomDockWidgetArea, time);
    const bool wide = (m_shown ? width() : screen()->availableSize().width()) >= 1500; // on a small screen it stands behind the pose
    addDockWidget(wide ? Qt::LeftDockWidgetArea : Qt::RightDockWidgetArea, scene);
    tabifyDockWidget(options, character);
    tabifyDockWidget(character, sound);
    tabifyDockWidget(pose, drawings);
    tabifyDockWidget(drawings, color);
    if (!wide)
        tabifyDockWidget(color, scene);
    for (QDockWidget* d : m_docks)
        d->show();
    (drawing ? drawings : pose)->raise();
    options->raise();
    // (sizes only hold once the window has its own)
    auto sizes = [=] {
        resizeDocks({time}, {std::clamp(height() * 3 / 10, 180, 340)}, Qt::Vertical);
        resizeDocks({options, pose}, {320, 320}, Qt::Horizontal);
        if (wide)
            resizeDocks({scene}, {236}, Qt::Horizontal);
        resizeDocks({options, pose}, {400, 330}, Qt::Vertical);
        (drawing ? drawings : pose)->raise();
        options->raise();
    };
    sizes();
    if (m_shown)
        QTimer::singleShot(0, this, sizes);
}

void MainWindow::fillLayouts()
{
    m_layouts->clear();
    connect(m_layouts->addAction("Animate"), &QAction::triggered, this, [this] { layout(false); });
    connect(m_layouts->addAction("Draw"), &QAction::triggered, this, [this] { layout(true); });
    QSettings s;
    s.beginGroup("layouts");
    const QStringList own = s.childKeys();
    for (const QString& key : own) {
        const QString name = QString::fromUtf8(QByteArray::fromHex(key.toLatin1())); // (any name is possible)
        const QByteArray state = s.value(key).toByteArray();
        connect(m_layouts->addAction(QString(name).replace("&", "&&")), &QAction::triggered, this, [this, state] { restoreState(state, kLayoutVersion); });
    }
    m_layouts->addSeparator();
    connect(m_layouts->addAction("Save Layout As…"), &QAction::triggered, this, [this] {
        const QString name = QInputDialog::getText(this, "Save Layout", "Name").trimmed();
        if (!name.isEmpty())
            QSettings().setValue("layouts/" + name.toUtf8().toHex(), saveState(kLayoutVersion));
    });
    QMenu* gone = m_layouts->addMenu("Delete Layout");
    gone->setEnabled(!own.isEmpty());
    for (const QString& key : own)
        connect(gone->addAction(QString::fromUtf8(QByteArray::fromHex(key.toLatin1())).replace("&", "&&")), &QAction::triggered, this,
                [key] { QSettings().remove("layouts/" + key); });
}

void MainWindow::refreshIcons()
{
    for (const auto& [a, name] : m_icons)
        a->setIcon(Theme::icon(a == m_actions.value("play") && a->isChecked() ? QString("pause") : name));
}

void MainWindow::refreshState()
{
    const Project& p = m_doc->project();
    const Scene& s = m_doc->scene();
    setWindowTitle(p.name + "[*] – AnimationStationPlus");
    setWindowModified(m_doc->dirty());
    auto step = [this](const char* id, const QString& word, const QString& name) {
        QAction* a = m_actions.value(id);
        a->setEnabled(!name.isEmpty());
        a->setText(name.isEmpty() ? word : word + " " + name);
    };
    step("undo", "&Undo", m_doc->undoName());
    step("redo", "&Redo", m_doc->redoName());
    const Part* part = m_doc->part();
    const bool free = part && !part->locked;
    for (const char* id : {"rename", "duplicate", "forward", "backward", "pose-prev", "pose-next", "copy"})
        m_actions.value(id)->setEnabled(part);
    const bool backdrop = part && part->kind == Part::Base && part->role == "background";
    for (const char* id : {"roles", "movements", "movement-save", "walk", "blink", "breathe", "swing"})
        m_actions.value(id)->setEnabled(part && !backdrop);
    m_actions.value("character-save")->setEnabled(!selectedCharacter().isEmpty());
    const bool clip = m_doc->sound();
    for (const char* id : {"sound-split", "sound-delete", "sound-length"})
        m_actions.value(id)->setEnabled(clip);
    m_actions.value("lips")->setEnabled(std::any_of(s.sounds.begin(), s.sounds.end(), [](const SoundTrack& t) { return !t.clips.isEmpty(); }));
    for (const char* id : {"delete", "pose-add", "pose-reset", "to-frames", "front-here", "behind-here", "pin", "import-drawings", "drawing-copy", "drawing-rename"})
        m_actions.value(id)->setEnabled(free);
    if (clip)
        m_actions.value("delete")->setEnabled(true);
    if (m_doc->cameraSelected()) {
        m_actions.value("pose-add")->setEnabled(true);
        m_actions.value("delete")->setEnabled(s.camera.hasKey(m_doc->frame()));
    }
    m_actions.value("paste")->setEnabled(!m_copied.isEmpty());
    m_actions.value("detach")->setEnabled(free && !part->parent.isEmpty());
    m_actions.value("select-up")->setEnabled(part && !part->parent.isEmpty());
    for (const char* id : {"drawing-delete", "drawing-prev", "drawing-next"})
        m_actions.value(id)->setEnabled(free && part->drawings.size() > 1);
    if (m_attach)
        m_attach->setEnabled(free);
    if (m_canvas->settings.setUp && (!part || part->bend.kind != Asp::Bend::Bones || (m_canvas->joint() < 0 && part->bend.points.size() > 1)))
        m_canvas->settings.setUp = false; // another part: bend, don't place joints
    refreshRig();
    if (const QString speed = p.rate.text() + " FPS"; speed != m_speed->text()) {
        m_speed->setText(speed);
        fitBar();
    }
    m_lengthText->setText(QString("%1 frames  ·  %2 s").arg(s.length).arg(s.length / p.rate.fps(), 0, 'f', 2));
    m_filling = true;
    m_frame->setMaximum(s.length);
    m_start->setMaximum(s.length);
    m_stop->setMaximum(s.length);
    m_start->setValue(s.loopStart);
    m_stop->setValue(s.loopStop);
    m_filling = false;
    refreshFrame();
    if (atHome())
        lockForHome();
}

void MainWindow::refreshFrame()
{
    m_filling = true;
    m_frame->setValue(m_doc->frame());
    m_filling = false;
    m_zoomText->setText(QString::number(std::lround(m_canvas->zoom() * devicePixelRatioF() * 100)) + "%");
    const Part* part = m_doc->part();
    m_where->setText((part ? part->name + "   " : m_doc->cameraSelected() ? QString("Camera   ") : QString()) + QString("Frame %1").arg(m_doc->frame()));
    m_actions.value("pose-remove")->setEnabled(part && !part->locked && part->poses.size() > 1 && part->hasPose(m_doc->frame()));
    if (m_doc->cameraSelected()) {
        m_actions.value("pose-remove")->setEnabled(m_doc->scene().camera.hasKey(m_doc->frame()));
        m_actions.value("delete")->setEnabled(m_doc->scene().camera.hasKey(m_doc->frame()));
    }
    QString hint;
    m_actions.value("repeat")->setEnabled(part && m_doc->rangeFrom() > 0);
    m_actions.value("choose-none")->setEnabled(m_doc->rangeFrom() > 0);
    if (!m_said.isEmpty())
        hint = m_said;
    else if (m_play.isActive())
        hint = "Playing. Press the space bar to stop.";
    else if (m_canvas->tool() == Canvas::Camera)
        hint = "Drag to move the camera. Shift and up or down zooms, Ctrl tilts.";
    else if (part && part->locked)
        hint = "This is locked. Click its lock in the Scene panel to change it.";
    else if (part && part->hidden)
        hint = "This part is hidden. Click its eye in the timeline to show it.";
    else if (part && m_canvas->tool() == Canvas::Pose && part->kind == Part::Base)
        hint = "Drag to move all of it. A click takes one part.";
    else if (part && m_canvas->tool() == Canvas::Pose && part->kind == Part::Bone && part->pose(m_doc->frame()).pin == Asp::Pose::Free)
        hint = Bending::isHand(m_doc->scene(), m_doc->selected()) ? "Drag it and the limb follows. Its white dot turns it."
                                                                  : "Drag to turn it. The white dot pulls the limb.";
    else if (part && m_canvas->tool() == Canvas::Pose)
        hint = part->pose(m_doc->frame()).pin != Asp::Pose::Free ? "Pinned: it stays here while the body moves. Drag it to a new spot, or press K to take the pin out."
            : !part->parent.isEmpty() && m_canvas->settings.joint ? "Drag to turn it around its joint. Corners resize."
                                                                  : "Drag to move. Corners resize. The round handle turns.";
    else if (Canvas::draws(m_canvas->tool()))
        hint = part ? "Drawing on \"" + part->name + "\". F7 starts a new drawing in this frame." : QString("Draw anywhere: it becomes a new part.");
    else if (m_canvas->tool() == Canvas::Cut)
        hint = part ? "Draw around the piece of \"" + part->name + "\" that should become a part of its own." : QString("Click the part you want to cut first.");
    else if (m_canvas->tool() == Canvas::Reach)
        hint = "Drag a hand or a foot.";
    else if (part && m_canvas->tool() == Canvas::Pivot)
        hint = "Drag the cross to the spot the part turns around.";
    m_hint->setText(hint);
    refreshPose();
}

void MainWindow::refreshPose()
{
    if (m_play.isActive())
        return; // (many times a second for nothing)
    const Part* p = m_doc->part();
    const Drawing* d = p ? p->drawing(m_doc->frame()) : nullptr;
    const int self = m_doc->selected();
    const Scene& sc = m_doc->scene();
    m_filling = true;
    m_poseTitle->setText(p ? QString("<b>%1</b>&nbsp;&nbsp;frame %2").arg(p->name.toHtmlEscaped()).arg(m_doc->frame()) : QString("Click a part to pose it"));
    for (QWidget* s : std::initializer_list<QWidget*>{m_x, m_y, m_w, m_hgt, m_angle, m_px, m_py, m_slant, m_opacity, m_order, m_parent, m_way, m_pinned})
        s->setEnabled(p && d && !p->locked);
    if (p && p->kind != Part::Picture) { // a bone only turns; a base has no picture to measure its turning point in
        for (QWidget* s : std::initializer_list<QWidget*>{m_px, m_py, m_opacity, m_order, m_parent})
            s->setEnabled(false);
        const int up = sc.parentOf(self);
        if (p->kind == Part::Bone)
            for (QWidget* s : std::initializer_list<QWidget*>{m_w, m_hgt, m_slant})
                s->setEnabled(false);
        if (p->kind == Part::Bone && up >= 0 && sc.parts[up].kind == Part::Bone)
            for (QWidget* s : std::initializer_list<QWidget*>{m_x, m_y})
                s->setEnabled(false);
    }
    m_parent->clear();
    m_parent->addItem("nothing");
    for (int i = 0; self >= 0 && i < sc.parts.size(); ++i)
        if (sc.canAttach(self, i))
            m_parent->addItem(sc.parts[i].name, sc.parts[i].id);
    m_parent->setCurrentIndex(p && !p->parent.isEmpty() ? std::max(0, m_parent->findData(p->parent)) : 0);
    m_between->setEnabled(p && !p->locked && p->poses.first().frame < p->lookFrame(m_doc->frame()) && p->poses.last().frame > p->lookFrame(m_doc->frame()));
    if (m_rangeText)
        m_rangeText->setText(m_doc->rangeFrom() ? QString("Frames %1 to %2 are chosen: a change of this part in one of them happens in all.").arg(m_doc->rangeFrom()).arg(m_doc->rangeTo()) : QString());
    m_rangeText->setVisible(m_doc->rangeFrom() > 0);
    if (p && d) {
        const Asp::Pose q = p->pose(m_doc->frame());
        m_x->setValue(q.pos.x());
        m_y->setValue(q.pos.y());
        m_w->setValue(q.sx * 100);
        m_hgt->setValue(q.sy * 100);
        m_angle->setValue(q.angle);
        m_px->setValue(100 * (p->pivot.x() - d->at.x()) / d->image.width());
        m_py->setValue(100 * (p->pivot.y() - d->at.y()) / d->image.height());
        m_slant->setValue(q.slant);
        m_opacity->setValue(q.opacity * 100);
        m_order->setValue(q.order);
        m_way->setCurrentIndex(p->poses[p->poseIndex(m_doc->frame())].move);
        m_pinned->setChecked(q.pin != Asp::Pose::Free);
    }
    m_filling = false;
}

void MainWindow::jumpPose(int direction)
{
    const Part* p = m_doc->part();
    if (!p)
        return;
    int to = 0;
    for (const Asp::Pose& q : p->poses)
        if (direction < 0 ? q.frame < m_doc->frame() : (q.frame > m_doc->frame() && !to))
            to = q.frame;
    if (to)
        m_doc->setFrame(to);
}

void MainWindow::setPlaying(bool on)
{
    if (on == m_play.isActive())
        return;
    if (on) {
        const Scene& s = m_doc->scene();
        if (m_doc->frame() < s.loopStart || m_doc->frame() >= s.loopStop)
            m_doc->setFrame(s.loopStart);
        m_playFrom = m_doc->frame();
        m_clock.start();
        m_play.start(std::clamp(int(500 / m_doc->project().rate.fps()), 4, 20));
        startSound();
    } else {
        m_play.stop();
        m_out.stop();
        m_sounding = false;
    }
    m_drawings->setPaused(on);
    m_character->setPaused(on);
    m_sound->setPaused(on);
    m_scene->setPaused(on);
    m_camera->setPaused(on);
    m_canvas->setPlaying(on);
    if (!on) {
        m_drawings->refresh();
        m_character->refresh();
        m_sound->refresh();
    }
    m_actions.value("play")->setText(on ? "&Pause" : "&Play");
    refreshIcons();
    refreshFrame();
}

void MainWindow::startSound()
{
    const Scene& s = m_doc->scene();
    m_out.stop();
    m_playFrom = m_doc->frame();
    m_clock.start();
    m_playing = s.sounds;
    m_sounding = Mixing::audible(s.sounds)
        && m_out.start(Mixing::feed(s.sounds, m_doc->project().rate, m_playFrom, s.loopStart, s.loopStop, m_actions.value("loop")->isChecked()));
}

void MainWindow::hearFrame()
{
    // A short piece while going through the frames: that is how the right frame for a sound is found
    if (m_play.isActive() || !isActiveWindow() || !m_actions.value("sound-scrub")->isChecked() || !Mixing::audible(m_doc->scene().sounds))
        return;
    const int f = m_doc->frame();
    const Rate r = m_doc->project().rate;
    m_out.start(Mixing::feed(m_doc->scene().sounds, r, f, f, f + std::max(1, int(std::ceil(0.08 * r.fps()))) - 1, false));
}

void MainWindow::playTick()
{
    // By what has come out of the speaker, or by the clock: when drawing is slow, frames are skipped and the speed stays right.
    const Scene& s = m_doc->scene();
    const double time = !m_sounding ? m_clock.nsecsElapsed() / 1e9 : m_out.finished() ? 1e6 : std::max(0.0, m_out.heard());
    int f = m_playFrom + int(std::min(1e8, time * m_doc->project().rate.fps() + 1e-6));
    if (f > s.loopStop) {
        if (!m_actions.value("loop")->isChecked()) {
            m_doc->setFrame(s.loopStop);
            m_actions.value("play")->setChecked(false);
            return;
        }
        f = s.loopStart + (f - s.loopStart) % (s.loopStop - s.loopStart + 1);
    }
    m_doc->setFrame(f);
}

int MainWindow::importLayers(const QString& file, bool ask)
{
    QFile f(file);
    Psd::File psd;
    QString why = f.open(QIODevice::ReadOnly) ? QString() : f.errorString();
    if (!why.isEmpty() || !Psd::read(f.readAll(), &psd, &why)) {
        QMessageBox::warning(this, "Import Layers", "\"" + QFileInfo(file).fileName() + "\" could not be opened.\n\n" + why);
        return 0;
    }
    LayersDialog d(psd, QFileInfo(file).completeBaseName(), this);
    if (ask && psd.layers.size() > 1 && d.exec() != QDialog::Accepted)
        return 0;
    const QList<Part> parts = d.parts(m_doc->project());
    if (parts.isEmpty())
        return 0;
    editScene("Import Layers", [&](Project& p) {
        p.scenes[0].parts = parts + p.scenes[0].parts;
        for (int i = 0; i < parts.size(); ++i)
            p.scenes[0].toView(&p.scenes[0].parts[i], m_doc->frame());
        return true;
    });
    m_doc->select(parts.first().id);
    say("Now drag each part onto the one it belongs to in the timeline, and put its turning point on the joint.");
    return int(parts.size());
}

void MainWindow::importDrawings(const QStringList& files)
{
    const int i = m_doc->selected();
    if (i < 0 || m_doc->part()->locked)
        return;
    QStringList problems;
    editScene("Import Drawings", [&](Project& p) {
        Part& part = p.scenes[0].parts[i];
        const QPointF mid = QRectF(part.drawing(m_doc->frame())->rect()).center();
        const int before = int(part.drawings.size());
        for (const QString& f : files) {
            QString why;
            const QImage img = readPicture(f, &why);
            if (img.isNull()) {
                problems << why;
                continue;
            }
            // With its middle on the middle of the drawing that shows now
            if (const auto d = Drawing::fromImage(QFileInfo(f).completeBaseName(), img, {}, (mid - QPointF(img.width(), img.height()) / 2).toPoint()))
                part.drawings.append(d);
        }
        return part.drawings.size() > before;
    });
    if (!problems.isEmpty())
        QMessageBox::warning(this, "Import Drawings", "This could not be opened:\n\n" + problems.join('\n'));
}

int MainWindow::importPictures(const QStringList& all)
{
    QStringList files, sounds;
    int layered = 0;
    for (const QString& file : all) {
        if (isSound(file)) {
            sounds << file;
            continue;
        }
        QFile f(file);
        if (f.open(QIODevice::ReadOnly) && Psd::isPsd(f.read(4)))
            layered += importLayers(file);
        else
            files << file;
    }
    if (!sounds.isEmpty())
        layered += importSounds(sounds);
    if (files.isEmpty())
        return layered;
    Project next = m_doc->project();
    Scene& s = next.scenes[0];
    QStringList problems;
    QString last;
    int count = 0;
    for (const QString& file : files) {
        QString why;
        const QImage img = readPicture(file, &why);
        if (img.isNull()) {
            problems << why;
            continue;
        }
        Part p = picturePart(QFileInfo(file).completeBaseName(), img, next);
        if (p.drawings.isEmpty()) {
            problems << QFileInfo(file).fileName() + ": not enough memory";
            continue;
        }
        s.toView(&p, m_doc->frame());
        s.parts.prepend(p);
        last = p.id;
        ++count;
    }
    if (count) {
        m_doc->apply(next, count == 1 ? "Import Picture" : "Import Pictures");
        m_doc->select(last);
    }
    if (!problems.isEmpty())
        QMessageBox::warning(this, "Import Picture", "This could not be opened:\n\n" + problems.join('\n'));
    return count + layered;
}

void MainWindow::openFile(const QString& file)
{
    if (QFileInfo(file).suffix().compare(ProjectFile::kSuffix, Qt::CaseInsensitive) == 0) {
        if (maybeSave())
            open(file);
    } else {
        importPictures({file});
    }
}

void MainWindow::open(const QString& file)
{
    m_actions.value("play")->setChecked(false);
    Project p;
    QString why;
    QStringList notes;
    if (!ProjectFile::load(file, &p, &why, &notes)) {
        QMessageBox::warning(this, "Open Project", "\"" + QFileInfo(file).fileName() + "\" could not be opened.\n\n" + why);
        return;
    }
    waitForAutosave();
    m_recovery->clear();
    m_doc->reset(p, file, true);
    m_canvas->fit();
    remember(file);
    happened("event:opened");
    if (!notes.isEmpty())
        QMessageBox::information(this, "Open Project", notes.join("\n\n"));
}

void MainWindow::remember(const QString& file)
{
    QSettings s;
    QStringList r = s.value("recent").toStringList();
    r.removeAll(file);
    r.prepend(file);
    r = r.mid(0, 40);
    s.setValue("recent", r);
    QVariantMap times = s.value("recentTimes").toMap();
    times.insert(file, QDateTime::currentDateTime());
    for (const QString& k : times.keys())
        if (!r.contains(k))
            times.remove(k);
    s.setValue("recentTimes", times);
}

void MainWindow::forget(const QString& file)
{
    QSettings s;
    QStringList r = s.value("recent").toStringList();
    file.isEmpty() ? r.clear() : void(r.removeAll(file));
    s.setValue("recent", r);
    fillHome();
}

void MainWindow::fillHome()
{
    QSettings s;
    QHash<QString, QDateTime> times;
    const QVariantMap m = s.value("recentTimes").toMap();
    for (auto i = m.begin(); i != m.end(); ++i)
        times.insert(i.key(), i.value().toDateTime());
    m_home->setRecent(s.value("recent").toStringList(), times);
}

bool MainWindow::atHome() const { return m_middle->currentWidget() == m_home; }

void MainWindow::showHome(bool on)
{
    if (on == atHome())
        return;
    setUpdatesEnabled(false);
    if (on) {
        m_actions.value("play")->setChecked(false);
        m_goBack = m_goBack || m_shown;
        // (before the window was there its panels have no real sizes yet)
        m_homeLayout = m_shown ? saveState(kLayoutVersion) : QSettings().value("window/layout").toByteArray();
        for (QDockWidget* d : m_docks)
            d->hide();
        for (QToolBar* t : findChildren<QToolBar*>())
            t->hide();
        fillHome();
        m_home->setBack(m_goBack ? m_doc->project().name : QString());
        m_home->setLessons(m_actions.contains("lessons"));
        m_middle->setCurrentWidget(m_home);
        lockForHome();
        happened("event:home");
    } else {
        m_goBack = true;
        m_middle->setCurrentIndex(0);
        for (QAction* a : m_homeLocked)
            a->setEnabled(true);
        m_homeLocked.clear();
        m_layouts->setEnabled(true);
        for (QToolBar* t : findChildren<QToolBar*>())
            t->show();
        if (m_homeLayout.isEmpty() || !restoreState(m_homeLayout, kLayoutVersion))
            layout(false);
        refreshState();
        m_canvas->setFocus();
        happened("event:home-left");
    }
    setUpdatesEnabled(true);
}

// Nothing may happen to a project that can't be seen: only these commands work at home.
void MainWindow::lockForHome()
{
    static const QStringList free{"home", "new", "open", "lessons", "theme", "intro", "about", "exit"};
    auto lock = [this](QAction* a) {
        if (a->isEnabled()) {
            a->setEnabled(false);
            m_homeLocked.append(a);
        }
    };
    for (auto i = m_actions.begin(); i != m_actions.end(); ++i)
        if (!free.contains(i.key()))
            lock(i.value());
    for (QDockWidget* d : m_docks)
        lock(d->toggleViewAction());
    m_layouts->setEnabled(false);
    setWindowTitle("AnimationStationPlus");
    setWindowModified(false);
}

bool MainWindow::saveTo(const QString& file)
{
    QString why;
    if (!ProjectFile::save(m_doc->project(), file, &why)) {
        QMessageBox::warning(this, "Save Project", "The project could not be saved.\n\n" + why);
        return false;
    }
    // What is looked at right now, for the home screen. Without it the project is just as good.
    const QSize size = m_doc->project().size;
    QByteArray png;
    QBuffer b(&png);
    b.open(QIODevice::WriteOnly);
    if (renderFrame(m_doc->scene(), m_doc->frame(), size, size.scaled(480, 480, Qt::KeepAspectRatio).expandedTo({1, 1}), true).save(&b, "PNG"))
        SafeFile::write(QFileInfo(file).absoluteDir().filePath(ProjectFile::kPreview), png, &why);
    m_doc->saved(file, QFileInfo(file).completeBaseName());
    waitForAutosave();
    m_recovery->clear();
    m_storedState = m_doc->stateId();
    remember(file);
    happened("event:saved");
    return true;
}

bool MainWindow::save()
{
    return m_doc->file().isEmpty() || !QFileInfo(m_doc->file()).absoluteDir().exists() ? saveAs() : saveTo(m_doc->file());
}

bool MainWindow::saveAs()
{
    QSettings s;
    const bool fresh = m_doc->file().isEmpty();
    SaveDialog d(fresh && m_doc->project().name == "Untitled" ? "My animation" : m_doc->project().name + (fresh ? "" : " copy"),
                 settingsDir(s, "paths/projects", QStandardPaths::DocumentsLocation), this);
    if (d.exec() != QDialog::Accepted || !saveTo(d.file()))
        return false;
    s.setValue("paths/projects", QFileInfo(QFileInfo(d.file()).absolutePath()).absolutePath());
    return true;
}

bool MainWindow::maybeSave()
{
    m_actions.value("play")->setChecked(false);
    if (!m_doc->dirty())
        return true;
    QMessageBox box(QMessageBox::Question, "AnimationStationPlus", "Save the changes to \"" + m_doc->project().name + "\"?",
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.button(QMessageBox::Discard)->setText("Don't Save");
    const int answer = box.exec();
    return answer == QMessageBox::Save ? save() : answer == QMessageBox::Discard;
}

void MainWindow::exportFile()
{
    m_actions.value("play")->setChecked(false);
    ExportDialog d(m_doc->project(), this);
    if (d.exec() != QDialog::Accepted)
        return;
    const auto choice = d.choice();
    const QString suffix = choice.video ? "mp4" : "gif";
    QSettings s;
    QString file = QFileDialog::getSaveFileName(this, d.windowTitle(), settingsDir(s, "paths/exports", choice.video ? QStandardPaths::MoviesLocation : QStandardPaths::PicturesLocation)
                                                    + "/" + m_doc->project().name + "." + suffix,
                                                choice.video ? "Video (*.mp4)" : "Animated GIF (*.gif)");
    if (file.isEmpty())
        return;
    if (QFileInfo(file).suffix().compare(suffix, Qt::CaseInsensitive) != 0) {
        file += "." + suffix;
        if (QFileInfo::exists(file)
            && QMessageBox::question(this, d.windowTitle(), "\"" + QFileInfo(file).fileName() + "\" is already there. Replace it?") != QMessageBox::Yes)
            return;
    }
    s.setValue("paths/exports", QFileInfo(file).absolutePath());
    if (!runExport(m_doc->project(), choice, file, this))
        return;
    happened("event:exported");
    QMessageBox done(QMessageBox::Information, d.windowTitle(), QString("\"%1\" is ready (%2 MB).").arg(QFileInfo(file).fileName()).arg(QFileInfo(file).size() / 1e6, 0, 'f', 1),
                     QMessageBox::Ok, this);
    auto* watch = done.addButton("Open It", QMessageBox::ActionRole);
    auto* folder = done.addButton("Show Folder", QMessageBox::ActionRole);
    done.exec();
    if (done.clickedButton() == watch)
        QDesktopServices::openUrl(QUrl::fromLocalFile(file));
    else if (done.clickedButton() == folder)
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(file).absolutePath()));
}

void MainWindow::waitForAutosave()
{
    if (!m_saver)
        return;
    m_saver->wait();
    delete m_saver;
    m_saver = nullptr;
}

void MainWindow::autosaveNow()
{
    if (m_saver && m_saver->isRunning())
        return;
    waitForAutosave();
    if (!m_doc->dirty() || m_doc->previewing() || m_doc->stateId() == m_storedState)
        return;
    m_storedState = m_doc->stateId();
    // Another thread writes a copy of the project as it is now, so work goes on without a hitch.
    m_saver = QThread::create([r = m_recovery.get(), p = m_doc->project(), f = m_doc->file()] {
        QString why;
        r->store(p, f, &why);
    });
    m_saver->start();
}

void MainWindow::offerRecovery()
{
    for (const Recovery::Found& f : Recovery::leftBehind(m_recoveryRoot)) {
        QMessageBox box(QMessageBox::Question, "Unsaved Work Found",
                        QString("The program didn't close normally last time. \"%1\" was kept as it was on %2.\n\nOpen it?").arg(f.name, QLocale().toString(f.when, QLocale::ShortFormat)),
                        QMessageBox::NoButton, this);
        auto* yes = box.addButton("Open It", QMessageBox::AcceptRole);
        auto* later = box.addButton("Ask Me Next Time", QMessageBox::RejectRole);
        auto* no = box.addButton("Delete It", QMessageBox::DestructiveRole);
        box.setDefaultButton(yes);
        box.setEscapeButton(later);
        box.exec();
        if (box.clickedButton() == no) {
            Recovery::discard(f);
        } else if (box.clickedButton() == yes) {
            Project p;
            QString why;
            if (!Recovery::load(f, &p, &why)) {
                QMessageBox::warning(this, "Unsaved Work Found", "It could not be opened.\n\n" + why);
                continue;
            }
            m_doc->reset(p, QFileInfo::exists(f.original) ? f.original : QString(), false);
            m_canvas->fit();
            // Only once this window has a copy of its own does the old one go.
            autosaveNow();
            waitForAutosave();
            if (m_recovery->hasCopy())
                Recovery::discard(f);
            break;
        }
    }
}

void MainWindow::showEvent(QShowEvent* e)
{
    QMainWindow::showEvent(e);
    Theme::titleBar(this);
    if (!m_shown) {
        m_shown = true;
        if (!atHome() && !QSettings().contains("window/layout"))
            QTimer::singleShot(0, this, &MainWindow::defaultLayout);
        if (!atHome())
            m_canvas->setFocus();
    }
}

// In a narrow window the bar gives up what is easiest to find elsewhere (all of it is in the menus), so that its last button stays.
void MainWindow::fitBar()
{
    auto* bar = findChild<QToolBar*>("main-bar");
    const QList<QStringList> stages{{}, {"first", "last"}, {"undo", "redo"}, {"theme"}, {"onion"}}; // (the first one = the words of the import button)
    auto drop = [&](int stage) {
        if (stage == 0)
            return m_import->setToolButtonStyle(Qt::ToolButtonIconOnly);
        for (const QString& id : stages[stage])
            bar->removeAction(m_actions.value(id));
    };
    auto restore = [&](int stage) {
        if (stage == 0)
            return m_import->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        const QList<QAction*> there = bar->actions();
        for (const QString& id : stages[stage]) {
            QAction* a = m_actions.value(id);
            int next = int(m_barOrder.indexOf(a)) + 1; // in front of the next one that is there
            while (next < m_barOrder.size() && !there.contains(m_barOrder[next]))
                ++next;
            bar->insertAction(next < m_barOrder.size() ? m_barOrder[next] : nullptr, a);
        }
    };
    if (m_barOrder.isEmpty())
        m_barOrder = bar->actions();
    while (!m_barSaved.isEmpty() && bar->sizeHint().width() + m_barSaved.last() <= width()) {
        m_barSaved.removeLast();
        restore(int(m_barSaved.size()));
    }
    while (m_barSaved.size() < stages.size() && bar->sizeHint().width() > width()) {
        const int before = bar->sizeHint().width();
        drop(int(m_barSaved.size()));
        m_barSaved.append(before - bar->sizeHint().width());
    }
}

void MainWindow::resizeEvent(QResizeEvent* e)
{
    QMainWindow::resizeEvent(e);
    fitBar();
}

void MainWindow::closeEvent(QCloseEvent* e)
{
    if (!maybeSave())
        return e->ignore();
    QSettings s;
    s.setValue("window/geometry", saveGeometry());
    if (!atHome())
        s.setValue("window/layout", saveState(kLayoutVersion));
    else if (!m_homeLayout.isEmpty())
        s.setValue("window/layout", m_homeLayout);
    waitForAutosave();
    m_recovery->clear();
    m_autosave.stop();
    e->accept();
}

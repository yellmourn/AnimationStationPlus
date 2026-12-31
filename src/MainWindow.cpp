#include "MainWindow.h"

#include "Dialogs.h"
#include "ProjectFile.h"
#include "Theme.h"
#include "Timeline.h"

#include <QActionGroup>
#include <QCheckBox>
#include <QCloseEvent>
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
constexpr int kLayoutVersion = 1; // raise it when panels change: saved arrangements from before are then left alone
const char* const kPictures = "Pictures (*.png *.jpg *.jpeg *.webp *.bmp)";
const char* const kPartColors[] = {"#e8a33d", "#5aa9e6", "#58b27a", "#a58be0", "#e57a8c", "#4fc1c0", "#c9b458", "#b98a68"};

// The head of a panel, looking like a tab. Presses go through to the panel, so it can be dragged by it.
class PanelHead : public QWidget
{
public:
    PanelHead(QDockWidget* d) : QWidget(d)
    {
        setObjectName("header");
        setAttribute(Qt::WA_StyledBackground);
        auto* tab = new QWidget;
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
        in->addWidget(new QLabel(d->windowTitle()));
        in->addWidget(close);
        auto* l = new QHBoxLayout(this);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(tab);
        l->addStretch();
    }
};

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
    makeActions();
    makeToolBar();
    makePanels();
    makeMenus();
    defaultLayout();

    connect(m_doc, &Document::changed, this, &MainWindow::refreshState);
    connect(m_doc, &Document::stateChanged, this, &MainWindow::refreshState);
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::refreshState);
    connect(m_doc, &Document::frameChanged, this, &MainWindow::refreshFrame);
    connect(m_canvas, &Canvas::zoomChanged, this, &MainWindow::refreshFrame);
    connect(m_canvas, &Canvas::toolChanged, this, &MainWindow::refreshFrame);
    connect(m_canvas, &Canvas::filesDropped, this, [this](const QStringList& f) { f.size() == 1 ? openFile(f[0]) : void(importPictures(f)); });
    connect(m_timeline, &Timeline::filesDropped, this, [this](const QStringList& f) { importPictures(f); });
    connect(m_timeline, &Timeline::onionChanged, this, [this](int b, int a) {
        m_canvas->setOnion(m_onion, b, a);
        QSettings().setValue("view/onionBefore", b);
        QSettings().setValue("view/onionAfter", a);
    });
    connect(m_timeline, &Timeline::frameWidthChanged, m_width, &QSlider::setValue);
    connect(m_timeline, &Timeline::menuWanted, this, [this](const QPoint& at, bool) { m_poseMenu->popup(at); });
    connect(Theme::notifier(), &Theme::Notifier::changed, this, &MainWindow::refreshIcons);
    connect(&m_play, &QTimer::timeout, this, &MainWindow::playTick);
    m_play.setTimerType(Qt::PreciseTimer);

    QSettings s;
    m_timeline->setOnion(true, s.value("view/onionBefore", 4).toInt(), s.value("view/onionAfter", 2).toInt());
    m_canvas->setOnion(true, m_timeline->onionBefore(), m_timeline->onionAfter());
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
        change(n.scenes[0].parts[i].poseForEdit(f));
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
        Part copy = m_doc->scene().parts[i];
        copy.id = newId();
        copy.name += " copy";
        editScene("Duplicate Part", [&](Project& p) {
            p.scenes[0].parts.insert(i, copy);
            return true;
        });
        m_doc->select(copy.id);
    });
    add("delete", "D&elete Part", "minus", {QKeySequence("Delete")}, [this] {
        const int i = m_doc->selected();
        if (i < 0 || m_doc->part()->locked)
            return;
        editScene("Delete Part", [i](Project& p) {
            p.scenes[0].parts.removeAt(i);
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
    add("pose-add", "&Add Pose Here", "key", {QKeySequence("F6")}, [this] { editPose("Add Pose", {}, [](Asp::Pose&) {}); });
    add("pose-remove", "&Remove Pose", {}, {QKeySequence("Shift+F6")}, [this] {
        const int i = m_doc->selected();
        if (i >= 0 && !m_doc->part()->locked)
            editScene("Remove Pose", [&](Project& p) { return p.scenes[0].parts[i].removePose(m_doc->frame()); });
    });
    add("pose-reset", "Re&set Pose", {}, {}, [this] {
        const QSize s = m_doc->project().size;
        editPose("Reset Pose", {}, [s](Asp::Pose& p) {
            p.pos = QPointF(s.width() / 2.0, s.height() / 2.0);
            p.angle = p.slant = 0;
            p.sx = p.sy = p.opacity = 1;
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
    add("about", "&About AnimationStationPlus", {}, {}, [this] { AboutDialog(this).exec(); });

    m_tools = new QActionGroup(this);
    const struct {
        const char *id, *name, *icon, *key;
        Canvas::Tool tool;
    } tools[] = {{"tool-pose", "Pose: move, turn and resize a part", "pose", "V", Canvas::Pose},
                 {"tool-pivot", "Turning point: the spot a part turns around", "pivot", "P", Canvas::Pivot},
                 {"tool-hand", "Hand: move the view", "hand", "H", Canvas::Hand},
                 {"tool-zoom", "Zoom: click to come closer, right-click to go back", "zoom", "Z", Canvas::Zoom}};
    for (const auto& t : tools) {
        const auto which = t.tool;
        auto* a = add(t.id, t.name, t.icon, {QKeySequence(t.key)}, [this, which] {
            m_canvas->setTool(which);
            m_options->setCurrentIndex(which);
        });
        a->setCheckable(true);
        m_tools->addAction(a);
    }
    m_actions["tool-pose"]->setChecked(true);
}

void MainWindow::makeMenus()
{
    auto fill = [this](QMenu* m, const QStringList& ids) {
        for (const QString& id : ids)
            id == "-" ? void(m->addSeparator()) : m->addAction(m_actions.value(id));
        return m;
    };
    QMenu* file = menuBar()->addMenu("&File");
    fill(file, {"new", "open"});
    m_recent = file->addMenu("Open &Recent");
    connect(m_recent, &QMenu::aboutToShow, this, [this] {
        m_recent->clear();
        for (const QString& f : QSettings().value("recent").toStringList())
            if (QFileInfo::exists(f))
                connect(m_recent->addAction(QFileInfo(f).completeBaseName().replace("&", "&&")), &QAction::triggered, this, [this, f] {
                    if (maybeSave())
                        open(f);
                });
        if (m_recent->isEmpty())
            m_recent->addAction("No projects yet")->setEnabled(false);
    });
    fill(file, {"-", "save", "save-as", "-", "import", "export", "-", "exit"});
    fill(menuBar()->addMenu("&Edit"), {"undo", "redo", "-", "duplicate", "delete"});
    fill(menuBar()->addMenu("&View"), {"zoom-in", "zoom-out", "zoom-fit", "zoom-100", "-", "onion", "-", "theme", "intro"});
    fill(menuBar()->addMenu("&Play"), {"play", "loop", "-", "first", "prev", "next", "last", "-", "loop-start", "loop-stop", "loop-all"});
    fill(menuBar()->addMenu("P&art"), {"import", "-", "rename", "duplicate", "delete", "-", "forward", "backward"});
    fill(menuBar()->addMenu("A&nimation"), {"pose-add", "pose-remove", "pose-reset", "-", "pose-prev", "pose-next", "-", "length", "speed", "size", "background"});
    QMenu* windows = menuBar()->addMenu("&Windows");
    for (QDockWidget* d : m_docks)
        windows->addAction(d->toggleViewAction());
    windows->addSeparator();
    windows->addMenu(m_layouts);
    fill(menuBar()->addMenu("&Help"), {"about"});
    m_poseMenu = new QMenu(this);
    fill(m_poseMenu, {"pose-add", "pose-remove", "pose-reset", "-", "rename", "duplicate", "delete", "-", "forward", "backward", "-", "loop-start", "loop-stop", "loop-all"});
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
    use({"new", "open", "save"});
    use({"undo", "redo"});
    auto* import = new QToolButton;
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
        auto* b = new QToolButton;
        b->setDefaultAction(a);
        b->setIconSize({20, 20});
        b->setFixedSize(36, 36);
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
    auto* center = new QPushButton("Put It in the Middle");
    connect(center, &QPushButton::clicked, this, [this] {
        const int i = m_doc->selected();
        if (i < 0 || m_doc->part()->locked || !m_doc->part()->drawing(m_doc->frame()))
            return;
        const QSizeF s = m_doc->part()->drawing(m_doc->frame())->image.size();
        editScene("Move Turning Point", [&](Project& p) {
            p.scenes[0].parts[i].movePivot({s.width() / 2, s.height() / 2});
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
    return m_options;
}

QWidget* MainWindow::makePose()
{
    auto* w = new QWidget;
    auto* g = new QGridLayout(w);
    g->setContentsMargins(12, 10, 12, 10);
    g->setVerticalSpacing(8);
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
    int row = 1;
    for (auto [name, a, b] : {std::tuple{"Position", m_x, m_y}, {"Size", m_w, m_hgt}, {"Angle", m_angle, static_cast<QDoubleSpinBox*>(nullptr)}, {"Turning point", m_px, m_py}}) {
        g->addWidget(new QLabel(name), row, 0);
        g->addWidget(a, row, 1);
        if (b)
            g->addWidget(b, row, 2);
        ++row;
    }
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
            const QSizeF size = p->drawing(m_doc->frame())->image.size();
            QPointF to = p->pivot;
            s == m_px ? to.setX(size.width() * v / 100) : to.setY(size.height() * v / 100);
            const int i = m_doc->selected();
            editScene("Move Turning Point", [&](Project& n) {
                n.scenes[0].parts[i].movePivot(to);
                return true;
            }, "pivot" + s->accessibleName());
        });
    return w;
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
    d->setTitleBarWidget(new PanelHead(d));
    m_docks.append(d);
    return d;
}

void MainWindow::makePanels()
{
    auto* middle = new QWidget;
    auto* row = new QHBoxLayout(middle);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(2);
    row->addWidget(makeTools());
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
    setCentralWidget(middle);
    dock("options", "Tool Options", makeToolOptions());
    dock("pose", "Pose", makePose());
    dock("timeline", "Timeline", makeTimeline());
}

void MainWindow::defaultLayout()
{
    setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
    setCorner(Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
    for (QDockWidget* d : m_docks) {
        d->setFloating(false);
        removeDockWidget(d);
    }
    addDockWidget(Qt::RightDockWidgetArea, m_docks[0]);
    addDockWidget(Qt::RightDockWidgetArea, m_docks[1]);
    addDockWidget(Qt::BottomDockWidgetArea, m_docks[2]);
    for (QDockWidget* d : m_docks)
        d->show();
    // (sizes only hold once the window has its own)
    auto sizes = [this] {
        resizeDocks({m_docks[2]}, {std::clamp(height() * 3 / 10, 200, 340)}, Qt::Vertical);
        resizeDocks({m_docks[0], m_docks[1]}, {310, 310}, Qt::Horizontal);
        resizeDocks({m_docks[0], m_docks[1]}, {200, 330}, Qt::Vertical);
    };
    sizes();
    if (m_shown)
        QTimer::singleShot(0, this, sizes);
}

void MainWindow::fillLayouts()
{
    m_layouts->clear();
    connect(m_layouts->addAction("Animate"), &QAction::triggered, this, &MainWindow::defaultLayout);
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
    for (const char* id : {"rename", "duplicate", "forward", "backward", "pose-prev", "pose-next"})
        m_actions.value(id)->setEnabled(part);
    for (const char* id : {"delete", "pose-add", "pose-reset"})
        m_actions.value(id)->setEnabled(free);
    m_speed->setText(p.rate.text() + " FPS");
    m_lengthText->setText(QString("%1 frames  ·  %2 s").arg(s.length).arg(s.length / p.rate.fps(), 0, 'f', 2));
    m_filling = true;
    m_frame->setMaximum(s.length);
    m_start->setMaximum(s.length);
    m_stop->setMaximum(s.length);
    m_start->setValue(s.loopStart);
    m_stop->setValue(s.loopStop);
    m_filling = false;
    refreshFrame();
}

void MainWindow::refreshFrame()
{
    m_filling = true;
    m_frame->setValue(m_doc->frame());
    m_filling = false;
    m_zoomText->setText(QString::number(std::lround(m_canvas->zoom() * devicePixelRatioF() * 100)) + "%");
    const Part* part = m_doc->part();
    m_where->setText((part ? part->name + "   " : QString()) + QString("Frame %1").arg(m_doc->frame()));
    m_actions.value("pose-remove")->setEnabled(part && !part->locked && part->poses.size() > 1 && part->hasPose(m_doc->frame()));
    QString hint;
    if (m_play.isActive())
        hint = "Playing. Press the space bar to stop.";
    else if (part && part->locked)
        hint = "This part is locked. Click its lock in the timeline to change it.";
    else if (part && part->hidden)
        hint = "This part is hidden. Click its eye in the timeline to show it.";
    else if (part && m_canvas->tool() == Canvas::Pose)
        hint = "Drag to move. Corners resize. The round handle turns.";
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
    m_filling = true;
    m_poseTitle->setText(p ? QString("<b>%1</b>&nbsp;&nbsp;frame %2").arg(p->name.toHtmlEscaped()).arg(m_doc->frame()) : QString("Click a part to pose it"));
    for (QDoubleSpinBox* s : {m_x, m_y, m_w, m_hgt, m_angle, m_px, m_py})
        s->setEnabled(p && d && !p->locked);
    if (p && d) {
        const Asp::Pose& q = p->pose(m_doc->frame());
        m_x->setValue(q.pos.x());
        m_y->setValue(q.pos.y());
        m_w->setValue(q.sx * 100);
        m_hgt->setValue(q.sy * 100);
        m_angle->setValue(q.angle);
        m_px->setValue(100 * p->pivot.x() / d->image.width());
        m_py->setValue(100 * p->pivot.y() / d->image.height());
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
    } else {
        m_play.stop();
    }
    m_canvas->setPlaying(on);
    m_actions.value("play")->setText(on ? "&Pause" : "&Play");
    refreshIcons();
    refreshFrame();
}

void MainWindow::playTick()
{
    // By the clock: when drawing is slow, frames are skipped and the speed stays right.
    const Scene& s = m_doc->scene();
    int f = m_playFrom + int(m_clock.nsecsElapsed() / 1e9 * m_doc->project().rate.fps());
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

int MainWindow::importPictures(const QStringList& files)
{
    Project next = m_doc->project();
    Scene& s = next.scenes[0];
    QStringList problems;
    QString last;
    int count = 0;
    for (const QString& file : files) {
        QImageReader r(file);
        r.setAutoTransform(true); // photos know which way is up
        r.setDecideFormatFromContent(true);
        QImage img = r.read();
        if (img.isNull()) {
            problems << QFileInfo(file).fileName() + ": " + r.errorString();
            continue;
        }
        if (img.colorSpace().isValid() && img.colorSpace() != QColorSpace(QColorSpace::SRgb))
            img.convertToColorSpace(QColorSpace::SRgb);
        const DrawingPtr d = Drawing::fromImage(QFileInfo(file).completeBaseName(), img);
        if (!d) {
            problems << QFileInfo(file).fileName() + ": not enough memory";
            continue;
        }
        Part p;
        p.id = newId();
        p.name = d->name;
        p.color = QColor(kPartColors[s.parts.size() % 8]);
        p.drawings = {d};
        p.pivot = {d->image.width() / 2.0, d->image.height() / 2.0};
        Asp::Pose q;
        q.pos = {next.size.width() / 2.0, next.size.height() / 2.0};
        q.sx = q.sy = std::min({1.0, double(next.size.width()) / d->image.width(), double(next.size.height()) / d->image.height()}); // too large ones are made to fit
        p.poses = {q};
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
    return count;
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
    if (!ProjectFile::load(file, &p, &why)) {
        QMessageBox::warning(this, "Open Project", "\"" + QFileInfo(file).fileName() + "\" could not be opened.\n\n" + why);
        return;
    }
    waitForAutosave();
    m_recovery->clear();
    m_doc->reset(p, file, true);
    m_canvas->fit();
    remember(file);
}

void MainWindow::remember(const QString& file)
{
    QSettings s;
    QStringList r = s.value("recent").toStringList();
    r.removeAll(file);
    r.prepend(file);
    s.setValue("recent", r.mid(0, 10));
}

bool MainWindow::saveTo(const QString& file)
{
    QString why;
    if (!ProjectFile::save(m_doc->project(), file, &why)) {
        QMessageBox::warning(this, "Save Project", "The project could not be saved.\n\n" + why);
        return false;
    }
    m_doc->saved(file, QFileInfo(file).completeBaseName());
    waitForAutosave();
    m_recovery->clear();
    m_storedState = m_doc->stateId();
    remember(file);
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
        if (!QSettings().contains("window/layout"))
            QTimer::singleShot(0, this, &MainWindow::defaultLayout);
        m_canvas->setFocus();
    }
}

void MainWindow::closeEvent(QCloseEvent* e)
{
    if (!maybeSave())
        return e->ignore();
    QSettings s;
    s.setValue("window/geometry", saveGeometry());
    s.setValue("window/layout", saveState(kLayoutVersion));
    waitForAutosave();
    m_recovery->clear();
    m_autosave.stop();
    e->accept();
}

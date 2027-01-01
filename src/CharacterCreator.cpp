#include "CharacterCreator.h"

#include "Bend.h"
#include "Character.h"
#include "Import.h"
#include "PartTree.h"
#include "Rig.h"
#include "SoundPanel.h"
#include "Theme.h"

#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QStandardPaths>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Asp;

namespace {
QLabel* muted(const QString& t)
{
    auto* l = new QLabel(t);
    l->setProperty("muted", true);
    l->setWordWrap(true);
    return l;
}
QWidget* page(QVBoxLayout** v)
{
    auto* w = new QWidget;
    *v = new QVBoxLayout(w);
    (*v)->setContentsMargins(0, 0, 0, 0);
    (*v)->setSpacing(7);
    return w;
}
} // namespace

CharacterCreator::CharacterCreator(const Project& project, const Scene& character, QWidget* parent) : QDialog(parent), m_doc(new Document(this))
{
    setWindowTitle("Character Creator");
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);
    Project p = project;
    p.name = character.name;
    p.scenes = {character};
    m_doc->reset(p, {}, true);
    m_canvas = new Canvas(m_doc);
    m_canvas->settings.rest = true;
    m_canvas->setOnion(false, 0, 0);
    m_tree = new PartTree(m_doc);

    add("undo", "Undo", "undo", "Ctrl+Z", {}, [this] { m_doc->undo(); });
    add("redo", "Redo", "redo", "Ctrl+Y", {}, [this] { m_doc->redo(); });
    add("import", "Add Pictures", "import", "Ctrl+I", "Pictures, or a layered file with all parts of the character in it", [this] {
        QSettings s;
        const QStringList f = QFileDialog::getOpenFileNames(this, "Add Pictures", s.value("paths/pictures", QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)).toString(), kPictureFiles);
        if (f.isEmpty())
            return;
        s.setValue("paths/pictures", QFileInfo(f[0]).absolutePath());
        importFiles(f);
    });
    add("from-parts", "Bones from the Parts", "bones", {}, "For a character whose parts are attached to each other already: every joint becomes a bone", [this] {
        int n = 0;
        edit("Bones from the Parts", [&](Scene& s) { return (n = Rig::fromParts(&s, std::max(0, base()), 1)) > 0; });
        say(n ? QString("%1 bones. Turn on Try It and drag a hand or a foot.").arg(n) : QString("There is no picture without a bone here."));
    });
    add("connect", "Connect Pictures", "link", {}, "Finds the right bones for every picture that isn't on a bone yet", [this] {
        int n = 0;
        edit("Connect Pictures", [&](Scene& s) { return (n = Rig::connectAll(&s, std::max(0, base()), 1)) > 0; });
        say(n ? QString("%1 connected. Click a picture to see and change which bones move it.").arg(n) : QString("There is nothing to connect: add bones, or pictures that aren't on a bone yet."));
    });
    add("mirror", "Copy to the Other Side", "mirror", {}, "The selected bone with everything on it once more, mirrored: draw one arm and get both", [this] {
        const int i = m_doc->selected();
        const Scene& s = m_doc->scene();
        int body = -1;
        for (int k : s.family(std::max(0, base())))
            if (body < 0 && s.parts[k].kind == Part::Bone)
                body = k;
        if (i < 0 || s.parts[i].kind != Part::Bone || i == body)
            return say("Click the first bone of an arm or a leg first.");
        const QLineF l = Rig::line(s, s.stand(1), body);
        edit("Copy to the Other Side", [&](Scene& n) { return Rig::mirror(&n, i, l.center().x(), 1) > 0; });
    });
    auto* tryIt = add("try", "Try It", "try", "T", "Move the character without changing how it is set up. Everything goes back when you turn this off.", {});
    tryIt->setCheckable(true);
    connect(tryIt, &QAction::toggled, this, &CharacterCreator::setTrying);
    add("forward", "In Front", "up", "Ctrl+]", "Nearer to you than the picture before it", [this] { order(-1); });
    add("backward", "Behind", "down", "Ctrl+[", "Behind the picture after it", [this] { order(1); });
    add("rename", "Rename", "pencil", "F2", {}, [this] {
        if (const Part* p = m_doc->part())
            m_tree->rename(p->id);
    });
    add("delete", "Delete", "minus", "Delete", {}, [this] {
        const int i = m_doc->selected();
        if (i < 0)
            return;
        if (m_doc->part()->kind == Part::Base)
            return say("The base stays: everything hangs on it. To take the character away, delete it in the timeline.");
        const QString up = m_doc->part()->parent;
        edit(m_doc->part()->kind == Part::Bone ? "Delete Bone" : "Delete Picture", [i](Scene& s) {
            s.removePart(i);
            return true;
        });
        m_doc->select(up);
    });
    const struct {
        const char *id, *name, *icon, *key, *tip;
        Canvas::Tool tool;
    } tools[] = {{"tool-pose", "Arrange", "pose", "V", "Arrange: move, turn and resize pictures. With Try It on: move the character by its bones", Canvas::Pose},
                 {"tool-bone", "Draw Bones", "bone", "G", "Draw bones: drag from joint to joint. Start at the end of a bone to grow the next one from it. Right-click deletes", Canvas::Bone},
                 {"tool-joint", "Move Joints", "joint", "J", "Move joints: drag the ends of bones to where they belong, and the ends of the orange arc to set how far a bone turns", Canvas::Joint},
                 {"tool-weights", "Weights", "weights", "W", "Weights: colors show how much a bone moves every spot. Drag the red outline wider or narrower", Canvas::Weights},
                 {"tool-cut", "Cut Out", "cut", "C", "Cut out: draw around an arm to make it a part of its own. The hole behind it is closed", Canvas::Cut},
                 {"tool-pivot", "Turning Point", "pivot", "P", "Turning point: the spot a picture without a bone turns around, such as an eye", Canvas::Pivot},
                 {"tool-hand", "Hand", "hand", "H", "Hand: move the view", Canvas::Hand},
                 {"tool-zoom", "Zoom", "zoom", "Z", "Zoom: click to come closer, right-click to go back", Canvas::Zoom}};
    auto* group = new QActionGroup(this);
    for (const auto& t : tools) {
        auto* a = add(t.id, t.name, t.icon, t.key, t.tip, [this, which = t.tool] {
            m_canvas->setTool(which);
            if (which == Canvas::Weights && m_canvas->weightPicture() < 0)
                say("Weights are for pictures that bend with several bones. Click a picture and tick its bones at the right.");
        });
        a->setCheckable(true);
        group->addAction(a);
    }
    m_actions["tool-pose"]->setChecked(true);

    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(10, 8, 10, 10);
    v->setSpacing(8);
    v->addWidget(makeTop());
    auto* mid = new QHBoxLayout;
    mid->setSpacing(8);
    mid->addWidget(makeLeft());
    mid->addWidget(makeTools());
    auto* center = new QVBoxLayout;
    auto* step = new QHBoxLayout;
    m_step = new QLabel;
    m_step->setWordWrap(true);
    m_stepButton = new QPushButton;
    m_stepButton->setProperty("primary", true);
    m_stepButton->setAutoDefault(false);
    connect(m_stepButton, &QPushButton::clicked, this, [this] {
        if (m_stepRun)
            m_stepRun();
    });
    step->addWidget(m_step, 1);
    step->addWidget(m_stepButton);
    center->addLayout(step);
    center->addWidget(m_canvas, 1);
    m_hint = muted({});
    m_hint->setMinimumHeight(m_hint->fontMetrics().height() * 2 + 2);
    m_hint->setAlignment(Qt::AlignTop);
    center->addWidget(m_hint);
    mid->addLayout(center, 1);
    mid->addWidget(makeRight());
    v->addLayout(mid, 1);
    auto* end = new QHBoxLayout;
    end->addWidget(muted("Nothing in your animation changes until you press Done."), 1);
    auto* cancel = new QPushButton("Cancel");
    auto* done = new QPushButton("Done");
    done->setProperty("primary", true);
    for (QPushButton* b : {cancel, done}) {
        b->setAutoDefault(false);
        end->addWidget(b);
    }
    connect(cancel, &QPushButton::clicked, this, &CharacterCreator::reject);
    connect(done, &QPushButton::clicked, this, &QDialog::accept);
    v->addLayout(end);

    connect(m_doc, &Document::changed, this, &CharacterCreator::refresh);
    connect(m_doc, &Document::selectionChanged, this, [this] {
        say({});
        refresh();
    });
    connect(m_doc, &Document::stateChanged, this, &CharacterCreator::refresh);
    connect(m_canvas, &Canvas::toolChanged, this, [this] {
        say({});
        refresh();
    });
    connect(m_canvas, &Canvas::weightChanged, this, &CharacterCreator::refreshWeights);
    connect(m_canvas, &Canvas::say, this, &CharacterCreator::say);
    connect(m_canvas, &Canvas::filesDropped, this, [this](const QStringList& f) { importFiles(f); });
    connect(m_tree, &PartTree::dropped, this, &CharacterCreator::drop);
    connect(m_tree, &PartTree::renamed, this, [this](const QString& id, const QString& name) {
        edit("Rename", [&](Scene& s) {
            if (const int i = s.indexOf(id); i >= 0)
                s.parts[i].name = name;
            return true;
        });
    });
    connect(m_tree, &PartTree::switched, this, [this](const QString& id, bool lock) {
        edit(lock ? "Lock" : "Show or Hide", [&](Scene& s) {
            const int i = s.indexOf(id);
            if (i < 0)
                return false;
            const bool on = lock ? !s.parts[i].locked : !s.parts[i].hidden;
            for (int k : s.family(i)) // with everything on it
                (lock ? s.parts[k].locked : s.parts[k].hidden) = on;
            return true;
        });
    });
    if (const int b = base(); b >= 0)
        m_doc->select(m_doc->scene().parts[b].id);
    m_canvas->setTool(Canvas::Pose);
    m_canvas->setFocus();
    refresh();
    const QSize room = QGuiApplication::primaryScreen()->availableSize();
    resize(std::min(1320, room.width() - 40), std::min(860, room.height() - 60));
}

CharacterCreator::~CharacterCreator()
{
    // (closing takes the focus away from the name, and the document goes before the rest does)
    m_name->disconnect(this);
    m_doc->disconnect(this);
    m_canvas->disconnect(this);
}

void CharacterCreator::showEvent(QShowEvent* e)
{
    Theme::titleBar(this);
    QDialog::showEvent(e);
    if (!m_shown) {
        m_shown = true;
        const Scene& s = m_doc->scene();
        if (const int b = base(); b >= 0 && s.parts.size() > 1)
            QMetaObject::invokeMethod(this, [this, b] {
                const Stand st = m_doc->scene().stand(1);
                m_canvas->show(st.to[b].mapRect(Rig::box(m_doc->scene(), st, b)));
            }, Qt::QueuedConnection);
    }
}

QString CharacterCreator::toolName() const
{
    for (auto it = m_actions.cbegin(); it != m_actions.cend(); ++it)
        if (it.key().startsWith("tool-") && it.value()->isChecked())
            return it.key();
    return {};
}

int CharacterCreator::base() const
{
    const Scene& s = m_doc->scene();
    for (int i = 0; i < s.parts.size(); ++i)
        if (s.parts[i].kind == Part::Base)
            return i;
    return s.parts.isEmpty() ? -1 : Character::rootOf(s, 0);
}

Scene CharacterCreator::result() const
{
    Scene s = m_doc->scene();
    for (Part& p : s.parts)
        p.poses = {p.poses.first()};
    if (const int b = base(); b >= 0)
        s.name = s.parts[b].name;
    return s;
}

bool CharacterCreator::changed() const { return m_doc->dirty(); }

void CharacterCreator::reject()
{
    if (changed()) {
        QMessageBox ask(QMessageBox::Question, "Character Creator", "Use what you changed on \"" + m_name->text() + "\"?", QMessageBox::NoButton, this);
        auto* yes = ask.addButton("Use It", QMessageBox::AcceptRole);
        ask.addButton("Don't Use It", QMessageBox::DestructiveRole);
        auto* stay = ask.addButton("Go On Working", QMessageBox::RejectRole);
        ask.setDefaultButton(yes);
        ask.exec();
        if (ask.clickedButton() == yes)
            return accept();
        if (ask.clickedButton() == stay || !ask.clickedButton())
            return;
    }
    QDialog::reject();
}

void CharacterCreator::say(const QString& text)
{
    if (!text.isEmpty())
        return m_hint->setText(text);
    const char* hint = "";
    switch (m_canvas->tool()) {
    case Canvas::Pose:
        hint = m_trying ? "Drag a hand or a foot, and the limb follows. Drag another bone to turn it, or the white dot at its end to pull what is above it. The ring moves everything."
                        : "Click a picture to move, turn or resize it. In the tree, drag it onto the bone that should move it.";
        break;
    case Canvas::Bone: hint = "Drag from joint to joint. Start on the white dot at the end of a bone, and the new one grows from it. Right-click deletes a bone."; break;
    case Canvas::Joint: hint = "Drag the white dots onto the joints of the picture, from the body outward. Ctrl takes all bones below along. Drag the ends of the orange arc to set how far a bone turns."; break;
    case Canvas::Weights: hint = "Red goes all the way with this bone, blue stays. Drag the red outline wider or narrower, and click another bone to see that one."; break;
    case Canvas::Cut: hint = "Draw around the piece of the selected picture that should become a part of its own."; break;
    case Canvas::Pivot: hint = "Drag the cross to the spot the selected picture turns around."; break;
    default: break;
    }
    m_hint->setText(hint);
}

void CharacterCreator::edit(const QString& name, const std::function<bool(Scene&)>& change, const QString& key)
{
    Project next = m_doc->project();
    if (change(next.scenes[0]))
        m_doc->apply(next, name, key);
}

QAction* CharacterCreator::add(const QString& id, const QString& text, const QString& icon, const QString& key, const QString& tip, const std::function<void()>& run)
{
    auto* a = new QAction(Theme::icon(icon), text, this);
    if (!key.isEmpty())
        a->setShortcut(QKeySequence(key));
    a->setToolTip((tip.isEmpty() ? text : tip) + (key.isEmpty() ? QString() : "  (" + QKeySequence(key).toString(QKeySequence::NativeText) + ")"));
    if (run)
        connect(a, &QAction::triggered, this, run);
    addAction(a);
    m_actions.insert(id, a);
    return a;
}

QWidget* CharacterCreator::makeTop()
{
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(4);
    h->addWidget(new QLabel("Name"));
    m_name = new QLineEdit;
    m_name->setFixedWidth(150);
    m_name->setAccessibleName("Name of the character");
    connect(m_name, &QLineEdit::editingFinished, this, [this] {
        const QString n = m_name->text().trimmed();
        const int b = base();
        if (!m_name->isModified())
            return;
        m_name->setModified(false);
        if (b < 0 || n.isEmpty() || n == m_doc->scene().parts[b].name)
            return refresh();
        edit("Rename", [&](Scene& s) {
            s.parts[b].name = n;
            return true;
        });
    });
    h->addWidget(m_name);
    auto button = [&](QAction* a, bool text = true) {
        auto* b = new QToolButton;
        b->setDefaultAction(a);
        b->setIconSize({18, 18});
        b->setToolButtonStyle(text ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
        h->addWidget(b);
        return b;
    };
    h->addSpacing(8);
    button(m_actions["import"]);
    auto* ready = new QToolButton;
    ready->setText(QString("Ready Skeleton  ") + QChar(0x25be));
    ready->setIcon(Theme::icon("person"));
    ready->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    ready->setPopupMode(QToolButton::InstantPopup);
    ready->setToolTip("Bones that are laid over your pictures. Then move their joints to where they belong");
    m_ready = new QMenu(ready);
    for (const auto& r : Rig::ready()) {
        auto* a = m_ready->addAction(r.name);
        a->setToolTip(r.note);
        a->setData(QString(r.id));
        connect(a, &QAction::triggered, this, [this, id = QString(r.id)] { addSkeleton(id); });
    }
    m_ready->setToolTipsVisible(true);
    ready->setMenu(m_ready);
    h->addWidget(ready);
    for (const char* id : {"from-parts", "connect", "mirror"})
        button(m_actions[id]);
    h->addStretch();
    button(m_actions["undo"], false);
    button(m_actions["redo"], false);
    button(m_actions["try"]);
    return w;
}

QWidget* CharacterCreator::makeLeft()
{
    auto* w = new QWidget;
    w->setFixedWidth(235);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    v->addWidget(m_tree, 1);
    auto* h = new QHBoxLayout;
    h->setSpacing(2);
    for (const char* id : {"forward", "backward", "rename", "delete"}) {
        auto* b = new QToolButton;
        b->setDefaultAction(m_actions[id]);
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        b->setIconSize({16, 16});
        h->addWidget(b);
    }
    h->addStretch();
    auto* bones = new QCheckBox("Show bones");
    bones->setChecked(true);
    connect(bones, &QCheckBox::toggled, this, [this](bool on) {
        m_canvas->settings.bones = on;
        m_canvas->refresh();
    });
    h->addWidget(bones);
    v->addLayout(h);
    return w;
}

QWidget* CharacterCreator::makeTools()
{
    auto* w = new QWidget;
    w->setObjectName("panel");
    w->setAttribute(Qt::WA_StyledBackground);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(4, 4, 4, 4);
    v->setSpacing(3);
    for (const char* id : {"tool-pose", "tool-bone", "tool-joint", "tool-weights", "tool-cut", "tool-pivot", "tool-hand", "tool-zoom"}) {
        auto* b = new QToolButton;
        b->setDefaultAction(m_actions[id]);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setIconSize({20, 20});
        b->setFixedWidth(94);
        v->addWidget(b);
    }
    v->addStretch();
    return w;
}

QWidget* CharacterCreator::makeRight()
{
    auto* inside = new QWidget;
    auto* v = new QVBoxLayout(inside);
    v->setContentsMargins(8, 4, 8, 4);
    v->setSpacing(8);
    m_title = new QLabel;
    m_title->setWordWrap(true);
    v->addWidget(m_title);
    QVBoxLayout* in = nullptr;

    m_roleRow = page(&in);
    auto* role = new QHBoxLayout;
    role->addWidget(new QLabel("It is the"));
    m_role = new QComboBox;
    for (const auto& r : Character::roles())
        m_role->addItem(r.name, QString(r.id));
    m_role->setMaxVisibleItems(16);
    m_role->setMinimumContentsLength(8);
    m_role->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_role->setAccessibleName("What it is in the character");
    m_role->setToolTip("Walking, blinking and ready movements find the legs, arms and eyes by this. Left and right are as you see them in the picture.");
    connect(m_role, &QComboBox::activated, this, [this] {
        const int i = m_doc->selected();
        edit("Who Is Who", [&](Scene& s) {
            s.parts[i].role = m_role->currentData().toString();
            return true;
        });
    });
    role->addWidget(m_role, 1);
    in->addLayout(role);

    // The base
    m_basePage = page(&in);
    in->addWidget(muted("Everything hangs on the base. In the animation, drag the ring at its feet, or double-click the character, and all of it moves.\n\nBranches move by themselves: click a bone or a picture, in the tree or right on the character."));

    // A picture
    m_picturePage = page(&in);
    in->addWidget(new QLabel("<b>Moved by</b>"));
    m_bones = new QListWidget;
    m_bones->setAccessibleName("Bones that move this picture");
    m_bones->setToolTip("Tick one bone: the picture goes along and keeps its shape. Tick several: it bends with them.");
    m_bones->setMinimumHeight(150);
    connect(m_bones, &QListWidget::itemChanged, this, [this] {
        if (m_filling || !m_doc->part())
            return;
        QList<int> on;
        for (int r = 0; r < m_bones->count(); ++r)
            if (m_bones->item(r)->checkState() == Qt::Checked)
                on.append(m_doc->scene().indexOf(m_bones->item(r)->data(Qt::UserRole).toString()));
        // (the list is filled again by this, so not while it still works on its item)
        QMetaObject::invokeMethod(this, [this, on, id = m_doc->part()->id] { connectTo(id, on); }, Qt::QueuedConnection);
    });
    in->addWidget(m_bones, 1);
    m_on = muted({});
    in->addWidget(m_on);
    m_fixed = new QCheckBox("Clicking it takes the bone");
    m_fixed->setToolTip("On: in the animation you move the bones and don't have to think about the picture. Off: it can be moved by itself, such as an eye.");
    connect(m_fixed, &QCheckBox::clicked, this, [this](bool on) {
        const int i = m_doc->selected();
        edit("Clicking It", [&](Scene& s) {
            s.parts[i].fixed = on;
            return true;
        });
    });
    in->addWidget(m_fixed);
    auto* toWeights = new QPushButton("Show How It Bends");
    toWeights->setAutoDefault(false);
    connect(toWeights, &QPushButton::clicked, this, [this] { m_actions["tool-weights"]->trigger(); });
    QVBoxLayout* bend = nullptr;
    m_bendBox = page(&bend);
    bend->addWidget(toWeights);
    in->addWidget(m_bendBox);

    // A bone
    m_bonePage = page(&in);
    m_limited = new QCheckBox("Only turns so far");
    m_limited->setToolTip("A knee doesn't bend forward. The bone stops at these angles, also when its foot is pulled.");
    auto limit = [&](double low, double high, const char* name) {
        auto* b = new QDoubleSpinBox;
        b->setRange(low, high);
        b->setDecimals(0);
        b->setSuffix("°");
        b->setAccessibleName(name);
        b->setKeyboardTracking(false);
        return b;
    };
    m_least = limit(-180, 0, "Least");
    m_most = limit(0, 180, "Most");
    auto setLimits = [this] {
        if (m_filling || !m_doc->part())
            return;
        const int i = m_doc->selected();
        edit("Limits", [&](Scene& s) {
            Part& p = s.parts[i];
            p.limited = m_limited->isChecked();
            p.least = m_least->value();
            p.most = m_most->value();
            return true;
        }, "limits" + m_doc->part()->id);
    };
    connect(m_limited, &QCheckBox::clicked, this, [this, setLimits](bool on) {
        if (on && m_least->value() <= -180 && m_most->value() >= 180) { // (something one can see)
            const QSignalBlocker a(m_least), b(m_most);
            m_least->setValue(-60);
            m_most->setValue(60);
        }
        setLimits();
    });
    connect(m_least, &QDoubleSpinBox::valueChanged, this, setLimits);
    connect(m_most, &QDoubleSpinBox::valueChanged, this, setLimits);
    in->addWidget(m_limited);
    auto* range = new QHBoxLayout;
    range->addWidget(new QLabel("from"));
    range->addWidget(m_least, 1);
    range->addWidget(new QLabel("to"));
    range->addWidget(m_most, 1);
    in->addLayout(range);
    in->addWidget(new QLabel("<b>When it is pulled</b>"));
    m_pulls = new QComboBox;
    m_pulls->addItem("The limb follows (by itself)", 0);
    m_pulls->addItem("Only this bone turns", -1);
    for (int n = 1; n <= 8; ++n)
        m_pulls->addItem(n == 1 ? QString("1 bone above it follows") : QString("%1 bones above it follow").arg(n), n);
    m_pulls->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_pulls->setMinimumContentsLength(10);
    m_pulls->setAccessibleName("When it is pulled");
    m_pulls->setToolTip("Drag a hand and the arm follows, but never farther than its bones reach. This sets how many bones give way.");
    connect(m_pulls, &QComboBox::activated, this, [this] {
        const int i = m_doc->selected();
        edit("When It Is Pulled", [&](Scene& s) {
            s.parts[i].pulls = m_pulls->currentData().toInt();
            return true;
        });
    });
    in->addWidget(m_pulls);
    m_boneText = muted({});
    in->addWidget(m_boneText);

    // Weights
    m_weightPage = page(&in);
    in->addWidget(new QLabel("<b>How far this bone moves the picture</b>"));
    m_weightBone = new QComboBox;
    m_weightBone->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_weightBone->setMinimumContentsLength(10);
    m_weightBone->setAccessibleName("Bone");
    connect(m_weightBone, &QComboBox::activated, this, [this] { m_canvas->setWeightBone(m_weightBone->currentData().toString()); });
    in->addWidget(m_weightBone);
    auto* g = new QGridLayout;
    g->setHorizontalSpacing(5);
    g->addWidget(muted("Left side"), 0, 1);
    g->addWidget(muted("Right side"), 0, 2);
    g->addWidget(muted("Start"), 1, 0);
    g->addWidget(muted("End"), 2, 0);
    for (int k = 0; k < 4; ++k) { // as Canvas::weightMark counts
        auto* b = m_wide[k] = new QDoubleSpinBox;
        b->setRange(1, 5000);
        b->setDecimals(0);
        b->setKeyboardTracking(false);
        b->setAccessibleName(QString(k < 2 ? "Left, " : "Right, ") + (k % 2 ? "end" : "start"));
        g->addWidget(b, 1 + k % 2, 1 + k / 2);
        connect(b, &QDoubleSpinBox::valueChanged, this, [this, k](double x) {
            const int i = m_canvas->weightPicture(), at = m_canvas->weightPoint();
            if (m_filling || i < 0 || at < 0)
                return;
            edit("Weights", [&](Scene& s) {
                Envelope& e = s.parts[i].bend.around[at];
                (k < 2 ? e.left : e.right)[k % 2] = x;
                if (m_canvas->settings.evenly)
                    (k < 2 ? e.right : e.left)[k % 2] = x;
                return true;
            }, QString("weight%1/%2/%3").arg(i).arg(at).arg(k));
        });
    }
    in->addLayout(g);
    m_evenly = new QCheckBox("Both sides together");
    m_evenly->setChecked(true);
    m_evenly->setToolTip("Turn this off to let one side of the bone hold on to more of the picture than the other");
    connect(m_evenly, &QCheckBox::toggled, this, [this](bool on) { m_canvas->settings.evenly = on; });
    in->addWidget(m_evenly);
    m_only = new QCheckBox("Nothing outside goes along");
    m_only->setToolTip("What lies outside the red outline of this bone never moves with it");
    connect(m_only, &QCheckBox::clicked, this, [this](bool on) {
        const int i = m_canvas->weightPicture(), at = m_canvas->weightPoint();
        edit("Weights", [&](Scene& s) {
            s.parts[i].bend.around[at].only = on;
            return true;
        });
    });
    in->addWidget(m_only);
    auto* soft = new QHBoxLayout;
    soft->addWidget(muted("Rubber"));
    m_stiff = new QSlider(Qt::Horizontal);
    m_stiff->setRange(10, 30);
    m_stiff->setAccessibleName("How sharply it bends");
    m_stiff->setToolTip("How soft or sharp the whole picture bends at its joints");
    connect(m_stiff, &QSlider::valueChanged, this, [this](int x) {
        const int i = m_canvas->weightPicture();
        if (!m_filling && i >= 0)
            edit("How It Bends", [&](Scene& s) {
                s.parts[i].bend.stiff = x / 10.0;
                return true;
            }, QString("stiff%1").arg(i));
    });
    soft->addWidget(m_stiff, 1);
    soft->addWidget(muted("Sharp"));
    in->addLayout(soft);
    auto* again = new QPushButton("Work Out Again");
    again->setAutoDefault(false);
    again->setToolTip("Puts the widths of all bones of this picture back to what the program finds by itself");
    connect(again, &QPushButton::clicked, this, [this] {
        const int i = m_canvas->weightPicture();
        edit("Weights", [&](Scene& s) {
            const QList<int> on = Rig::bonesOf(s, i);
            s.parts[i].bend.around.clear();
            Rig::connect(&s, i, on, 1);
            return true;
        });
    });
    in->addWidget(again);
    in->addWidget(muted("Turn on Try It to see it while it is bent: the outline can be dragged there too."));

    for (QWidget* w : {m_roleRow, m_basePage, m_picturePage, m_bonePage, m_weightPage})
        v->addWidget(w, w == m_picturePage ? 1 : 0);
    v->addStretch();
    auto* area = new QScrollArea;
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setWidget(inside);
    area->setFixedWidth(262);
    return area;
}

// -------------------------------------------------------------------------------------------------------- what is done

void CharacterCreator::importFiles(const QStringList& files, bool ask)
{
    QList<Part> parts = partsFromFiles(files, m_doc->project(), this, ask);
    if (parts.isEmpty())
        return;
    for (Part& p : parts) // (layers saved as pictures of the same size have a lot of nothing around them)
        for (DrawingPtr& d : p.drawings)
            if (const auto less = Drawing::cropped(d->name, d->image, d->at); less && !less->empty())
                d = less;
    edit(parts.size() == 1 ? "Add Picture" : "Add Pictures", [&](Scene& s) {
        QStringList ids;
        for (const Part& p : std::as_const(parts))
            ids << p.id;
        s.parts = parts + s.parts;
        for (const QString& id : std::as_const(ids)) {
            int to = -1;
            for (int i = 0; i < s.parts.size() && to < 0; ++i)
                if (s.parts[i].kind == Part::Base)
                    to = i;
            if (const int i = s.indexOf(id); to >= 0 && s.parts[i].parent.isEmpty())
                s.attach(i, to, 1, false);
        }
        return true;
    });
    m_doc->select(parts.first().id);
}

void CharacterCreator::addSkeleton(const QString& id)
{
    const Scene& s = m_doc->scene();
    const int b = base(), now = m_doc->selected();
    if (b < 0)
        return;
    const Stand st = s.stand(1);
    bool bones = false;
    const bool pictures = !Rig::seen(s, st, s.family(b)).isEmpty();
    for (const Part& p : s.parts)
        bones = bones || p.kind == Part::Bone;
    const QSizeF size = m_doc->project().size;
    QRectF where;
    int on = b;
    if (bones) { // a tail on what is selected
        on = now >= 0 && s.parts[now].kind == Part::Bone ? now : b;
        const double len = size.height() * 0.3;
        const QPointF from = on == b ? st.to[b].map(s.parts[b].pivot) : Rig::line(s, st, on).p2();
        where = QRectF(from.x() - 20, from.y() - len * 0.02, 40, len);
    } else if (pictures) {
        where = Rig::seen(s, st, s.family(b));
    } else {
        const double h = size.height() * 0.8, w = id == "four" ? h * 1.2 : h * 0.6;
        const QPointF feet = st.to[b].map(s.parts[b].pivot);
        where = QRectF(feet.x() - w / 2, feet.y() - h, w, h);
    }
    edit("Ready Skeleton", [&](Scene& n) { return Rig::addReady(&n, on, id, where, 1) > 0; });
    m_actions["tool-joint"]->trigger();
    if (!m_actions["tool-joint"]->isChecked())
        m_actions["tool-joint"]->setChecked(true);
}

void CharacterCreator::connectTo(const QString& id, const QList<int>& bones)
{
    edit("Connect to Bones", [&](Scene& s) {
        const int i = s.indexOf(id);
        if (i < 0 || s.parts[i].kind != Part::Picture)
            return false;
        Rig::connect(&s, i, bones, 1);
        return true;
    });
    refresh();
}

void CharacterCreator::drop(const QString& id, const QString& onto, bool more)
{
    const Scene& s = m_doc->scene();
    const int i = s.indexOf(id), to = s.indexOf(onto);
    if (i < 0 || to < 0 || s.parts[i].kind == Part::Base)
        return;
    if (s.parts[i].kind == Part::Picture && s.parts[to].kind != Part::Picture) {
        QList<int> on = more && s.parts[to].kind == Part::Bone ? Rig::bonesOf(s, i) : QList<int>();
        if (s.parts[to].kind == Part::Bone)
            on.append(to);
        connectTo(id, on);
        return m_doc->select(id);
    }
    if (s.parts[i].kind == Part::Bone && s.parts[to].kind == Part::Picture)
        return say("A bone can't hang on a picture. Drag the picture onto the bone.");
    if (!s.canAttach(i, to))
        return say("That hangs on this one already, so it can't go the other way around.");
    edit("Attach", [&](Scene& n) {
        n.attach(i, to, 1, false);
        Rig::reconnect(&n, n.parts[i].kind == Part::Bone ? std::max(0, Rig::baseOf(n, i)) : i, 1);
        return true;
    });
}

void CharacterCreator::order(int by)
{
    const Scene& s = m_doc->scene();
    const int i = m_doc->selected();
    if (i < 0)
        return;
    if (s.parts[i].kind != Part::Picture)
        return say("Bones are never in the finished picture. Click the picture you want in front or behind.");
    int to = i + by;
    while (to >= 0 && to < s.parts.size() && s.parts[to].kind != Part::Picture)
        to += by;
    if (to >= 0 && to < s.parts.size())
        edit("Change Order", [&](Scene& n) {
            n.parts.move(i, to);
            return true;
        });
}

void CharacterCreator::setTrying(bool on)
{
    if (on == m_trying)
        return;
    m_trying = on;
    m_canvas->settings.rest = !on;
    if (on) {
        const auto t = m_canvas->tool();
        m_doc->setFrame(2);
        if (t != Canvas::Weights && t != Canvas::Hand && t != Canvas::Zoom) {
            m_actions["tool-pose"]->setChecked(true);
            m_canvas->setTool(Canvas::Pose);
        }
    } else {
        m_doc->setFrame(1);
        if (std::any_of(m_doc->scene().parts.begin(), m_doc->scene().parts.end(), [](const Part& p) { return p.poses.size() > 1; }))
            edit("Try It", [](Scene& s) {
                for (Part& p : s.parts)
                    p.poses = {p.poses.first()};
                return true;
            });
    }
    m_actions["try"]->setText(on ? "Stop Trying" : "Try It");
    m_actions["tool-pose"]->setText(on ? "Move" : "Arrange");
    say({});
    refresh();
    m_canvas->refresh();
    emit trying(on);
}

// ------------------------------------------------------------------------------------------------------- what is shown

void CharacterCreator::next()
{
    const Scene& s = m_doc->scene();
    int bones = 0, loose = 0, pictures = 0;
    for (int i = 0; i < s.parts.size(); ++i) {
        bones += s.parts[i].kind == Part::Bone;
        if (s.parts[i].kind != Part::Picture)
            continue;
        ++pictures;
        int up = s.parentOf(i);
        while (up >= 0 && s.parts[up].kind == Part::Picture)
            up = s.parentOf(up);
        loose += up < 0 || s.parts[up].kind == Part::Base;
    }
    bool joined = false;
    for (int i = 0; i < s.parts.size(); ++i)
        joined = joined || (s.parts[i].kind == Part::Picture && s.parentOf(i) >= 0 && s.parts[s.parentOf(i)].kind == Part::Picture);
    QString text, button;
    if (m_trying) {
        text = "Trying it out. Drag a hand or a foot.";
        button = "Stop Trying";
        m_stepRun = [this] { m_actions["try"]->setChecked(false); };
    } else if (!pictures) {
        text = bones ? "<b>Next:</b> add the pictures of the character, one for each part or one that bends." : "<b>1.</b> Add the pictures of the character: one for each part, or a single one that bends.";
        button = "Add Pictures…";
        m_stepRun = [this] { m_actions["import"]->trigger(); };
    } else if (!bones && joined) {
        text = "<b>2.</b> The parts are attached to each other already, so their joints can become bones.";
        button = "Bones from the Parts";
        m_stepRun = [this] { m_actions["from-parts"]->trigger(); };
    } else if (!bones) {
        text = "<b>2.</b> Lay a ready skeleton over it, or draw bones yourself from joint to joint.";
        button = "Draw Bones";
        m_stepRun = [this] { m_actions["tool-bone"]->trigger(); };
    } else if (loose) {
        text = QString("<b>3.</b> Move the joints to where they belong. Then connect: %1 not on a bone yet.").arg(loose == 1 ? QString("1 picture is") : QString("%1 pictures are").arg(loose));
        button = "Connect Pictures";
        m_stepRun = [this] { m_actions["connect"]->trigger(); };
    } else {
        text = "<b>4.</b> Every picture is on a bone. Try how it moves.";
        button = "Try It";
        m_stepRun = [this] { m_actions["try"]->setChecked(true); };
    }
    m_step->setText(text);
    m_stepButton->setText(button);
    m_actions["connect"]->setEnabled(bones && loose);
    m_actions["from-parts"]->setEnabled(loose > 0);
    for (QAction* a : m_ready->actions())
        a->setEnabled(!bones || a->data() == "tail");
}

void CharacterCreator::refresh()
{
    const Scene& s = m_doc->scene();
    const Part* p = m_doc->part();
    const int b = base();
    m_filling = true;
    if (!m_name->hasFocus() || !m_name->isModified())
        m_name->setText(b >= 0 ? s.parts[b].name : QString());
    m_actions["undo"]->setEnabled(!m_doc->undoName().isEmpty());
    m_actions["redo"]->setEnabled(!m_doc->redoName().isEmpty());
    const bool weights = m_canvas->tool() == Canvas::Weights && m_canvas->weightPicture() >= 0;
    const bool picture = p && p->kind == Part::Picture, bone = p && p->kind == Part::Bone;
    m_title->setText(!p ? QString("Click a part of the character") : "<b>" + (weights ? s.parts[m_canvas->weightPicture()].name : p->name).toHtmlEscaped() + "</b>&nbsp;&nbsp;" + (weights || picture ? "picture" : bone ? "bone" : "the whole character"));
    m_roleRow->setVisible(!weights && (bone || (picture && !p->fixed && !p->bend.skin())));
    m_basePage->setVisible(!weights && p && p->kind == Part::Base);
    m_picturePage->setVisible(!weights && picture);
    m_bonePage->setVisible(!weights && bone);
    m_weightPage->setVisible(weights);
    for (const char* id : {"forward", "backward"})
        m_actions[id]->setEnabled(picture);
    for (const char* id : {"rename", "delete"})
        m_actions[id]->setEnabled(p);
    m_actions["mirror"]->setEnabled(bone);
    for (const char* id : {"tool-bone", "tool-joint", "tool-cut", "tool-pivot"})
        m_actions[id]->setEnabled(!m_trying);
    if (p)
        m_role->setCurrentIndex(std::max(0, m_role->findData(p->role)));
    if (picture && !m_doc->previewing()) {
        const QList<int> on = Rig::bonesOf(s, m_doc->selected());
        const int scroll = m_bones->currentRow();
        m_bones->clear();
        QHash<int, int> deep;
        const std::function<void(int, int)> list = [&](int i, int depth) {
            if (s.parts[i].kind == Part::Bone) {
                auto* item = new QListWidgetItem(QString(depth * 3, ' ') + s.parts[i].name, m_bones);
                item->setData(Qt::UserRole, s.parts[i].id);
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
                item->setCheckState(on.contains(i) ? Qt::Checked : Qt::Unchecked);
            }
            for (int k = 0; k < s.parts.size(); ++k)
                if (s.parentOf(k) == i && s.parts[k].kind == Part::Bone)
                    list(k, s.parts[i].kind == Part::Bone ? depth + 1 : depth);
        };
        if (b >= 0)
            list(b, 0);
        m_bones->setCurrentRow(scroll);
        m_on->setText(!m_bones->count() ? QString("There are no bones yet.")
                      : on.isEmpty()    ? (s.parentOf(m_doc->selected()) >= 0 && s.parts[s.parentOf(m_doc->selected())].kind == Part::Picture
                                                 ? "It goes along with the picture \"" + s.parts[s.parentOf(m_doc->selected())].name + "\"."
                                                 : QString("It isn't on a bone. Tick one, or drag it onto a bone in the tree."))
                      : on.size() == 1  ? "It goes along with \"" + s.parts[on[0]].name + "\" and keeps its shape. Tick another bone to let it bend."
                                        : QString("It bends with these %1 bones.").arg(on.size()));
        m_fixed->setVisible(on.size() == 1);
        m_fixed->setChecked(p->fixed);
        m_bendBox->setVisible(on.size() > 1);
    }
    if (bone) {
        m_limited->setChecked(p->limited);
        m_least->setValue(p->least);
        m_most->setValue(p->most);
        m_least->setEnabled(p->limited);
        m_most->setEnabled(p->limited);
        m_pulls->setCurrentIndex(std::max(0, m_pulls->findData(p->pulls)));
        QStringList above, on;
        for (int i : Bending::givesWay(s, m_doc->selected()))
            above << s.parts[i].name;
        for (int i = 0; i < s.parts.size(); ++i)
            if (s.parts[i].kind == Part::Picture && Rig::bonesOf(s, i).contains(m_doc->selected()))
                on << s.parts[i].name;
        m_boneText->setText((above.isEmpty() ? QString("Nothing above it gives way when it is pulled.") : "Pull it, and these turn too: " + above.join(", ") + ".") + "\n\n"
                            + (on.isEmpty() ? QString("There is no picture on this bone.") : "It moves: " + on.join(", ") + "."));
    }
    m_filling = false;
    next();
    refreshWeights();
}

void CharacterCreator::refreshWeights()
{
    const int i = m_canvas->weightPicture(), at = m_canvas->weightPoint();
    if (i < 0 || at < 0 || m_canvas->tool() != Canvas::Weights || at >= m_doc->scene().parts[i].bend.around.size())
        return;
    const Scene& s = m_doc->scene();
    const Asp::Bend& b = s.parts[i].bend;
    m_filling = true;
    m_weightBone->clear();
    for (const QString& id : b.drivers)
        if (const int k = id.isEmpty() ? -1 : s.indexOf(id); k >= 0)
            m_weightBone->addItem(s.parts[k].name, id);
    m_weightBone->setCurrentIndex(m_weightBone->findData(b.drivers[at]));
    const Envelope& e = b.around[at];
    for (int k = 0; k < 4; ++k)
        m_wide[k]->setValue((k < 2 ? e.left : e.right)[k % 2]);
    m_evenly->setChecked(m_canvas->settings.evenly);
    m_only->setChecked(e.only);
    m_stiff->setValue(int(std::lround(b.stiff * 10)));
    m_filling = false;
}

// ------------------------------------------------------------------------------------------------------- a new character

NewCharacterDialog::NewCharacterDialog(const Scene& s, int selected, int frame, QWidget* parent) : QDialog(parent)
{
    setWindowTitle("New Character");
    auto* v = new QVBoxLayout(this);
    auto* f = new QFormLayout;
    m_name = new QLineEdit("Character");
    m_name->selectAll();
    f->addRow("Name", m_name);
    v->addLayout(f);
    m_list = new QListWidget;
    m_list->setIconSize({40, 30});
    m_list->setAccessibleName("Pictures that belong to it");
    for (int i = 0; i < s.parts.size(); ++i) {
        const Part& p = s.parts[i];
        if (!p.parent.isEmpty() || p.kind != Part::Picture || p.locked || s.family(i).size() > 1)
            continue;
        auto* item = new QListWidgetItem(p.name, m_list);
        item->setIcon(mouthPicture(*p.drawings[p.drawingIndex(frame)], {40, 30}, devicePixelRatioF()));
        item->setData(Qt::UserRole, p.id);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(i == selected ? Qt::Checked : Qt::Unchecked);
    }
    if (m_list->count()) {
        v->addWidget(new QLabel("Which pictures of this animation belong to it?"));
        v->addWidget(m_list, 1);
    } else {
        m_list->hide();
    }
    v->addWidget(muted("You can add more pictures, and layered files, in the next window."));
    auto* h = new QHBoxLayout;
    h->addStretch();
    auto* cancel = new QPushButton("Cancel");
    auto* ok = new QPushButton("Next");
    ok->setProperty("primary", true);
    ok->setDefault(true);
    h->addWidget(cancel);
    h->addWidget(ok);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    v->addLayout(h);
    setMinimumWidth(380);
}

QString NewCharacterDialog::name() const { return m_name->text().trimmed().isEmpty() ? QString("Character") : m_name->text().trimmed(); }

QStringList NewCharacterDialog::pictures() const
{
    QStringList out;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->checkState() == Qt::Checked)
            out << m_list->item(i)->data(Qt::UserRole).toString();
    return out;
}

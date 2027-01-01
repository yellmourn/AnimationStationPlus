#include "CharacterPanel.h"

#include "Character.h"
#include "Render.h"
#include "SoundPanel.h"
#include "Theme.h"

#include <QAction>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFormLayout>
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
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
const char* const kHelperNames[] = {"Blink", "Breathe", "Swing", "Walk"};
} // namespace

// -------------------------------------------------------------------------------------------------------------- board

class Pad : public QWidget
{
public:
    Pad(CharacterPanel* panel, Control::Kind kind) : m_panel(panel), m_kind(kind)
    {
        setMinimumSize(118, 124);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
        setContextMenuPolicy(Qt::PreventContextMenu);
        setAccessibleName(kind == Control::Turn ? "Turn board" : "Expression board");
        setToolTip("Drag the point. Double-click a name to go all the way there. Right-click a name to rename or delete it.");
    }
    QSize sizeHint() const override { return {138, 132}; }
    void show(const Control* c, const QPointF& at, bool making)
    {
        m_looks.clear();
        m_has = c && (!c->looks.isEmpty() || making);
        if (c)
            for (const Look& l : c->looks)
                m_looks.append({l.name, l.at});
        m_at = at;
        m_making = making;
        setCursor(m_has ? Qt::CrossCursor : Qt::ArrowCursor);
        update();
    }
    QPointF toWidget(const QPointF& p) const { return QPointF(width() / 2.0 + p.x() * (width() / 2.0 - 20), height() / 2.0 + p.y() * (height() / 2.0 - 20)); }

protected:
    QPointF fromWidget(const QPointF& q) const
    {
        QPointF p((q.x() - width() / 2.0) / (width() / 2.0 - 20), (q.y() - height() / 2.0) / (height() / 2.0 - 20));
        if (m_kind == Control::Turn)
            p = {std::clamp(p.x(), -1.0, 1.0), std::clamp(p.y(), -1.0, 1.0)};
        else if (const double r = std::hypot(p.x(), p.y()); r > 1)
            p /= r;
        return std::hypot(p.x(), p.y()) < 0.09 ? QPointF() : p; // the middle is easy to hit
    }
    int lookAt(const QPointF& q) const
    {
        for (int i = 0; i < m_looks.size(); ++i)
            if (QLineF(toWidget(m_looks[i].second), q).length() < 15)
                return i;
        return -1;
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto& k = Theme::c();
        p.setPen(QPen(k.grid, 1));
        p.setBrush(k.field);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.drawRoundedRect(box, 5, 5);
        if (!m_has) {
            p.setPen(k.muted);
            p.drawText(box.adjusted(8, 6, -8, -6), Qt::AlignCenter | Qt::TextWordWrap, m_kind == Control::Turn ? "No views yet" : "No expressions yet");
            return;
        }
        const QPointF mid = toWidget({0, 0});
        p.setPen(QPen(k.grid, 1));
        if (m_kind == Control::Turn) {
            p.drawLine(toWidget({-1, 0}), toWidget({1, 0}));
            p.drawLine(toWidget({0, -1}), toWidget({0, 1}));
        } else {
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(mid, width() / 2.0 - 20, height() / 2.0 - 20);
            for (const auto& l : std::as_const(m_looks))
                p.drawLine(mid, toWidget(l.second));
        }
        p.setBrush(k.muted);
        p.setPen(Qt::NoPen);
        p.drawEllipse(mid, 2, 2);
        QFont f = font();
        f.setPixelSize(10);
        p.setFont(f);
        QList<QRectF> taken;
        for (const auto& l : std::as_const(m_looks)) {
            const QPointF q = toWidget(l.second);
            p.setPen(Qt::NoPen);
            p.setBrush(k.text);
            p.drawEllipse(q, 3, 3);
            const int w = p.fontMetrics().horizontalAdvance(l.first) + 4;
            QRectF t(q.x() - w / 2.0, q.y() + (l.second.y() < -0.01 ? -17 : 4), w, 13);
            t.moveLeft(std::clamp(t.left(), 2.0, std::max(2.0, width() - w - 2.0)));
            auto covered = [&] { return std::any_of(taken.begin(), taken.end(), [&](const QRectF& o) { return o.intersects(t); }); };
            for (double down : {0.0, 13.0, -21.0, -34.0, 26.0}) { // names never lie on each other
                const double top = q.y() + (l.second.y() < -0.01 ? -17 : 4);
                t.moveTop(top + down);
                if (!covered())
                    break;
                t.moveTop(top);
            }
            taken.append(t);
            QColor back = k.field;
            back.setAlphaF(0.75f);
            p.fillRect(t, back);
            p.setPen(k.text);
            p.drawText(t, Qt::AlignCenter, l.first);
        }
        const QPointF at = toWidget(m_at);
        p.setPen(QPen(k.accent, 1.5));
        if (!m_making)
            p.drawLine(mid, at);
        p.setPen(QPen(m_making ? QColor("#e8a33d") : k.accent, 2.5));
        p.setBrush(k.panel);
        p.drawEllipse(at, 7, 7);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (!m_has)
            return;
        if (e->button() == Qt::RightButton && !m_making)
            return m_panel->padMenu(m_kind, lookAt(e->position()), e->globalPosition().toPoint());
        if (e->button() == Qt::LeftButton) {
            m_down = true;
            mouseMoveEvent(e);
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (m_down)
            m_panel->drag(m_kind, fromWidget(e->position()), false);
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton || !m_down)
            return;
        m_down = false;
        m_panel->drag(m_kind, fromWidget(e->position()), true);
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (const int i = lookAt(e->position()); i >= 0 && e->button() == Qt::LeftButton && !m_making)
            m_panel->drag(m_kind, m_looks[i].second, true);
    }

private:
    CharacterPanel* m_panel;
    Control::Kind m_kind;
    QList<QPair<QString, QPointF>> m_looks;
    QPointF m_at;
    bool m_has = false, m_making = false, m_down = false;
};

// -------------------------------------------------------------------------------------------------------------- panel

CharacterPanel::CharacterPanel(Document* doc, const std::function<QAction*(const QString&)>& command, QWidget* parent) : QWidget(parent), m_doc(doc)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(12, 10, 12, 10);
    v->setSpacing(7);
    auto button = [](const QString& text, const QString& tip, const QString& icon = {}) {
        auto* b = new QToolButton;
        b->setText(text);
        b->setToolTip(tip);
        if (!icon.isEmpty()) {
            auto set = [b, icon] { b->setIcon(Theme::icon(icon)); };
            set();
            QObject::connect(Theme::notifier(), &Theme::Notifier::changed, b, set);
            b->setToolButtonStyle(text.isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
        }
        return b;
    };
    auto line = [&] {
        auto* l = new QFrame;
        l->setObjectName("toolLine");
        l->setFixedHeight(1);
        return l;
    };
    auto* top = new QHBoxLayout;
    m_title = new QLabel;
    m_title->setWordWrap(true);
    top->addWidget(m_title, 1);
    auto* who = new QToolButton;
    who->setDefaultAction(command("roles"));
    top->addWidget(who);
    v->addLayout(top);
    m_all = new QWidget;
    auto* a = new QVBoxLayout(m_all);
    a->setContentsMargins(0, 0, 0, 0);
    a->setSpacing(7);
    v->addWidget(m_all);

    // Posing a new view
    m_makeBar = new QWidget;
    auto* mb = new QVBoxLayout(m_makeBar);
    mb->setContentsMargins(0, 0, 0, 0);
    m_makeText = muted("");
    mb->addWidget(m_makeText);
    auto* mr = new QHBoxLayout;
    m_makeName = new QLineEdit;
    m_makeName->setAccessibleName("Name");
    auto* keep = new QPushButton("Keep");
    keep->setProperty("primary", true);
    auto* no = new QPushButton("Cancel");
    mr->addWidget(m_makeName, 1);
    mr->addWidget(keep);
    mr->addWidget(no);
    mb->addLayout(mr);
    a->addWidget(m_makeBar);
    connect(keep, &QPushButton::clicked, this, &CharacterPanel::keepLook);
    connect(m_makeName, &QLineEdit::returnPressed, this, &CharacterPanel::keepLook);
    connect(no, &QPushButton::clicked, this, &CharacterPanel::cancelLook);

    m_boards = new QWidget;
    auto* g = new QGridLayout(m_boards);
    g->setContentsMargins(0, 0, 0, 0);
    g->setSpacing(5);
    for (int i = 0; i < 2; ++i) {
        const auto kind = Control::Kind(i);
        Board& b = m_board[i];
        b.which = new QComboBox;
        b.which->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        b.which->setMinimumContentsLength(6);
        b.which->setAccessibleName(i ? "Whose expressions" : "What turns");
        b.pad = new Pad(this, kind);
        b.make = button("", i ? "New expression: pose the face, then keep it" : "New view: pose the head or body as it looks from that side, then keep it", "plus");
        b.out = button("", "Take out the change in this frame", "minus");
        b.on = button("", "Use this board, or leave it out for now", "eye");
        b.on->setCheckable(true);
        b.ready = new QPushButton(i ? "Starter Faces" : "Simple Turn");
        b.ready->setToolTip(i ? "Makes happy, sad, angry, surprised and sleepy from the eyebrows, eyes and mouth. Change them as you like."
                              : "Makes four views from the front one: what is on the head moves over it like on a ball. For more than that, pose views of your own.");
        g->addWidget(b.which, 0, i);
        g->addWidget(b.pad, 1, i);
        auto* h = new QHBoxLayout;
        h->setSpacing(1);
        h->addWidget(b.ready, 1);
        h->addStretch();
        h->addWidget(b.make);
        h->addWidget(b.out);
        h->addWidget(b.on);
        g->addLayout(h, 2, i);
        connect(b.make, &QToolButton::clicked, this, [this, kind] { startLook(kind); });
        connect(b.which, &QComboBox::activated, this, [this, i] {
            m_board[i].shown = m_board[i].which->currentData().toString();
            refresh();
        });
        connect(b.on, &QToolButton::clicked, this, [this, kind](bool on) {
            edit(on ? "Use Board" : "Leave Out Board", [&](Project& p) {
                const int c = control(kind);
                if (c >= 0)
                    p.scenes[0].controls[c].on = on;
                return c >= 0;
            });
        });
        connect(b.out, &QToolButton::clicked, this, [this, kind] {
            edit("Take Out Change", [&](Project& p) {
                const int c = control(kind), f = m_doc->frame();
                return c >= 0 && p.scenes[0].controls[c].keys.removeIf([f](const Control::Key& q) { return q.frame == f; }) > 0;
            });
        });
        connect(b.ready, &QPushButton::clicked, this, [this, i, kind] {
            const int r = root();
            if (r < 0)
                return;
            QString why, made;
            edit(i ? "Starter Faces" : "Simple Turn", [&](Project& p) {
                Scene& s = p.scenes[0];
                if (std::none_of(s.parts.begin(), s.parts.end(), [](const Part& q) { return !q.role.isEmpty(); }))
                    Character::guessRoles(&s, r);
                const int c = control(kind);
                int on = c >= 0 ? s.indexOf(s.controls[c].root) : Character::find(s, r, "head");
                if (on < 0)
                    on = m_doc->selected();
                made = s.parts[on].name;
                return i ? Character::makeFaces(&s, on, m_doc->frame(), &why) : Character::makeTurn(&s, on, m_doc->frame(), &why);
            });
            emit say(why.isEmpty() ? QString("Now drag the point on the board: \"%1\" follows.").arg(made) : why);
        });
    }
    a->addWidget(m_boards);
    auto* views = new QToolButton;
    views->setDefaultAction(command("turnaround"));
    views->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    a->addWidget(views);
    auto* tr = new QHBoxLayout;
    m_takes = new QSpinBox;
    m_takes->setRange(0, 1000);
    m_takes->setValue(6);
    m_takes->setSuffix(" frames");
    m_takes->setSpecialValueText("no time");
    m_takes->setAccessibleName("A change takes");
    m_takes->setToolTip("How long it takes to get from the last look to the new one, which is reached in this frame");
    tr->addWidget(new QLabel("A change takes"));
    tr->addWidget(m_takes);
    tr->addStretch();
    a->addLayout(tr);

    a->addWidget(line());
    auto* self = new QHBoxLayout;
    self->setSpacing(2);
    self->addWidget(new QLabel("<b>Moves by itself</b>"), 1);
    m_add = button("Add", "Let it blink, breathe, walk, or let hair swing", "plus");
    m_add->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(m_add);
    for (auto [text, kind] : {std::pair{"Walk", Helper::Walk}, {"Blink", Helper::Blink}, {"Breathe", Helper::Breathe}, {"Swing the selected part", Helper::Swing}})
        connect(menu->addAction(text), &QAction::triggered, this, [this, k = kind] { addHelper(k); });
    m_add->setMenu(menu);
    m_poses = button("", "Turn it into ordinary poses, so you can change every frame by hand", "key");
    m_remove = button("", "Take it away", "minus");
    for (QToolButton* b : {m_add, m_poses, m_remove})
        self->addWidget(b);
    a->addLayout(self);
    m_list = new QListWidget;
    m_list->setFixedHeight(76);
    m_list->setAccessibleName("Moves by itself");
    a->addWidget(m_list);
    m_settings = new QWidget;
    m_form = new QFormLayout(m_settings);
    m_form->setContentsMargins(0, 0, 0, 0);
    m_form->setVerticalSpacing(4);
    a->addWidget(m_settings);
    connect(m_poses, &QToolButton::clicked, this, &CharacterPanel::toPoses);
    connect(m_remove, &QToolButton::clicked, this, [this] {
        const QList<int> gone = group();
        edit("Stop Moving by Itself", [&](Project& p) {
            for (int i = int(gone.size()) - 1; i >= 0; --i)
                p.scenes[0].helpers.removeAt(gone[i]);
            return !gone.isEmpty();
        });
    });
    connect(m_list, &QListWidget::currentRowChanged, this, [this] {
        if (!m_filling)
            fillHelper();
    });
    connect(m_list, &QListWidget::itemChanged, this, [this](QListWidgetItem* it) {
        if (m_filling)
            return;
        const bool on = it->checkState() == Qt::Checked;
        m_list->setCurrentItem(it);
        edit(on ? "Move by Itself" : "Pause Moving by Itself", [&](Project& p) {
            for (int i : group())
                p.scenes[0].helpers[i].on = on;
            return true;
        });
    });

    a->addWidget(line());
    auto* of = new QHBoxLayout;
    of->setSpacing(2);
    of->addWidget(new QLabel("<b>Outfit</b>"));
    m_outfit = new QComboBox;
    m_outfit->setAccessibleName("Outfit");
    of->addWidget(m_outfit, 1);
    auto* plus = button("", "New outfit: the parts you tick get drawings of their own in it", "plus");
    auto* color = button("", "Swap a color of the selected part", "fill");
    auto* less = button("", "Delete this outfit", "minus");
    for (QToolButton* b : {plus, color, less})
        of->addWidget(b);
    a->addLayout(of);
    connect(m_outfit, &QComboBox::activated, this, [this] {
        edit("Change Outfit", [this](Project& p) {
            Character::wear(&p.scenes[0], m_outfit->currentText());
            return p.scenes[0].outfit != m_doc->scene().outfit;
        });
    });
    connect(plus, &QToolButton::clicked, this, &CharacterPanel::newOutfit);
    connect(color, &QToolButton::clicked, this, &CharacterPanel::swapColor);
    connect(less, &QToolButton::clicked, this, [this] {
        edit("Delete Outfit", [this](Project& p) {
            const auto n = p.scenes[0].outfits.size();
            Character::removeOutfit(&p.scenes[0], p.scenes[0].outfit);
            return p.scenes[0].outfits.size() != n;
        });
    });
    auto* more = new QHBoxLayout;
    for (const char* id : {"movements", "character-new"}) {
        auto* b = new QToolButton;
        b->setDefaultAction(command(id));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        more->addWidget(b);
    }
    more->addStretch();
    v->addWidget(line());
    v->addLayout(more);
    v->addStretch();

    for (auto signal : {&Document::changed, &Document::frameChanged, &Document::selectionChanged})
        connect(doc, signal, this, &CharacterPanel::refresh);
    refresh();
}

QSize CharacterPanel::minimumSizeHint() const
{
    const QSize s = layout()->minimumSize();
    return {s.width(), std::max(s.height(), layout()->totalHeightForWidth(std::max(width(), s.width())))};
}

bool CharacterPanel::event(QEvent* e)
{
    const bool done = QWidget::event(e);
    if (e->type() == QEvent::LayoutRequest || e->type() == QEvent::Resize) // (the scroll area doesn't notice by itself)
        for (int ms : {0, 50}) // (texts and buttons that show for the first time get their real size a little later)
            QTimer::singleShot(ms, this, [this] {
                const int high = std::max(minimumSizeHint().height(), parentWidget() ? parentWidget()->height() : 0);
                if (height() != high)
                    resize(width(), high);
            });
    return done;
}

void CharacterPanel::edit(const QString& name, const std::function<bool(Project&)>& change, const QString& key)
{
    Project next = m_doc->project();
    if (change(next))
        m_doc->apply(next, name, key);
}

int CharacterPanel::root() const { return m_doc->selected() < 0 ? -1 : Character::rootOf(m_doc->scene(), m_doc->selected()); }

int CharacterPanel::control(Control::Kind k) const
{
    const Scene& s = m_doc->scene();
    const int r = root();
    if (r < 0)
        return -1;
    const QList<int> all = s.family(r);
    int near = -1;
    for (int i = 0; i < s.controls.size(); ++i)
        if (s.controls[i].kind == k && all.contains(s.indexOf(s.controls[i].root))) {
            if (s.controls[i].id == m_board[k].shown)
                return i;
            near = near < 0 ? i : near;
        }
    for (int p = m_doc->selected(), guard = 0; p >= 0 && guard < 256; p = s.parentOf(p), ++guard) // the nearest one above
        if (const int i = s.findControl(s.parts[p].id, k); i >= 0)
            return i;
    return near;
}

void CharacterPanel::drag(Control::Kind k, const QPointF& to, bool done)
{
    if (making()) { // where the new look belongs
        m_makeAt = to;
        return refresh();
    }
    const int c = control(k), f = m_doc->frame();
    if (c < 0)
        return;
    if (!m_dragging) {
        m_dragging = true;
        m_start = m_doc->project();
    }
    Project next = m_start;
    Control& b = next.scenes[0].controls[c];
    const bool there = std::any_of(b.keys.begin(), b.keys.end(), [f](const Control::Key& q) { return q.frame == f; });
    if (!there) {
        const int takes = m_takes->value();
        const QPointF was = b.at(f);
        const bool moving = [&] { // on its way already: this is only a correction
            for (int i = 0; i + 1 < b.keys.size(); ++i)
                if (b.keys[i].frame < f && b.keys[i + 1].frame > f && b.keys[i].move != Pose::Hold)
                    return true;
            return false;
        }();
        if (!moving && f > 1) {
            int before = 0;
            for (const Control::Key& q : std::as_const(b.keys))
                if (q.frame < f)
                    before = q.frame;
            if (!before) { // it started looking normal, or as it did before the first change
                b.keyForEdit(1).move = Pose::Hold;
                b.keyForEdit(1).at = was;
                before = 1;
            }
            if (takes > 0) {
                const int go = std::max(before, f - takes);
                Control::Key& q = b.keyForEdit(go);
                q.at = go == before ? q.at : was;
                q.move = Pose::EaseBoth;
            } else {
                b.keyForEdit(before).move = Pose::Hold;
            }
        }
        Control::Key& q = b.keyForEdit(f);
        if (!moving)
            q.move = Pose::Hold;
    }
    b.keyForEdit(f).at = to;
    b.on = true;
    if (!done)
        return m_doc->preview(next);
    m_dragging = false;
    m_doc->apply(next, k == Control::Turn ? "Turn" : "Expression");
}

void CharacterPanel::padMenu(Control::Kind k, int look, const QPoint& at)
{
    const int c = control(k);
    if (c < 0)
        return;
    QMenu m(this);
    if (look >= 0) {
        const QString name = m_doc->scene().controls[c].looks[look].name;
        connect(m.addAction("Rename \"" + QString(name).replace("&", "&&") + "\"…"), &QAction::triggered, this, [=] {
            bool ok = false;
            const QString now = QInputDialog::getText(this, "Rename", "Name", QLineEdit::Normal, name, &ok).trimmed();
            if (ok && !now.isEmpty())
                edit("Rename Look", [&](Project& p) {
                    p.scenes[0].controls[c].looks[look].name = now;
                    return true;
                });
        });
        connect(m.addAction("Delete \"" + QString(name).replace("&", "&&") + "\""), &QAction::triggered, this, [=] {
            edit("Delete Look", [&](Project& p) {
                p.scenes[0].controls[c].looks.removeAt(look);
                return true;
            });
        });
        m.addSeparator();
    }
    if (k == Control::Turn) {
        QAction* blend = m.addAction("Drawings Turn into Each Other");
        blend->setCheckable(true);
        blend->setChecked(m_doc->scene().controls[c].blend);
        connect(blend, &QAction::triggered, this, [=](bool on) {
            edit(on ? "Blend Drawings" : "Swap Drawings", [&](Project& p) {
                p.scenes[0].controls[c].blend = on;
                return true;
            });
        });
    }
    connect(m.addAction("Turn into Ordinary Poses"), &QAction::triggered, this, [=] {
        edit("Turn into Poses", [&](Project& p) { return Character::toPoses(&p.scenes[0], p.scenes[0].controls[c].id); });
        emit say("It is made of ordinary poses now, so you can change every frame by hand.");
    });
    connect(m.addAction(k == Control::Turn ? "Delete All Views" : "Delete All Expressions"), &QAction::triggered, this, [=] {
        edit("Delete Board", [&](Project& p) {
            p.scenes[0].controls.removeAt(c);
            return true;
        });
    });
    m.exec(at);
}

void CharacterPanel::startLook(Control::Kind k)
{
    const int r = root();
    if (r < 0 || making())
        return;
    const int i = m_doc->selected(), f = m_doc->frame();
    Project next = m_doc->project();
    Scene& s = next.scenes[0];
    int c = control(k);
    if (m_board[k].which->currentData().toString() == "new" || c < 0) {
        Control fresh;
        fresh.id = newId();
        int on = i;
        if (m_board[k].which->currentData().toString() != "new") // the head, if it is known
            if (const int h = Character::find(s, r, "head"); h >= 0)
                on = h;
        fresh.root = s.parts[on].id;
        fresh.kind = k;
        s.controls.append(fresh);
        c = int(s.controls.size()) - 1;
    }
    m_making = s.controls[c].id;
    m_makeAt = Character::freeSpot(s.controls[c]);
    s.controls[c].on = false; // posed from the plain look
    m_makePart = s.controls[c].root;
    m_before = s;
    m_makeFrame = f;
    m_board[k].shown = m_making;
    const auto name = [&]() -> QString {
        if (k == Control::Turn)
            for (auto [at, n] : {std::pair{QPointF(-1, 0), "Left"}, {QPointF(1, 0), "Right"}, {QPointF(0, -1), "Up"}, {QPointF(0, 1), "Down"}})
                if (at == m_makeAt)
                    return n;
        return QString(k == Control::Turn ? "View %1" : "Face %1").arg(s.controls[c].looks.size() + 1);
    }();
    m_makeName->setText(name);
    m_makeText->setText(QString("Now pose \"%1\" and what is on it as it should look: move, turn, resize, bend, or swap drawings. Click the board where it belongs, then press Keep.")
                            .arg(s.parts[s.indexOf(m_makePart)].name));
    m_doc->apply(next, k == Control::Turn ? "New View" : "New Expression");
    m_makeName->selectAll();
    refresh();
}

void CharacterPanel::keepLook()
{
    if (!making())
        return;
    const QString id = m_making, name = m_makeName->text().trimmed();
    bool kept = false;
    edit("Keep Look", [&](Project& p) {
        Scene& s = p.scenes[0];
        for (int c = 0; c < s.controls.size(); ++c)
            if (s.controls[c].id == id) {
                kept = Character::keepLook(&s, c, m_before, m_makeFrame, name.isEmpty() ? QString("Look") : name, m_makeAt);
                s.controls[c].on = true;
            }
        return kept;
    });
    if (!kept)
        return emit say("Nothing was changed yet. Pose it first, or press Cancel.");
    m_making.clear();
    refresh();
    emit say("Kept. Drag the point on the board toward \"" + name + "\" to use it.");
}

void CharacterPanel::cancelLook()
{
    if (!making())
        return;
    const QString id = m_making;
    m_making.clear();
    edit("Cancel Look", [&](Project& p) {
        Scene& s = p.scenes[0];
        for (Part& q : s.parts)
            if (const int old = m_before.indexOf(q.id); old >= 0)
                q.poses = m_before.parts[old].poses;
        for (int c = int(s.controls.size()) - 1; c >= 0; --c)
            if (s.controls[c].id == id) {
                s.controls[c].on = true;
                if (s.controls[c].looks.isEmpty())
                    s.controls.removeAt(c);
            }
        return true;
    });
    refresh();
}

void CharacterPanel::addHelper(Helper::Kind k)
{
    const int i = m_doc->selected(), r = root();
    if (i < 0)
        return;
    const double fps = m_doc->project().rate.fps();
    QString line;
    edit(QString("Add ") + kHelperNames[k], [&](Project& p) {
        Scene& s = p.scenes[0];
        if (std::none_of(s.parts.begin(), s.parts.end(), [](const Part& q) { return !q.role.isEmpty(); }))
            Character::guessRoles(&s, r);
        QList<int> on{k == Helper::Swing ? i : k == Helper::Blink ? i : r};
        if (k == Helper::Blink) {
            QList<int> eyes;
            for (const char* role : {"eye-l", "eye-r", "eyes"})
                if (const int e = Character::find(s, r, role); e >= 0)
                    eyes.append(e);
            if (!eyes.isEmpty() && !s.parts[i].role.startsWith("eye"))
                on = eyes;
            else if (s.parts[i].role == "eye-l" || s.parts[i].role == "eye-r")
                on = eyes;
        }
        for (int part : std::as_const(on)) {
            const QString id = s.parts[part].id;
            s.helpers.removeIf([&](const Helper& h) { return h.root == id && h.kind == k && k != Helper::Walk; });
            Helper h;
            h.id = newId();
            h.root = id;
            h.kind = k;
            if (k == Helper::Blink) {
                h.every = 3.5 * fps;
                h.lasts = std::max(2, int(std::lround(0.18 * fps)));
                for (int d = 0; d < s.parts[part].drawings.size(); ++d) { // the closed eye goes by its name
                    const QString n = s.parts[part].drawings[d]->name.toLower();
                    if (n.contains("half"))
                        h.half = d;
                    else if (n.contains("closed") || n.contains("shut"))
                        h.closed = d;
                }
            } else if (k == Helper::Breathe) {
                h.every = 3.2 * fps;
            } else if (k == Helper::Swing) {
                h.every = 0.7 * fps;
            } else {
                const double leg = Character::legLength(s, part, m_doc->frame());
                h.every = std::max(2.0, std::round(0.5 * fps));
                h.step = leg > 0 ? std::round(leg * 0.7) : 100;
                // Arrives in this frame, or at the end when that is too early
                h.last = m_doc->frame() > h.every * 2 ? m_doc->frame() : s.length;
            }
            if (line.isEmpty())
                line = h.id;
            s.helpers.append(h);
        }
        return true;
    });
    if (const int row = int(m_lines.indexOf(line)); row >= 0)
        m_list->setCurrentRow(row);
    const Scene& s = m_doc->scene();
    if (k == Helper::Walk && Character::legLength(s, r, m_doc->frame()) <= 0)
        emit say("No legs were found. Press \"Who Is Who\" and tell which parts are the legs.");
    else if (k == Helper::Walk)
        emit say("It walks in and arrives where it stands now. The settings below change that.");
    else if (k == Helper::Swing && s.parts[i].bend.kind != Asp::Bend::Bones)
        emit say("It swings around its turning point. With bones in it, it swings softly from one end to the other.");
}

QList<int> CharacterPanel::group() const
{
    QList<int> out;
    const Scene& s = m_doc->scene();
    const QString id = m_lines.value(m_list->currentRow());
    const Helper* first = nullptr;
    for (const Helper& h : s.helpers)
        if (h.id == id)
            first = &h;
    if (!first)
        return out;
    const int r = Character::rootOf(s, s.indexOf(first->root));
    for (int i = 0; i < s.helpers.size(); ++i) {
        const Helper& h = s.helpers[i];
        if (h.id == id || (h.kind == Helper::Blink && first->kind == Helper::Blink && Character::rootOf(s, s.indexOf(h.root)) == r))
            out.append(i);
    }
    return out;
}

void CharacterPanel::toPoses()
{
    const QList<int> all = group();
    if (all.isEmpty())
        return;
    QStringList ids;
    for (int i : all)
        ids << m_doc->scene().helpers[i].id;
    edit("Turn into Poses", [&](Project& p) {
        for (const QString& id : ids)
            Character::toPoses(&p.scenes[0], id);
        return true;
    });
    emit say("It is made of ordinary poses now, so you can change every frame by hand.");
}

void CharacterPanel::editHelper(const QString& key, const std::function<void(Helper&)>& change)
{
    if (m_filling)
        return;
    const QList<int> all = group();
    if (all.isEmpty())
        return;
    edit("Moves by Itself", [&](Project& p) {
        for (int i : all)
            change(p.scenes[0].helpers[i]);
        return true;
    }, key + m_lines.value(m_list->currentRow()));
}

void CharacterPanel::fillHelper()
{
    const QList<int> all = group();
    m_poses->setEnabled(!all.isEmpty());
    m_remove->setEnabled(!all.isEmpty());
    m_settings->setVisible(!all.isEmpty());
    if (all.isEmpty()) {
        m_formOf.clear();
        return;
    }
    const Scene& s = m_doc->scene();
    const Helper& h = s.helpers[all[0]];
    const double fps = m_doc->project().rate.fps();
    const Part& part = s.parts[s.indexOf(h.root)];
    QString of = h.id + QString::number(fps) + QString::number(s.length);
    for (const DrawingPtr& d : part.drawings)
        of += h.kind == Helper::Blink ? d->name + d->id : QString();
    m_filling = true;
    if (of != m_formOf) {
        m_formOf = of;
        m_loaders.clear();
        while (m_form->rowCount())
            m_form->removeRow(0);
        auto number = [&](const QString& name, double min, double max, int decimals, const QString& unit, const std::function<double(const Helper&)>& get, const std::function<void(Helper&, double)>& set, const QString& tip = {}) {
            auto* b = new QDoubleSpinBox;
            b->setRange(min, max);
            b->setDecimals(decimals);
            b->setMinimumWidth(74);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed); // (two beside each other have to fit)
            b->setSingleStep(decimals ? 0.1 : 1);
            b->setSuffix(unit);
            b->setKeyboardTracking(false);
            b->setAccessibleName(name);
            b->setToolTip(tip);
            connect(b, &QDoubleSpinBox::valueChanged, this, [=](double v) { editHelper(name, [&](Helper& x) { set(x, v); }); });
            m_loaders.append([b, get](const Helper& x) { b->setValue(get(x)); });
            return b;
        };
        auto check = [&](const QString& name, bool Helper::*value) {
            auto* b = new QCheckBox(name);
            connect(b, &QCheckBox::toggled, this, [=](bool on) { editHelper({}, [&](Helper& x) { x.*value = on; }); });
            m_loaders.append([b, value](const Helper& x) { b->setChecked(x.*value); });
            return b;
        };
        auto pair = [](QWidget* a, QWidget* b) {
            auto* w = new QWidget;
            auto* l = new QHBoxLayout(w);
            l->setContentsMargins(0, 0, 0, 0);
            l->addWidget(a, 1);
            if (b)
                l->addWidget(b, 1);
            return w;
        };
        auto percent = [&](const QString& name) {
            return number(name, 0, 500, 0, "%", [](const Helper& x) { return x.amount * 100; }, [](Helper& x, double v) { x.amount = v / 100; });
        };
        auto seconds = [&](const QString& name, double max) {
            return number(name, 0.1, max, 1, " s", [fps](const Helper& x) { return x.every / fps; }, [fps](Helper& x, double v) { x.every = std::max(1.0, v * fps); });
        };
        auto frames = [&] {
            auto* a = number("From frame", 1, 99999, 0, "", [](const Helper& x) { return x.first; }, [](Helper& x, double v) { x.first = int(v); });
            auto* z = number("To frame", 0, 100000, 0, "", [](const Helper& x) { return x.last; }, [](Helper& x, double v) { x.last = int(v); });
            a->setPrefix("from ");
            z->setPrefix("to ");
            z->setSpecialValueText("to the end");
            return pair(a, z);
        };
        auto list = [&](const QString& name, const QStringList& items, const std::function<int(const Helper&)>& get, const std::function<void(Helper&, int)>& set) {
            auto* b = new QComboBox;
            b->addItems(items);
            b->setAccessibleName(name);
            b->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            b->setMinimumContentsLength(8);
            connect(b, &QComboBox::activated, this, [=](int v) { editHelper({}, [&](Helper& x) { set(x, v); }); });
            m_loaders.append([b, get](const Helper& x) { b->setCurrentIndex(get(x)); });
            return b;
        };
        switch (h.kind) {
        case Helper::Blink: {
            m_form->addRow("About every", seconds("Blink about every", 600));
            m_form->addRow("It takes", number("A blink takes", 1, 100, 0, " frames", [](const Helper& x) { return x.lasts; }, [](Helper& x, double v) { x.lasts = int(v); }));
            QStringList names{"squeeze the eye"};
            for (const DrawingPtr& d : part.drawings)
                names << d->name;
            m_form->addRow("Closed eye", list("Closed eye", names, [](const Helper& x) { return x.closed + 1; }, [](Helper& x, int v) { x.closed = v - 1; }));
            names[0] = "none";
            m_form->addRow("Half open", list("Half open eye", names, [](const Helper& x) { return x.half + 1; }, [](Helper& x, int v) { x.half = v - 1; }));
            break;
        }
        case Helper::Breathe:
            m_form->addRow("One breath", seconds("One breath takes", 60));
            m_form->addRow("How deep", percent("How deep"));
            break;
        case Helper::Swing:
            m_form->addRow("One swing", seconds("One swing takes", 20));
            m_form->addRow("How much", percent("How much it swings"));
            break;
        case Helper::Walk:
            m_form->addRow("Way of walking", list("Way of walking", {"Normal", "Sneaking", "Marching", "Tired", "Running"}, [](const Helper& x) { return int(x.style); }, [](Helper& x, int v) { x.style = Helper::Style(v); }));
            m_form->addRow("Frames", frames());
            m_form->addRow("Direction", list("Direction", {"to the left", "to the right"}, [](const Helper& x) { return int(x.toRight); }, [](Helper& x, int v) { x.toRight = v; }));
            m_form->addRow("It", list("Where it walks", {"arrives where it stands", "leaves from where it stands", "walks on the spot"}, [](const Helper& x) { return x.inPlace ? 2 : x.arrive ? 0 : 1; },
                                      [](Helper& x, int v) {
                                          x.inPlace = v == 2;
                                          x.arrive = v != 1;
                                      }));
            m_form->addRow("One step", pair(number("One step takes", 1, 1000, 0, " frames", [](const Helper& x) { return x.every; }, [](Helper& x, double v) { x.every = v; }),
                                            number("Length of a step", 0, 10000, 0, " wide", [](const Helper& x) { return x.step; }, [](Helper& x, double v) { x.step = v; })));
            m_form->addRow("Arms swing", number("Arms swing", 0, 180, 0, QString(QChar(0x00b0)), [](const Helper& x) { return x.arms; }, [](Helper& x, double v) { x.arms = v; }));
            m_form->addRow("Up and down", percent("Up and down"));
            m_form->addRow("", check("Look the other way", &Helper::mirror));
            break;
        }
    }
    for (const auto& load : std::as_const(m_loaders))
        load(h);
    m_filling = false;
}

void CharacterPanel::newOutfit()
{
    const int r = root();
    if (r < 0)
        return;
    const Scene& s = m_doc->scene();
    QDialog d(this);
    d.setWindowTitle("New Outfit");
    auto* name = new QLineEdit(QString("Outfit %1").arg(std::max<int>(2, int(s.outfits.size()) + 1)));
    auto* list = new QListWidget;
    for (int i : s.family(r)) {
        const QString role = s.parts[i].role;
        auto* it = new QListWidgetItem(s.parts[i].name, list);
        it->setData(Qt::UserRole, i);
        const bool clothes = role == "body" || role.startsWith("arm") || role.startsWith("thigh") || role.startsWith("shin") || role.startsWith("foot") || role == "clothes" || i == m_doc->selected();
        it->setCheckState(clothes ? Qt::Checked : Qt::Unchecked);
    }
    list->setMinimumSize(300, 220);
    auto* f = new QFormLayout;
    f->addRow("Name", name);
    auto* v = new QVBoxLayout(&d);
    v->addLayout(f);
    v->addWidget(muted("The parts you tick get drawings of their own in this outfit. Everything else, and every movement, stays the same."));
    v->addWidget(list, 1);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText("Make Outfit");
    for (QAbstractButton* b : box->buttons())
        b->setIcon({});
    connect(box, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    v->addWidget(box);
    if (d.exec() != QDialog::Accepted)
        return;
    QString n = name->text().trimmed();
    if (n.isEmpty() || s.outfits.contains(n) || n == "Standard")
        return emit say("There is an outfit with that name already.");
    QList<int> parts;
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->checkState() == Qt::Checked)
            parts.append(list->item(i)->data(Qt::UserRole).toInt());
    edit("New Outfit", [&](Project& p) {
        Character::addOutfit(&p.scenes[0], n, parts);
        return true;
    });
    emit say("Draw on the clothes or swap their colors. The other outfit stays as it was.");
}

void CharacterPanel::swapColor()
{
    const Part* p = m_doc->part();
    if (!p || p->locked)
        return;
    const int i = m_doc->selected();
    const Drawing& d = *p->drawings[p->drawingIndex(m_doc->frame())];
    // The color it has most of, for a start
    QHash<QRgb, int> count;
    for (int y = 0; y < d.image.height(); y += 3)
        for (int x = 0; x < d.image.width(); x += 3)
            if (const QRgb c = d.image.pixel(x, y); qAlpha(c) == 255 && qGray(c) > 60)
                ++count[c & 0xfff8f8f8];
    QRgb most = 0xffffffff;
    for (auto it = count.begin(); it != count.end(); ++it)
        if (it.value() > count.value(most))
            most = it.key();
    const QColor from = QColorDialog::getColor(QColor(most), this, "The color to replace in \"" + p->name + "\"");
    if (!from.isValid())
        return;
    const QColor to = QColorDialog::getColor(from, this, "The new color");
    if (!to.isValid())
        return;
    int changed = 0;
    edit("Swap Color", [&](Project& n) { return (changed = Character::recolor(&n.scenes[0].parts[i], from, to, 0.3)) > 0; });
    emit say(changed ? QString("Changed in %1 %2.").arg(changed).arg(changed == 1 ? "drawing" : "drawings") : QString("That color isn't in this part."));
}

void CharacterPanel::refresh()
{
    if (m_paused)
        return;
    const Scene& s = m_doc->scene();
    if (making() && (std::none_of(s.controls.begin(), s.controls.end(), [this](const Control& c) { return c.id == m_making && !c.on; }) || s.indexOf(m_makePart) < 0))
        m_making.clear(); // undone
    const int r = root();
    m_all->setVisible(r >= 0);
    m_makeBar->setVisible(making());
    m_title->setText(r < 0 ? QString("Click a part of a character, or start with the practice character.")
                           : QString("<b>%1</b>&nbsp;&nbsp;with %2 parts").arg(s.parts[r].name.toHtmlEscaped()).arg(s.family(r).size()));
    if (r < 0)
        return;
    m_filling = true;
    const QList<int> all = s.family(r);
    for (int i = 0; i < 2; ++i) {
        Board& b = m_board[i];
        const bool other = making() && std::none_of(s.controls.begin(), s.controls.end(), [&](const Control& c) { return c.id == m_making && c.kind == i; });
        const int c = control(Control::Kind(i));
        b.which->clear();
        for (const Control& q : s.controls)
            if (q.kind == i && all.contains(s.indexOf(q.root)))
                b.which->addItem(QString("%1: %2").arg(i ? "Face" : "Turn", s.parts[s.indexOf(q.root)].name), q.id);
        const Part& now = s.parts[m_doc->selected()];
        if (s.findControl(now.id, Control::Kind(i)) < 0)
            b.which->addItem(QString("%1: new for %2").arg(i ? "Face" : "Turn", now.name), "new");
        const bool fresh = b.shown == "new" && b.which->findData("new") >= 0;
        b.which->setCurrentIndex(std::max(0, fresh ? b.which->findData("new") : c >= 0 ? b.which->findData(s.controls[c].id) : 0));
        const Control* shown = c >= 0 && !fresh ? &s.controls[c] : nullptr;
        const bool mine = making() && !other;
        b.pad->show(shown, mine ? m_makeAt : shown ? shown->at(m_doc->frame()) : QPointF(), mine);
        b.pad->setEnabled(!other);
        b.which->setEnabled(!making());
        b.make->setEnabled(!making());
        const bool some = shown && (!shown->looks.isEmpty() || mine);
        b.ready->setVisible(!some); // (there is room for one of them)
        b.out->setVisible(some);
        b.on->setVisible(some);
        b.ready->setEnabled(!making());
        b.on->setEnabled(shown && !making());
        b.on->setChecked(shown && shown->on);
        const int f = m_doc->frame();
        b.out->setEnabled(shown && !making() && std::any_of(shown->keys.begin(), shown->keys.end(), [f](const Control::Key& q) { return q.frame == f; }));
    }
    // What moves by itself: one line for both eyes
    QStringList ids, names;
    QList<bool> on;
    bool blinks = false;
    for (const Helper& h : s.helpers) {
        const int p = s.indexOf(h.root);
        if (!all.contains(p) || (h.kind == Helper::Blink && blinks))
            continue;
        blinks = blinks || h.kind == Helper::Blink;
        ids << h.id;
        on << h.on;
        names << (h.kind == Helper::Walk ? QString("Walk, frame %1 to %2").arg(h.first).arg(h.last ? QString::number(h.last) : QString("the end"))
                  : h.kind == Helper::Swing ? "Swing: " + s.parts[p].name : QString(kHelperNames[h.kind]));
    }
    const QString was = m_lines.value(m_list->currentRow());
    if (ids != m_lines) {
        m_lines = ids;
        m_list->clear();
        for (const QString& n : std::as_const(names))
            (new QListWidgetItem(n, m_list))->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        m_list->setCurrentRow(std::max(ids.isEmpty() ? -1 : 0, int(ids.indexOf(was))));
    }
    for (int i = 0; i < ids.size(); ++i) {
        m_list->item(i)->setText(names[i]);
        m_list->item(i)->setCheckState(on[i] ? Qt::Checked : Qt::Unchecked);
    }
    m_list->setVisible(!ids.isEmpty());
    m_outfit->clear();
    m_outfit->addItems(s.outfits.isEmpty() ? QStringList{"Standard"} : s.outfits);
    m_outfit->setCurrentText(s.outfits.isEmpty() ? QString("Standard") : s.outfit);
    m_filling = false;
    fillHelper();
}

// ------------------------------------------------------------------------------------------------------------ dialogs

RolesDialog::RolesDialog(const Scene& scene, int root, QWidget* parent) : QDialog(parent)
{
    setWindowTitle("Who Is Who");
    Scene s = scene;
    Character::guessRoles(&s, root);
    auto* v = new QVBoxLayout(this);
    auto* top = muted("This is how the program finds the legs for walking and the eyes for blinking. Most names were understood already. Left and right are as you see them in the picture.");
    v->addWidget(top);
    auto* inside = new QWidget;
    auto* g = new QGridLayout(inside);
    g->setContentsMargins(0, 0, 8, 0);
    g->setVerticalSpacing(3);
    int row = 0;
    for (int i : s.family(root)) {
        const Part& p = s.parts[i];
        auto* pic = new QLabel;
        pic->setPixmap(mouthPicture(*p.drawings[p.drawingIndex(1)], {40, 30}, devicePixelRatioF()));
        auto* b = new QComboBox;
        for (const auto& r : Character::roles())
            b->addItem(r.name, QString(r.id));
        b->setCurrentIndex(std::max(0, b->findData(p.role)));
        b->setAccessibleName(p.name);
        b->setFocusPolicy(Qt::StrongFocus);
        b->setMaxVisibleItems(14);
        m_boxes.insert(p.id, b);
        g->addWidget(pic, row, 0);
        g->addWidget(new QLabel(p.name), row, 1);
        g->addWidget(b, row++, 2);
    }
    g->setColumnStretch(1, 1);
    g->setRowStretch(row, 1);
    auto* area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(inside);
    area->setMinimumSize(460, std::min(430, row * 34 + 10));
    v->addWidget(area, 1);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    for (QAbstractButton* b : box->buttons())
        b->setIcon({});
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(box);
}

QHash<QString, QString> RolesDialog::roles() const
{
    QHash<QString, QString> out;
    for (auto it = m_boxes.begin(); it != m_boxes.end(); ++it)
        out.insert(it.key(), it.value()->currentData().toString());
    return out;
}

MovementDialog::MovementDialog(const Document& doc, const QString& folder, QWidget* parent)
    : QDialog(parent), m_p(doc.project()), m_part(doc.selected()), m_frame(doc.frame()), m_folder(folder)
{
    setWindowTitle("Ready Movements");
    m_list = new QListWidget;
    m_list->setMinimumSize(190, 250);
    m_list->setAccessibleName("Movements");
    m_picture = new QLabel;
    m_picture->setFixedSize(360, 250);
    m_picture->setAlignment(Qt::AlignCenter);
    m_strength = new QSlider(Qt::Horizontal);
    m_strength->setRange(10, 250);
    m_strength->setValue(100);
    m_strength->setAccessibleName("How strong");
    m_length = new QSpinBox;
    m_length->setRange(0, 10000);
    m_length->setSpecialValueText("as it was made");
    m_length->setSuffix(" frames");
    m_times = new QSpinBox;
    m_times->setRange(1, 1000);
    m_times->setPrefix("× ");
    m_note = muted("");
    m_delete = new QPushButton("Delete This One");
    auto* f = new QFormLayout;
    f->addRow("How strong", m_strength);
    f->addRow("Takes", m_length);
    f->addRow("Times", m_times);
    auto* right = new QVBoxLayout;
    right->addWidget(m_picture);
    right->addLayout(f);
    right->addWidget(m_note);
    right->addStretch();
    auto* h = new QHBoxLayout;
    auto* left = new QVBoxLayout;
    left->addWidget(m_list, 1);
    left->addWidget(m_delete);
    h->addLayout(left);
    h->addLayout(right, 1);
    auto* v = new QVBoxLayout(this);
    v->addLayout(h);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_use = box->button(QDialogButtonBox::Ok);
    m_use->setText("Use It from This Frame On");
    m_use->setProperty("primary", true);
    for (QAbstractButton* b : box->buttons())
        b->setIcon({});
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(box);
    fill();
    connect(m_list, &QListWidget::currentRowChanged, this, &MovementDialog::prepare);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    connect(m_strength, &QSlider::valueChanged, this, &MovementDialog::prepare);
    connect(m_length, &QSpinBox::valueChanged, this, &MovementDialog::prepare);
    connect(m_times, &QSpinBox::valueChanged, this, &MovementDialog::prepare);
    connect(m_delete, &QPushButton::clicked, this, [this] {
        const Movement m = movement();
        if (m.own && QMessageBox::question(this, "Delete Movement", "Delete \"" + m.name + "\"? Animations that use it stay as they are.") == QMessageBox::Yes) {
            QFile::remove(m.file);
            fill();
        }
    });
    connect(&m_timer, &QTimer::timeout, this, [this] {
        const QSize s = m_p.size.scaled(m_picture->size(), Qt::KeepAspectRatio);
        const qreal r = devicePixelRatioF();
        QImage i = renderFrame(m_shown, m_frame + m_at, m_p.size, s * r, true);
        i.setDevicePixelRatio(r);
        m_picture->setPixmap(QPixmap::fromImage(i));
        m_at = m_at >= m_until ? 0 : m_at + 1;
    });
    m_list->setCurrentRow(0);
    prepare();
    m_timer.start(std::max(15, int(1000 / m_p.rate.fps())));
}

void MovementDialog::fill()
{
    m_movements = Movements::ready() + Movements::own(m_folder);
    m_list->clear();
    for (const Movement& m : std::as_const(m_movements))
        m_list->addItem(m.own ? m.name + "  (yours)" : m.name);
    m_list->setCurrentRow(0);
}

void MovementDialog::prepare()
{
    const Movement m = movement();
    m_delete->setVisible(m.own);
    Scene s = m_p.scenes[0];
    const int n = m.name.isEmpty() ? 0 : Movements::use(&s, m, m_part, m_frame, m_p.rate, strength(), length(), 1);
    m_shown = s;
    m_at = 0;
    const int one = length() ? length() : int(std::lround(m.length * m_p.rate.fps() / m.fps));
    m_until = std::max(1, std::min(one + int(m_p.rate.fps() / 2), s.length - m_frame));
    m_use->setEnabled(n > 0);
    m_note->setText(n > 0 ? QString("About %1 frames each time. It becomes ordinary poses, so you can change them afterwards.").arg(one)
                          : "The parts this needs weren't found. \"Who Is Who\" in the Character panel tells which part is which.");
}

Movement MovementDialog::movement() const { return m_movements.value(m_list->currentRow()); }
double MovementDialog::strength() const { return m_strength->value() / 100.0; }
int MovementDialog::length() const { return m_length->value(); }
int MovementDialog::times() const { return m_times->value(); }
bool MovementDialog::choose(const QString& name)
{
    for (int i = 0; i < m_movements.size(); ++i)
        if (m_movements[i].name == name) {
            m_list->setCurrentRow(i);
            return true;
        }
    return false;
}

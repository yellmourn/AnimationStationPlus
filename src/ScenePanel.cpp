#include "ScenePanel.h"

#include "Camera.h"
#include "Character.h"
#include "Style.h"
#include "Theme.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDropEvent>
#include <QFormLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QScrollBar>
#include <QSlider>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Asp;

namespace {
enum Type { PartRow, CameraRow, SoundRow };
enum Role { IdRole = Qt::UserRole, TypeRole, KindRole, EyeRole, LockRole, DimRole, LookRole }; // eye and lock: 0 off, 1 on, 2 some of its branches
constexpr int kSwitch = 22, kIconWide = 20;
const char* const kIcons[] = {"person", "landscape", "import", "bones", "camera", "sound"};

QLabel* muted(const QString& t)
{
    auto* l = new QLabel(t);
    l->setProperty("muted", true);
    l->setWordWrap(true);
    return l;
}

QDoubleSpinBox* number(double from, double to, int digits, const QString& unit, const QString& name, const QString& tip = {})
{
    auto* s = new QDoubleSpinBox;
    s->setRange(from, to);
    s->setDecimals(digits);
    s->setSuffix(unit);
    s->setKeyboardTracking(false);
    s->setAccessibleName(name);
    s->setToolTip(tip);
    s->setMinimumWidth(64);
    return s;
}
} // namespace

class SceneTree : public QTreeWidget
{
public:
    explicit SceneTree(ScenePanel* p) : QTreeWidget(p), m_panel(p)
    {
        setColumnCount(3);
        setHeaderHidden(true);
        header()->setStretchLastSection(false);
        header()->setMinimumSectionSize(kSwitch);
        header()->setSectionResizeMode(0, QHeaderView::Stretch);
        header()->setSectionResizeMode(1, QHeaderView::Fixed);
        header()->resizeSection(1, kSwitch + 4);
        header()->setSectionResizeMode(2, QHeaderView::Fixed);
        header()->resizeSection(2, kSwitch + 2);
        setColumnHidden(2, true); // (only in a scene with a style)
        setIndentation(14);
        setUniformRowHeights(true);
        setAlternatingRowColors(false); // (drawn below)
        setSelectionMode(SingleSelection);
        setDragDropMode(InternalMove);
        setAutoExpandDelay(600);
        setEditTriggers(EditKeyPressed);
        setContextMenuPolicy(Qt::NoContextMenu);
        setAccessibleName("Scene");
        setMinimumHeight(90);
        setItemDelegate(new Rows(this));
        setStyleSheet("QTreeView { background: palette(window); border: none; outline: none; }"
                      "QTreeView::item { border: none; } QTreeView::item:selected { background: transparent; }");
    }
    QRect eye(const QModelIndex& i) const
    {
        const QRect r = visualRect(i.siblingAtColumn(0));
        return {r.left(), r.top(), kSwitch, r.height()};
    }
    QRect lock(const QModelIndex& i) const { return visualRect(i.siblingAtColumn(1)); }
    QRect look(const QModelIndex& i) const { return visualRect(i.siblingAtColumn(2)); }
    QModelIndex index(QTreeWidgetItem* i) const { return indexFromItem(i); }

protected:
    class Rows : public QStyledItemDelegate
    {
    public:
        explicit Rows(SceneTree* t) : QStyledItemDelegate(t), m_tree(t) {}
        QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {80, 22}; }
        void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override
        {
            const auto& k = Theme::c();
            const qreal ratio = m_tree->devicePixelRatioF();
            auto icon = [&](const QRect& r, const char* name, int state, double off, double some) {
                QColor c = k.text;
                c.setAlphaF(float(state == 1 ? 1 : state == 2 ? some : off));
                p->drawPixmap(r.x() + (r.width() - 16) / 2, r.y() + (r.height() - 16) / 2, Theme::pixmap(name, 16, c, ratio));
            };
            const int type = i.siblingAtColumn(0).data(TypeRole).toInt();
            if (i.column() == 1) {
                if (type == PartRow) {
                    const int lock = i.siblingAtColumn(0).data(LockRole).toInt();
                    icon(o.rect, lock ? "lock" : "unlock", lock, 0.28, 0.55);
                }
                return;
            }
            if (i.column() == 2) {
                if (type == PartRow) { // off = as drawn, in color = a style of its own
                    const int look = i.siblingAtColumn(0).data(LookRole).toInt();
                    p->save();
                    QColor c = look == 2 ? k.accent : k.text;
                    c.setAlphaF(look ? 1.f : 0.28f);
                    p->drawPixmap(o.rect.x() + (o.rect.width() - 16) / 2, o.rect.y() + (o.rect.height() - 16) / 2, Theme::pixmap(look ? "style" : "style-off", 16, c, ratio));
                    p->restore();
                }
                return;
            }
            const int eye = i.data(EyeRole).toInt();
            if (type == SoundRow)
                icon({o.rect.x(), o.rect.y(), kSwitch, o.rect.height()}, eye ? "sound" : "sound-off", eye, 0.35, 0.6);
            else if (type == PartRow)
                icon({o.rect.x(), o.rect.y(), kSwitch, o.rect.height()}, eye ? "eye" : "eye-off", eye, 0.35, 0.6);
            const bool dim = i.data(DimRole).toBool();
            if (type != SoundRow)
                p->drawPixmap(o.rect.x() + kSwitch + 1, o.rect.y() + (o.rect.height() - 15) / 2,
                              Theme::pixmap(kIcons[i.data(KindRole).toInt()], 15, type == CameraRow ? k.accent : k.muted, ratio));
            const QRect text = o.rect.adjusted(kSwitch + (type == SoundRow ? 0 : kIconWide), 0, -2, 0);
            QFont f = o.font;
            f.setBold(i.data(KindRole).toInt() <= ScenePanel::Background && !i.parent().isValid());
            p->setFont(f);
            p->setPen(dim ? k.muted : k.text);
            p->drawText(text, Qt::AlignVCenter, QFontMetrics(f).elidedText(i.data().toString(), Qt::ElideRight, text.width()));
        }
        void updateEditorGeometry(QWidget* e, const QStyleOptionViewItem& o, const QModelIndex&) const override
        {
            e->setGeometry(o.rect.adjusted(kSwitch + kIconWide - 6, 0, 0, 0));
        }
        void setModelData(QWidget* e, QAbstractItemModel*, const QModelIndex& i) const override
        {
            const QString name = static_cast<QLineEdit*>(e)->text().trimmed(), id = i.data(IdRole).toString();
            const int type = i.data(TypeRole).toInt();
            if (!name.isEmpty() && name != i.data().toString()) // (the list is filled again by that: not while the field is still open)
                QMetaObject::invokeMethod(m_tree->m_panel, [p = m_tree->m_panel, id, type, name] { p->rename(id, type, name); }, Qt::QueuedConnection);
        }

    private:
        SceneTree* m_tree;
    };

    void drawRow(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override
    {
        const auto& k = Theme::c();
        const QRect r(0, o.rect.y(), viewport()->width(), o.rect.height());
        if (selectionModel()->isSelected(i.siblingAtColumn(0)))
            p->fillRect(r, k.accentSoft);
        else if ((o.rect.y() + verticalOffset()) / std::max(1, o.rect.height()) % 2)
            p->fillRect(r, k.header);
        QTreeWidget::drawRow(p, o, i);
    }
    void drawBranches(QPainter* p, const QRect& r, const QModelIndex& i) const override
    {
        if (!model()->hasChildren(i))
            return;
        const QPointF c(r.right() - 6, r.center().y() + 0.5);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(Theme::c().text);
        p->drawPolygon(isExpanded(i) ? QPolygonF({c + QPointF(-4.5, -2.5), c + QPointF(4.5, -2.5), c + QPointF(0, 3)}) : QPolygonF({c + QPointF(-2.5, -4.5), c + QPointF(-2.5, 4.5), c + QPointF(3, 0)}));
        p->restore();
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        const QPoint at = e->position().toPoint();
        const QModelIndex i = indexAt(at);
        if (i.isValid() && e->button() == Qt::LeftButton)
            for (int which : {int(ScenePanel::Eye), int(ScenePanel::Lock), int(ScenePanel::Look)})
                if ((which == ScenePanel::Eye ? eye(i) : which == ScenePanel::Lock ? lock(i) : look(i)).contains(at)) {
                    const QModelIndex row = i.siblingAtColumn(0);
                    m_panel->toggle(row.data(IdRole).toString(), row.data(TypeRole).toInt(), which, e->modifiers() & Qt::AltModifier);
                    return;
                }
        QTreeWidget::mousePressEvent(e);
        if (i.isValid()) {
            const QModelIndex row = i.siblingAtColumn(0);
            const QString id = row.data(IdRole).toString(); // (the row may be gone after this)
            m_panel->choose(id, row.data(TypeRole).toInt());
            if (e->button() == Qt::RightButton)
                emit m_panel->menuWanted(e->globalPosition().toPoint());
        } else if (e->button() == Qt::LeftButton) {
            m_panel->m_doc->select({});
        }
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        const QPoint at = e->position().toPoint();
        const QModelIndex i = indexAt(at);
        if (i.isValid() && e->button() == Qt::LeftButton && (eye(i).contains(at) || lock(i).contains(at) || look(i).contains(at)))
            return mousePressEvent(e);
        const QModelIndex row = i.siblingAtColumn(0);
        if (i.isValid() && row.data(TypeRole).toInt() != CameraRow)
            edit(row);
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        QTreeWidget::keyPressEvent(e);
        if (const auto* i = currentItem(); i && state() != EditingState
            && (e->key() == Qt::Key_Up || e->key() == Qt::Key_Down || e->key() == Qt::Key_Left || e->key() == Qt::Key_Right || e->key() == Qt::Key_Home || e->key() == Qt::Key_End))
            m_panel->choose(i->data(0, IdRole).toString(), i->data(0, TypeRole).toInt());
    }
    void dropEvent(QDropEvent* e) override
    {
        const auto* from = currentItem();
        const auto* to = itemAt(e->position().toPoint());
        const auto where = dropIndicatorPosition();
        e->setDropAction(Qt::IgnoreAction); // (the document changes, and the list follows)
        e->accept();
        if (from && to && from != to && from->data(0, TypeRole).toInt() == PartRow && to->data(0, TypeRole).toInt() == PartRow)
            QMetaObject::invokeMethod(m_panel, [p = m_panel, a = from->data(0, IdRole).toString(), b = to->data(0, IdRole).toString(), where] {
                p->moveTo(a, b, where == OnItem ? ScenePanel::On : where == AboveItem ? ScenePanel::Before : ScenePanel::After);
            }, Qt::QueuedConnection);
    }
    bool viewportEvent(QEvent* e) override
    {
        if (e->type() != QEvent::ToolTip)
            return QTreeWidget::viewportEvent(e);
        auto* h = static_cast<QHelpEvent*>(e);
        const QModelIndex i = indexAt(h->pos());
        QString t;
        if (i.isValid()) {
            const int type = i.siblingAtColumn(0).data(TypeRole).toInt();
            if (type == SoundRow)
                t = eye(i).contains(h->pos()) ? "Mute" : "Click to see its settings";
            else if (type == CameraRow)
                t = "Click to move the camera";
            else if (eye(i).contains(h->pos()))
                t = "Show or hide, with all its branches. Hold Alt for this one alone.";
            else if (lock(i).contains(h->pos()))
                t = "Lock, with all its branches: it can't be clicked or moved in the picture. Hold Alt for this one alone.";
            else if (look(i).contains(h->pos()))
                t = "In the style of the scene, or as you drew it so it stands out, with all its branches. Hold Alt for this one alone.\nThe Style panel can give it a style of its own.";
            else
                t = i.siblingAtColumn(0).data().toString() + "\nClick to select. Double-click to rename. Drag to change the order or the branch.";
        }
        t.isEmpty() ? QToolTip::hideText() : QToolTip::showText(h->globalPos(), t, this);
        return true;
    }

private:
    ScenePanel* m_panel;
};

ScenePanel::ScenePanel(Document* doc, const std::function<QAction*(const QString&)>& command, QWidget* parent) : QWidget(parent), m_doc(doc)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(6, 6, 6, 6);
    v->setSpacing(5);
    auto* row = new QHBoxLayout;
    row->setSpacing(1);
    const char* names[] = {"Characters", "Backgrounds", "Pictures", "Bones", "Camera", "Sounds"};
    const int off = QSettings().value("scene/off", 0).toInt();
    for (int k = 0; k < kKinds; ++k) {
        auto* b = new QToolButton;
        b->setCheckable(true);
        b->setChecked(!(off >> k & 1));
        b->setIconSize({16, 16});
        b->setFixedSize(27, 25);
        b->setFocusPolicy(Qt::TabFocus);
        b->setToolTip(QString("%1: show them in this list").arg(names[k]));
        b->setAccessibleName(names[k]);
        connect(b, &QToolButton::toggled, this, [this] {
            int bits = 0;
            for (int i = 0; i < kKinds; ++i)
                bits |= m_kinds[i]->isChecked() ? 0 : 1 << i;
            QSettings().setValue("scene/off", bits);
            m_state.clear();
            rebuild();
        });
        m_kinds.append(b);
        row->addWidget(b);
    }
    row->addStretch();
    auto* all = new QToolButton;
    all->setIconSize({16, 16});
    all->setFixedSize(27, 25);
    all->setToolTip("Open or close all branches");
    all->setAccessibleName("Open or close all branches");
    connect(all, &QToolButton::clicked, this, [this] {
        const bool open = m_open.isEmpty();
        m_open.clear();
        if (open)
            for (const Part& p : m_doc->scene().parts)
                m_open.insert(p.id);
        m_state.clear();
        rebuild();
    });
    row->addWidget(all);
    v->addLayout(row);
    m_search = new QLineEdit;
    m_search->setPlaceholderText("Search");
    m_search->setClearButtonEnabled(true);
    m_search->setAccessibleName("Search the scene");
    connect(m_search, &QLineEdit::textChanged, this, [this] {
        m_state.clear();
        rebuild();
    });
    v->addWidget(m_search);
    m_tree = new SceneTree(this);
    connect(m_tree, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* i) {
        if (!m_filling)
            m_open.insert(i->data(0, IdRole).toString());
    });
    connect(m_tree, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* i) {
        if (!m_filling)
            m_open.remove(i->data(0, IdRole).toString());
    });
    v->addWidget(m_tree, 1);

    m_depth = new QWidget;
    auto* d = new QVBoxLayout(m_depth);
    d->setContentsMargins(2, 2, 2, 0);
    d->setSpacing(4);
    m_title = new QLabel;
    m_title->setTextFormat(Qt::PlainText);
    d->addWidget(m_title);
    auto* line = new QHBoxLayout;
    m_slider = new QSlider(Qt::Horizontal);
    m_slider->setRange(0, 300);
    m_slider->setPageStep(10);
    m_slider->setAccessibleName("Speed with the camera");
    m_speed = number(0, 400, 0, "%", "Speed in percent");
    const QString tip = "How fast it passes when the camera moves.\n0% stands still like the sky, 100% is where characters stand, more is right in front of the camera.";
    m_slider->setToolTip(tip);
    m_speed->setToolTip(tip);
    line->addWidget(m_slider, 1);
    line->addWidget(m_speed);
    d->addLayout(line);
    auto speed = [this](double percent) {
        edit("Distance", "distance", [percent](Scene& s, int i) { s.setDistance(i, Depth::distance(percent / 100)); });
    };
    connect(m_slider, &QSlider::valueChanged, this, [speed](int x) { speed(x); });
    connect(m_speed, &QDoubleSpinBox::valueChanged, this, speed);
    m_note = muted({});
    d->addWidget(m_note);
    auto* form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->setSpacing(4);
    m_repeat = new QComboBox;
    m_repeat->addItems({"Once", "Over and over", "Over and over, mirrored"});
    m_repeat->setAccessibleName("Sideways");
    m_repeat->setToolTip("The picture goes on to the left and right without an end. Mirrored also works for pictures whose ends don't fit together.");
    m_repeat->setMinimumContentsLength(8);
    m_repeat->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    connect(m_repeat, &QComboBox::activated, this, [this](int r) { edit("Repeat Picture", {}, [r](Scene& s, int i) { s.parts[i].repeat = Part::Repeat(r); }); });
    form->addRow("Sideways", m_repeat);
    auto* drift = new QHBoxLayout;
    m_x = number(-9999, 9999, 0, {}, "Drift across", "Moves by itself so many pixels in a second, like clouds. Less than 0 goes to the left.");
    m_y = number(-9999, 9999, 0, {}, "Drift down", "Moves by itself so many pixels in a second. Less than 0 goes up.");
    for (QDoubleSpinBox* s : {m_x, m_y}) {
        drift->addWidget(s);
        connect(s, &QDoubleSpinBox::valueChanged, this, [this] {
            const QPointF by = QPointF(m_x->value(), m_y->value()) / m_doc->project().rate.fps();
            edit("Drift", "drift", [by](Scene& s, int i) { s.parts[i].drift = by; });
        });
    }
    form->addRow("Drifts", drift);
    d->addLayout(form);
    v->addWidget(m_depth);
    auto* more = new QToolButton;
    more->setDefaultAction(command("background-new"));
    more->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    v->addWidget(more);

    auto icons = [this, all] {
        for (int k = 0; k < kKinds; ++k)
            m_kinds[k]->setIcon(Theme::icon(kIcons[k]));
        all->setIcon(Theme::icon("branches"));
        m_tree->viewport()->update();
    };
    connect(Theme::notifier(), &Theme::Notifier::changed, this, icons);
    icons();
    connect(doc, &Document::changed, this, &ScenePanel::rebuild);
    connect(doc, &Document::selectionChanged, this, &ScenePanel::refresh);
    rebuild();
}

QSize ScenePanel::minimumSizeHint() const
{
    const QSize s = layout()->minimumSize();
    return {s.width(), std::max(s.height(), layout()->totalHeightForWidth(std::max(width(), s.width())))};
}

bool ScenePanel::event(QEvent* e)
{
    const bool done = QWidget::event(e);
    if (e->type() == QEvent::LayoutRequest || e->type() == QEvent::Resize) // (the scroll area doesn't notice by itself)
        QTimer::singleShot(0, this, [this] {
            const int high = std::max(minimumSizeHint().height(), parentWidget() ? parentWidget()->height() : 0);
            if (height() != high)
                resize(width(), high);
        });
    return done;
}

QSize ScenePanel::minimumSizeHint() const // as the scroll area reckons, or the two change the height back and forth without an end
{
    const QSize s = layout()->minimumSize();
    return {s.width(), std::max(s.height(), layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(std::max(width(), s.width())) : 0)};
}

QWidget* ScenePanel::list() const { return m_tree->viewport(); }

void ScenePanel::setPaused(bool on)
{
    m_paused = on;
    if (!on)
        rebuild();
}

void ScenePanel::show(Kind k, bool on) { m_kinds[k]->setChecked(on); }
void ScenePanel::search(const QString& t) { m_search->setText(t); }

ScenePanel::Kind ScenePanel::kindOf(int i) const
{
    const Scene& s = m_doc->scene();
    if (s.parts[i].kind == Part::Bone)
        return Bone;
    const int root = Character::rootOf(s, i);
    if (Background::is(s.parts[root]))
        return Background;
    return s.parts[root].kind == Part::Base || s.family(root).size() > 1 ? Character : Picture;
}

void ScenePanel::rebuild()
{
    if (m_paused)
        return;
    const Scene& s = m_doc->scene();
    const int n = int(s.parts.size());
    // Only when something in the list is different (dragging a part changes the scene many times a second)
    QString state = s.id + '|';
    for (const Part& p : s.parts)
        state += p.id + p.parent + '/' + p.name + '/' + p.role + QChar('0' + p.kind) + QChar('0' + p.hidden) + QChar('0' + p.locked);
    const bool styled = Styles::used(s);
    state += styled ? '|' + s.style.id : QString();
    for (const Part& p : s.parts)
        state += p.style + '/';
    for (const SoundTrack& t : s.sounds)
        state += t.id + t.name + QChar('0' + t.muted) + QString::number(t.clips.size());
    if (state == m_state)
        return refresh();
    m_state = state;
    m_tree->setColumnHidden(2, !styled);
    const bool was = m_filling;
    m_filling = true;
    const int scrolled = m_tree->verticalScrollBar()->value();
    m_tree->clear();
    m_items.clear();
    const QString word = m_search->text().trimmed();
    auto row = [&](QTreeWidgetItem* up, const QString& id, const QString& name, Type type, Kind kind, int eye, int lock, bool dim) {
        auto* i = up ? new QTreeWidgetItem(up) : new QTreeWidgetItem(m_tree);
        i->setText(0, name);
        i->setData(0, IdRole, id);
        i->setData(0, TypeRole, type);
        i->setData(0, KindRole, kind);
        i->setData(0, EyeRole, eye);
        i->setData(0, LockRole, lock);
        i->setData(0, DimRole, dim);
        i->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | (type == PartRow ? Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled : Qt::NoItemFlags) | (type == CameraRow ? Qt::NoItemFlags : Qt::ItemIsEditable));
        m_items.insert(id, i);
        return i;
    };
    if (m_kinds[Camera]->isChecked() && (word.isEmpty() || QString("Camera").contains(word, Qt::CaseInsensitive)))
        row(nullptr, Document::kCamera, "Camera", CameraRow, Camera, 1, 0, false);
    QHash<QString, QList<int>> below;
    for (int i = 0; i < n; ++i)
        below[s.parentOf(i) < 0 ? QString() : s.parts[i].parent].append(i);
    // From the branches back to the root: what of it is shown, locked and looked for?
    QList<int> shown(n, 0), locked(n, 0), count(n, 0);
    QList<bool> wanted(n, false);
    QList<int> todo = below.value({}), order;
    while (!todo.isEmpty()) {
        const int i = todo.takeFirst();
        order.append(i);
        todo = below.value(s.parts[i].id) + todo;
    }
    for (int k = int(order.size()) - 1; k >= 0; --k) {
        const int i = order[k];
        const Part& p = s.parts[i];
        shown[i] += !p.hidden;
        locked[i] += p.locked;
        ++count[i];
        wanted[i] = wanted[i] || (m_kinds[kindOf(i)]->isChecked() && (word.isEmpty() || p.name.contains(word, Qt::CaseInsensitive)));
        if (const int up = s.parentOf(i); up >= 0) {
            shown[up] += shown[i];
            locked[up] += locked[i];
            count[up] += count[i];
            wanted[up] = wanted[up] || (wanted[i] && !word.isEmpty()); // (the way to what was found)
        }
    }
    QHash<int, QTreeWidgetItem*> at;
    for (int i : std::as_const(order)) {
        const Part& p = s.parts[i];
        QTreeWidgetItem* up = at.value(s.parentOf(i)); // (what is left out hands its branches on)
        if (!wanted[i]) {
            at[i] = up;
            continue;
        }
        auto state = [&](int some) { return some == 0 ? 0 : some == count[i] ? 1 : 2; };
        at[i] = row(up, p.id, p.name, PartRow, kindOf(i), p.hidden && shown[i] ? 2 : state(shown[i]), state(locked[i]), p.hidden || p.locked);
        const QString mine = Styles::of(s, i);
        at[i]->setData(0, LookRole, mine.isEmpty() ? 0 : mine == s.style.id ? 1 : 2);
    }
    for (int i : std::as_const(order))
        if (at[i] && at[i]->childCount() && at[i]->data(0, IdRole).toString() == s.parts[i].id)
            at[i]->setExpanded(!word.isEmpty() || m_open.contains(s.parts[i].id));
    if (m_kinds[Sound]->isChecked())
        for (const SoundTrack& t : s.sounds)
            if (word.isEmpty() || t.name.contains(word, Qt::CaseInsensitive))
                row(nullptr, t.id, t.name, SoundRow, Sound, !t.muted, 0, t.muted);
    m_tree->verticalScrollBar()->setValue(scrolled);
    m_filling = was;
    refresh();
}

void ScenePanel::refresh()
{
    if (m_paused)
        return;
    m_filling = true;
    const Scene& s = m_doc->scene();
    QString id = m_doc->selectedId();
    if (m_doc->sound())
        for (const SoundTrack& t : s.sounds)
            for (const Clip& c : t.clips)
                if (c.id == m_doc->clip())
                    id = t.id;
    QTreeWidgetItem* item = m_items.value(id);
    if (item != m_tree->currentItem() || (item && !item->isSelected())) {
        for (auto* up = item ? item->parent() : nullptr; up; up = up->parent()) {
            m_open.insert(up->data(0, IdRole).toString());
            up->setExpanded(true);
        }
        m_tree->setCurrentItem(item);
        if (item)
            m_tree->scrollToItem(item);
        else
            m_tree->clearSelection();
    }
    const int i = m_doc->selected();
    const bool any = i >= 0 && !m_doc->sound();
    m_depth->setVisible(any);
    if (any) {
        const Part& p = s.parts[i];
        const int root = Character::rootOf(s, i);
        // The branches of a character stand where the character stands
        const bool own = i == root || Background::is(s.parts[root]);
        const double speed = Depth::speed(s.distance(i)) * 100;
        m_title->setText("When the camera moves");
        m_slider->setValue(int(std::lround(speed)));
        m_speed->setValue(speed);
        for (QWidget* w : std::initializer_list<QWidget*>{m_slider, m_speed})
            w->setEnabled(own && !p.locked);
        for (QWidget* w : std::initializer_list<QWidget*>{m_repeat, m_x, m_y})
            w->setEnabled(!p.locked && p.kind != Part::Bone);
        m_repeat->setEnabled(m_repeat->isEnabled() && p.kind == Part::Picture);
        m_repeat->setCurrentIndex(p.repeat);
        m_x->setValue(p.drift.x() * m_doc->project().rate.fps());
        m_y->setValue(p.drift.y() * m_doc->project().rate.fps());
        m_note->setText(!own          ? "Goes along with \"" + s.parts[root].name + "\"."
                        : p.locked    ? "Locked. Click its lock to change it."
                        : speed < 0.5 ? "Stands still, like the sky."
                        : speed < 97  ? "Passes slower: it is far away."
                        : speed < 104 ? "Passes like the characters."
                                      : "Passes faster: it is right in front.");
    }
    m_filling = false;
}

void ScenePanel::edit(const QString& name, const QString& key, const std::function<void(Scene&, int)>& change)
{
    const int i = m_doc->selected();
    if (m_filling || i < 0 || m_doc->part()->locked)
        return;
    Project next = m_doc->project();
    change(next.scenes[0], i);
    m_doc->apply(next, name, key.isEmpty() ? key : key + m_doc->part()->id);
}

void ScenePanel::choose(const QString& id, int type)
{
    if (type == SoundRow) {
        for (const SoundTrack& t : m_doc->scene().sounds)
            if (t.id == id && !t.clips.isEmpty())
                m_doc->selectClip(t.clips.first().id);
        emit soundWanted();
        return;
    }
    m_doc->select(id);
    if (type == CameraRow)
        emit cameraWanted();
}

void ScenePanel::toggle(const QString& id, int type, int which, bool alone)
{
    Project next = m_doc->project();
    Scene& s = next.scenes[0];
    if (type == SoundRow) {
        for (SoundTrack& t : s.sounds)
            if (t.id == id && which == Eye) {
                t.muted = !t.muted;
                m_doc->apply(next, t.muted ? "Mute Sound" : "Hear Sound");
                return;
            }
        return;
    }
    const int i = s.indexOf(id);
    if (i < 0)
        return;
    if (which == Look) {
        const bool off = !Styles::of(s, i).isEmpty(); // it has a style: take it away
        if (alone) // what hangs on it stays as it is
            for (int k = 0; k < s.parts.size(); ++k)
                if (s.parentOf(k) == i && s.parts[k].style.isEmpty()) {
                    const QString was = Styles::of(s, k);
                    s.parts[k].style = was.isEmpty() ? QString("none") : was == s.style.id ? QString("scene") : was;
                }
        if (!alone)
            for (int k : s.family(i))
                s.parts[k].style.clear();
        s.parts[i].style = off ? "none" : "";
        if (!off && Styles::of(s, i).isEmpty()) // (what it hangs on has none)
            s.parts[i].style = "scene";
        m_doc->apply(next, off ? "Leave Out of the Style" : "Draw in the Style");
        return;
    }
    const QList<int> all = alone ? QList<int>{i} : s.family(i);
    auto value = [which](Part& p) -> bool& { return which == Eye ? p.hidden : p.locked; };
    // When only some are, the click makes them all alike: locked, or shown
    const bool every = std::all_of(all.begin(), all.end(), [&](int k) { return value(s.parts[k]); }), some = std::any_of(all.begin(), all.end(), [&](int k) { return value(s.parts[k]); });
    const bool on = which == Eye ? !some : !every;
    for (int k : all)
        value(s.parts[k]) = on;
    const QString what = all.size() > 1 ? "Branch" : "Part";
    m_doc->apply(next, (which == Eye ? on ? "Hide " : "Show " : on ? "Lock " : "Unlock ") + what);
}

void ScenePanel::rename(const QString& id, int type, const QString& name)
{
    Project next = m_doc->project();
    Scene& s = next.scenes[0];
    if (type == SoundRow) {
        for (SoundTrack& t : s.sounds)
            if (t.id == id)
                t.name = name;
        return m_doc->apply(next, "Rename Sound");
    }
    const int i = s.indexOf(id);
    if (i < 0)
        return;
    s.parts[i].name = name;
    m_doc->apply(next, "Rename Part");
}

bool ScenePanel::moveTo(const QString& id, const QString& target, Where where)
{
    Project next = m_doc->project();
    Scene& s = next.scenes[0];
    const int i = s.indexOf(id), to = s.indexOf(target);
    if (i < 0 || to < 0 || i == to)
        return false;
    if (s.parts[i].locked) {
        emit say("\"" + s.parts[i].name + "\" is locked. Click its lock first.");
        return false;
    }
    if (!s.canAttach(i, where == On ? to : s.parentOf(to)) || (where != On && s.family(i).contains(to))) {
        emit say("That one hangs on this one already, so it can't go the other way around.");
        return false;
    }
    if (where == On) {
        if (s.parentOf(i) == to)
            return false;
        s.attach(i, to, m_doc->frame(), false);
        m_open.insert(target);
        emit say("Attached. It now moves and turns with \"" + s.parts[to].name + "\".");
    } else if (!s.moveNextTo(i, to, where == Before, m_doc->frame())) {
        return false;
    }
    m_doc->apply(next, where == On ? "Attach Part" : "Change Order");
    return true;
}

QStringList ScenePanel::rows() const
{
    QStringList out;
    std::function<void(QTreeWidgetItem*, int)> add = [&](QTreeWidgetItem* i, int deep) {
        out << QString(deep * 2, ' ') + i->text(0);
        for (int k = 0; i->isExpanded() && k < i->childCount(); ++k)
            add(i->child(k), deep + 1);
    };
    for (int k = 0; k < m_tree->topLevelItemCount(); ++k)
        add(m_tree->topLevelItem(k), 0);
    return out;
}

QPoint ScenePanel::point(const QString& id, int which) const
{
    auto* i = m_items.value(id);
    if (!i)
        return {-1, -1};
    const QModelIndex x = m_tree->index(i);
    return which == Eye ? m_tree->eye(x).center() : which == Lock ? m_tree->lock(x).center() : which == Look ? m_tree->look(x).center() : m_tree->eye(x).center() + QPoint(kSwitch + kIconWide, 0);
}

// ------------------------------------------------------------------------------------------------------------ camera

CameraPanel::CameraPanel(Document* doc, QWidget* parent) : QWidget(parent), m_doc(doc)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(12, 10, 12, 10);
    m_title = new QLabel;
    v->addWidget(m_title);
    auto* form = new QFormLayout;
    form->setSpacing(5);
    auto* at = new QHBoxLayout;
    m_x = number(-1e6, 1e6, 0, {}, "Camera across", "How far the camera went to the right, in pixels of the picture");
    m_y = number(-1e6, 1e6, 0, {}, "Camera down", "How far the camera went down, in pixels of the picture");
    at->addWidget(m_x);
    at->addWidget(m_y);
    form->addRow("Position", at);
    m_zoom = number(10, 2000, 0, "%", "Camera zoom", "More than 100% comes closer");
    form->addRow("Zoom", m_zoom);
    m_angle = number(-36000, 36000, 1, QString(QChar(0x00b0)), "Camera angle");
    form->addRow("Tilt", m_angle);
    m_way = new QComboBox;
    m_way->addItems({"Jumps (a cut)", "Evenly", "Starts slowly", "Stops slowly", "Starts and stops slowly"});
    m_way->setAccessibleName("On to the next position");
    m_way->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_way->setMinimumContentsLength(10);
    form->addRow("To the next", m_way);
    v->addLayout(form);
    for (QDoubleSpinBox* s : {m_x, m_y})
        connect(s, &QDoubleSpinBox::valueChanged, this, [this] { edit("Move Camera", "camera-pos", [this](Camera::Key& k) { k.pos = {m_x->value(), m_y->value()}; }); });
    connect(m_zoom, &QDoubleSpinBox::valueChanged, this, [this](double z) { edit("Camera Zoom", "camera-zoom", [z](Camera::Key& k) { k.zoom = z / 100; }); });
    connect(m_angle, &QDoubleSpinBox::valueChanged, this, [this](double a) { edit("Tilt Camera", "camera-angle", [a](Camera::Key& k) { k.angle = a; }); });
    connect(m_way, &QComboBox::activated, this, [this](int w) {
        Project next = m_doc->project();
        auto& keys = next.scenes[0].camera.keys;
        for (int i = int(keys.size()) - 1; i >= 0; --i)
            if (keys[i].frame <= m_doc->frame() || i == 0) {
                keys[i].move = Pose::Move(w);
                return m_doc->apply(next, "Camera Movement");
            }
    });
    m_deep = new QCheckBox("Zooming in goes into the picture");
    m_deep->setToolTip("On: near things grow faster than far ones, as if the camera drives forward.\nOff: everything grows alike, as with the zoom of a lens.");
    connect(m_deep, &QCheckBox::toggled, this, [this](bool on) {
        if (m_filling)
            return;
        Project next = m_doc->project();
        next.scenes[0].camera.deep = on;
        m_doc->apply(next, "Camera Zoom");
    });
    v->addWidget(m_deep);
    auto* row = new QHBoxLayout;
    auto* moves = new QPushButton("Ready Moves");
    auto* menu = new QMenu(moves);
    const char* names[] = {"Move to the &Left", "Move to the &Right", "Move &Up", "Move &Down", "Go &In", "Go &Out"};
    for (int i = 0; i < 6; ++i)
        connect(menu->addAction(names[i]), &QAction::triggered, this, [this, i] { ready(Move(i)); });
    moves->setMenu(menu);
    moves->setToolTip("A whole camera move in one click: over the frames that are chosen in the timeline, or over the whole animation");
    row->addWidget(moves);
    auto* gone = new QPushButton("Remove Here");
    gone->setToolTip("Takes the camera's position in this frame out");
    connect(gone, &QPushButton::clicked, this, &CameraPanel::remove);
    m_remove = gone;
    row->addWidget(gone);
    v->addLayout(row);
    v->addWidget(muted("Drag in the picture to move the camera. Hold Shift and drag up or down to zoom, Ctrl and drag to tilt. Every position is a square in the timeline."));
    v->addStretch();
    connect(doc, &Document::changed, this, &CameraPanel::refresh);
    connect(doc, &Document::frameChanged, this, &CameraPanel::refresh);
    refresh();
}

void CameraPanel::setPaused(bool on)
{
    m_paused = on;
    if (!on)
        refresh();
}

void CameraPanel::refresh()
{
    if (m_paused)
        return;
    m_filling = true;
    const Camera& c = m_doc->scene().camera;
    const int f = m_doc->frame();
    const Camera::Key k = c.at(f);
    m_title->setText(QString("<b>Camera</b>&nbsp;&nbsp;frame %1").arg(f));
    m_x->setValue(k.pos.x());
    m_y->setValue(k.pos.y());
    m_zoom->setValue(k.zoom * 100);
    m_angle->setValue(k.angle);
    m_way->setEnabled(!c.keys.isEmpty());
    m_way->setCurrentIndex(c.keys.isEmpty() ? int(Pose::EaseBoth) : int(k.move));
    m_deep->setChecked(c.deep);
    m_remove->setEnabled(c.hasKey(f));
    m_filling = false;
}

void CameraPanel::edit(const QString& name, const QString& key, const std::function<void(Camera::Key&)>& change)
{
    if (m_filling)
        return;
    Project next = m_doc->project();
    change(next.scenes[0].camera.keyForEdit(m_doc->frame()));
    m_doc->apply(next, name, QString("%1/%2").arg(key).arg(m_doc->frame()));
}

void CameraPanel::remove()
{
    Project next = m_doc->project();
    if (next.scenes[0].camera.removeKey(m_doc->frame()))
        m_doc->apply(next, "Remove Camera Position");
}

void CameraPanel::ready(Move m)
{
    Project next = m_doc->project();
    Camera& c = next.scenes[0].camera;
    const int from = m_doc->rangeFrom() ? m_doc->rangeFrom() : 1, to = m_doc->rangeFrom() ? m_doc->rangeTo() : m_doc->scene().length;
    if (to <= from)
        return;
    const Camera::Key after = c.at(to);
    Camera::Key a = c.at(from);
    a.frame = from;
    a.move = Pose::EaseBoth;
    Camera::Key b = a;
    b.frame = to;
    b.move = after.move;
    const QSizeF s = QSizeF(next.size) * 0.6 / a.zoom;
    b.pos += m == PanLeft ? QPointF(-s.width(), 0) : m == PanRight ? QPointF(s.width(), 0) : m == TiltUp ? QPointF(0, -s.height()) : m == TiltDown ? QPointF(0, s.height()) : QPointF();
    b.zoom *= m == GoIn ? 1.5 : m == GoOut ? 1 / 1.5 : 1;
    if (from > 1)
        c.keyForEdit(from); // (what was before stays as it was)
    c.keys.removeIf([&](const Camera::Key& k) { return k.frame >= from && k.frame <= to; });
    c.keys.append({a, b});
    std::sort(c.keys.begin(), c.keys.end(), [](const Camera::Key& x, const Camera::Key& y) { return x.frame < y.frame; });
    m_doc->apply(next, "Camera Move");
}

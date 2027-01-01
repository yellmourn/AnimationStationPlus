#include "PartTree.h"

#include "Rig.h"
#include "Theme.h"

#include <QDropEvent>
#include <QHeaderView>
#include <QPainter>

using namespace Asp;

PartTree::PartTree(Document* doc, QWidget* parent) : QTreeWidget(parent), m_doc(doc)
{
    setColumnCount(3);
    setHeaderHidden(true);
    setIndentation(15);
    setIconSize({18, 18});
    setDragDropMode(InternalMove);
    setEditTriggers(EditKeyPressed);
    setAccessibleName("Parts of the character");
    header()->setStretchLastSection(false);
    header()->setMinimumSectionSize(20);
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int c : {1, 2}) {
        header()->setSectionResizeMode(c, QHeaderView::Fixed);
        header()->resizeSection(c, 24);
    }
    connect(doc, &Document::changed, this, &PartTree::refill);
    connect(doc, &Document::selectionChanged, this, &PartTree::follow);
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
        m_shape.clear();
        refill();
    });
    connect(this, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* now) {
        if (!m_filling && now)
            m_doc->select(now->data(0, Qt::UserRole).toString());
    });
    connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* i, int column) {
        if (column > 0)
            emit switched(i->data(0, Qt::UserRole).toString(), column == 2);
    });
    connect(this, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* i, int column) {
        if (column == 0)
            editItem(i, 0);
    });
    connect(this, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* i, int column) {
        if (m_filling || column != 0)
            return;
        const QString name = i->text(0).trimmed();
        m_shape.clear(); // (an empty name goes back to what it was)
        const QString id = i->data(0, Qt::UserRole).toString();
        QMetaObject::invokeMethod(this, [this, id, name] { name.isEmpty() ? refill() : emit renamed(id, name); }, Qt::QueuedConnection);
    });
    connect(this, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* i) {
        if (!m_filling)
            m_closed.insert(i->data(0, Qt::UserRole).toString());
    });
    connect(this, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* i) {
        if (!m_filling)
            m_closed.remove(i->data(0, Qt::UserRole).toString());
    });
    refill();
}

QTreeWidgetItem* PartTree::itemOf(const QString& part) const { return m_items.value(part); }

void PartTree::rename(const QString& part)
{
    if (QTreeWidgetItem* i = itemOf(part)) {
        setFocus();
        editItem(i, 0);
    }
}

void PartTree::refill()
{
    const Scene& s = m_doc->scene();
    QString shape;
    for (const Part& p : s.parts)
        shape += p.id + p.parent + p.name + QString::number(p.kind) + (p.hidden ? 'h' : '-') + (p.locked ? 'l' : '-') + p.bend.drivers.join(',') + p.drawings.first()->id + p.color.name() + '\n';
    if (shape == m_shape)
        return follow();
    m_shape = shape;
    m_filling = true;
    clear();
    m_items.clear();
    const auto& k = Theme::c();
    const qreal ratio = devicePixelRatioF();
    auto make = [&](int i) {
        const Part& p = s.parts[i];
        auto* t = new QTreeWidgetItem;
        t->setText(0, p.name);
        t->setData(0, Qt::UserRole, p.id);
        t->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable | Qt::ItemIsDropEnabled | (p.kind == Part::Base ? Qt::NoItemFlags : Qt::ItemIsDragEnabled));
        if (p.kind == Part::Picture) {
            QPixmap pic(QSize(18, 18) * ratio);
            pic.setDevicePixelRatio(ratio);
            pic.fill(Qt::transparent);
            int level = 0;
            const Drawing& d = *p.drawings.value(p.poses.first().drawing, p.drawings.first());
            const QImage small = d.reduced(36.0 / std::max(d.image.width(), d.image.height()), &level);
            QPainter q(&pic);
            q.setRenderHint(QPainter::SmoothPixmapTransform);
            const QSizeF fit = QSizeF(small.size()).scaled(18, 18, Qt::KeepAspectRatio);
            q.drawImage(QRectF(QPointF((18 - fit.width()) / 2, (18 - fit.height()) / 2), fit), small);
            q.end();
            t->setIcon(0, pic);
            const auto on = Rig::bonesOf(s, i);
            if (on.size() > 1) {
                QStringList names;
                for (int b : on)
                    names << s.parts[b].name;
                t->setToolTip(0, "Bends with " + names.join(", "));
            } else {
                t->setToolTip(0, "Drag it onto the bone that should move it. Hold Ctrl to add a bone to those it has: then it bends.");
            }
        } else {
            t->setIcon(0, Theme::icon(p.kind == Part::Base ? "person" : "bone", p.kind == Part::Base ? k.accent : p.color));
            if (p.kind == Part::Base) {
                QFont f = font();
                f.setBold(true);
                t->setFont(0, f);
                t->setToolTip(0, "The base: move it, and the whole character moves. Double-click to rename.");
            }
        }
        if (p.hidden)
            t->setForeground(0, k.muted);
        QColor off = k.text;
        off.setAlphaF(0.3f);
        t->setIcon(1, Theme::icon(p.hidden ? "eye-off" : "eye", p.hidden ? off : k.text));
        t->setIcon(2, Theme::icon(p.locked ? "lock" : "unlock", p.locked ? k.accent : off));
        t->setToolTip(1, "Show or hide");
        t->setToolTip(2, "Lock: can't be changed by accident");
        m_items.insert(p.id, t);
        return t;
    };
    for (int i = 0; i < s.parts.size(); ++i)
        make(i);
    for (const bool bones : {true, false}) // bones first, then the pictures
        for (const Part& p : s.parts)
            if ((p.kind != Part::Picture) == bones) {
                QTreeWidgetItem* up = m_items.value(p.parent);
                up ? up->addChild(m_items.value(p.id)) : addTopLevelItem(m_items.value(p.id));
            }
    for (auto it = m_items.begin(); it != m_items.end(); ++it)
        it.value()->setExpanded(!m_closed.contains(it.key()));
    m_filling = false;
    follow();
}

void PartTree::follow()
{
    m_filling = true;
    const Part* p = m_doc->part();
    QTreeWidgetItem* i = p ? itemOf(p->id) : nullptr;
    setCurrentItem(i);
    if (i)
        scrollToItem(i);
    m_filling = false;
}

void PartTree::dragMoveEvent(QDragMoveEvent* e)
{
    QTreeWidget::dragMoveEvent(e);
    const QTreeWidgetItem *onto = itemAt(e->position().toPoint()), *from = currentItem();
    if (onto && from && onto != from)
        e->acceptProposedAction();
    else
        e->ignore();
}

void PartTree::dropEvent(QDropEvent* e)
{
    // (the tree itself is filled again from the document, so the items don't move here)
    const QTreeWidgetItem *onto = itemAt(e->position().toPoint()), *from = currentItem();
    e->setDropAction(Qt::IgnoreAction);
    e->accept();
    if (onto && from && onto != from)
        emit dropped(from->data(0, Qt::UserRole).toString(), onto->data(0, Qt::UserRole).toString(), e->modifiers() & Qt::ControlModifier);
}

QRect PartTree::rowOf(const QString& name)
{
    for (QTreeWidgetItemIterator i(this); *i; ++i)
        if ((*i)->text(0) == name) {
            if (!viewport()->rect().contains(visualItemRect(*i)))
                scrollToItem(*i);
            return visualItemRect(*i) & viewport()->rect();
        }
    return {};
}

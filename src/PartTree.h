#pragma once

#include "Document.h"

#include <QTreeWidget>

// A character as a tree: its base at the top, bones and pictures as branches below what they hang on. Shows and hides, locks, renames,
// and takes what is dragged from one branch to another.
class PartTree : public QTreeWidget
{
    Q_OBJECT
public:
    explicit PartTree(Document* doc, QWidget* parent = nullptr);
    QTreeWidgetItem* itemOf(const QString& part) const;
    void rename(const QString& part);
    QRect rowOf(const QString& name); // in the viewport; scrolls there

signals:
    void dropped(const QString& part, const QString& onto, bool add); // add: Ctrl was held
    void renamed(const QString& part, const QString& name);
    void switched(const QString& part, bool lock);                    // its eye or its lock was clicked

protected:
    void dropEvent(QDropEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;

private:
    void refill();
    void follow(); // the selection of the document
    Document* m_doc;
    QHash<QString, QTreeWidgetItem*> m_items;
    QSet<QString> m_closed;
    QString m_shape;      // what the tree looks like, to fill it again only when that changed
    bool m_filling = false;
};

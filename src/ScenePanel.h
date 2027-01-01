#pragma once

#include "Document.h"

#include <QHash>
#include <QSet>
#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSlider;
class QToolButton;
class QTreeWidgetItem;
class SceneTree;

// Everything in the scene as a tree: characters and backgrounds open up to show their branches. An eye and a lock on every row,
// buttons to leave kinds of things out, a field to search, and below what the selected thing does when the camera moves.
class ScenePanel : public QWidget
{
    Q_OBJECT
public:
    enum Kind { Character, Background, Picture, Bone, Camera, Sound, kKinds };
    enum Switch { Eye, Lock, Look }; // Look = is it drawn in the style of the scene?
    explicit ScenePanel(Document* doc, const std::function<QAction*(const QString&)>& command, QWidget* parent = nullptr);
    QSize minimumSizeHint() const override; // as high as its texts need at this width; event() and the scroll area have to agree on it
    void setPaused(bool on); // while playing
    void show(Kind k, bool on);
    void search(const QString& text);
    // Puts a thing on a branch, or right before or after another one in the list.
    enum Where { On, Before, After };
    bool moveTo(const QString& id, const QString& target, Where where);
    QStringList rows() const;                                // the names that show, with two spaces for each level (for the checks)
    void toggleLook(const QString& id) { toggle(id, 0, Look, false); } // in the style, or as drawn
    QWidget* list() const;
    QSize minimumSizeHint() const override;
    QPoint point(const QString& id, int which = -1) const;   // in the list: on its name, or on a switch

signals:
    void cameraWanted();
    void soundWanted();
    void menuWanted(const QPoint& globalPos);
    void say(const QString& text);

protected:
    bool event(QEvent* e) override;

private:
    friend class SceneTree;
    void rebuild();
    void refresh();      // what is selected, and its settings
    void choose(const QString& id, int type);
    void toggle(const QString& id, int type, int which, bool alone);
    void rename(const QString& id, int type, const QString& name);
    Kind kindOf(int part) const;
    void edit(const QString& name, const QString& key, const std::function<void(Asp::Scene&, int)>& change);

    Document* m_doc;
    SceneTree* m_tree;
    QLineEdit* m_search;
    QList<QToolButton*> m_kinds;
    QHash<QString, QTreeWidgetItem*> m_items;
    QSet<QString> m_open;
    QString m_state;
    QWidget* m_depth;
    QLabel *m_title, *m_note;
    QSlider* m_slider;
    QDoubleSpinBox *m_speed, *m_x, *m_y;
    QComboBox* m_repeat;
    bool m_filling = false, m_paused = false;
};

// The settings of the camera tool.
class CameraPanel : public QWidget
{
    Q_OBJECT
public:
    explicit CameraPanel(Document* doc, QWidget* parent = nullptr);
    void setPaused(bool on);
    enum Move { PanLeft, PanRight, TiltUp, TiltDown, GoIn, GoOut };
    void ready(Move m); // over the chosen frames, or over all of them
    void remove();      // the key in this frame

private:
    void refresh();
    void edit(const QString& name, const QString& key, const std::function<void(Asp::Camera::Key&)>& change);
    Document* m_doc;
    QLabel* m_title;
    QDoubleSpinBox *m_x, *m_y, *m_zoom, *m_angle;
    QComboBox* m_way;
    QCheckBox* m_deep;
    QWidget* m_remove;
    bool m_filling = false, m_paused = false;
};

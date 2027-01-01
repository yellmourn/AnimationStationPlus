#pragma once

#include "Canvas.h"
#include "Document.h"

#include <QDialog>

#include <functional>

class PartTree;
class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QPushButton;
class QSlider;
class QSpinBox;
class QToolButton;

// Where a character is put together: its tree at the left, the character with its bones in the middle, and at the right what belongs to
// the branch that is selected. Works on a copy of the character alone (Rig::takeOut); result() goes back with Rig::putBack.
// Frame 1 is how it is set up, frame 2 is for trying it out.
class CharacterCreator : public QDialog
{
    Q_OBJECT
public:
    CharacterCreator(const Asp::Project& project, const Asp::Scene& character, QWidget* parent = nullptr);
    ~CharacterCreator() override;
    Asp::Scene result() const;
    bool changed() const;

    Document* document() const { return m_doc; }
    Canvas* canvas() const { return m_canvas; }
    PartTree* tree() const { return m_tree; }
    QString toolName() const; // the id of its command
    QAction* command(const QString& id) const { return m_actions.value(id); }
    void importFiles(const QStringList& files, bool ask = true);
    void addSkeleton(const QString& id);
    void say(const QString& text);

signals:
    void trying(bool on);

public slots:
    void reject() override;

protected:
    void showEvent(QShowEvent* e) override;

private:
    int base() const;
    void edit(const QString& name, const std::function<bool(Asp::Scene&)>& change, const QString& key = {});
    QAction* add(const QString& id, const QString& text, const QString& icon, const QString& key, const QString& tip, const std::function<void()>& run);
    QWidget* makeTop();
    QWidget* makeLeft();
    QWidget* makeTools();
    QWidget* makeRight();
    void setTrying(bool on);
    void connectTo(const QString& part, const QList<int>& bones);
    void drop(const QString& part, const QString& onto, bool more);
    void refresh();
    void refreshWeights();
    void next();    // what the line above the picture suggests
    void order(int by);

    Document* m_doc;
    Canvas* m_canvas;
    PartTree* m_tree;
    QHash<QString, QAction*> m_actions;
    QLineEdit* m_name;
    QMenu* m_ready;
    QLabel *m_title, *m_hint, *m_step, *m_on, *m_boneText;
    QPushButton* m_stepButton;
    std::function<void()> m_stepRun;
    QWidget *m_basePage, *m_picturePage, *m_bonePage, *m_weightPage, *m_bendBox;
    QListWidget* m_bones;
    QComboBox *m_role, *m_pulls, *m_weightBone;
    QWidget* m_roleRow;
    QCheckBox *m_fixed, *m_limited, *m_evenly, *m_only;
    QDoubleSpinBox *m_least, *m_most, *m_wide[4];
    QSlider* m_stiff;
    bool m_filling = false, m_trying = false, m_shown = false;
};

// For a new character: its name, and which pictures of the animation belong to it.
class NewCharacterDialog : public QDialog
{
    Q_OBJECT
public:
    NewCharacterDialog(const Asp::Scene& s, int selected, int frame, QWidget* parent = nullptr);
    QString name() const;
    QStringList pictures() const;

private:
    QLineEdit* m_name;
    QListWidget* m_list;
};

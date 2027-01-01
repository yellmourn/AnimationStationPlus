#pragma once

#include "Document.h"
#include "Movement.h"

#include <QDialog>
#include <QTimer>
#include <QWidget>

#include <functional>

class QAction;
class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QSpinBox;
class QToolButton;
class Pad;

// What the character of the selected part can do: turn and make faces on a board, move by itself, change clothes.
class CharacterPanel : public QWidget
{
    Q_OBJECT
public:
    CharacterPanel(Document* doc, const std::function<QAction*(const QString&)>& command, QWidget* parent = nullptr);
    void refresh();
    void setPaused(bool on) { m_paused = on; }
    QSize minimumSizeHint() const override; // as high as its texts need at this width, so nothing is squeezed in the scroll area

protected:
    bool event(QEvent* e) override;
    void fit();

public:
    // Used by the buttons, and by the checks
    void drag(Asp::Control::Kind k, const QPointF& to, bool done);
    void startLook(Asp::Control::Kind k);
    void keepLook();
    void cancelLook();
    bool making() const { return !m_making.isEmpty(); }
    void addHelper(Asp::Helper::Kind k);
    void toPoses();

signals:
    void say(const QString& text);

private:
    friend class Pad;
    struct Board {
        Pad* pad;
        QComboBox* which;
        QToolButton *make, *out, *on;
        QPushButton* ready;
        QString shown; // id of the control
    };
    void edit(const QString& name, const std::function<bool(Asp::Project&)>& change, const QString& key = {});
    int root() const; // of the selected part, -1 = nothing
    int control(Asp::Control::Kind k) const;
    void padMenu(Asp::Control::Kind k, int look, const QPoint& at);
    void editHelper(const QString& key, const std::function<void(Asp::Helper&)>& change);
    QList<int> group() const; // the helpers of the chosen line: both eyes blink together
    void fillHelper();
    void newOutfit();
    void swapColor();
    Document* m_doc;
    QLabel *m_title, *m_makeText;
    QWidget *m_all, *m_makeBar, *m_boards, *m_settings;
    QLineEdit* m_makeName;
    Board m_board[2];
    QSpinBox* m_takes;
    QListWidget* m_list;
    QToolButton *m_add, *m_poses, *m_remove;
    QComboBox* m_outfit;
    QFormLayout* m_form;
    QList<std::function<void(const Asp::Helper&)>> m_loaders;
    QString m_formOf;
    QStringList m_lines; // ids of the first helper of each line
    QString m_making, m_makePart;
    Asp::Scene m_before;
    int m_makeFrame = 1;
    QPointF m_makeAt;
    bool m_filling = false, m_paused = false, m_dragging = false;
    Asp::Project m_start;
};

// Which part is the head, which the left arm...
class RolesDialog : public QDialog
{
    Q_OBJECT
public:
    RolesDialog(const Asp::Scene& s, int root, QWidget* parent = nullptr);
    QHash<QString, QString> roles() const; // part id -> role

private:
    QHash<QString, QComboBox*> m_boxes;
};

// Ready movements and those of your own, with a small picture that moves.
class MovementDialog : public QDialog
{
    Q_OBJECT
public:
    MovementDialog(const Document& doc, const QString& folder, QWidget* parent = nullptr);
    Asp::Movement movement() const;
    double strength() const;
    int length() const; // 0 = as it was made
    int times() const;
    bool choose(const QString& name);

private:
    void prepare();
    void fill();
    Asp::Project m_p;
    int m_part, m_frame;
    QString m_folder;
    QList<Asp::Movement> m_movements;
    QListWidget* m_list;
    QSlider* m_strength;
    QSpinBox *m_length, *m_times;
    QLabel *m_picture, *m_note;
    QPushButton *m_use, *m_delete;
    Asp::Scene m_shown;
    QTimer m_timer;
    int m_at = 0, m_until = 1;
};

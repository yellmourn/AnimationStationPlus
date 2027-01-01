#pragma once

#include "Document.h"

#include <QWidget>

#include <functional>

class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSlider;
class QToolButton;
class Ball;

// Turning and posing a 3D model, its expressions, and how it is drawn: light, shadow and ink lines.
class ModelPanel : public QWidget
{
    Q_OBJECT
public:
    using EditPose = std::function<void(const QString& name, const QString& key, const std::function<void(Asp::Pose&)>& change)>;
    ModelPanel(Document* doc, const std::function<QAction*(const QString&)>& command, const EditPose& editPose, QWidget* parent = nullptr);
    void refresh();
    void setPaused(bool on) { m_paused = on; }
    QSize minimumSizeHint() const override;

signals:
    void say(const QString& text);

protected:
    bool event(QEvent* e) override;

private:
    QString dial(int i) const; // "turn", "joint:Head:tip"...
    void setDial(int i, double v);
    void look(const QString& key, const std::function<void(Asp::Cartoon&)>& change);
    Document* m_doc;
    EditPose m_editPose;
    QLabel *m_title, *m_none;
    QWidget *m_all, *m_faceRow;
    Ball *m_ball, *m_light;
    QComboBox *m_what, *m_face, *m_hold, *m_ink;
    QDoubleSpinBox* m_angle[3];
    QSlider *m_much, *m_edge, *m_dark, *m_round, *m_line;
    QCheckBox *m_shade, *m_inner;
    QString m_shownOf;
    bool m_filling = false, m_paused = false;
};

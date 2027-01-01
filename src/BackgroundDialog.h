#pragma once

#include "Camera.h"
#include "Document.h"

#include <QDialog>
#include <QSet>
#include <QTimer>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSlider;

// A background from several pictures, or from the layers of one file: which one is in front, how fast each one passes, and a
// preview in which the camera goes from side to side.
class BackgroundDialog : public QDialog
{
    Q_OBJECT
public:
    BackgroundDialog(const Asp::Project& into, QWidget* parent = nullptr);
    void addFiles(const QStringList& files); // pictures and layered files, the first one in front
    QString put(Asp::Project* p) const;      // returns the id of what holds it together
    int count() const { return int(m_layers.size()); }

private:
    void fill();
    void refresh();
    void changed();
    void setRow(int row);
    Asp::Project m_into, m_try;
    QList<Asp::Background::Layer> m_layers; // front to back
    QSize m_size;
    QSet<QString> m_single; // pictures of their own (not layers of a file, which know their place)
    bool m_own = false, m_filling = false;  // speeds were set by hand
    QListWidget* m_list;
    QLineEdit* m_name;
    QLabel *m_picture, *m_note;
    QDoubleSpinBox* m_speed;
    QComboBox* m_repeat;
    QCheckBox *m_front, *m_lock;
    QWidget *m_settings, *m_ok;
    QTimer m_timer;
    double m_at = 0;
};

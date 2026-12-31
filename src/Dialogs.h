#pragma once

#include "Gif.h"
#include "Model.h"
#include "Psd.h"

#include <QDialog>
#include <QHash>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QSpinBox;

QComboBox* rateBox(const Asp::Rate& r); // 12, 24, 23.976... or typed
Asp::Rate rateOf(const QComboBox* box);

class NewDialog : public QDialog
{
    Q_OBJECT
public:
    explicit NewDialog(QWidget* parent = nullptr);
    Asp::Project project() const;

private:
    void preset(bool video);
    QRadioButton *m_gif, *m_video;
    QComboBox *m_size, *m_rate;
    QSpinBox *m_w, *m_h, *m_len;
    QLabel* m_time;
};

// Where a new project goes: a name and the folder that will hold the project's own folder.
class SaveDialog : public QDialog
{
    Q_OBJECT
public:
    SaveDialog(const QString& name, const QString& where, QWidget* parent = nullptr);
    QString file() const; // the .asplus file to write
    void accept() override;

private:
    void check();
    QLineEdit *m_name, *m_where;
    QLabel* m_note;
    QPushButton* m_ok;
};

class SizeDialog : public QDialog
{
    Q_OBJECT
public:
    SizeDialog(const QSize& s, QWidget* parent = nullptr);
    QSize size() const;

private:
    QSpinBox *m_w, *m_h;
};

class SpeedDialog : public QDialog
{
    Q_OBJECT
public:
    SpeedDialog(const Asp::Rate& r, QWidget* parent = nullptr);
    Asp::Rate rate() const;
    bool keepTime() const;

private:
    QComboBox* m_rate;
    QCheckBox* m_keep;
};

// What becomes of a layered picture: every layer a part, or a group as one part with several drawings.
class LayersDialog : public QDialog
{
    Q_OBJECT
public:
    enum Group { Separate, Drawings, OnePicture };
    LayersDialog(const Asp::Psd::File& f, const QString& name, QWidget* parent = nullptr);
    QList<Asp::Part> parts(const Asp::Project& into) const; // front to back
    void setGroup(int layer, Group g);

private:
    QImage flat(int layer, QPoint* at) const;
    Asp::Psd::File m_f;
    QHash<int, QComboBox*> m_groups;
    QCheckBox* m_fit;
};

class ExportDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ExportDialog(const Asp::Project& p, QWidget* parent = nullptr);
    struct Choice {
        bool video = false;
        QSize size;
        int from = 1, count = 1;
        int quality = 1;
        Asp::Gif::Options gif;
    };
    Choice choice() const;

private:
    void refresh();
    Asp::Project m_p;
    QRadioButton *m_gif, *m_mp4;
    QComboBox *m_size, *m_frames, *m_quality, *m_loops;
    QCheckBox *m_clear, *m_blend;
    QPushButton* m_edge;
    QColor m_edgeColor = Qt::white;
    QLabel* m_note;
    QList<QWidget*> m_gifOnly, m_mp4Only;
};

// Writes the file in the background, with a progress window. Returns true when it was written.
bool runExport(const Asp::Project& p, const ExportDialog::Choice& c, const QString& file, QWidget* parent);

class AboutDialog : public QDialog
{
    Q_OBJECT
public:
    explicit AboutDialog(QWidget* parent = nullptr);
};

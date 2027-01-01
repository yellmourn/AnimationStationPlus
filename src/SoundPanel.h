#pragma once

#include "Document.h"

#include <QDialog>
#include <QTimer>
#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QSlider;
class QToolButton;

int mouthOf(const Document& doc);                            // the mouth that is meant now: selected, or of the selected character. -1 = none
QPixmap mouthPicture(const Asp::Drawing& d, const QSize& size, qreal ratio);

// The piece of sound clicked in the timeline, and the shapes of the mouth in this frame.
class SoundPanel : public QWidget
{
    Q_OBJECT
public:
    // commands: what the buttons do, by name
    SoundPanel(Document* doc, const std::function<QAction*(const QString&)>& command, QWidget* parent = nullptr);
    void refresh();
    void setPaused(bool on) { m_paused = on; }
    QSize minimumSizeHint() const override; // as high as its texts need at this width, so nothing is squeezed in the scroll area

protected:
    bool event(QEvent* e) override;
    void fit();

public:

private:
    void edit(const QString& name, const QString& key, const std::function<void(Asp::SoundTrack&, Asp::Clip&)>& change);
    void shape(int which);
    Document* m_doc;
    QLabel *m_title, *m_mouthTitle;
    QWidget *m_some, *m_shapes;
    QComboBox* m_kind;
    QCheckBox *m_muted, *m_next;
    QSlider* m_volume;
    QLabel* m_loud;
    QDoubleSpinBox *m_in, *m_out;
    QList<QToolButton*> m_mouths;
    QString m_shown;
    bool m_filling = false, m_paused = false;
};

// Speak into the microphone: countdown, level, and the animation runs along.
class RecordDialog : public QDialog
{
    Q_OBJECT
public:
    explicit RecordDialog(const Asp::Rate& rate, QWidget* parent = nullptr);
    ~RecordDialog() override;
    Asp::SoundPtr sound() const { return m_sound; }
    void take(const QList<qint16>& samples); // what was recorded (the checks hand some in)
    void done(int r) override;

signals:
    void play(bool on); // the animation, from where it was

private:
    void begin();
    void finish();
    void tick();
    Asp::Rate m_rate;
    Asp::SoundIn m_in;
    Asp::SoundOut m_out;
    Asp::SoundPtr m_sound;
    QTimer m_timer;
    int m_count = 0; // tenths of a second until it starts
    bool m_recording = false, m_trying = false;
    QComboBox* m_device;
    QCheckBox *m_along, *m_wait;
    QLabel *m_big, *m_note;
    QProgressBar* m_level;
    QPushButton *m_record, *m_listen, *m_use;
};

// Which voice, which mouth, which drawing is which shape.
class LipsDialog : public QDialog
{
    Q_OBJECT
public:
    LipsDialog(const Document& doc, QWidget* parent = nullptr);
    QString clip() const;
    QString mouth() const; // "" = a new one of ours
    QList<int> shapes() const;
    bool english() const;
    QString words() const;

private:
    void fillShapes();
    Asp::Project m_p;
    QComboBox *m_clip, *m_mouth;
    QList<QComboBox*> m_boxes;
    QRadioButton *m_english, *m_other;
    QPlainTextEdit* m_words;
    QLabel* m_note;
    QWidget* m_table;
};

// Something that takes a while, in another thread behind a small window. false = stopped by the person.
bool runWork(QWidget* parent, const QString& title, const std::function<void(const std::function<bool(double)>& progress)>& work);

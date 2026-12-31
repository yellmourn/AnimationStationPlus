#pragma once

#include "Document.h"

#include <QColor>
#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSlider;
class QSpinBox;

// The color to draw with: a field, a bar with all hues, and the palette that is saved with the project.
class ColorPanel : public QWidget
{
    Q_OBJECT
public:
    explicit ColorPanel(Document* doc, QWidget* parent = nullptr);
    void setColor(const QColor& c);
    QColor color() const { return m_color; }

signals:
    void changed(const QColor& c);

private:
    friend class ColorField;
    void choose(const QColor& c); // by hand
    void show(const QColor& c);
    Document* m_doc;
    QColor m_color = Qt::black;
    double m_hue = 0; // (black, white and greys have none of their own)
    QWidget *m_field, *m_swatches;
    QLineEdit* m_code;
};

// The colors of the palette in rows. A click takes one, a right click removes it.
class Swatches : public QWidget
{
    Q_OBJECT
public:
    Swatches(Document* doc, bool canChange, QWidget* parent = nullptr);
    void setCurrent(const QColor& c);
    int heightForWidth(int w) const override;
    bool hasHeightForWidth() const override { return true; }
    QSize sizeHint() const override { return {220, heightForWidth(220)}; }

signals:
    void picked(const QColor& c);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;

private:
    QRect box(int i) const;
    Document* m_doc;
    QColor m_current;
    bool m_change;
};
QList<QColor> paletteOf(const Asp::Project& p); // its own, or the colors everyone starts with

// The drawings of the selected part, and which one this frame shows.
class DrawingsPanel : public QWidget
{
    Q_OBJECT
public:
    explicit DrawingsPanel(Document* doc, const QList<QAction*>& commands, QWidget* parent = nullptr);
    void refresh();
    void setPaused(bool on) { m_paused = on; } // while playing

private:
    void use(int drawing);
    void loop();
    Document* m_doc;
    QListWidget* m_list;
    QSlider* m_slider;
    QLabel *m_title, *m_note;
    QCheckBox *m_loop, *m_all;
    QSpinBox *m_from, *m_to;
    QStringList m_shown;
    bool m_filling = false, m_paused = false;
};

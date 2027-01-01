#pragma once

#include "Document.h"

#include <QWidget>

#include <functional>

class QLineEdit;
class QScrollBar;

// The timeline, which is also the list of parts. Left: switches, color, name and values. Right: a row of frames for
// each part, with a bar for how long it is on screen and a square for every pose.
class Timeline : public QWidget
{
    Q_OBJECT
public:
    explicit Timeline(Document* doc, QWidget* parent = nullptr);
    void setOnion(bool on, int before, int after);
    int onionBefore() const { return m_before; }
    int onionAfter() const { return m_after; }
    void setFrameWidth(int px);
    int frameWidth() const { return m_fw; }
    void renamePart(int part);
    void fold(const QString& base, bool on);
    QSize sizeHint() const override { return {900, 300}; }
    QSize minimumSizeHint() const override { return {500, 110}; }
    // For the checks: where things are.
    QPoint framePoint(int part, int frame) const;
    QPoint soundPoint(int track, int frame) const;
    QPoint boardPoint(int control, int frame) const;
    QPoint cameraPoint(int frame) const;
    QPoint switchPoint(int part, int which) const; // 0 show, 1 only this, 2 lock, 3 faint copies, 4 color, 5 open

signals:
    void onionChanged(int before, int after);
    void frameWidthChanged(int px);
    void menuWanted(const QPoint& globalPos, bool onFrames);
    void filesDropped(const QStringList& files);
    void say(const QString& text);
    void soundWanted(); // the panel with its settings
    void boardWanted();
    void cameraWanted();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    bool event(QEvent* e) override; // tooltips

private:
    struct Row {
        int part;
        int value; // -1 = the part itself, 0 position, 1 size, 2 angle, from kBoard on: a board of it; from kSound on (part -1): sounds
    };
    enum Drag { None, Scrub, Before, After, Length, MovePose, First, Last, Reorder, Range, MoveClip, ClipFirst, ClipLast, MoveKey, MoveCamera };
    static constexpr int kBoard = 10, kSound = 1000, kCamera = 2000;
    const Asp::Control* board(int row) const; // null = another kind of row
    int track(int row) const;                 // -1 = another kind of row
    int clipAt(int track, int x) const;       // -1 = none
    void paintSound(QPainter& p, int row, int y);
    void paintBoard(QPainter& p, int row, int y);
    bool camera(int row) const { return row >= 0 && m_rows[row].value == kCamera; }
    void paintCamera(QPainter& p, int y);
    void renameRow(int y, const QString& name, const std::function<void(const QString&)>& done);
    void rebuild();
    void updateScroll();
    int rowAt(int y) const;
    int frameAt(int x) const; // may lie outside the animation
    int xOf(int frame) const;
    int yOf(int row) const;
    void toggle(int part, int which);
    void cancelDrag();
    void showFrame(int frame);

    Document* m_doc;
    QScrollBar *m_h, *m_v;
    QLineEdit* m_edit = nullptr;
    QList<Row> m_rows;
    QSet<QString> m_open;
    QSet<QString> m_folded; // characters of which only the base and what is selected show
    int m_fw = 22, m_before = 4, m_after = 2;
    bool m_onion = true;
    Drag m_drag = None;
    bool m_moved = false;
    QPoint m_from;
    int m_fromFrame = 0, m_shiftAt = 0, // m_shiftAt = the frame where Shift and the mouse went down together
        m_dropAt = -1, m_dropOn = -1;
    QString m_part; // or the clip or board that is dragged
    Asp::Project m_start;
};

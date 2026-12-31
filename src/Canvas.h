#pragma once

#include "Document.h"

#include <QCache>
#include <QWidget>

// The picture in the middle: shows the frame and has the handles for posing.
class Canvas : public QWidget
{
    Q_OBJECT
public:
    enum Tool { Pose, Pivot, Hand, Zoom };
    struct Settings {
        bool move = true, turn = true, resize = true; // which handles work
        bool keepShape = true, snap = false;
    };
    explicit Canvas(Document* doc, QWidget* parent = nullptr);

    Settings settings;
    void setTool(Tool t);
    Tool tool() const { return m_tool; }
    void setOnion(bool on, int before, int after);
    void setPlaying(bool on);
    double zoom() const { return m_zoom; }
    void setZoom(double z, QPointF around = {-1, -1});
    void fit();
    QTransform view() const;     // from the picture to the window (used by the checks too)
    QPointF handle(int i) const; // window position: 0-7 around the picture from the top left, 8 = turn, 9 = turning point

signals:
    void zoomChanged();
    void toolChanged();
    void filesDropped(const QStringList& files);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void resizeEvent(QResizeEvent*) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    enum Drag { None, Pan, Move, Turn, Resize, MovePivot };
    bool editable() const;
    int hit(const QPointF& at) const; // handle under the mouse, -1 = none
    void updateCursor(const QPointF& at);
    void dragTo(const QPointF& at, Qt::KeyboardModifiers mods);
    void endDrag(bool keep);
    QPointF local(int i) const; // handle 0-7 in the drawing

    Document* m_doc;
    Tool m_tool = Pose;
    double m_zoom = 1;
    QPointF m_pan;           // middle of the picture from the middle of the window
    bool m_fit = true, m_playing = false, m_onion = true;
    int m_before = 4, m_after = 2;
    Drag m_drag = None;
    int m_grab = -1;
    bool m_moved = false;
    QPointF m_from, m_panFrom;
    Asp::Project m_start;
    QString m_part;
    QCache<int, QPixmap> m_played; // finished frames while playing
};

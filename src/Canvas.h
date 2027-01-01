#pragma once

#include "Bend.h"
#include "Document.h"
#include "Paint.h"
#include "Render.h"

#include <QCache>
#include <QPixmap>
#include <QTimer>
#include <QWidget>

#include <memory>

// The picture in the middle: shows the frame and has the tools for posing (Canvas.cpp), drawing and cutting (CanvasDraw.cpp),
// bending and pulling limbs (CanvasRig.cpp).
class Canvas : public QWidget
{
    Q_OBJECT
public:
    enum Tool { Pose, Pivot, Hand, Zoom, Brush, Pencil, Eraser, Fill, Pick, Cut, Trace, Bend, Reach, Camera };
    struct Settings {
        bool move = true, turn = true, resize = true; // which handles work
        bool keepShape = true, snap = false;
        bool joint = true;             // a part that is attached turns around its joint when it is dragged
        Asp::Paint::Brush brush[3];    // ink, pencil, eraser; sizes in pixels of the picture
        QColor color = QColor("#20262b");
        Asp::Paint::Fill fill;
        Asp::Paint::Cut cut;
        bool cutAttach = true;         // the piece stays attached to where it was cut from
        bool eachFrame = false;        // drawing in a frame that shows an earlier drawing starts a new one
        int detail = 2;                // how much finer new drawings are than the picture
        bool setUp = false;            // bones: placing joints instead of bending
        bool other = false;            // elbow or knee to the other side
        bool keepAngle = true;         // the hand keeps its angle when it is pulled
    };
    explicit Canvas(Document* doc, QWidget* parent = nullptr);

    Settings settings;
    void setTool(Tool t);
    Tool tool() const { return m_tool; }
    static bool draws(Tool t) { return t == Brush || t == Pencil || t == Eraser || t == Fill; }
    void setOnion(bool on, int before, int after);
    void setPlaying(bool on);
    void setStyled(bool on); // shows the style of the scene (not while drawing: there it's your own colors)
    bool styled() const { return m_styled && !draws(m_tool) && m_tool != Pick && m_tool != Cut && m_tool != Trace; }
    double zoom() const { return m_zoom; }
    void setZoom(double z, QPointF around = {-1, -1});
    void fit();
    QTransform view() const;     // from the picture to the window (used by the checks too)
    QPointF handle(int i) const; // window position: 0-7 around the picture from the top left, 8 = turn, 9 = turning point
    void refresh();              // something in the picture looks different
    void putTracedBack();
    bool traced() const { return !m_traced.isEmpty(); }
    int joint() const { return m_joint; }
    void setJoint(int i);
    void removeJoint();
    QPointF jointAt(int i) const; // window position of a grid point, pin or joint
    void changeBrushSize(double factor);

signals:
    void zoomChanged();
    void toolChanged();
    void colorPicked(const QColor& c);
    void jointChanged();
    void tracedChanged();
    void brushSizeChanged();
    void say(const QString& text); // something the person should know, shown below the picture
    void filesDropped(const QStringList& files);

protected:
    bool event(QEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void tabletEvent(QTabletEvent* e) override;
    void leaveEvent(QEvent*) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void resizeEvent(QResizeEvent*) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    enum Drag { None, Pan, Move, Turn, Resize, MovePivot, Draw, CutLine, MoveGhost, BendPoint, Pull, MoveCamera, ZoomCamera, TurnCamera };
    bool editable() const;
    int hit(const QPointF& at) const; // handle under the mouse, -1 = none
    void updateCursor(const QPointF& at);
    void dragTo(const QPointF& at, Qt::KeyboardModifiers mods);
    void endDrag(bool keep);
    void begin(Drag d); // remembers how everything is
    QPointF local(int i) const; // handle 0-7 in the drawing
    // Hands in a changed pose: also for every frame that is chosen in the timeline.
    void poseChanged(Asp::Project& next, int part, int frame, bool finish = false, const QString& name = {}, const QString& key = {});
    void paintScene(QPainter& p, const Asp::Scene& s, Asp::RenderOptions o) const;
    void drawHandles(QPainter& p);

    // Drawing
    double brushScale() const; // window pixels for one pixel of the picture
    bool prepare(Asp::Project* next, int* part); // which part and drawing a stroke goes to; makes them when needed
    void startStroke(const QPointF& at, double pressure, bool eraser);
    void moveStroke(const QPointF& at, double pressure);
    void endStroke(bool keep);
    void paintStroke(QPainter& p, const QRect& area);
    void fillAt(const QPointF& at);
    void pickAt(const QPointF& at);
    void finishDrawing(Asp::Project& next, int part, const Asp::DrawingPtr& d, const QString& name);
    void finishCut();
    void moveGhost(const QPointF& at, Qt::KeyboardModifiers mods);
    bool grabGhost(const QPointF& at);
    void drawCursor(QPainter& p);
    QRect cursorRect() const;

    // The camera and what is chosen without handles (CanvasScene.cpp)
    void dragCamera(const QPointF& at);
    void drawCamera(QPainter& p);
    void drawChosen(QPainter& p);
    void nudgeCamera(const QPointF& by);

    // Bending
    void pressBend(QMouseEvent* e);
    void dragBend(const QPointF& at);
    bool startPull(const QPointF& at);
    void dragPull(const QPointF& at);
    void drawRig(QPainter& p);
    int nearJoint(const QPointF& at) const;

    Document* m_doc;
    Tool m_tool = Pose;
    double m_zoom = 1;
    QPointF m_pan;           // middle of the picture from the middle of the window
    bool m_fit = true, m_playing = false, m_onion = true, m_styled = true, m_rough = false;
    int m_before = 4, m_after = 2;
    Drag m_drag = None;
    int m_grab = -1;
    bool m_moved = false;
    QPointF m_from, m_panFrom, m_mouse{-1000, -1000};
    Asp::Project m_start;
    QString m_part;
    QTimer m_sharpen;              // after a drag the style is drawn finely again
    QCache<int, QPixmap> m_played; // finished frames while playing
    QPixmap m_still;               // the frame, without handles
    bool m_stale = true;

    std::unique_ptr<Asp::Paint::Stroke> m_stroke;
    QPixmap m_below, m_above; // what is behind and in front of the part being drawn on
    QTransform m_strokeTo;    // from the part to the window
    double m_strokeOpacity = 1;
    bool m_pen = false;       // a stroke with the tablet
    QPolygonF m_line;         // the cut so far, in the picture
    bool m_corners = false;   // it is clicked corner by corner
    QHash<QString, QTransform> m_traced;
    QString m_ghost;
    QTransform m_ghostFrom, m_ghostTo;
    QPointF m_ghostMiddle;
    int m_joint = -1;
    QPointF m_hold;
};

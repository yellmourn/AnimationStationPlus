#pragma once

// What an animation is made of. Plain values: copying a Project is cheap (lists and pictures are shared until changed),
// so an undo step is simply a copy. No windows in here: the companion app will use this library too.

#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QList>
#include <QMutex>
#include <QPointF>
#include <QSize>
#include <QString>
#include <QTransform>

#include <memory>

namespace Asp {

// A picture. Never changes once made, so every pose and undo step can share it. Keeps the PNG it is saved as.
class Drawing
{
public:
    static std::shared_ptr<const Drawing> fromImage(const QString& name, const QImage& image, const QString& id = {});
    static std::shared_ptr<const Drawing> fromPng(const QString& name, const QByteArray& png, const QString& id);

    QString id, name;
    QImage image;   // ARGB32 premultiplied, all its original pixels
    QByteArray png;

    // The picture halved until it is at most twice as large as needed (scale = how large it gets drawn): sharp but
    // without the jagged edges of shrinking in one go. `level` = how many times it was halved.
    QImage reduced(double scale, int* level) const;

private:
    mutable QMutex m_lock;
    mutable QList<QImage> m_levels;
};
using DrawingPtr = std::shared_ptr<const Drawing>;

// How a part stands from one frame on, until the next pose.
struct Pose {
    int frame = 1;         // frames count from 1
    QPointF pos;           // where the turning point is, in the space of the part it is attached to
    double angle = 0;      // degrees, clockwise
    double sx = 1, sy = 1;
    double slant = 0;      // degrees
    double opacity = 1;
    int drawing = 0;       // index in Part::drawings

    bool sameLook(const Pose& o) const;
    QTransform matrix(const QPointF& pivot) const;
};

struct Part {
    QString id, name;
    QString parent;        // id of the part it is attached to ("" = the picture)
    QColor color;          // its mark in the timeline
    QPointF pivot;         // turning point, in pixels of the drawing
    double distance = 0;   // from the camera (later)
    bool hidden = false, locked = false, onion = true;
    int first = 1, last = 0; // frames it is on screen; last 0 = to the end
    QList<DrawingPtr> drawings;
    QList<Pose> poses;     // sorted, never empty

    int poseIndex(int frame) const;       // the pose that counts in this frame
    bool hasPose(int frame) const { return poses[poseIndex(frame)].frame == frame; }
    const Pose& pose(int frame) const { return poses[poseIndex(frame)]; }
    Pose& poseForEdit(int frame);         // makes a pose there when there is none
    bool removePose(int frame);           // (the last one left can't be removed)
    bool visible(int frame) const { return frame >= first && (last == 0 || frame <= last); }
    const Drawing* drawing(int frame) const;
    // Moves the turning point; the part stays where it is in every frame.
    void movePivot(const QPointF& to);
};

struct Scene {
    QString id, name;
    int length = 24;
    int loopStart = 1, loopStop = 24;
    QColor background = Qt::white;
    QList<Part> parts;     // front to back, as the timeline shows them

    int indexOf(const QString& partId) const;
    // From the part's drawing to the picture, with everything it is attached to.
    QTransform transform(int part, int frame) const;
    QTransform parentTransform(int part, int frame) const;
    double opacity(int part, int frame) const;
    void setLength(int frames);
};

struct Rate {
    int num = 12, den = 1;
    double fps() const { return double(num) / den; }
    QString text() const;
    static Rate from(double fps); // knows 23.976, 29.97 and 59.94
    bool operator==(const Rate& o) const { return num == o.num && den == o.den; }
};

struct Project {
    QString name = QStringLiteral("Untitled");
    QSize size{800, 600};
    Rate rate;
    QList<Scene> scenes;

    static Project blank(const QSize& size, const Rate& rate, int length);
    // Another speed. keepTime: the movement takes as long as before, so poses move to other frames.
    void setRate(const Rate& r, bool keepTime);
};

QString newId();

} // namespace Asp

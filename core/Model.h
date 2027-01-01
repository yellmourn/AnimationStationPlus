#pragma once

// What an animation is made of. Plain values: copying a Project is cheap (lists and pictures are shared until changed),
// so an undo step is simply a copy. No windows in here: the companion app will use this library too.

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QImage>
#include <QList>
#include <QMutex>
#include <QPointF>
#include <QSize>
#include <QString>
#include <QTransform>

#include "Sound.h"

#include <memory>

namespace Asp {

// A picture. Never changes once made, so every pose and undo step can share it. Keeps the PNG it is saved as.
class Drawing
{
public:
    static std::shared_ptr<const Drawing> fromImage(const QString& name, const QImage& image, const QString& id = {}, const QPoint& at = {});
    // Only the area where something is (nothing at all = one see-through pixel).
    static std::shared_ptr<const Drawing> cropped(const QString& name, const QImage& image, const QPoint& at);
    std::shared_ptr<const Drawing> renamed(const QString& name) const;
    static std::shared_ptr<const Drawing> fromPng(const QString& name, const QByteArray& png, const QString& id, const QPoint& at = {});

    QString id, name;
    QImage image;   // ARGB32 premultiplied, all its original pixels
    QPoint at;      // where its top left corner is, in the space of its part
    QByteArray png() const; // made when it is asked for the first time
    QRect rect() const { return QRect(at, image.size()); }
    bool empty() const { return image.width() <= 1 && image.height() <= 1 && qAlpha(image.pixel(0, 0)) == 0; }

    // The picture halved until it is at most twice as large as needed (scale = how large it gets drawn): sharp but
    // without the jagged edges of shrinking in one go. `level` = how many times it was halved.
    QImage reduced(double scale, int* level) const;

private:
    mutable QMutex m_lock;
    mutable QList<QImage> m_levels;
    mutable QByteArray m_png;
};
using DrawingPtr = std::shared_ptr<const Drawing>;
QImage halved(const QImage& s);

// How a part can be bent. The points lie in the space of the part's drawings, as they are at rest. A pose holds one value
// for each of them: how far a grid point or a pin was moved, or (bones) the angle of the bone that ends there, in x.
// How far a bone holds on to the picture around it: the width of a shape on both sides of it, at its start and at its end. What lies
// between two bones goes with the one whose shape it is deeper in. Left and right as seen along the bone.
struct Envelope {
    double left[2] = {0, 0}, right[2] = {0, 0}; // start, end; pixels of the picture
    bool only = false;                          // nothing outside the shape goes along
};

struct Bend {
    enum Kind { None, Grid, Pins, Bones };
    Kind kind = None;
    int cols = 0, rows = 0;   // grid: number of points each way
    double stiff = 1.6;       // bones: 1 = like rubber, 3 = a sharp bend
    QList<QPointF> points;
    QList<int> parents;       // bones: the joint a bone starts from (always an earlier one), -1 = the first joint
    QList<Envelope> around;   // bones: one for each point (the bone that ends there); empty = all the same
    // A picture that hangs on several bones of the skeleton: which one ends at each point ("" = only joins two), and the angle it had
    // when they were connected. The angles come from those bones then (Scene::place), not from the poses of this part.
    QStringList drivers;
    QList<double> zero;
    bool skin() const { return !drivers.isEmpty(); }
    bool any() const { return kind != None && !points.isEmpty() && (kind != Bones || points.size() > 1); }
};

// How a part stands from one frame on, until the next pose.
struct Pose {
    enum Move { Hold, Even, EaseIn, EaseOut, EaseBoth }; // how it gets to the next pose
    enum Pin { Free, PinHere, PinGoesOn };
    int frame = 1;         // frames count from 1
    QPointF pos;           // where the turning point is, in the space of the part it is attached to
    double angle = 0;      // degrees, clockwise
    double sx = 1, sy = 1;
    double slant = 0;      // degrees
    double opacity = 1;
    int drawing = 0;       // index in Part::drawings
    int order = 0;         // so many places nearer to the viewer than in the list
    Move move = Hold;
    Pin pin = Free;        // stays on its spot in the picture until a pose without a pin; the limb it is attached to gives way
    QList<QPointF> bend;   // see Bend; missing values count as 0

    QPointF bent(int i) const { return i < bend.size() ? bend[i] : QPointF(); }
    void setBent(int i, const QPointF& v);
    static Pose between(const Pose& a, const Pose& b, double t); // (drawing, order and pin of a)
    // Takes over place, angle, size and slant from a matrix, with `pivot` as the turning point.
    void setMatrix(const QTransform& t, const QPointF& pivot);
    bool sameLook(const Pose& o) const;
    bool mirrored() const { return (sx < 0) != (sy < 0); }
    QTransform matrix(const QPointF& pivot) const;
};

struct Part {
    // Bones and the base of a character are parts too, with an empty drawing, so they have poses, pins and a row in the timeline
    // like everything else. They are never in the finished picture.
    enum Kind { Picture, Bone, Base };
    Kind kind = Picture;
    QPointF tip;             // a bone goes from its turning point to here
    bool limited = false;    // how far it turns from how it was set up, in degrees
    double least = -180, most = 180;
    bool fixed = false;      // stays as it is on its bone: a click on it takes the bone
    int pulls = 0;           // so many parts above it give way when it is pulled; 0 = decided by itself, -1 = none
    bool rested = false;     // has a pose in which it was set up
    QString id, name;
    QString parent;        // id of the part it is attached to ("" = the picture)
    QPointF anchor;        // the spot of that part it holds on to: when that part bends, it goes along
    QColor color;          // its mark in the timeline
    QPointF pivot;         // turning point, in pixels of the drawing
    double distance = 0;   // behind the place where the camera is sharp (0), see Camera.h; that of what it is attached to comes on top
    enum Repeat { Once, Again, Mirrored };
    Repeat repeat = Once;    // the picture goes on to the left and right without an end
    QPointF drift;           // moves by itself so far in every frame, in the picture (clouds)
    bool hidden = false, locked = false, onion = true;
    // In a scene with a style (see Style.h)
    enum Shape { ShapeAuto, ShapeRound, ShapeFlat, ShapeSky };
    Shape shape = ShapeAuto; // round = gets shadows like a ball; flat = a wall, a path; sky = colors run from top to bottom
    QString style;           // "" = like the part it hangs on, or the scene; "scene" = like the scene in any case; "none" = as drawn; else a style of its own
    double shade = 0;        // -1 = no shadow on it, 0 = as the light says, 1 = almost all of it in shadow
    bool pivotSet = true;    // false = a new drawing, whose turning point stays in its middle
    int first = 1, last = 0; // frames it is on screen; last 0 = to the end
    int loopFrom = 0, loopTo = 0; // these frames repeat to the end by themselves; loopTo 0 = no
    bool loopAll = false;    // the movement repeats too, not only the drawings
    Bend bend;
    QString role;            // what it is in a character ("head", "thigh-l"...), see Character.h
    QList<int> mouth;        // a mouth: the drawing for each shape of Lips.h, -1 = none
    QString voice;           // a mouth: the clips it speaks, with spaces in between
    QHash<QString, QList<DrawingPtr>> wardrobe; // its drawings in the outfits that aren't worn now
    QList<DrawingPtr> drawings;
    QList<Pose> poses;     // sorted, never empty
    Pose rest;             // how it was set up in the character creator

    double restAngle() const { return rested ? rest.angle : poses.isEmpty() ? 0 : poses.first().angle; }
    double allowed(double angle) const;   // the nearest angle within its limits

    int drawingFrame(int frame) const { return loopTo > 0 && frame > loopTo ? loopFrom + (frame - loopFrom) % (loopTo - loopFrom + 1) : frame; }
    int lookFrame(int frame) const { return loopAll ? drawingFrame(frame) : frame; } // where its pose comes from
    int keyIndex(int frame) const;        // the last pose up to a frame, loops left aside
    int poseIndex(int frame) const { return keyIndex(lookFrame(frame)); } // the pose that counts in this frame
    bool hasPose(int frame) const { return poses[poseIndex(frame)].frame == lookFrame(frame); }
    Pose pose(int frame) const;           // how it stands, also on its way from one pose to the next
    Pose& poseForEdit(int frame);         // makes a pose there when there is none
    bool removePose(int frame);           // (the last one left can't be removed)
    int drawingIndex(int frame) const { return poses[keyIndex(drawingFrame(frame))].drawing; }
    void setDrawing(int frame, int index); // from this frame on, until the next pose with another drawing
    void replaceDrawing(int index, const DrawingPtr& d);
    void removeDrawing(int index);
    // The same change in many frames: what changed from `was` to `is` happens to every pose from..to, and frames after stay.
    void changeRange(int from, int to, int length, const Pose& was, const Pose& is);
    // Every frame from..to that is on the way between poses becomes a pose of its own.
    void toFrames(int from, int to);
    // Frames taken along: the poses from..to, counted from 0. lay() puts them somewhere, and what comes after stays as it was.
    QList<Pose> strip(int from, int to) const;
    void lay(const QList<Pose>& strip, int at, int count, int length);
    bool between(int frame, double t);    // a pose here, between the one before and the one after
    int usedFrom(int frame) const;        // first frame in a row with the same drawing
    int usedTo(int frame, int length) const;
    bool visible(int frame) const { return frame >= first && (last == 0 || frame <= last); }
    const Drawing* drawing(int frame) const;
    // Moves the turning point; the part stays where it is in every frame.
    void movePivot(const QPointF& to);
};

// What one saved view or expression does to a part, as a change of how it stands.
struct Change {
    QPointF pos;
    double angle = 0, sx = 1, sy = 1, slant = 0, opacity = 1;
    int order = 0;
    int from = -1, drawing = -1; // shows `drawing` where the part would show `from`
    QList<QPointF> bend;
    bool any() const;
    static Change between(const Pose& before, const Pose& now);
    void put(Pose* p, double much) const; // much: 0 = not at all, 1 = all of it
};
struct Look {
    QString name;
    QPointF at;                      // its spot on the board, -1 to 1 each way
    QHash<QString, Change> parts;    // by part id
};
// A board with a point to drag: between views (left, right, up, down) or between faces (happy, sad...). In the middle nothing
// changes. Later the webcam can move the same point.
struct Control {
    enum Kind { Turn, Face };
    struct Key {
        int frame = 1;
        QPointF at;
        Pose::Move move = Pose::EaseBoth;
    };
    QString id, root;                // root = the part it belongs to, with everything attached
    Kind kind = Face;
    bool on = true;
    QList<Look> looks;
    QList<Key> keys;                 // sorted
    QPointF at(int frame) const;
    QList<double> weights(const QPointF& at) const; // of every look
    Key& keyForEdit(int frame);
};
// Something a character does by itself. Comes on top of the poses made by hand; can be turned into ordinary ones.
struct Helper {
    enum Kind { Blink, Breathe, Swing, Walk };
    enum Style { Normal, Sneak, March, Tired, Run };
    QString id, root;                // root: blink and swing = the part itself, breathe and walk = the body
    Kind kind = Blink;
    bool on = true;
    int first = 1, last = 0;         // frames; last 0 = to the end
    double every = 48;               // frames: between blinks, for one breath, for one swing, for one step
    double amount = 1;               // how much
    int half = -1, closed = -1;      // blink: drawings; -1 = the eye gets squeezed
    int lasts = 4;                   // blink: frames
    Style style = Normal;            // walk
    double step = 120, arms = 25;    // walk: length of a step in the picture, how far the arms swing
    bool toRight = true, arrive = true, inPlace = false, mirror = false; // arrive: ends where the character stands
};

// Where the picture is taken from. Without keys everything shows as it was placed.
struct Camera {
    struct Key {
        int frame = 1;
        QPointF pos;                 // how far it went from the middle of the picture, for what stands at distance 0
        double zoom = 1, angle = 0;
        Pose::Move move = Pose::EaseBoth;
        bool operator==(const Key& o) const { return frame == o.frame && pos == o.pos && zoom == o.zoom && angle == o.angle && move == o.move; }
    };
    QList<Key> keys;                 // sorted
    bool deep = true;                // zooming in goes into the picture: near things grow faster than far ones
    QPointF middle;                  // of the picture
    Key at(int frame) const;
    Key& keyForEdit(int frame);      // makes one there when there is none
    bool hasKey(int frame) const;
    bool removeKey(int frame);
    // From the picture as it was placed to the picture as the camera sees it, for what moves along at this speed (see Camera.h).
    // seen: 0 = the camera has gone past it.
    QTransform matrix(const Key& k, double speed, double* seen = nullptr) const;
};

// How everything stands in one frame.
struct Stand {
    QList<Pose> pose;
    QList<Pose> added;       // what the helpers put on top (only angle and bend are kept); empty = nothing
    Pose byHand(int part) const; // angle and bend without that
    QList<QTransform> cam;   // what the camera does to each part, after everything else; empty = nothing
    QList<QTransform> outer; // from the space a part's position is counted in to the picture
    QList<QTransform> to;    // from a part's drawings to the picture (its bend comes before that)
};

// How a whole scene is drawn, see Style.h.
struct SceneStyle {
    QString id;              // "" = as drawn
    QString time = "day";
    bool ownLight = false;   // the light comes from `angle` instead of where it comes from at that time of day
    double angle = 130;      // degrees: 0 = from the right, 90 = from above
    double shadow = 1, line = 1, color = 1, glow = 1, texture = 1; // how strong, 0 to 2
    bool ground = true;      // figures throw a shadow on the ground
    bool operator==(const SceneStyle& o) const
    {
        return id == o.id && time == o.time && ownLight == o.ownLight && angle == o.angle && shadow == o.shadow && line == o.line && color == o.color
            && glow == o.glow && texture == o.texture && ground == o.ground;
    }
};

struct Rate;
struct Scene {
    QString id, name;
    int length = 24;
    int loopStart = 1, loopStop = 24;
    QColor background = Qt::white;
    QList<Part> parts;     // front to back, as the timeline shows them
    QList<SoundTrack> sounds;
    QList<Control> controls;
    QList<Helper> helpers;
    QStringList outfits;   // names; the first is how the character was made
    QString outfit;        // worn now
    SceneStyle style;
    Camera camera;

    int indexOf(const QString& partId) const;
    int parentOf(int part) const { return parts[part].parent.isEmpty() ? -1 : indexOf(parts[part].parent); }
    QList<int> family(int part) const;            // it and everything attached to it
    void limit(Stand* s) const;                   // every joint within its limits
    bool canAttach(int part, int to) const;       // no circles
    Stand stand(int frame, bool pins = true, bool helpers = true, bool camera = true) const;
    void look(Stand* s, int frame) const;         // puts the camera on a stand that was worked out without it
    bool moving() const;                          // is there anything for the camera to do?
    double distance(int part) const;              // with that of everything it is attached to
    void setDistance(int part, double whole);
    void toView(Part* p, int frame) const;        // a new part that isn't attached: what was placed for the picture goes where the camera looks
    void place(Stand* s) const;                   // works out the matrices again after a pose in it was changed
    QTransform transform(int part, int frame) const { return stand(frame).to[part]; }
    QTransform parentTransform(int part, int frame) const { return stand(frame).outer[part]; }
    QList<int> order(const Stand& s) const;       // back to front
    // Attaches (to = -1: detaches). Nothing jumps in `frame`. everywhere: in no other frame either (it then keeps its own way).
    void attach(int part, int to, int frame, bool everywhere);
    // Puts it and everything on it right before or after another one in the list, on the same branch. Nothing jumps in `frame`.
    bool moveNextTo(int part, int other, bool before, int frame);
    void removePart(int part);                    // what was attached to it goes to the part it was attached to
    void setPin(int part, int frame, bool on);
    void insertFrames(int at, int count);         // more of frame `at`
    void removeFrames(int at, int count);
    double opacity(int part, int frame) const;
    void removeDrawing(int part, int index);      // and what points to it
    int findControl(const QString& root, Control::Kind k) const;
    bool findClip(const QString& id, int* track, int* clip) const;
    void moveClip(int track, int clip, int start); // a mouth that speaks it goes along
    bool splitClip(const QString& id, int frame, const Rate& r); // two pieces, the second begins in this frame
    void trimClip(int track, int clip, int first, int last, const Rate& r); // the frames it is heard in; the sound itself stays in its place
    void removeClip(const QString& id);           // an empty row goes too
    void setLength(int frames);
};

struct Rate { // frames per second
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
    QList<QColor> colors;  // the palette

    static Project blank(const QSize& size, const Rate& rate, int length);
    // A part to draw on, as large as the picture but `detail` times as fine, with one empty drawing.
    Part drawingPart(const QString& name, int detail) const;
    // Another speed. keepTime: the movement takes as long as before, so poses move to other frames.
    void setRate(const Rate& r, bool keepTime);
};

QString newId();
QColor partColor(int number); // marks in the timeline

} // namespace Asp

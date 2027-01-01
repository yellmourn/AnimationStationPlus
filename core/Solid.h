#pragma once

// 3D models that are drawn like a cartoon: reading them (.glb, .gltf, .vrm, .fbx, .obj), turning and posing them, and the drawing
// itself in flat colors with an ink line. Everything on the processor. In the scene a model is a part like any other.
//
// The dials of a pose: "turn", "tip", "roll" = the whole model, in degrees (turn 90 = looks to the right of the picture);
// "joint:<name>:turn" and so on = one joint; "face:<name>" = an expression, 0 to 1.

#include "Model.h"

#include <QMatrix4x4>
#include <QVector2D>
#include <QVector3D>

#include <array>
#include <functional>

namespace Asp {

// Never changes once made, so every pose, undo step and drawing can share it.
struct Solid {
    struct Material {
        QString name;
        QColor color = Qt::white;
        QImage texture;          // RGBA, not premultiplied
        bool clear = false;      // see-through places let what is behind shine through (else they are holes)
        bool both = true;        // seen from behind too
    };
    struct Joint {
        QString name, label;     // label: a friendly name when the file tells what it is ("Head")
        int parent = -1;         // always an earlier one
        QMatrix4x4 local;        // at rest
        bool moves = false;      // worth showing: something hangs on it
    };
    struct Hold {                // what a corner hangs on
        int joint = 0;
        QMatrix4x4 inverse;      // from the space of the corners to that of the joint, at rest
    };
    struct Shift {               // one way to change the shape (a smile, a blink)
        QString name;
        QList<int> corner;
        QList<QVector3D> by;
    };
    struct Face {
        QString name;
        QList<std::pair<int, double>> shifts;
    };

    QString id, name, suffix;
    QByteArray file;             // as it is kept in the project (a small archive: the model and its pictures)
    QList<QVector3D> corners, normals;
    QList<QVector2D> places;     // in the texture
    QList<std::array<quint16, 4>> holds; // numbers in `hold`
    QList<std::array<float, 4>> shares;  // together 1
    QList<int> triangles;        // three corners each
    QList<int> materialOf;       // for each triangle
    QList<Material> materials;
    QList<Joint> joints;
    QList<Hold> hold;
    QList<Shift> shifts;
    QList<Face> faces;
    QVector3D middle;            // at rest
    float reach = 1;             // from there to the farthest corner
    QMap<QString, double> start; // dials it comes in with (arms down)

    int jointCalled(const QString& name) const;
    // `beside` gives the files the model names (pictures, .bin, .mtl); they are kept with it.
    static std::shared_ptr<const Solid> read(const QString& fileName, const QByteArray& data, const std::function<QByteArray(const QString&)>& beside, QString* error);
    static std::shared_ptr<const Solid> fromFile(const QString& path, QString* error);
    static std::shared_ptr<const Solid> fromKept(const QByteArray& kept, const QString& id, const QString& name, QString* error);
    static std::shared_ptr<const Solid> practice(); // our own head, to try everything with
};

namespace Toon {

constexpr int kSide = 1000; // a model fills a square of this size in the space of its part, its middle in the middle

// Color, line and direction apart, as large as asked for: a style of the whole scene can put them together in another way.
struct Sheet {
    int side = 0;
    QList<QRgb> color;             // flat, without light; premultiplied
    QList<QVector3D> way;          // where the surface faces: x right, y down, z to the viewer
    QList<uchar> line;             // 0 to 255
    QList<QRgb> ink;               // the color of what the line belongs to
};
Sheet sheet(const Solid& s, const QMap<QString, double>& dials, const Cartoon& how, int side);
QImage finish(const Sheet& sheet, const Cartoon& how);
// Both, kept for a while: the same picture is asked for many times. side = pixels.
QImage draw(const SolidPtr& s, const QMap<QString, double>& dials, const Cartoon& how, int side);
// As a drawing in the space of the part: for bending it by hand and for finding what is under the mouse.
DrawingPtr drawing(const Part& p, const Pose& q);
// A part made of a model. Its one drawing is only there so that everything that asks for the size of a part gets an answer.
Part part(const SolidPtr& s, const QString& name);
QList<std::pair<QString, QString>> jointsToTurn(const Solid& s); // name, label: the well-known ones first

} // namespace Toon
} // namespace Asp

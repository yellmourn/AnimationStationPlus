#pragma once

#include "Model.h"

// How far something stands from the camera decides how fast it passes when the camera moves. Distance 0 is where characters stand:
// it moves exactly as the camera does. In the window this is a speed: 1 = like the characters, 0 = stands still (the sky),
// 2 = twice as fast (a bush right in front of the camera).
namespace Asp::Depth {
constexpr double kNear = 1000;       // from the camera to distance 0
constexpr double kFar = 1e9;         // as far as the sky
constexpr double kFastest = 4;
double speed(double distance);
double distance(double speed);
} // namespace Asp::Depth

namespace Asp::Background {
// One layer of a background, as it was made or opened
struct Layer {
    QString name;
    DrawingPtr drawing;              // `at` = where it lies in a picture of `size`
    double speed = 1;
    Part::Repeat repeat = Part::Once;
    QPointF drift;                   // in the picture for each frame
    double opacity = 1;
    bool hidden = false;
    bool front = false;              // in front of everybody
};
// The speeds for this many layers, from the front (1: characters stand on it) to the back.
QList<double> speeds(int count);
// Layers front to back. They hang on one part without a picture that holds them together; returns its id. `size` = the picture the
// layers were made for; it is made to cover the whole frame.
QString add(Project* p, const QString& name, const QList<Layer>& layers, const QSize& size, bool locked);
constexpr const char* kRole = "background";
inline bool is(const Part& p) { return p.role == QLatin1String(kRole); }
} // namespace Asp::Background

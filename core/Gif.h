#pragma once

// Animated GIFs. Frames are asked for one at a time, so a long animation doesn't fill the memory.
// One set of colors for the whole animation, or they would flicker.

#include "Model.h"

#include <functional>

namespace Asp::Gif {

struct Options {
    bool transparent = false;
    QColor edge = Qt::white; // soft edges on a see-through background are mixed with this: a GIF pixel is solid or empty
    bool blend = true;       // dots that imitate missing colors
    int loops = 0;           // 0 = forever
};
// Hundredths of a second for each frame, so that the sum stays right: at 12 a second 8, 9, 8, 8, 9, 8...
QList<int> delays(int frames, const Rate& rate);
// GIFs above 50 frames a second play slowly in browsers: every how many-th frame is used.
int frameStep(const Rate& rate);

// `frame(i)`, i from 0, gives a null picture to stop. It is called twice for some frames (first to choose the colors).
bool write(const QString& path, int count, const Rate& rate, const Options& o, const std::function<QImage(int)>& frame, QString* error);

} // namespace Asp::Gif

#pragma once

// MP4 through FFmpeg, a program of its own in the "ffmpeg" folder next to ours. Frames go to it one at a time.

#include "Model.h"

#include <functional>

namespace Asp::Video {
QString ffmpegPath(); // empty = not there
// The standard sizes keep the shape of the picture: the largest that fits, both sides even (MP4 needs that).
QSize fitted(const QSize& picture, const QSize& box);
// quality: 0 smaller file, 1 good, 2 best. `frame(i)` from 0; a null picture stops. The old file stays until the new one is done.
bool writeMp4(const QString& path, int count, const Rate& rate, const QSize& evenSize, int quality, const std::function<QImage(int)>& frame,
              QString* error, const QString& sound = {}); // sound = a file of Mixing::write
} // namespace Asp::Video

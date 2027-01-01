#pragma once

// Mouth shapes from a voice. Two listeners: Rhubarb Lip Sync (a program of its own in the "lips" folder, the better one) and a
// simple one of our own, which works without it and with any language.

#include "Model.h"

#include <functional>

namespace Asp::Lips {
enum Shape { Closed, Teeth, Open, Wide, Round, Pucker, Lip, Tongue, Rest, kShapes };
struct Kind {
    const char *name, *sounds, *letter; // the letter cartoonists and Rhubarb use
};
const Kind& kind(int shape);

// Which drawing of a part is which shape, guessed from the names of its drawings. -1 = it has none.
QList<int> guess(const Part& mouth);
// The drawing for a shape, or the nearest one there is. -1 = no shapes set.
int drawingFor(const QList<int>& mouth, int shape);

QString listenerPath(); // Rhubarb; empty = not there
// `words` = what is said, if known (helps with English). progress: 0 to 1; return false to stop.
// True with a text in `error` = Rhubarb failed and our simple listener did it instead.
// Cues are in seconds of the sound file and cover the clip.
bool listen(const Clip& clip, bool english, const QString& words, QList<Cue>* out, QString* error, const std::function<bool(double)>& progress = {});
QList<Cue> simple(const QList<float>& voice, int rate); // our own
QList<Cue> parse(const QByteArray& tsv);                // Rhubarb's answer

// Puts the shapes into the mouth, frame by frame while the clip lasts. Shapes shorter than a frame are left out, except a closed one.
void write(Scene* s, int mouth, const Clip& clip, const QList<Cue>& cues, const Rate& r);
} // namespace Asp::Lips

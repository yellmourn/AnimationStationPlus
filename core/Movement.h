#pragma once

// Movements that fit every character: saved as changes of the parts by what they are ("arm-r", "head"), so a wave made for one
// also works on another. Ready ones come with the program.

#include "Model.h"

namespace Asp {

struct Movement {
    struct Track {
        QString role, name;      // found by what it is, or else by its name; "self" = the part it is used on
        QList<Pose> steps;       // frame 0 = the start; place, angle, sizes as changes from how the part stands there
        bool ground = false;     // squashing keeps its lower edge where it is
    };
    QString name;
    int length = 12;
    double fps = 12, size = 1;   // the height of the character it was made with: places grow with it
    bool own = false;
    QList<Track> tracks;
    QList<Control::Key> turn, face;
    QString file;
};

namespace Movements {
QList<Movement> ready();         // made by us
QList<Movement> own(const QString& folder, QStringList* problems = nullptr);
bool save(const Movement& m, const QString& folder, QString* error);
Movement take(const Scene& s, int root, int from, int to, const Rate& r, const QString& name);
// How many parts moved. strength 1 = as it was made; length in frames (0 = as long as it was made).
int use(Scene* s, const Movement& m, int part, int frame, const Rate& r, double strength, int length, int times);
} // namespace Movements
} // namespace Asp

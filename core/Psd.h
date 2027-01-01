#pragma once

// Layered pictures from Photoshop, PhotoEditorPlus, Krita and others (.psd and .psb), only for reading.

#include <QImage>
#include <QList>
#include <QPoint>
#include <QString>
#include <QStringList>

namespace Asp::Psd {

struct Layer {
    QString name;
    bool group = false, visible = true;
    int parent = -1;     // the group it is in (index in File::layers)
    double opacity = 1;
    QImage image;        // its mask and clipping are worked in; premultiplied, 8 bits
    QPoint at;           // in the picture
};
struct File {
    QSize size;
    QList<Layer> layers; // front to back; a group comes right before what is in it
    QStringList notes;   // what looks different from the program it was made with
};

bool isPsd(const QByteArray& start);
bool read(const QByteArray& data, File* out, QString* error);
QImage flat(const File& f, int layer, QPoint* at); // a layer, or everything in a group as one picture

} // namespace Asp::Psd

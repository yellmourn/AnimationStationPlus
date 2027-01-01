#pragma once

#include "Model.h"

#include <QStringList>

class QWidget;

// Pictures from files, for the animation and for the character creator.
extern const char* const kPictureFiles;                          // for "Open" windows
QImage readPicture(const QString& file, QString* problem);      // empty = it couldn't be read, and why
// A part in the middle of the picture; too large ones are made to fit. No drawings = not enough memory.
Asp::Part picturePart(const QString& name, const QImage& img, const Asp::Project& into);
// Every picture and every layer of layered files, front to back. Shows what went wrong. Asks about layers when `ask` is on.
QList<Asp::Part> partsFromFiles(const QStringList& files, const Asp::Project& into, QWidget* parent, bool ask = true);

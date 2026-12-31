#pragma once

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

// Small .zip files (entries stored as they are: our pictures are PNGs, which don't get smaller).
namespace Asp::Zip {
using Entries = QList<QPair<QString, QByteArray>>;
QByteArray pack(const Entries& entries);
bool unpack(const QByteArray& zip, Entries* entries, QString* error); // checks every entry's checksum
} // namespace Asp::Zip

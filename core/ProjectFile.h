#pragma once

// A project is a folder:
//   <name>/<name>.asplus          what is in it: size, speed, the scenes in order (JSON)
//   <name>/scenes/<id>.aspscene   one scene: a zip with scene.json and its drawings as PNGs
// Every scene is a file of its own, so a damaged one can't take the others with it.

#include "Model.h"

namespace Asp::ProjectFile {
constexpr int kFormat = 2; // raise it when an older program could no longer read the files correctly
inline const char* const kSuffix = "asplus";

// `file` = the .asplus file; its folder has to exist.
bool save(const Project& p, const QString& file, QString* error);
bool load(const QString& file, Project* p, QString* error);

QByteArray sceneToBytes(const Scene& s);
bool sceneFromBytes(const QByteArray& data, Scene* s, QString* error);
} // namespace Asp::ProjectFile

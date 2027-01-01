#pragma once

// A project is a folder:
//   <name>/<name>.asplus          what is in it: size, speed, the scenes in order (JSON)
//   <name>/scenes/<id>.aspscene   one scene: a zip with scene.json and its drawings as PNGs
//   <name>/preview.png         a small picture of it for the home screen; may be missing
//   <name>/sounds/<id>.<ending>    the sounds, as they were imported or packed as FLAC
// Every scene is a file of its own, so a damaged one can't take the others with it.

#include "Model.h"

namespace Asp::ProjectFile {
constexpr int kFormat = 3; // raise it when an older program could no longer read the files correctly
inline const char* const kSuffix = "asplus";
inline const char* const kPreview = "preview.png";

// `file` = the .asplus file; its folder has to exist.
// `sounds` = where its sounds go, seen from there (copies of unsaved work share one folder, so a song isn't written again each time).
bool save(const Project& p, const QString& file, QString* error, const QString& sounds = QStringLiteral("sounds"));
// notes: what is missing although the project opens, such as a sound that is gone.
bool load(const QString& file, Project* p, QString* error, QStringList* notes = nullptr);

QByteArray sceneToBytes(const Scene& s);
bool sceneFromBytes(const QByteArray& data, Scene* s, QString* error, const QString& soundFolder = {}, QStringList* notes = nullptr);
} // namespace Asp::ProjectFile

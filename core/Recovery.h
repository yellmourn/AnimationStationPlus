#pragma once

// Copies of work that isn't saved yet, in a folder of the program's own. Each running program has one of these folders and
// keeps a lock on it; a folder without a living owner is what a crash left behind.

#include "Model.h"

#include <QDateTime>

#include <memory>

class QLockFile;

namespace Asp {

class Recovery
{
public:
    explicit Recovery(const QString& root);
    ~Recovery(); // a normal end: the copy goes away
    // May run in another thread, one at a time.
    bool store(const Project& p, const QString& originalFile, QString* error);
    bool hasCopy() const;
    void clear(); // saved or not wanted

    struct Found {
        QString dir, name, original;
        QDateTime when;
    };
    static QList<Found> leftBehind(const QString& root);
    static bool load(const Found& f, Project* p, QString* error);
    static void discard(const Found& f);

private:
    QString m_dir;
    std::unique_ptr<QLockFile> m_lock;
};

} // namespace Asp

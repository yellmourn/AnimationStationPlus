#include "Recovery.h"

#include "ProjectFile.h"
#include "SafeFile.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>

namespace Asp {

Recovery::Recovery(const QString& root) : m_dir(root + "/" + newId())
{
    QDir().mkpath(m_dir);
    m_lock = std::make_unique<QLockFile>(m_dir + "/in-use.lock");
    m_lock->setStaleLockTime(0); // only a dead owner frees it, however long the program runs
    m_lock->tryLock(0);
}

Recovery::~Recovery()
{
    m_lock->unlock();
    QDir(m_dir).removeRecursively();
}

bool Recovery::store(const Project& p, const QString& original, QString* error)
{
    const QString next = m_dir + "/copy-" + newId();
    if (!QDir().mkpath(next) || !ProjectFile::save(p, next + "/project.asplus", error, "../sounds"))
        return false;
    const QJsonObject info{{"name", p.name}, {"original", original}, {"when", QDateTime::currentDateTime().toString(Qt::ISODate)}, {"copy", QDir(next).dirName()}};
    // The note names the copy that counts; only then does the one before go.
    if (!SafeFile::write(m_dir + "/info.json", QJsonDocument(info).toJson(), error))
        return false;
    for (const QString& d : QDir(m_dir).entryList({"copy-*"}, QDir::Dirs))
        if (d != QDir(next).dirName())
            QDir(m_dir + "/" + d).removeRecursively();
    return true;
}

bool Recovery::hasCopy() const { return QFile::exists(m_dir + "/info.json"); }

void Recovery::clear()
{
    QFile::remove(m_dir + "/info.json");
    QDir(m_dir + "/sounds").removeRecursively();
    for (const QString& d : QDir(m_dir).entryList({"copy-*"}, QDir::Dirs))
        QDir(m_dir + "/" + d).removeRecursively();
}

QList<Recovery::Found> Recovery::leftBehind(const QString& root)
{
    QList<Found> out;
    for (const QString& name : QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString dir = root + "/" + name;
        QLockFile lock(dir + "/in-use.lock");
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0))
            continue; // another window of the program is using it
        QFile f(dir + "/info.json");
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        f.close();
        lock.unlock();
        if (o.isEmpty())
            QDir(dir).removeRecursively();
        else
            out.append({dir, o["name"].toString(), o["original"].toString(), QDateTime::fromString(o["when"].toString(), Qt::ISODate)});
    }
    return out;
}

bool Recovery::load(const Found& f, Project* p, QString* error)
{
    QFile info(f.dir + "/info.json");
    if (!info.open(QIODevice::ReadOnly)) {
        if (error)
            *error = info.errorString();
        return false;
    }
    const QString copy = QJsonDocument::fromJson(info.readAll()).object()["copy"].toString();
    if (!ProjectFile::load(f.dir + "/" + copy + "/project.asplus", p, error))
        return false;
    p->name = f.name;
    return true;
}

void Recovery::discard(const Found& f) { QDir(f.dir).removeRecursively(); }

} // namespace Asp

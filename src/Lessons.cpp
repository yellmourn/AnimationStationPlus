#include "Lessons.h"

#include "SafeFile.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QPainter>
#include <QSettings>
#include <QStandardPaths>
#include <QSvgRenderer>

using namespace Asp;

namespace {
const QString kRoot = ":/lessons/";

QMap<QString, std::function<void(Project&)>>& makers()
{
    static QMap<QString, std::function<void(Project&)>> m;
    return m;
}

QList<Lesson> read()
{
    QList<Lesson> out;
    for (const QFileInfo& i : QDir(kRoot).entryInfoList({"*.json"}, QDir::Files, QDir::Name)) {
        QFile f(i.filePath());
        if (!f.open(QIODevice::ReadOnly))
            continue;
        QJsonParseError why;
        const QJsonObject all = QJsonDocument::fromJson(f.readAll(), &why).object();
        if (why.error != QJsonParseError::NoError)
            qWarning("%s: %s at %d", qPrintable(i.fileName()), qPrintable(why.errorString()), why.offset);
        for (const QJsonValue& v : all["lessons"].toArray()) {
            const QJsonObject o = v.toObject();
            Lesson l;
            l.group = all["group"].toString();
            l.id = o["id"].toString();
            l.title = o["title"].toString();
            l.about = o["about"].toString();
            l.scene = o["scene"].toString();
            l.files = o["files"].toString();
            l.minutes = o["minutes"].toInt();
            for (const QJsonValue& s : o["steps"].toArray())
                l.steps.append({s[0].toString(), s[1].toString(), s[2].toString()});
            out.append(l);
        }
    }
    return out;
}
} // namespace

LessonScene::LessonScene(const char* name, const std::function<void(Project&)>& make) { makers().insert(name, make); }

namespace Lessons {

const QList<Lesson>& all()
{
    static const QList<Lesson> l = read();
    return l;
}

const Lesson* find(const QString& id)
{
    for (const Lesson& l : all())
        if (l.id == id)
            return &l;
    return nullptr;
}

Project practice(const QString& scene)
{
    Project p = Project::blank({800, 600}, {12, 1}, 24);
    if (const auto make = makers().value(scene))
        make(p);
    Scene& s = p.scenes[0];
    for (int i = 0; i < s.parts.size(); ++i)
        if (!s.parts[i].color.isValid())
            s.parts[i].color = partColor(i);
    s.loopStop = s.length;
    return p;
}

QStringList scenes() { return makers().keys(); }

DrawingPtr picture(const QString& file, const QString& id, const QString& name)
{
    QSvgRenderer r(kRoot + file);
    if (!r.isValid() || !r.elementExists(id)) {
        qWarning("no picture %s in %s", qPrintable(id), qPrintable(file));
        return {};
    }
    QImage i(r.defaultSize(), QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    QPainter p(&i);
    p.setRenderHint(QPainter::Antialiasing);
    r.render(&p, id, r.boundsOnElement(id));
    p.end();
    return Drawing::cropped(name.isEmpty() ? id : name, i, {});
}

Part part(const QString& name, const QList<DrawingPtr>& drawings, const QPointF& pivot, const QPointF& to, double scale)
{
    Part p;
    p.id = newId();
    p.name = name;
    p.drawings = drawings;
    p.pivot = pivot;
    Pose q;
    q.pos = pivot * scale + to;
    q.sx = q.sy = scale;
    p.poses = {q};
    return p;
}

QStringList fileSets()
{
    return QDir(kRoot + "files").entryList(QDir::Dirs, QDir::Name);
}

QString folder(const QString& set)
{
    const QString root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/Practice Files";
    for (const QString& one : set.isEmpty() ? fileSets() : QStringList{set}) {
        const QString to = root + "/" + one;
        if (!QDir().mkpath(to))
            return {};
        for (const QFileInfo& i : QDir(kRoot + "files/" + one).entryInfoList(QDir::Files)) {
            QByteArray data;
            QString file = to + "/" + i.fileName();
            if (i.suffix() == "svg") {
                file = to + "/" + i.completeBaseName() + ".png";
                QSvgRenderer r(i.filePath());
                QImage img(r.defaultSize() * 2, QImage::Format_ARGB32_Premultiplied);
                img.fill(Qt::transparent);
                QPainter p(&img);
                r.render(&p);
                p.end();
                QBuffer b(&data);
                img.save(&b, "PNG");
            } else if (QFile f(i.filePath()); f.open(QIODevice::ReadOnly)) {
                data = f.readAll();
            }
            if (QFile old(file); old.open(QIODevice::ReadOnly) && old.readAll() == data)
                continue;
            if (data.isEmpty() || !SafeFile::write(file, data))
                return {};
        }
    }
    return set.isEmpty() ? root : root + "/" + set;
}

bool isDone(const QString& id) { return QSettings().value("lessons/done").toStringList().contains(id); }

void setDone(const QString& id)
{
    QSettings s;
    QStringList l = s.value("lessons/done").toStringList();
    if (!l.contains(id))
        s.setValue("lessons/done", l << id);
}

} // namespace Lessons

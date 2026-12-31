#include "ProjectFile.h"

#include "SafeFile.h"
#include "Zip.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>

namespace Asp::ProjectFile {
namespace {
bool fail(QString* error, const QString& why)
{
    if (error)
        *error = why;
    return false;
}
QJsonArray xy(const QPointF& p) { return {p.x(), p.y()}; }
QPointF xy(const QJsonValue& v)
{
    const QJsonArray a = v.toArray();
    return {a.at(0).toDouble(), a.at(1).toDouble()};
}
QJsonArray points(const QList<QPointF>& l)
{
    QJsonArray a;
    for (const QPointF& p : l)
        a.append(xy(p));
    return a;
}
QList<QPointF> points(const QJsonValue& v)
{
    QList<QPointF> l;
    for (const QJsonValue& p : v.toArray())
        l.append(xy(p));
    return l;
}
const char* const kMoves[] = {"hold", "even", "in", "out", "both"};
const char* const kBends[] = {"none", "grid", "pins", "bones"};
template<int N>
int which(const char* const (&names)[N], const QString& s)
{
    for (int i = 0; i < N; ++i)
        if (s == QLatin1String(names[i]))
            return i;
    return 0;
}
const char* kTooNew = "This project was made with a newer version of AnimationStationPlus. Please update the program to open it.";
} // namespace

QByteArray sceneToBytes(const Scene& s)
{
    Zip::Entries files;
    QHash<QString, bool> written;
    QJsonArray parts;
    for (const Part& p : s.parts) {
        QJsonArray drawings, poses;
        for (const DrawingPtr& d : p.drawings) {
            drawings.append(QJsonObject{{"id", d->id}, {"name", d->name}, {"at", QJsonArray{d->at.x(), d->at.y()}}});
            if (!written.value(d->id)) {
                written[d->id] = true;
                files.append({"drawings/" + d->id + ".png", d->png()});
            }
        }
        for (const Pose& q : p.poses) {
            QJsonObject o{{"frame", q.frame}, {"pos", xy(q.pos)}, {"angle", q.angle}, {"scale", xy(QPointF(q.sx, q.sy))},
                          {"slant", q.slant}, {"opacity", q.opacity}, {"drawing", q.drawing}};
            if (q.order)
                o["order"] = q.order;
            if (q.move != Pose::Hold)
                o["move"] = kMoves[q.move];
            if (q.pin != Pose::Free)
                o["pin"] = q.pin == Pose::PinHere ? "here" : "on";
            if (!q.bend.isEmpty())
                o["bend"] = points(q.bend);
            poses.append(o);
        }
        QJsonObject part{{"id", p.id}, {"name", p.name}, {"parent", p.parent}, {"color", p.color.name()}, {"pivot", xy(p.pivot)},
                                 {"distance", p.distance}, {"hidden", p.hidden}, {"locked", p.locked}, {"onion", p.onion}, {"first", p.first},
                                 {"last", p.last}, {"drawings", drawings}, {"poses", poses}};
        if (!p.parent.isEmpty())
            part["anchor"] = xy(p.anchor);
        if (!p.pivotSet)
            part["pivotSet"] = false;
        if (p.loopTo)
            part["loop"] = QJsonObject{{"from", p.loopFrom}, {"to", p.loopTo}, {"all", p.loopAll}};
        if (p.bend.kind != Bend::None) {
            QJsonArray parents;
            for (int i : p.bend.parents)
                parents.append(i);
            part["bend"] = QJsonObject{{"kind", kBends[p.bend.kind]}, {"cols", p.bend.cols}, {"rows", p.bend.rows}, {"stiff", p.bend.stiff},
                                       {"points", points(p.bend.points)}, {"parents", parents}};
        }
        parts.append(part);
    }
    const QJsonObject root{{"format", kFormat}, {"id", s.id}, {"name", s.name}, {"length", s.length}, {"loopStart", s.loopStart},
                           {"loopStop", s.loopStop}, {"background", s.background.name()}, {"parts", parts}};
    files.prepend({"scene.json", QJsonDocument(root).toJson()});
    return Zip::pack(files);
}

bool sceneFromBytes(const QByteArray& data, Scene* s, QString* error)
{
    Zip::Entries files;
    if (!Zip::unpack(data, &files, error))
        return false;
    QHash<QString, QByteArray> by;
    for (const auto& f : files)
        by.insert(f.first, f.second);
    const QJsonObject root = QJsonDocument::fromJson(by.value("scene.json")).object();
    if (root.isEmpty())
        return fail(error, "The scene's description is missing.");
    if (root["format"].toInt() > kFormat)
        return fail(error, kTooNew);
    s->id = root["id"].toString();
    s->name = root["name"].toString();
    s->length = std::clamp(root["length"].toInt(24), 1, 100000);
    s->loopStop = std::clamp(root["loopStop"].toInt(s->length), 1, s->length);
    s->loopStart = std::clamp(root["loopStart"].toInt(1), 1, s->loopStop);
    s->background = QColor(root["background"].toString("#ffffff"));
    QHash<QString, DrawingPtr> drawings;
    for (const QJsonValue& v : root["parts"].toArray()) {
        const QJsonObject o = v.toObject();
        Part p;
        p.id = o["id"].toString();
        p.name = o["name"].toString();
        p.parent = o["parent"].toString();
        p.color = QColor(o["color"].toString("#888888"));
        p.pivot = xy(o["pivot"]);
        p.distance = o["distance"].toDouble();
        p.hidden = o["hidden"].toBool();
        p.locked = o["locked"].toBool();
        p.onion = o["onion"].toBool(true);
        p.first = std::max(1, o["first"].toInt(1));
        p.last = std::max(0, o["last"].toInt());
        for (const QJsonValue& dv : o["drawings"].toArray()) {
            const QString id = dv.toObject()["id"].toString();
            DrawingPtr& d = drawings[id];
            if (!d)
                d = Drawing::fromPng(dv.toObject()["name"].toString(), by.value("drawings/" + id + ".png"), id, xy(dv.toObject()["at"]).toPoint());
            if (!d)
                return fail(error, QString("The picture of \"%1\" can't be read.").arg(p.name));
            p.drawings.append(d);
        }
        p.anchor = xy(o["anchor"]);
        p.pivotSet = o["pivotSet"].toBool(true);
        const QJsonObject loop = o["loop"].toObject();
        p.loopTo = std::max(0, loop["to"].toInt());
        p.loopFrom = p.loopTo ? std::clamp(loop["from"].toInt(1), 1, p.loopTo) : 0;
        p.loopAll = loop["all"].toBool();
        const QJsonObject bend = o["bend"].toObject();
        Bend& b = p.bend;
        b.kind = Bend::Kind(which(kBends, bend["kind"].toString()));
        b.cols = bend["cols"].toInt();
        b.rows = bend["rows"].toInt();
        b.stiff = std::clamp(bend["stiff"].toDouble(1.6), 0.5, 10.0);
        b.points = points(bend["points"]);
        for (const QJsonValue& v : bend["parents"].toArray())
            b.parents.append(v.toInt(-1));
        bool sound = b.kind != Bend::Grid || (b.cols >= 2 && b.rows >= 2 && b.points.size() == qsizetype(b.cols) * b.rows);
        if (b.kind == Bend::Bones) {
            sound = b.parents.size() == b.points.size();
            for (int i = 0; sound && i < b.parents.size(); ++i)
                sound = i == 0 ? b.parents[i] == -1 : b.parents[i] >= 0 && b.parents[i] < i;
        }
        if (!sound)
            b = {};
        for (const QJsonValue& pv : o["poses"].toArray()) {
            const QJsonObject q = pv.toObject();
            Pose pose;
            pose.frame = std::max(1, q["frame"].toInt(1));
            pose.pos = xy(q["pos"]);
            pose.angle = q["angle"].toDouble();
            const QPointF k = xy(q["scale"]);
            pose.sx = k.x();
            pose.sy = k.y();
            pose.slant = q["slant"].toDouble();
            pose.opacity = q["opacity"].toDouble(1);
            pose.drawing = q["drawing"].toInt();
            pose.order = q["order"].toInt();
            pose.move = Pose::Move(which(kMoves, q["move"].toString()));
            pose.pin = q["pin"].toString() == "here" ? Pose::PinHere : q["pin"].toString() == "on" ? Pose::PinGoesOn : Pose::Free;
            pose.bend = points(q["bend"]);
            p.poses.append(pose);
        }
        std::stable_sort(p.poses.begin(), p.poses.end(), [](const Pose& a, const Pose& b) { return a.frame < b.frame; });
        if (p.poses.isEmpty())
            p.poses.append(Pose{});
        s->parts.append(p);
    }
    return true;
}

bool save(const Project& p, const QString& file, QString* error)
{
    const QDir dir = QFileInfo(file).absoluteDir();
    if (!dir.exists() || !dir.mkpath("scenes"))
        return fail(error, "The project's folder can't be written.");
    QJsonArray scenes;
    for (const Scene& s : p.scenes) {
        // Scenes first: the list never names one that isn't there yet.
        const QByteArray bytes = sceneToBytes(s);
        if (bytes.size() > qint64(4000) * 1000 * 1000)
            return fail(error, QString("\"%1\" is too large: one scene can hold up to 4 GB of pictures.").arg(s.name));
        if (!SafeFile::write(dir.filePath("scenes/" + s.id + ".aspscene"), bytes, error))
            return false;
        scenes.append(QJsonObject{{"id", s.id}, {"name", s.name}});
    }
    QJsonArray colors;
    for (const QColor& c : p.colors)
        colors.append(c.name());
    const QJsonObject production{{"name", p.name}, {"width", p.size.width()}, {"height", p.size.height()},
                                 {"rate", QJsonArray{p.rate.num, p.rate.den}}, {"scenes", scenes}, {"colors", colors}};
    const QJsonObject root{{"program", "AnimationStationPlus"}, {"format", kFormat}, {"productions", QJsonArray{production}}, {"library", QJsonArray{}}};
    return SafeFile::write(file, QJsonDocument(root).toJson(), error);
}

bool load(const QString& file, Project* out, QString* error)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return fail(error, f.errorString());
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root["program"].toString() != "AnimationStationPlus")
        return fail(error, "This is not an AnimationStationPlus project, or it is damaged.");
    if (root["format"].toInt() > kFormat)
        return fail(error, kTooNew);
    const QJsonObject o = root["productions"].toArray().at(0).toObject();
    Project p;
    p.name = QFileInfo(file).completeBaseName();
    p.size = QSize(std::clamp(o["width"].toInt(800), 1, 16384), std::clamp(o["height"].toInt(600), 1, 16384));
    const QJsonArray r = o["rate"].toArray();
    p.rate = {std::max(1, r.at(0).toInt(12)), std::max(1, r.at(1).toInt(1))};
    if (!(p.rate.fps() >= 1 && p.rate.fps() <= 120))
        p.rate = {12, 1};
    for (const QJsonValue& v : o["colors"].toArray())
        if (const QColor c(v.toString()); c.isValid())
            p.colors.append(c);
    const QDir dir = QFileInfo(file).absoluteDir();
    for (const QJsonValue& v : o["scenes"].toArray()) {
        const QString id = v.toObject()["id"].toString(), name = v.toObject()["name"].toString();
        QFile sf(dir.filePath("scenes/" + QFileInfo(id).fileName() + ".aspscene"));
        if (!sf.open(QIODevice::ReadOnly))
            return fail(error, QString("The file of \"%1\" is missing from the project's folder. When you copy a project, take its whole folder along.").arg(name));
        Scene s;
        QString why;
        if (!sceneFromBytes(sf.readAll(), &s, &why))
            return fail(error, name + ": " + why);
        s.id = id;
        p.scenes.append(s);
    }
    if (p.scenes.isEmpty())
        return fail(error, "The project has no scenes.");
    *out = p;
    return true;
}

} // namespace Asp::ProjectFile

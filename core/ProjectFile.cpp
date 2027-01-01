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
const char* const kShapes[] = {"auto", "round", "flat", "sky"};
const char* const kTracks[] = {"music", "voice", "effect"};
const char* const kHelpers[] = {"blink", "breathe", "swing", "walk"};
const char* const kRepeats[] = {"once", "again", "mirrored"};
const char* const kStyles[] = {"normal", "sneak", "march", "tired", "run"};

QJsonArray numbers(const QList<int>& l)
{
    QJsonArray a;
    for (int i : l)
        a.append(i);
    return a;
}

QJsonObject toJson(const Change& c)
{
    QJsonObject o{{"pos", xy(c.pos)}, {"angle", c.angle}, {"scale", xy(QPointF(c.sx, c.sy))}, {"slant", c.slant}, {"opacity", c.opacity}, {"order", c.order}};
    if (c.drawing >= 0) {
        o["from"] = c.from;
        o["drawing"] = c.drawing;
    }
    if (!c.bend.isEmpty())
        o["bend"] = points(c.bend);
    return o;
}
Change change(const QJsonObject& o)
{
    Change c;
    c.pos = xy(o["pos"]);
    c.angle = o["angle"].toDouble();
    c.sx = xy(o["scale"]).x();
    c.sy = xy(o["scale"]).y();
    c.slant = o["slant"].toDouble();
    c.opacity = o["opacity"].toDouble(1);
    c.order = o["order"].toInt();
    c.from = o["from"].toInt(-1);
    c.drawing = o["drawing"].toInt(-1);
    c.bend = points(o["bend"]);
    return c;
}

void writeExtras(const Scene& s, QJsonObject* root)
{
    QJsonArray sounds, controls, helpers;
    for (const SoundTrack& t : s.sounds) {
        QJsonArray clips;
        for (const Clip& c : t.clips) {
            QJsonArray cues;
            for (const Cue& q : c.cues)
                cues.append(QJsonArray{q.at, q.shape});
            clips.append(QJsonObject{{"id", c.id}, {"sound", c.sound->id}, {"name", c.sound->name}, {"ending", c.sound->suffix}, {"start", c.start}, {"skip", c.skip},
                                     {"length", c.length}, {"volume", c.volume}, {"fadeIn", c.fadeIn}, {"fadeOut", c.fadeOut}, {"mouth", cues}, {"span", c.span}});
        }
        sounds.append(QJsonObject{{"id", t.id}, {"name", t.name}, {"kind", kTracks[t.kind]}, {"muted", t.muted}, {"clips", clips}});
    }
    for (const Control& c : s.controls) {
        QJsonArray looks, keys;
        for (const Look& l : c.looks) {
            QJsonObject parts;
            for (auto it = l.parts.begin(); it != l.parts.end(); ++it)
                parts[it.key()] = toJson(it.value());
            looks.append(QJsonObject{{"name", l.name}, {"at", xy(l.at)}, {"parts", parts}});
        }
        for (const Control::Key& k : c.keys)
            keys.append(QJsonObject{{"frame", k.frame}, {"at", xy(k.at)}, {"move", kMoves[k.move]}});
        controls.append(QJsonObject{{"id", c.id}, {"part", c.root}, {"kind", c.kind == Control::Turn ? "turn" : "face"}, {"on", c.on}, {"looks", looks}, {"keys", keys}});
    }
    for (const Helper& h : s.helpers)
        helpers.append(QJsonObject{{"id", h.id}, {"part", h.root}, {"kind", kHelpers[h.kind]}, {"on", h.on}, {"first", h.first}, {"last", h.last}, {"every", h.every},
                                   {"amount", h.amount}, {"half", h.half}, {"closed", h.closed}, {"lasts", h.lasts}, {"style", kStyles[h.style]}, {"step", h.step}, {"arms", h.arms},
                                   {"right", h.toRight}, {"arrive", h.arrive}, {"inPlace", h.inPlace}, {"mirror", h.mirror}});
    for (auto [name, list] : {std::pair{"sounds", &sounds}, {"controls", &controls}, {"helpers", &helpers}})
        if (!list->isEmpty())
            (*root)[name] = *list;
    if (const SceneStyle& y = s.style; !(y == SceneStyle())) { // (also without a style: single parts can have one)
        QJsonObject o{{"id", y.id}, {"time", y.time}, {"shadow", y.shadow}, {"line", y.line}, {"color", y.color}, {"glow", y.glow}, {"texture", y.texture}, {"ground", y.ground}};
        if (y.ownLight)
            o["light"] = y.angle;
        (*root)["style"] = o;
    }
    if (!s.camera.keys.isEmpty() || !s.camera.deep) {
        QJsonArray keys;
        for (const Camera::Key& k : s.camera.keys)
            keys.append(QJsonObject{{"frame", k.frame}, {"pos", xy(k.pos)}, {"zoom", k.zoom}, {"angle", k.angle}, {"move", kMoves[k.move]}});
        (*root)["camera"] = QJsonObject{{"deep", s.camera.deep}, {"keys", keys}};
    }
    if (!s.outfits.isEmpty()) {
        (*root)["outfits"] = QJsonArray::fromStringList(s.outfits);
        (*root)["outfit"] = s.outfit;
    }
}

void readExtras(const QJsonObject& root, Scene* s, const QString& folder, QStringList* notes)
{
    QHash<QString, SoundPtr> known;
    for (const QJsonValue& v : root["sounds"].toArray()) {
        const QJsonObject o = v.toObject();
        SoundTrack t{o["id"].toString(), o["name"].toString(), SoundTrack::Kind(which(kTracks, o["kind"].toString())), o["muted"].toBool(), {}};
        for (const QJsonValue& w : o["clips"].toArray()) {
            const QJsonObject q = w.toObject();
            Clip c;
            c.id = q["id"].toString();
            c.start = std::max(1, q["start"].toInt(1));
            c.skip = std::max(0.0, q["skip"].toDouble());
            c.length = std::max(0.0, q["length"].toDouble());
            c.volume = std::clamp(q["volume"].toDouble(1), 0.0, 4.0);
            c.fadeIn = std::max(0.0, q["fadeIn"].toDouble());
            c.fadeOut = std::max(0.0, q["fadeOut"].toDouble());
            c.span = q["span"].toInt();
            for (const QJsonValue& m : q["mouth"].toArray())
                c.cues.append({m.toArray().at(0).toDouble(), m.toArray().at(1).toInt()});
            const QString id = QFileInfo(q["sound"].toString()).fileName(), name = q["name"].toString(), ending = QFileInfo("x." + q["ending"].toString()).suffix();
            SoundPtr& p = known[id];
            if (!p) {
                QString why;
                const QString file = folder + "/" + id + "." + ending;
                p = QFileInfo::exists(file) ? Sound::fromFile(file, &why, id, name) : nullptr;
                if (!p) { // the rest of the project opens all the same
                    p = Sound::missing(id, name, ending);
                    if (notes)
                        notes->append(QString("The sound \"%1\" is missing from the project's folder or can't be read, so it stays silent.").arg(name));
                }
            }
            c.sound = p;
            t.clips.append(c);
        }
        std::stable_sort(t.clips.begin(), t.clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
        s->sounds.append(t);
    }
    const QJsonObject camera = root["camera"].toObject();
    s->camera.deep = camera["deep"].toBool(true);
    for (const QJsonValue& v : camera["keys"].toArray()) {
        const QJsonObject o = v.toObject();
        s->camera.keys.append({std::max(1, o["frame"].toInt(1)), xy(o["pos"]), std::clamp(o["zoom"].toDouble(1), 0.05, 50.0), o["angle"].toDouble(), Pose::Move(which(kMoves, o["move"].toString()))});
    }
    std::stable_sort(s->camera.keys.begin(), s->camera.keys.end(), [](const Camera::Key& a, const Camera::Key& b) { return a.frame < b.frame; });
    for (const QJsonValue& v : root["controls"].toArray()) {
        const QJsonObject o = v.toObject();
        Control c;
        c.id = o["id"].toString();
        c.root = o["part"].toString();
        c.kind = o["kind"] == "turn" ? Control::Turn : Control::Face;
        c.on = o["on"].toBool(true);
        for (const QJsonValue& w : o["looks"].toArray()) {
            Look l{w.toObject()["name"].toString(), xy(w.toObject()["at"]), {}};
            const QJsonObject parts = w.toObject()["parts"].toObject();
            for (auto it = parts.begin(); it != parts.end(); ++it)
                l.parts.insert(it.key(), change(it.value().toObject()));
            c.looks.append(l);
        }
        for (const QJsonValue& w : o["keys"].toArray())
            c.keys.append({std::max(1, w.toObject()["frame"].toInt(1)), xy(w.toObject()["at"]), Pose::Move(which(kMoves, w.toObject()["move"].toString()))});
        std::stable_sort(c.keys.begin(), c.keys.end(), [](const Control::Key& a, const Control::Key& b) { return a.frame < b.frame; });
        s->controls.append(c);
    }
    for (const QJsonValue& v : root["helpers"].toArray()) {
        const QJsonObject o = v.toObject();
        Helper h;
        h.id = o["id"].toString();
        h.root = o["part"].toString();
        h.kind = Helper::Kind(which(kHelpers, o["kind"].toString()));
        h.on = o["on"].toBool(true);
        h.first = std::max(1, o["first"].toInt(1));
        h.last = std::max(0, o["last"].toInt());
        h.every = std::clamp(o["every"].toDouble(48), 1.0, 100000.0);
        h.amount = std::clamp(o["amount"].toDouble(1), 0.0, 10.0);
        h.half = o["half"].toInt(-1);
        h.closed = o["closed"].toInt(-1);
        h.lasts = std::clamp(o["lasts"].toInt(4), 1, 1000);
        h.style = Helper::Style(which(kStyles, o["style"].toString()));
        h.step = std::clamp(o["step"].toDouble(120), 0.0, 1e5);
        h.arms = std::clamp(o["arms"].toDouble(25), 0.0, 180.0);
        h.toRight = o["right"].toBool(true);
        h.arrive = o["arrive"].toBool(true);
        h.inPlace = o["inPlace"].toBool();
        h.mirror = o["mirror"].toBool();
        s->helpers.append(h);
    }
    s->style = {};
    if (const QJsonObject o = root["style"].toObject(); !o.isEmpty()) {
        SceneStyle& y = s->style;
        y.id = o["id"].toString();
        y.time = o["time"].toString("day");
        y.ownLight = o.contains("light");
        y.angle = o["light"].toDouble(y.angle);
        for (auto [name, to] : {std::pair{"shadow", &y.shadow}, {"line", &y.line}, {"color", &y.color}, {"glow", &y.glow}, {"texture", &y.texture}})
            *to = std::clamp(o[name].toDouble(1), 0.0, 2.0);
        y.ground = o["ground"].toBool(true);
    }
    for (const QJsonValue& v : root["outfits"].toArray())
        s->outfits.append(v.toString());
    s->outfit = root["outfit"].toString();
}

const char* kTooNew = "This project was made with a newer version of AnimationStationPlus. Please update the program to open it.";
} // namespace

QByteArray sceneToBytes(const Scene& s)
{
    Zip::Entries files;
    QHash<QString, bool> written;
    QJsonArray parts;
    for (const Part& p : s.parts) {
        QJsonArray poses;
        auto list = [&](const QList<DrawingPtr>& l) {
            QJsonArray a;
            for (const DrawingPtr& d : l) {
                a.append(QJsonObject{{"id", d->id}, {"name", d->name}, {"at", QJsonArray{d->at.x(), d->at.y()}}});
                if (!written.value(d->id)) {
                    written[d->id] = true;
                    files.append({"drawings/" + d->id + ".png", d->png()});
                }
            }
            return a;
        };
        const QJsonArray drawings = list(p.drawings);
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
        if (p.kind != Part::Picture)
            part["kind"] = p.kind == Part::Bone ? "bone" : "base";
        if (p.shape != Part::ShapeAuto)
            part["shape"] = kShapes[p.shape];
        if (!p.style.isEmpty())
            part["style"] = p.style;
        if (p.shade != 0)
            part["shade"] = p.shade;
        if (p.kind == Part::Bone)
            part["tip"] = xy(p.tip);
        if (p.limited)
            part["limits"] = QJsonArray{p.least, p.most};
        if (p.fixed)
            part["fixed"] = true;
        if (p.pulls)
            part["pulls"] = p.pulls;
        if (p.rested)
            part["rest"] = QJsonObject{{"pos", xy(p.rest.pos)}, {"angle", p.rest.angle}, {"scale", xy(QPointF(p.rest.sx, p.rest.sy))}, {"slant", p.rest.slant},
                                       {"opacity", p.rest.opacity}, {"drawing", p.rest.drawing}, {"order", p.rest.order}, {"bend", points(p.rest.bend)}};
        if (p.repeat != Part::Once)
            part["repeat"] = kRepeats[p.repeat];
        if (p.drift != QPointF())
            part["drift"] = xy(p.drift);
        if (!p.parent.isEmpty())
            part["anchor"] = xy(p.anchor);
        if (!p.pivotSet)
            part["pivotSet"] = false;
        if (!p.role.isEmpty())
            part["role"] = p.role;
        if (!p.mouth.isEmpty())
            part["mouth"] = numbers(p.mouth);
        if (!p.voice.isEmpty())
            part["voice"] = p.voice;
        if (!p.wardrobe.isEmpty()) {
            QJsonObject w;
            for (auto it = p.wardrobe.begin(); it != p.wardrobe.end(); ++it)
                w[it.key()] = list(it.value());
            part["wardrobe"] = w;
        }
        if (p.loopTo)
            part["loop"] = QJsonObject{{"from", p.loopFrom}, {"to", p.loopTo}, {"all", p.loopAll}};
        if (p.bend.kind != Bend::None) {
            QJsonArray parents;
            for (int i : p.bend.parents)
                parents.append(i);
            part["bend"] = QJsonObject{{"kind", kBends[p.bend.kind]}, {"cols", p.bend.cols}, {"rows", p.bend.rows}, {"stiff", p.bend.stiff},
                                       {"points", points(p.bend.points)}, {"parents", parents}};
            QJsonObject more = part["bend"].toObject();
            if (!p.bend.around.isEmpty()) {
                QJsonArray around;
                for (const Envelope& e : p.bend.around)
                    around.append(QJsonArray{e.left[0], e.left[1], e.right[0], e.right[1], e.only});
                more["around"] = around;
            }
            if (p.bend.skin()) {
                QJsonArray zero;
                for (double z : p.bend.zero)
                    zero.append(z);
                more["drivers"] = QJsonArray::fromStringList(p.bend.drivers);
                more["zero"] = zero;
            }
            part["bend"] = more;
        }
        parts.append(part);
    }
    QJsonObject root{{"format", kFormat}, {"id", s.id}, {"name", s.name}, {"length", s.length}, {"loopStart", s.loopStart},
                           {"loopStop", s.loopStop}, {"background", s.background.name()}, {"parts", parts}};
    writeExtras(s, &root);
    files.prepend({"scene.json", QJsonDocument(root).toJson()});
    return Zip::pack(files);
}

bool sceneFromBytes(const QByteArray& data, Scene* s, QString* error, const QString& soundFolder, QStringList* notes)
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
        p.distance = std::clamp(o["distance"].toDouble(), -1e9, 1e9);
        p.repeat = Part::Repeat(which(kRepeats, o["repeat"].toString()));
        p.drift = o.contains("drift") ? xy(o["drift"]) : QPointF();
        p.kind = o["kind"] == "bone" ? Part::Bone : o["kind"] == "base" ? Part::Base : Part::Picture;
        p.tip = xy(o["tip"]);
        p.shape = Part::Shape(which(kShapes, o["shape"].toString()));
        p.style = o["style"].toString();
        p.shade = std::clamp(o["shade"].toDouble(), -1.0, 1.0);
        if (const QJsonArray l = o["limits"].toArray(); l.size() == 2) {
            p.limited = true;
            p.least = std::clamp(l[0].toDouble(), -180.0, 180.0);
            p.most = std::clamp(l[1].toDouble(), p.least, 180.0);
        }
        p.fixed = o["fixed"].toBool();
        p.pulls = std::clamp(o["pulls"].toInt(), -1, 100);
        if (const QJsonObject q = o["rest"].toObject(); !q.isEmpty()) {
            p.rested = true;
            p.rest.pos = xy(q["pos"]);
            p.rest.angle = q["angle"].toDouble();
            p.rest.sx = xy(q["scale"]).x();
            p.rest.sy = xy(q["scale"]).y();
            p.rest.slant = q["slant"].toDouble();
            p.rest.opacity = q["opacity"].toDouble(1);
            p.rest.drawing = q["drawing"].toInt();
            p.rest.order = q["order"].toInt();
            p.rest.bend = points(q["bend"]);
        }
        p.hidden = o["hidden"].toBool();
        p.locked = o["locked"].toBool();
        p.onion = o["onion"].toBool(true);
        p.first = std::max(1, o["first"].toInt(1));
        p.last = std::max(0, o["last"].toInt());
        auto list = [&](const QJsonArray& a, QList<DrawingPtr>* l) {
            for (const QJsonValue& dv : a) {
                const QString id = dv.toObject()["id"].toString();
                DrawingPtr& d = drawings[id];
                if (!d)
                    d = Drawing::fromPng(dv.toObject()["name"].toString(), by.value("drawings/" + id + ".png"), id, xy(dv.toObject()["at"]).toPoint());
                if (!d)
                    return false;
                l->append(d);
            }
            return true;
        };
        bool whole = list(o["drawings"].toArray(), &p.drawings);
        const QJsonObject wardrobe = o["wardrobe"].toObject();
        for (auto it = wardrobe.begin(); it != wardrobe.end(); ++it)
            whole = whole && list(it.value().toArray(), &p.wardrobe[it.key()]);
        if (!whole)
            return fail(error, QString("The picture of \"%1\" can't be read.").arg(p.name));
        p.role = o["role"].toString();
        p.voice = o["voice"].toString();
        for (const QJsonValue& m : o["mouth"].toArray())
            p.mouth.append(m.toInt(-1) < p.drawings.size() ? m.toInt(-1) : -1);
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
        if (const QJsonArray around = bend["around"].toArray(); b.kind == Bend::Bones && around.size() == b.points.size())
            for (const QJsonValue& v : around) {
                const QJsonArray a = v.toArray();
                Envelope e;
                e.left[0] = std::max(0.0, a.at(0).toDouble());
                e.left[1] = std::max(0.0, a.at(1).toDouble());
                e.right[0] = std::max(0.0, a.at(2).toDouble());
                e.right[1] = std::max(0.0, a.at(3).toDouble());
                e.only = a.at(4).toBool();
                b.around.append(e);
            }
        if (const QJsonArray drivers = bend["drivers"].toArray(), zero = bend["zero"].toArray(); b.kind == Bend::Bones && drivers.size() == b.points.size() && zero.size() == drivers.size())
            for (int i = 0; i < drivers.size(); ++i) {
                b.drivers.append(drivers[i].toString());
                b.zero.append(zero[i].toDouble());
            }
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
    readExtras(root, s, soundFolder, notes);
    return true;
}

bool save(const Project& p, const QString& file, QString* error, const QString& sounds)
{
    const QDir dir = QFileInfo(file).absoluteDir();
    if (!dir.exists() || !dir.mkpath("scenes"))
        return fail(error, "The project's folder can't be written.");
    QJsonArray scenes;
    for (const Scene& s : p.scenes)
        for (const SoundTrack& t : s.sounds)
            for (const Clip& c : t.clips) { // (a sound never changes: once it is there, it is right)
                const QString to = dir.filePath(sounds + "/" + c.sound->id + "." + c.sound->suffix);
                if (c.sound->file.isEmpty() || QFileInfo(to).size() == c.sound->file.size())
                    continue;
                if (!dir.mkpath(sounds) || !SafeFile::write(to, c.sound->file, error))
                    return false;
            }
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
    const QJsonObject root{{"program", "AnimationStationPlus"}, {"format", kFormat}, {"sounds", sounds}, {"productions", QJsonArray{production}}, {"library", QJsonArray{}}};
    return SafeFile::write(file, QJsonDocument(root).toJson(), error);
}

bool load(const QString& file, Project* out, QString* error, QStringList* notes)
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
    const QString sounds = dir.filePath(root["sounds"].toString() == "../sounds" ? "../sounds" : "sounds"); // (nowhere else)
    for (const QJsonValue& v : o["scenes"].toArray()) {
        const QString id = v.toObject()["id"].toString(), name = v.toObject()["name"].toString();
        QFile sf(dir.filePath("scenes/" + QFileInfo(id).fileName() + ".aspscene"));
        if (!sf.open(QIODevice::ReadOnly))
            return fail(error, QString("The file of \"%1\" is missing from the project's folder. When you copy a project, take its whole folder along.").arg(name));
        Scene s;
        QString why;
        if (!sceneFromBytes(sf.readAll(), &s, &why, sounds, notes))
            return fail(error, name + ": " + why);
        s.id = id;
        s.camera.middle = QPointF(p.size.width(), p.size.height()) / 2;
        p.scenes.append(s);
    }
    if (p.scenes.isEmpty())
        return fail(error, "The project has no scenes.");
    *out = p;
    return true;
}

} // namespace Asp::ProjectFile

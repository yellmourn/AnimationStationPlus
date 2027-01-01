// Reading 3D models: glTF and VRM by ourselves, FBX and OBJ with ufbx.

#include "Solid.h"
#include "Zip.h"

#include "ufbx.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Asp {
namespace {

using Beside = std::function<QByteArray(const QString&)>;
constexpr qsizetype kMost = 4000000; // corners or triangles: more than any character has, and it still fits in memory

bool fail(QString* error, const QString& why)
{
    if (error)
        *error = why;
    return false;
}

QImage texture(const QByteArray& data)
{
    QImage img;
    if (!img.loadFromData(data))
        return {};
    if (std::max(img.width(), img.height()) > 2048)
        img = img.scaled(2048, 2048, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return img.convertToFormat(QImage::Format_ARGB32);
}

bool seeThrough(const QImage& t) // a real share of half see-through places, not only soft edges
{
    if (t.isNull())
        return false;
    qint64 some = 0, all = 0;
    for (int y = 0; y < t.height(); y += 3) {
        const QRgb* l = reinterpret_cast<const QRgb*>(t.constScanLine(y));
        for (int x = 0; x < t.width(); x += 3, ++all)
            some += qAlpha(l[x]) > 20 && qAlpha(l[x]) < 200;
    }
    return some * 25 > all;
}

void corner(Solid* s, const QVector3D& p, const QVector3D& n, const QVector2D& uv, const std::array<quint16, 4>& h, const std::array<float, 4>& w)
{
    s->corners.append(p);
    s->normals.append(n);
    s->places.append(uv);
    s->holds.append(h);
    s->shares.append(w);
}

void evenNormals(Solid* s, qsizetype firstTriangle, qsizetype firstCorner) // for a mesh that has none
{
    for (qsizetype t = firstTriangle; t < s->materialOf.size(); ++t) {
        const int a = s->triangles[3 * t], b = s->triangles[3 * t + 1], c = s->triangles[3 * t + 2];
        const QVector3D n = QVector3D::crossProduct(s->corners[b] - s->corners[a], s->corners[c] - s->corners[a]);
        for (int i : {a, b, c})
            s->normals[i] += n;
    }
    for (qsizetype i = firstCorner; i < s->normals.size(); ++i)
        s->normals[i].normalize();
}

// ------------------------------------------------------------------------------------------------------------- glTF, VRM

struct Gltf {
    QJsonObject root;
    QList<QByteArray> buffers;

    QJsonObject item(const char* list, int i) const { return root[QLatin1String(list)].toArray().at(i).toObject(); }
    QByteArray view(int i) const
    {
        const QJsonObject v = item("bufferViews", i);
        const qint64 at = v["byteOffset"].toInteger(), size = v["byteLength"].toInteger();
        const QByteArray b = buffers.value(v["buffer"].toInt(-1));
        return at < 0 || size < 0 || at > b.size() || size > b.size() - at ? QByteArray() : b.mid(at, size);
    }
    static int parts(const QString& type)
    {
        return type == "SCALAR" ? 1 : type == "VEC2" ? 2 : type == "VEC3" ? 3 : type == "VEC4" || type == "MAT2" ? 4 : type == "MAT3" ? 9 : type == "MAT4" ? 16 : 0;
    }
    static int size(int kind) { return kind == 5120 || kind == 5121 ? 1 : kind == 5122 || kind == 5123 ? 2 : kind == 5125 || kind == 5126 ? 4 : 0; }
    static double one(const char* p, int kind, bool whole)
    {
        switch (kind) {
        case 5120: return whole ? std::max(qint8(*p) / 127.0, -1.0) : qint8(*p);
        case 5121: return whole ? quint8(*p) / 255.0 : quint8(*p);
        case 5122: { const auto v = qFromLittleEndian<qint16>(p); return whole ? std::max(v / 32767.0, -1.0) : v; }
        case 5123: { const auto v = qFromLittleEndian<quint16>(p); return whole ? v / 65535.0 : v; }
        case 5125: return qFromLittleEndian<quint32>(p);
        case 5126: return qFromLittleEndian<float>(p);
        default: return 0;
        }
    }
    bool fill(QList<double>* out, int buffer, qint64 offset, int kind, bool whole, int n, qint64 count, int step) const
    {
        const QByteArray b = view(buffer);
        const int each = size(kind);
        if (!step)
            step = each * n;
        if (!each || offset < 0 || step < 0 || count < 0 || (count > 0 && offset + (count - 1) * step + qint64(each) * n > b.size()))
            return false;
        for (qint64 i = 0; i < count; ++i)
            for (int k = 0; k < n; ++k)
                (*out)[i * n + k] = one(b.constData() + offset + i * step + k * each, kind, whole);
        return true;
    }
    // n = how many numbers each item has
    QList<double> read(int accessor, int n) const
    {
        if (accessor < 0)
            return {};
        const QJsonObject a = item("accessors", accessor);
        const qint64 count = a["count"].toInteger();
        if (parts(a["type"].toString()) != n || count <= 0 || count > kMost)
            return {};
        QList<double> out(count * n, 0.0);
        const int kind = a["componentType"].toInt();
        const bool whole = a["normalized"].toBool();
        if (a.contains("bufferView") && !fill(&out, a["bufferView"].toInt(), a["byteOffset"].toInteger(), kind, whole, n, count, item("bufferViews", a["bufferView"].toInt())["byteStride"].toInt()))
            return {};
        if (const QJsonObject s = a["sparse"].toObject(); !s.isEmpty()) { // only some of them differ
            const qint64 some = s["count"].toInteger();
            const QJsonObject where = s["indices"].toObject(), what = s["values"].toObject();
            if (some < 0 || some > count)
                return {};
            QList<double> at(some, 0.0), v(some * n, 0.0);
            if (!fill(&at, where["bufferView"].toInt(), where["byteOffset"].toInteger(), where["componentType"].toInt(), false, 1, some, 0)
                || !fill(&v, what["bufferView"].toInt(), what["byteOffset"].toInteger(), kind, whole, n, some, 0))
                return {};
            for (qint64 i = 0; i < some; ++i)
                if (at[i] < count)
                    std::copy_n(v.begin() + i * n, n, out.begin() + qint64(at[i]) * n);
        }
        return out;
    }
};

const QHash<QString, QString>& bodyNames() // as VRM calls them
{
    static const QHash<QString, QString> names{{"head", "Head"}, {"neck", "Neck"}, {"leftEye", "Left eye"}, {"rightEye", "Right eye"}, {"jaw", "Jaw"}, {"upperChest", "Upper chest"}, {"chest", "Chest"},
                                               {"spine", "Spine"}, {"hips", "Hips"}, {"leftShoulder", "Left shoulder"}, {"leftUpperArm", "Left arm"}, {"leftLowerArm", "Left forearm"}, {"leftHand", "Left hand"},
                                               {"rightShoulder", "Right shoulder"}, {"rightUpperArm", "Right arm"}, {"rightLowerArm", "Right forearm"}, {"rightHand", "Right hand"},
                                               {"leftUpperLeg", "Left leg"}, {"leftLowerLeg", "Left lower leg"}, {"leftFoot", "Left foot"}, {"rightUpperLeg", "Right leg"}, {"rightLowerLeg", "Right lower leg"}, {"rightFoot", "Right foot"}};
    return names;
}

QMatrix4x4 placeOf(const QJsonObject& n)
{
    QMatrix4x4 m;
    if (const QJsonArray a = n["matrix"].toArray(); a.size() == 16) {
        for (int i = 0; i < 16; ++i)
            m(i % 4, i / 4) = float(a[i].toDouble());
        return m;
    }
    const QJsonArray t = n["translation"].toArray(), r = n["rotation"].toArray(), s = n["scale"].toArray();
    if (t.size() == 3)
        m.translate(float(t[0].toDouble()), float(t[1].toDouble()), float(t[2].toDouble()));
    if (r.size() == 4)
        m.rotate(QQuaternion(float(r[3].toDouble()), float(r[0].toDouble()), float(r[1].toDouble()), float(r[2].toDouble())));
    if (s.size() == 3)
        m.scale(float(s[0].toDouble()), float(s[1].toDouble()), float(s[2].toDouble()));
    return m;
}

bool readGltf(const QByteArray& data, const Beside& beside, Solid* s, QString* error)
{
    Gltf g;
    QByteArray json = data, bin;
    if (data.startsWith("glTF")) {
        if (data.size() < 20 || qFromLittleEndian<quint32>(data.constData() + 4) != 2)
            return fail(error, "This is an old kind of glTF file (version 1). Save it again with a newer program.");
        qint64 at = 12;
        json.clear();
        while (at + 8 <= data.size()) {
            const qint64 size = qFromLittleEndian<quint32>(data.constData() + at);
            const QByteArray kind = data.mid(at + 4, 4);
            if (size > data.size() - at - 8)
                return fail(error, "The file is not complete.");
            if (kind == "JSON" && json.isEmpty())
                json = data.mid(at + 8, size);
            else if (kind.startsWith("BIN") && bin.isEmpty())
                bin = data.mid(at + 8, size);
            at += 8 + ((size + 3) & ~qint64(3));
        }
    }
    g.root = QJsonDocument::fromJson(json.trimmed()).object();
    if (g.root["asset"].toObject().isEmpty())
        return fail(error, "This is not a 3D model the program knows, or it is damaged.");
    for (const QJsonValue& v : g.root["extensionsRequired"].toArray())
        if (const QString e = v.toString(); e == "KHR_draco_mesh_compression" || e == "EXT_meshopt_compression" || e == "KHR_texture_basisu")
            return fail(error, "This model was squeezed in a way the program can't read. Export it again without compression.");
    auto external = [&](const QString& uri) -> QByteArray {
        if (uri.startsWith("data:"))
            return QByteArray::fromBase64(uri.mid(uri.indexOf(',') + 1).toLatin1());
        return beside ? beside(QUrl::fromPercentEncoding(uri.toUtf8())) : QByteArray();
    };
    const QJsonArray buffers = g.root["buffers"].toArray();
    for (int i = 0; i < buffers.size(); ++i) {
        const QString uri = buffers[i].toObject()["uri"].toString();
        g.buffers.append(uri.isEmpty() ? bin : external(uri));
        if (g.buffers.last().isEmpty())
            return fail(error, QString("The file \"%1\" belongs to this model and is missing. Keep it in the same folder.").arg(uri));
    }

    // Joints = all nodes, each after the one it hangs on
    const QJsonArray nodes = g.root["nodes"].toArray();
    QList<int> parent(nodes.size(), -1), number(nodes.size(), -1), order;
    for (int i = 0; i < nodes.size(); ++i)
        for (const QJsonValue& c : nodes[i].toObject()["children"].toArray())
            if (const int k = c.toInt(-1); k >= 0 && k < nodes.size() && parent[k] < 0 && k != i)
                parent[k] = i;
    for (int i = 0; i < nodes.size(); ++i)
        if (parent[i] < 0)
            order.append(i);
    for (int at = 0; at < order.size(); ++at)
        for (int i = 0; i < nodes.size(); ++i)
            if (parent[i] == order[at])
                order.append(i);
    const QJsonObject more = g.root["extensions"].toObject(), vrm0 = more["VRM"].toObject(), vrm1 = more["VRMC_vrm"].toObject();
    QHash<int, QString> labels;
    for (const QJsonValue& v : vrm0["humanoid"].toObject()["humanBones"].toArray())
        labels.insert(v.toObject()["node"].toInt(-1), bodyNames().value(v.toObject()["bone"].toString()));
    const QJsonObject human = vrm1["humanoid"].toObject()["humanBones"].toObject();
    for (auto it = human.begin(); it != human.end(); ++it)
        labels.insert(it.value().toObject()["node"].toInt(-1), bodyNames().value(it.key()));
    QHash<QString, int> used;
    for (int i : std::as_const(order)) {
        const QJsonObject n = nodes[i].toObject();
        Solid::Joint j;
        j.name = n["name"].toString();
        if (j.name.isEmpty())
            j.name = QString("Joint %1").arg(i + 1);
        if (const int again = used[j.name]++; again)
            j.name += QString(" (%1)").arg(again + 1);
        j.label = labels.value(i);
        j.parent = parent[i] < 0 ? -1 : number[parent[i]];
        j.local = placeOf(n);
        if (j.parent < 0 && !vrm0.isEmpty()) { // (VRM 0 looks the other way)
            QMatrix4x4 back;
            back.rotate(180, 0, 1, 0);
            j.local = back * j.local;
        }
        number[i] = int(s->joints.size());
        s->joints.append(j);
    }

    // Materials
    QHash<int, QImage> images;
    auto picture = [&](int t) -> QImage {
        const int i = g.item("textures", t)["source"].toInt(-1);
        if (t < 0 || i < 0)
            return {};
        if (!images.contains(i)) {
            const QJsonObject o = g.item("images", i);
            images.insert(i, texture(o.contains("bufferView") ? g.view(o["bufferView"].toInt()) : external(o["uri"].toString())));
        }
        return images.value(i);
    };
    for (const QJsonValue& v : g.root["materials"].toArray()) {
        const QJsonObject o = v.toObject(), pbr = o["pbrMetallicRoughness"].toObject();
        Solid::Material m;
        m.name = o["name"].toString();
        if (const QJsonArray c = pbr["baseColorFactor"].toArray(); c.size() == 4) {
            auto seen = [](double x) { x = std::clamp(x, 0.0, 1.0); return x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1 / 2.4) - 0.055; }; // (the file counts light, not how it looks)
            m.color = QColor::fromRgbF(float(seen(c[0].toDouble())), float(seen(c[1].toDouble())), float(seen(c[2].toDouble())), float(std::clamp(c[3].toDouble(), 0.0, 1.0)));
        }
        if (const QJsonObject t = pbr["baseColorTexture"].toObject(); !t.isEmpty())
            m.texture = picture(t["index"].toInt(-1));
        m.clear = o["alphaMode"].toString() == "BLEND" && (m.color.alphaF() < 0.9f || seeThrough(m.texture));
        if (o["alphaMode"].toString("OPAQUE") == "OPAQUE" && !m.texture.isNull())
            m.texture = m.texture.convertToFormat(QImage::Format_RGB32).convertToFormat(QImage::Format_ARGB32);
        m.both = o["doubleSided"].toBool();
        s->materials.append(m);
    }
    const int plain = int(s->materials.size());
    s->materials.append({"Plain", QColor(200, 200, 205), {}, false, true});

    // Meshes, where the nodes put them
    QHash<QString, int> shiftAt; // "mesh/target" and "node/target" -> shift
    QHash<QString, int> faceAt;
    auto face = [&](const QString& name) -> Solid::Face& {
        if (!faceAt.contains(name)) {
            faceAt.insert(name, int(s->faces.size()));
            s->faces.append({name, {}});
        }
        return s->faces[faceAt[name]];
    };
    QHash<QString, QList<int>> byMesh, byNode;
    bool skipped = false;
    for (int ni = 0; ni < nodes.size(); ++ni) {
        const QJsonObject n = nodes[ni].toObject();
        if (!n.contains("mesh") || number[ni] < 0)
            continue;
        const int mi = n["mesh"].toInt();
        const QJsonObject mesh = g.item("meshes", mi);
        QList<int> hold; // joints of its skin
        if (n.contains("skin")) {
            const QJsonObject skin = g.item("skins", n["skin"].toInt());
            const QJsonArray joints = skin["joints"].toArray();
            const QList<double> inverse = g.read(skin["inverseBindMatrices"].toInt(-1), 16);
            for (int k = 0; k < joints.size(); ++k) {
                const int j = joints[k].toInt(-1);
                Solid::Hold h;
                h.joint = j >= 0 && j < nodes.size() && number[j] >= 0 ? number[j] : number[ni];
                if (inverse.size() >= (k + 1) * 16)
                    for (int e = 0; e < 16; ++e)
                        h.inverse(e % 4, e / 4) = float(inverse[k * 16 + e]);
                hold.append(int(s->hold.size()));
                s->hold.append(h);
                s->joints[h.joint].moves = true;
            }
        }
        if (hold.isEmpty()) {
            hold.append(int(s->hold.size()));
            s->hold.append(Solid::Hold{number[ni], QMatrix4x4()});
            s->joints[number[ni]].moves = true;
        }
        const QJsonArray names = mesh["extras"].toObject()["targetNames"].toArray();
        for (const QJsonValue& pv : mesh["primitives"].toArray()) {
            const QJsonObject p = pv.toObject(), a = p["attributes"].toObject();
            const int mode = p["mode"].toInt(4);
            const QList<double> pos = g.read(a["POSITION"].toInt(-1), 3);
            if (mode < 4 || pos.isEmpty() || p["extensions"].toObject().contains("KHR_draco_mesh_compression")) {
                skipped = true;
                continue;
            }
            const int count = int(pos.size() / 3);
            const QList<double> nor = g.read(a["NORMAL"].toInt(-1), 3), uv = g.read(a["TEXCOORD_0"].toInt(-1), 2), jo = g.read(a["JOINTS_0"].toInt(-1), 4), we = g.read(a["WEIGHTS_0"].toInt(-1), 4);
            QList<double> index = g.read(p["indices"].toInt(-1), 1);
            if (index.isEmpty() && !p.contains("indices"))
                for (int i = 0; i < count; ++i)
                    index.append(i);
            if (s->corners.size() + count > kMost || s->materialOf.size() + index.size() / 3 > kMost)
                return fail(error, "This model is too large.");
            const int first = int(s->corners.size());
            const qsizetype firstTriangle = s->materialOf.size();
            for (int i = 0; i < count; ++i) {
                std::array<quint16, 4> h{quint16(hold[0]), 0, 0, 0};
                std::array<float, 4> w{1, 0, 0, 0};
                if (jo.size() == count * 4 && we.size() == count * 4) {
                    double sum = 0;
                    for (int k = 0; k < 4; ++k)
                        sum += std::max(0.0, we[i * 4 + k]);
                    if (sum > 1e-6)
                        for (int k = 0; k < 4; ++k) {
                            const int j = int(jo[i * 4 + k]);
                            h[k] = quint16(hold.value(j, hold[0]));
                            w[k] = float(std::max(0.0, we[i * 4 + k]) / sum);
                        }
                }
                corner(s, {float(pos[i * 3]), float(pos[i * 3 + 1]), float(pos[i * 3 + 2])},
                       nor.size() == pos.size() ? QVector3D(float(nor[i * 3]), float(nor[i * 3 + 1]), float(nor[i * 3 + 2])) : QVector3D(),
                       uv.size() == count * 2 ? QVector2D(float(uv[i * 2]), float(uv[i * 2 + 1])) : QVector2D(), h, w);
            }
            const int material = p.contains("material") ? std::clamp(p["material"].toInt(), 0, plain) : plain;
            auto triangle = [&](int x, int y, int z) {
                if (std::min({x, y, z}) < 0 || std::max({x, y, z}) >= count)
                    return;
                s->triangles << first + x << first + y << first + z;
                s->materialOf.append(material);
            };
            for (int i = 0; i + 2 < index.size(); i += mode == 4 ? 3 : 1) {
                const int x = int(index[i]), y = int(index[i + 1]), z = int(index[i + 2]);
                mode == 6 ? triangle(int(index[0]), y, z) : mode == 5 && i % 2 ? triangle(y, x, z) : triangle(x, y, z);
            }
            if (nor.size() != pos.size())
                evenNormals(s, firstTriangle, first);
            const QJsonArray targets = p["targets"].toArray();
            for (int t = 0; t < targets.size(); ++t) {
                const QList<double> by = g.read(targets[t].toObject()["POSITION"].toInt(-1), 3);
                if (by.size() != pos.size())
                    continue;
                Solid::Shift d;
                d.name = names.at(t).toString(QString("%1 %2").arg(mesh["name"].toString("Shape")).arg(t + 1));
                for (int i = 0; i < count; ++i)
                    if (const QVector3D v{float(by[i * 3]), float(by[i * 3 + 1]), float(by[i * 3 + 2])}; v.lengthSquared() > 1e-14f) {
                        d.corner.append(first + i);
                        d.by.append(v);
                    }
                if (d.corner.isEmpty())
                    continue;
                byMesh[QString("%1/%2").arg(mi).arg(t)].append(int(s->shifts.size()));
                byNode[QString("%1/%2").arg(ni).arg(t)].append(int(s->shifts.size()));
                s->shifts.append(d);
            }
        }
    }
    if (s->materialOf.isEmpty())
        return fail(error, skipped ? "The shapes in this model are kept in a way the program can't read. Export it again without compression." : "There is nothing to see in this model.");

    // Expressions: those the file names, else every change of shape by itself
    for (const QJsonValue& v : vrm0["blendShapeMaster"].toObject()["blendShapeGroups"].toArray()) {
        const QJsonObject o = v.toObject();
        for (const QJsonValue& b : o["binds"].toArray())
            for (int i : byMesh.value(QString("%1/%2").arg(b.toObject()["mesh"].toInt()).arg(b.toObject()["index"].toInt())))
                face(o["name"].toString()).shifts.append({i, b.toObject()["weight"].toDouble(100) / 100});
    }
    const QJsonObject said = vrm1["expressions"].toObject();
    for (const char* kind : {"preset", "custom"}) {
        const QJsonObject all = said[QLatin1String(kind)].toObject();
        for (auto it = all.begin(); it != all.end(); ++it)
            for (const QJsonValue& b : it.value().toObject()["morphTargetBinds"].toArray())
                for (int i : byNode.value(QString("%1/%2").arg(b.toObject()["node"].toInt()).arg(b.toObject()["index"].toInt())))
                    face(it.key()).shifts.append({i, b.toObject()["weight"].toDouble(1)});
    }
    if (s->faces.isEmpty())
        for (int i = 0; i < s->shifts.size(); ++i)
            face(s->shifts[i].name).shifts.append({i, 1.0});
    return true;
}

// --------------------------------------------------------------------------------------------------------------- FBX, OBJ

QMatrix4x4 matrix(const ufbx_matrix& m)
{
    return QMatrix4x4(float(m.m00), float(m.m01), float(m.m02), float(m.m03), float(m.m10), float(m.m11), float(m.m12), float(m.m13), float(m.m20), float(m.m21), float(m.m22), float(m.m23), 0, 0, 0, 1);
}
QString text(const ufbx_string& s) { return QString::fromUtf8(s.data, qsizetype(s.length)); }

struct Lent { // files the model asks for, kept until it is read
    const Beside* beside;
};
size_t lentRead(void* user, void* to, size_t size)
{
    auto* b = static_cast<std::pair<QByteArray, qsizetype>*>(user);
    const qsizetype n = std::min(qsizetype(size), b->first.size() - b->second);
    std::memcpy(to, b->first.constData() + b->second, size_t(n));
    b->second += n;
    return size_t(n);
}
void lentClose(void* user) { delete static_cast<std::pair<QByteArray, qsizetype>*>(user); }
bool lentOpen(void* user, ufbx_stream* stream, const char* path, size_t length, const ufbx_open_file_info*)
{
    const Beside& beside = *static_cast<Lent*>(user)->beside;
    const QByteArray data = beside ? beside(QString::fromUtf8(path, qsizetype(length))) : QByteArray();
    if (data.isEmpty())
        return false;
    stream->read_fn = lentRead;
    stream->skip_fn = nullptr;
    stream->close_fn = lentClose;
    stream->user = new std::pair<QByteArray, qsizetype>(data, 0);
    return true;
}

bool readFbx(const QByteArray& data, const QString& fileName, const Beside& beside, Solid* s, QString* error)
{
    ufbx_load_opts o = {};
    o.target_axes = ufbx_axes_right_handed_y_up;
    o.target_unit_meters = 1;
    o.space_conversion = UFBX_SPACE_CONVERSION_ADJUST_TRANSFORMS;
    o.generate_missing_normals = true;
    o.load_external_files = true;
    o.ignore_missing_external_files = true;
    o.ignore_animation = true;
    o.obj_search_mtl_by_filename = true;
    const QByteArray name = fileName.toUtf8();
    o.filename = {name.constData(), size_t(name.size())};
    Lent lent{&beside};
    o.open_file_cb.fn = lentOpen;
    o.open_file_cb.user = &lent;
    ufbx_error why;
    ufbx_scene* f = ufbx_load_memory(data.constData(), size_t(data.size()), &o, &why);
    if (!f)
        return fail(error, "This 3D model can't be read: " + text(why.description));
    struct Free {
        ufbx_scene* f;
        ~Free() { ufbx_free_scene(f); }
    } free{f};

    QHash<const ufbx_node*, int> number;
    QHash<QString, int> used;
    for (const ufbx_node* n : f->nodes) { // (parents come first)
        Solid::Joint j;
        j.name = n->is_root ? QString("Root") : text(n->name);
        if (const int again = used[j.name]++; again)
            j.name += QString(" (%1)").arg(again + 1);
        j.parent = n->parent ? number.value(n->parent, -1) : -1;
        j.local = matrix(n->node_to_parent);
        number.insert(n, int(s->joints.size()));
        s->joints.append(j);
    }
    QHash<const ufbx_material*, int> materials;
    for (const ufbx_material* m : f->materials) {
        Solid::Material k;
        k.name = text(m->name);
        const ufbx_material_map& c = m->pbr.base_color.has_value || m->pbr.base_color.texture ? m->pbr.base_color : m->fbx.diffuse_color;
        auto seen = [](double x) { return float(std::clamp(x, 0.0, 1.0)); };
        if (c.has_value)
            k.color = QColor::fromRgbF(seen(c.value_vec3.x), seen(c.value_vec3.y), seen(c.value_vec3.z));
        if (const ufbx_texture* t = c.texture) {
            if (t->content.size)
                k.texture = texture(QByteArray(static_cast<const char*>(t->content.data), qsizetype(t->content.size)));
            for (const ufbx_string& path : {t->relative_filename, t->filename, t->absolute_filename})
                if (k.texture.isNull() && path.length && beside)
                    k.texture = texture(beside(text(path)));
            if (!k.texture.isNull())
                k.color = Qt::white;
        }
        materials.insert(m, int(s->materials.size()));
        s->materials.append(k);
    }
    const int plain = int(s->materials.size());
    s->materials.append({"Plain", QColor(200, 200, 205), {}, false, true});

    for (const ufbx_node* n : f->nodes) {
        const ufbx_mesh* m = n->mesh;
        if (!m || !n->visible || !m->num_triangles)
            continue;
        if (s->corners.size() + qsizetype(m->num_indices) > kMost || s->materialOf.size() + qsizetype(m->num_triangles) > kMost)
            return fail(error, "This model is too large.");
        QList<int> hold;
        const ufbx_skin_deformer* skin = m->skin_deformers.count ? m->skin_deformers.data[0] : nullptr;
        if (skin)
            for (const ufbx_skin_cluster* c : skin->clusters) {
                hold.append(int(s->hold.size()));
                s->hold.append({number.value(c->bone_node, 0), matrix(c->geometry_to_bone)});
                s->joints[number.value(c->bone_node, 0)].moves = true;
            }
        const int own = int(s->hold.size()); // what no bone holds
        s->hold.append({number.value(n), matrix(n->geometry_to_node)});
        if (!skin)
            s->joints[number.value(n)].moves = true;
        const int first = int(s->corners.size());
        for (size_t i = 0; i < m->num_indices; ++i) {
            const quint32 v = m->vertex_indices.data[i];
            const ufbx_vec3 p = m->vertices.data[v], q = ufbx_get_vertex_vec3(&m->vertex_normal, i);
            const ufbx_vec2 t = m->vertex_uv.exists ? ufbx_get_vertex_vec2(&m->vertex_uv, i) : ufbx_vec2{};
            std::array<quint16, 4> h{quint16(own), 0, 0, 0};
            std::array<float, 4> w{1, 0, 0, 0};
            if (skin && v < skin->vertices.count) {
                const ufbx_skin_vertex sv = skin->vertices.data[v]; // the strongest first
                double sum = 0;
                const int many = int(std::min<quint32>(4, sv.num_weights));
                for (int k = 0; k < many; ++k)
                    sum += skin->weights.data[sv.weight_begin + k].weight;
                if (sum > 1e-6)
                    for (int k = 0; k < many; ++k) {
                        const ufbx_skin_weight& x = skin->weights.data[sv.weight_begin + k];
                        h[k] = quint16(hold[int(x.cluster_index)]);
                        w[k] = float(x.weight / sum);
                    }
            }
            corner(s, {float(p.x), float(p.y), float(p.z)}, {float(q.x), float(q.y), float(q.z)}, {float(t.x), 1 - float(t.y)}, h, w);
        }
        QList<uint32_t> tri(qsizetype(m->max_face_triangles) * 3);
        for (size_t fi = 0; fi < m->faces.count; ++fi) {
            const ufbx_face face = m->faces.data[fi];
            const int many = int(ufbx_triangulate_face(tri.data(), size_t(tri.size()), m, face));
            int material = plain;
            if (m->face_material.count) {
                const quint32 k = m->face_material.data[fi];
                const ufbx_material* found = k < n->materials.count ? n->materials.data[k] : k < m->materials.count ? m->materials.data[k] : nullptr;
                material = materials.value(found, plain);
            }
            for (int t = 0; t < many; ++t) {
                s->triangles << first + int(tri[3 * t]) << first + int(tri[3 * t + 1]) << first + int(tri[3 * t + 2]);
                s->materialOf.append(material);
            }
        }
        for (const ufbx_blend_deformer* d : m->blend_deformers)
            for (const ufbx_blend_channel* c : d->channels) {
                if (!c->target_shape)
                    continue;
                const ufbx_blend_shape* b = c->target_shape;
                QHash<quint32, QVector3D> by;
                for (size_t k = 0; k < b->num_offsets; ++k)
                    by.insert(b->offset_vertices.data[k], QVector3D(float(b->position_offsets.data[k].x), float(b->position_offsets.data[k].y), float(b->position_offsets.data[k].z)));
                Solid::Shift x;
                x.name = text(c->name);
                for (size_t i = 0; i < m->num_indices; ++i)
                    if (const auto it = by.constFind(m->vertex_indices.data[i]); it != by.constEnd()) {
                        x.corner.append(first + int(i));
                        x.by.append(*it);
                    }
                if (!x.corner.isEmpty()) {
                    s->faces.append({x.name, {{int(s->shifts.size()), 1.0}}});
                    s->shifts.append(x);
                }
            }
    }
    return !s->materialOf.isEmpty() || fail(error, "There is nothing to see in this model.");
}

// ----------------------------------------------------------------------------------------------------------------- all

void guessLabels(Solid* s) // for models that don't tell which joint is the head
{
    if (std::any_of(s->joints.begin(), s->joints.end(), [](const auto& j) { return !j.label.isEmpty(); }))
        return;
    auto plain = [](QString n) {
        n = n.section(':', -1).toLower(); // ("mixamorig:Head")
        QString o;
        for (QChar c : n)
            o += c.isLetter() ? c : QChar(' ');
        return o.simplified().replace(' ', "");
    };
    const QList<std::pair<const char*, const char*>> names{{"head", "Head"}, {"neck", "Neck"}, {"jaw", "Jaw"}, {"spine", "Spine"}, {"hips", "Hips"}, {"pelvis", "Hips"}, {"leftarm", "Left arm"}, {"leftforearm", "Left forearm"},
                                                           {"lefthand", "Left hand"}, {"rightarm", "Right arm"}, {"rightforearm", "Right forearm"}, {"righthand", "Right hand"}, {"leftupleg", "Left leg"},
                                                           {"leftleg", "Left lower leg"}, {"leftfoot", "Left foot"}, {"rightupleg", "Right leg"}, {"rightleg", "Right lower leg"}, {"rightfoot", "Right foot"}};
    for (const auto& [n, label] : names)
        for (Solid::Joint& j : s->joints)
            if (j.label.isEmpty() && plain(j.name) == n) {
                j.label = label;
                break;
            }
}

void finish(Solid* s)
{
    guessLabels(s);
    // Its size, as it stands at rest
    QList<QMatrix4x4> now;
    for (const Solid::Joint& j : std::as_const(s->joints))
        now.append(j.parent < 0 ? j.local : now[j.parent] * j.local);
    QList<QMatrix4x4> to;
    for (const Solid::Hold& h : std::as_const(s->hold))
        to.append(now[h.joint] * h.inverse);
    QList<QVector3D> at;
    QVector3D low(1e30f, 1e30f, 1e30f), high = -low;
    for (int i = 0; i < s->corners.size(); ++i) {
        QVector3D p;
        for (int k = 0; k < 4; ++k)
            if (s->shares[i][k] > 0)
                p += to[s->holds[i][k]].map(s->corners[i]) * s->shares[i][k];
        at.append(p);
        for (int k = 0; k < 3; ++k) {
            low[k] = std::min(low[k], p[k]);
            high[k] = std::max(high[k], p[k]);
        }
    }
    s->middle = (low + high) / 2;
    s->reach = 0;
    for (const QVector3D& p : std::as_const(at))
        s->reach = std::max(s->reach, (p - s->middle).length());
    if (!(s->reach > 1e-9f) || !std::isfinite(s->reach))
        s->reach = 1;
    // Most characters come with their arms stretched out: down with them
    for (const auto& [arm, hand] : {std::pair{"Left arm", "Left hand"}, {"Right arm", "Right hand"}}) {
        int a = -1, h = -1;
        for (int i = 0; i < s->joints.size(); ++i) {
            if (s->joints[i].label == arm)
                a = i;
            if (s->joints[i].label == hand)
                h = i;
        }
        if (a < 0 || h < 0)
            continue;
        const QVector3D d = now[h].column(3).toVector3D() - now[a].column(3).toVector3D();
        const double down = std::atan2(-d.y(), std::abs(d.x())) * 180 / M_PI;
        if (down < 50 && d.length() > 1e-6f)
            s->start.insert("joint:" + s->joints[a].name + ":roll", (d.x() > 0 ? 1 : -1) * (72 - down));
    }
}

} // namespace

std::shared_ptr<const Solid> Solid::read(const QString& fileName, const QByteArray& data, const Beside& beside, QString* error)
{
    auto s = std::make_shared<Solid>();
    const QFileInfo f(fileName);
    s->id = newId();
    s->name = f.completeBaseName();
    s->suffix = f.suffix().toLower();
    Zip::Entries kept{{"model." + s->suffix, data}};
    const Beside keep = [&](const QString& name) {
        const QString plain = QFileInfo(QString(name).replace('\\', '/')).fileName();
        for (const auto& k : std::as_const(kept))
            if (k.first == "with/" + plain)
                return k.second;
        const QByteArray b = beside ? beside(name) : QByteArray();
        if (!b.isEmpty() && !plain.isEmpty())
            kept.append({"with/" + plain, b});
        return b;
    };
    bool ok = false;
    if (data.startsWith("glTF") || s->suffix == "gltf" || s->suffix == "glb" || s->suffix == "vrm")
        ok = readGltf(data, keep, s.get(), error);
    else if (s->suffix == "fbx" || s->suffix == "obj")
        ok = readFbx(data, fileName, keep, s.get(), error);
    else
        fail(error, "The program reads 3D models as .glb, .gltf, .vrm, .fbx and .obj. Export the model as one of these.");
    if (!ok)
        return {};
    if (s->hold.size() > 65535) {
        fail(error, "This model has too many joints.");
        return {};
    }
    finish(s.get());
    s->file = Zip::pack(kept);
    return s;
}

std::shared_ptr<const Solid> Solid::fromFile(const QString& path, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        fail(error, f.errorString());
        return {};
    }
    if (f.size() > qint64(1) << 30) {
        fail(error, "This model is too large.");
        return {};
    }
    const QString folder = QFileInfo(path).absolutePath();
    return read(QFileInfo(path).fileName(), f.readAll(), [folder](const QString& name) { // only files next to it or below: a model can name any path
        const QString clean = QString(name).replace('\\', '/');
        QStringList places{folder + "/" + QFileInfo(clean).fileName()};
        for (const char* sub : {"textures", "Textures", "texture", "maps", "images"})
            places << folder + "/" + sub + "/" + QFileInfo(clean).fileName();
        if (QFileInfo(clean).isRelative() && !clean.contains(".."))
            places.prepend(folder + "/" + clean);
        for (const QString& p : std::as_const(places)) {
            QFile b(p);
            if (QFileInfo(p).isFile() && QFileInfo(p).size() < (qint64(1) << 29) && b.open(QIODevice::ReadOnly))
                return b.readAll();
        }
        return QByteArray();
    }, error);
}

std::shared_ptr<const Solid> Solid::fromKept(const QByteArray& kept, const QString& id, const QString& name, QString* error)
{
    Zip::Entries all;
    if (!Zip::unpack(kept, &all, error))
        return {};
    for (const auto& e : std::as_const(all))
        if (e.first.startsWith("model.")) {
            const auto s = read(e.first, e.second, [&all](const QString& n) {
                const QString plain = "with/" + QFileInfo(QString(n).replace('\\', '/')).fileName();
                for (const auto& o : all)
                    if (o.first == plain)
                        return o.second;
                return QByteArray();
            }, error);
            if (!s)
                return {};
            auto same = std::make_shared<Solid>(*s);
            same->id = id;
            same->name = name;
            same->file = kept;
            return same;
        }
    fail(error, "The 3D model is missing.");
    return {};
}

} // namespace Asp

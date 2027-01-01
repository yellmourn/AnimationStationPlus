// The practice head in 3D: worked out from round shapes, so it is all our own. It is written as a .glb and read again, like
// any other model.

#include "Solid.h"

#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <functional>

namespace Asp {
namespace {

using Field = std::function<float(const QVector3D&)>; // below 0 = inside

float ball(const QVector3D& p, const QVector3D& r)
{
    const float a = (p / r).length(), b = (p / (r * r)).length();
    return b < 1e-6f ? -std::min({r.x(), r.y(), r.z()}) : a * (a - 1) / b;
}
float soft(float a, float b, float k) // both, melted together
{
    const float h = std::max(k - std::abs(a - b), 0.f) / k;
    return std::min(a, b) - h * h * k / 4;
}
float rod(const QVector3D& p, const QVector3D& a, const QVector3D& b, float ra, float rb)
{
    const QVector3D q = p - a, d = b - a;
    const float h = std::clamp(QVector3D::dotProduct(q, d) / d.lengthSquared(), 0.f, 1.f);
    return (q - d * h).length() - (ra + (rb - ra) * h);
}
float skull(const QVector3D& p) { return ball(p - QVector3D(0, 0.16f, -0.06f), {0.99f, 0.90f, 1.02f}); }

struct Shape {
    QList<QVector3D> at, way;
    QList<quint32> triangles;
};

// The surface where the field is 0: every small cube cut into six pieces (marching tetrahedra)
Shape surface(const Field& f, const QVector3D& low, const QVector3D& high, int n)
{
    Shape s;
    const QVector3D step = (high - low) / float(n);
    const int w = n + 1;
    auto at = [&](int i) { return low + QVector3D(i % w, i / w % w, i / w / w) * step; };
    QList<float> v(w * w * w);
    for (int i = 0; i < v.size(); ++i)
        v[i] = f(at(i));
    QHash<quint64, quint32> known;
    auto cut = [&](int a, int b) { // where the surface crosses an edge
        if (a > b)
            std::swap(a, b);
        const quint64 key = quint64(a) << 32 | quint32(b);
        if (const auto it = known.constFind(key); it != known.constEnd())
            return *it;
        const QVector3D p = at(a) + (at(b) - at(a)) * (v[a] / (v[a] - v[b]));
        const float e = 0.004f;
        const QVector3D g(f(p + QVector3D(e, 0, 0)) - f(p - QVector3D(e, 0, 0)), f(p + QVector3D(0, e, 0)) - f(p - QVector3D(0, e, 0)), f(p + QVector3D(0, 0, e)) - f(p - QVector3D(0, 0, e)));
        s.at.append(p);
        s.way.append(g.normalized());
        return *known.insert(key, quint32(s.at.size() - 1));
    };
    auto add = [&](quint32 a, quint32 b, quint32 c) { // its front to the outside
        if (a == b || b == c || a == c)
            return;
        if (QVector3D::dotProduct(QVector3D::crossProduct(s.at[b] - s.at[a], s.at[c] - s.at[a]), s.way[a] + s.way[b] + s.way[c]) < 0)
            std::swap(b, c);
        s.triangles << a << b << c;
    };
    static const int six[6][4] = {{0, 5, 1, 6}, {0, 1, 2, 6}, {0, 2, 3, 6}, {0, 3, 7, 6}, {0, 7, 4, 6}, {0, 4, 5, 6}};
    for (int z = 0; z < n; ++z)
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const int o = (z * w + y) * w + x, c[8] = {o, o + 1, o + 1 + w, o + w, o + w * w, o + 1 + w * w, o + 1 + w + w * w, o + w + w * w};
                for (const auto& t : six) {
                    int in[4], out[4], ni = 0, no = 0;
                    for (int k : t)
                        v[c[k]] < 0 ? in[ni++] = c[k] : out[no++] = c[k];
                    if (ni == 1)
                        add(cut(in[0], out[0]), cut(in[0], out[1]), cut(in[0], out[2]));
                    else if (ni == 3)
                        add(cut(out[0], in[0]), cut(out[0], in[1]), cut(out[0], in[2]));
                    else if (ni == 2) {
                        const quint32 a = cut(in[0], out[0]), b = cut(in[0], out[1]), d = cut(in[1], out[0]), e = cut(in[1], out[1]);
                        add(a, b, e);
                        add(a, e, d);
                    }
                }
            }
    return s;
}

QImage face() // painted on from the front: x and y from -1.3 to 1.3
{
    QImage img(1040, 1040, QImage::Format_ARGB32_Premultiplied);
    img.fill(QColor("#f6cfae"));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(520, 520);
    p.scale(400, 400);
    const QColor line("#2a2f3a");
    for (int side : {-1, 1}) {
        const QPointF c(side * 0.40, 0.03);
        QPainterPath ball;
        ball.addEllipse(c, 0.17, 0.23);
        p.fillPath(ball, Qt::white);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#2c5d73"));
        p.drawEllipse(c + QPointF(0, 0.03), 0.105, 0.145);
        p.setBrush(line);
        p.drawEllipse(c + QPointF(0, 0.035), 0.06, 0.085);
        p.setBrush(Qt::white);
        p.drawEllipse(c + QPointF(0.04, -0.045), 0.037, 0.045);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(line, 0.045));
        p.drawPath(ball);
        QPainterPath brow(c + QPointF(-0.18, -0.325 + (side < 0 ? 0.02 : 0)));
        brow.quadTo(c + QPointF(0, -0.42), c + QPointF(0.18, -0.325 + (side > 0 ? 0.02 : 0)));
        p.setPen(QPen(QColor("#123f54"), 0.075, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(brow);
    }
    QPainterPath mouth(QPointF(-0.21, 0.545));
    mouth.quadTo(0, 0.625, 0.21, 0.545);
    p.setPen(QPen(line, 0.045, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(mouth);
    p.end();
    return img;
}

} // namespace

std::shared_ptr<const Solid> Solid::practice()
{
    static const std::shared_ptr<const Solid> made = [] {
        const Field skin = [](const QVector3D& p) {
            float s = soft(skull(p), ball(p - QVector3D(0, -0.36f, 0.24f), {0.72f, 0.67f, 0.68f}), 0.35f);
            s = soft(s, ball(p - QVector3D(0, -0.25f, 0.95f), {0.085f, 0.085f, 0.17f}), 0.1f);
            return std::min(s, ball({std::abs(p.x()) - 1, p.y() + 0.1f, p.z() + 0.05f}, {0.13f, 0.2f, 0.15f}));
        };
        const Field hair = [](const QVector3D& p) {
            const float fringe = 0.6f - 0.17f * std::sqrt(0.02f + std::pow(std::sin(p.x() * 3.3f + 0.9f), 2.f)) - 0.1f * p.x() * p.x();
            const float t = std::clamp((p.y() - 0.1f) / -0.8f, 0.f, 1.f), ear = 0.1f - 0.52f * t * t * (3 - 2 * t);
            const float open = soft(fringe - p.y(), p.z() - ear, 0.12f); // the face looks out there
            float h = -soft(-(skull(p) - 0.1f), soft(-open * 0.75f, p.y() + 0.62f, 0.12f), 0.12f); // (round edges: sharp ones would come out ragged)
            float tail = rod(p, {0.45f, 0.72f, -0.7f}, {0.95f, 0.8f, -0.95f}, 0.13f, 0.25f);
            tail = soft(tail, rod(p, {0.95f, 0.8f, -0.95f}, {1.35f, 0.25f, -1.1f}, 0.25f, 0.24f), 0.3f);
            tail = soft(tail, rod(p, {1.35f, 0.25f, -1.1f}, {1.7f, -0.75f, -1.05f}, 0.24f, 0.03f), 0.3f);
            return std::min(h, tail);
        };
        const Field neck = [](const QVector3D& p) { return std::max(rod(p, {0, -0.6f, -0.1f}, {0, -1.6f, -0.12f}, 0.2f, 0.2f), -(p.y() + 1.5f)); };
        const Shape shapes[] = {surface(skin, {-1.3f, -1.15f, -1.2f}, {1.3f, 1.15f, 1.35f}, 44), surface(hair, {-1.25f, -0.85f, -1.5f}, {1.85f, 1.25f, 1.15f}, 48), surface(neck, {-0.3f, -1.6f, -0.45f}, {0.3f, -0.5f, 0.25f}, 16)};

        QByteArray bin;
        QJsonArray views, accessors, meshes;
        auto add = [&](const void* data, qsizetype size, QJsonObject accessor) {
            views.append(QJsonObject{{"buffer", 0}, {"byteOffset", bin.size()}, {"byteLength", size}});
            bin.append(static_cast<const char*>(data), size);
            bin.append(QByteArray((4 - bin.size() % 4) % 4, '\0'));
            if (accessor.isEmpty())
                return int(views.size()) - 1;
            accessor["bufferView"] = int(views.size()) - 1;
            accessors.append(accessor);
            return int(accessors.size()) - 1;
        };
        for (int i = 0; i < 3; ++i) {
            const Shape& s = shapes[i];
            QList<float> at, way, place;
            for (int k = 0; k < s.at.size(); ++k) {
                const QVector3D &p = s.at[k], &n = s.way[k];
                at << p.x() << p.y() << p.z();
                way << n.x() << n.y() << n.z();
                // (the back of the head gets the edge of the picture, where nothing is painted)
                const float far = std::max(0.001f, std::hypot(p.x(), p.y())), to = std::max(far, std::min(1.25f, -p.z() * 6)) / far;
                place << 0.5f + p.x() * to / 2.6f << 0.5f - p.y() * to / 2.6f;
            }
            const auto v3 = [&](const QList<float>& l) { return add(l.constData(), l.size() * 4, {{"componentType", 5126}, {"count", l.size() / 3}, {"type", "VEC3"}}); };
            QJsonObject a{{"POSITION", v3(at)}, {"NORMAL", v3(way)}};
            if (i == 0)
                a["TEXCOORD_0"] = add(place.constData(), place.size() * 4, {{"componentType", 5126}, {"count", place.size() / 2}, {"type", "VEC2"}});
            const int index = add(s.triangles.constData(), s.triangles.size() * 4, {{"componentType", 5125}, {"count", s.triangles.size()}, {"type", "SCALAR"}});
            meshes.append(QJsonObject{{"name", i == 0 ? "Face" : i == 1 ? "Hair" : "Neck"}, {"primitives", QJsonArray{QJsonObject{{"attributes", a}, {"indices", index}, {"material", i}}}}});
        }
        QByteArray png;
        QBuffer b(&png);
        b.open(QIODevice::WriteOnly);
        face().save(&b, "PNG");
        const int picture = add(png.constData(), png.size(), {});
        auto light = [](const char* c) { // colors are kept as light in these files
            const QColor q(c);
            auto l = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
            return QJsonObject{{"baseColorFactor", QJsonArray{l(q.redF()), l(q.greenF()), l(q.blueF()), 1.0}}};
        };
        const QJsonArray materials{QJsonObject{{"name", "Skin"}, {"pbrMetallicRoughness", QJsonObject{{"baseColorTexture", QJsonObject{{"index", 0}}}}}},
                                   QJsonObject{{"name", "Hair"}, {"pbrMetallicRoughness", light("#2f8fb8")}}, QJsonObject{{"name", "Neck"}, {"pbrMetallicRoughness", light("#e8b28c")}}};
        // The head turns on the neck. (What hangs on it was made around its own middle.)
        const QJsonArray nodes{QJsonObject{{"name", "Neck"}, {"mesh", 2}, {"children", QJsonArray{1}}}, QJsonObject{{"name", "Head"}, {"translation", QJsonArray{0, -0.6, -0.1}}, {"children", QJsonArray{2, 3}}},
                               QJsonObject{{"name", "Face"}, {"mesh", 0}, {"translation", QJsonArray{0, 0.6, 0.1}}}, QJsonObject{{"name", "Hair"}, {"mesh", 1}, {"translation", QJsonArray{0, 0.6, 0.1}}}};
        const QJsonObject root{{"asset", QJsonObject{{"version", "2.0"}, {"generator", "AnimationStationPlus"}}}, {"scene", 0}, {"scenes", QJsonArray{QJsonObject{{"nodes", QJsonArray{0}}}}}, {"nodes", nodes},
                               {"meshes", meshes}, {"materials", materials}, {"textures", QJsonArray{QJsonObject{{"source", 0}}}}, {"images", QJsonArray{QJsonObject{{"bufferView", picture}, {"mimeType", "image/png"}}}},
                               {"bufferViews", views}, {"accessors", accessors}, {"buffers", QJsonArray{QJsonObject{{"byteLength", bin.size()}}}}};
        QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Compact);
        json.append(QByteArray((4 - json.size() % 4) % 4, ' '));
        QByteArray glb;
        auto number = [&glb](quint32 v) {
            for (int i = 0; i < 4; ++i)
                glb.append(char(v >> (8 * i)));
        };
        glb.append("glTF");
        number(2);
        number(quint32(12 + 8 + json.size() + 8 + bin.size()));
        number(quint32(json.size()));
        glb.append("JSON").append(json);
        number(quint32(bin.size()));
        glb.append("BIN\0", 4).append(bin);
        QString why;
        const auto s = read("Practice head.glb", glb, {}, &why);
        if (!s)
            qWarning("practice head: %s", qPrintable(why));
        return s;
    }();
    return made;
}

} // namespace Asp

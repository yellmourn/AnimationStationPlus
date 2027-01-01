#include "Solid.h"

#include <QCache>
#include <QMutex>
#include <QPainter>
#include <QPainterPath>
#include <QQuaternion>

#include <algorithm>
#include <cmath>
#include <thread>
#include <vector>

namespace Asp {

int Solid::jointCalled(const QString& n) const
{
    for (int i = 0; i < joints.size(); ++i)
        if (joints[i].name == n)
            return i;
    return -1;
}

namespace Toon {
namespace {

template<typename F>
void bands(int count, F&& each) // rows shared out over the processor
{
    const int n = std::clamp(int(std::thread::hardware_concurrency()), 1, 12);
    if (n == 1 || count < 64)
        return each(0, count);
    std::vector<std::thread> all;
    for (int i = 1; i < n; ++i)
        all.emplace_back([&each, count, i, n] { each(count * i / n, count * (i + 1) / n); });
    each(0, count / n);
    for (std::thread& t : all)
        t.join();
}

// turn: to the right of the picture; tip: looks up; roll: clockwise
QQuaternion turned(double turn, double tip, double roll)
{
    return QQuaternion::fromAxisAndAngle(0, 0, 1, float(-roll)) * QQuaternion::fromAxisAndAngle(0, 1, 0, float(turn)) * QQuaternion::fromAxisAndAngle(1, 0, 0, float(-tip));
}

struct Shown {
    QList<QVector3D> at, way; // in the picture: x right, y up, z to the viewer, 1 = the reach of the model
};

Shown posed(const Solid& s, const QMap<QString, double>& dials)
{
    Shown out;
    QList<QVector3D> corners = s.corners;
    for (const Solid::Face& f : s.faces)
        if (const double much = dials.value("face:" + f.name); much != 0)
            for (const auto& [i, k] : f.shifts) {
                const Solid::Shift& d = s.shifts[i];
                for (int n = 0; n < d.corner.size(); ++n)
                    corners[d.corner[n]] += d.by[n] * float(much * k);
            }
    // Every joint turns as seen in the picture, however the program that made it has laid its axes
    QList<QMatrix4x4> rest, now;
    for (const Solid::Joint& j : s.joints) {
        rest.append(j.parent < 0 ? j.local : rest[j.parent] * j.local);
        QMatrix4x4 m = j.local;
        const QString key = "joint:" + j.name + ":";
        const double a = dials.value(key + "turn"), b = dials.value(key + "tip"), c = dials.value(key + "roll");
        if (a != 0 || b != 0 || c != 0) {
            QMatrix4x4 only; // the turn of the joint at rest, without its place and size
            QVector3D x = rest.last().column(0).toVector3D().normalized(), y = rest.last().column(1).toVector3D();
            y = (y - x * QVector3D::dotProduct(x, y)).normalized();
            QVector3D z = QVector3D::crossProduct(x, y);
            only.setColumn(0, QVector4D(x, 0));
            only.setColumn(1, QVector4D(y, 0));
            only.setColumn(2, QVector4D(z, 0));
            QMatrix4x4 r;
            r.rotate(turned(a, b, c));
            m = m * (only.transposed() * r * only);
        }
        now.append(j.parent < 0 ? m : now[j.parent] * m);
    }
    QMatrix4x4 whole;
    whole.scale(1 / s.reach);
    whole.rotate(turned(dials.value("turn"), dials.value("tip"), dials.value("roll")));
    whole.translate(-s.middle);
    QList<QMatrix4x4> to;
    for (const Solid::Hold& h : s.hold)
        to.append(whole * now[h.joint] * h.inverse);
    out.at.resize(corners.size());
    out.way.resize(corners.size());
    // (pointers: a list that is still shared would be copied by every thread at once as soon as one of them reaches into it)
    const QVector3D* const from3 = corners.constData();
    QVector3D *const at = out.at.data(), *const way = out.way.data();
    bands(int(corners.size()), [&](int from, int end) {
        for (int i = from; i < end; ++i) {
            QVector3D p, n;
            for (int k = 0; k < 4; ++k)
                if (const float w = s.shares[i][k]; w > 0) {
                    const QMatrix4x4& m = to.at(s.holds[i][k]);
                    p += m.map(from3[i]) * w;
                    n += m.mapVector(s.normals[i]) * w;
                }
            at[i] = p;
            way[i] = n.normalized();
        }
    });
    return out;
}

QRgb pick(const QImage& t, float u, float v) // bilinear, repeats; not premultiplied
{
    const int w = t.width(), h = t.height();
    u = (u - std::floor(u)) * w - 0.5f;
    v = (v - std::floor(v)) * h - 0.5f;
    const int x = int(std::floor(u)), y = int(std::floor(v)), fx = int((u - x) * 256), fy = int((v - y) * 256);
    auto at = [&](int a, int b) { return reinterpret_cast<const QRgb*>(t.constScanLine((b + h) % h))[(a + w) % w]; };
    const QRgb a = at(x, y), b = at(x + 1, y), c = at(x, y + 1), d = at(x + 1, y + 1);
    auto mix = [&](int p, int q, int r, int s) { return ((p * (256 - fx) + q * fx) * (256 - fy) + (r * (256 - fx) + s * fx) * fy) >> 16; };
    return qRgba(mix(qRed(a), qRed(b), qRed(c), qRed(d)), mix(qGreen(a), qGreen(b), qGreen(c), qGreen(d)), mix(qBlue(a), qBlue(b), qBlue(c), qBlue(d)),
                 mix(qAlpha(a), qAlpha(b), qAlpha(c), qAlpha(d)));
}

// What belongs together: a clear line goes on where it gets faint, faint ones alone and specks go away. edge = pixel * 2 + faint
std::vector<int> lines(const std::vector<int>& edges, int side, int least)
{
    std::vector<uchar> mark(size_t(side) * side, 0); // 1 faint, 2 clear
    for (int e : edges)
        mark[size_t(e / 2)] = std::max<uchar>(mark[size_t(e / 2)], e % 2 ? 1 : 2);
    std::vector<int> out, all, open;
    for (int e : edges) {
        if (!mark[size_t(e / 2)])
            continue;
        all.clear();
        open.assign(1, e / 2);
        int clear = mark[size_t(e / 2)] == 2, left = side, right = 0, top = side, bottom = 0;
        mark[size_t(e / 2)] = 0;
        while (!open.empty()) {
            const int i = open.back(), x = i % side, y = i / side;
            open.pop_back();
            all.push_back(i);
            left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y);
            for (int b = std::max(0, y - 2); b <= std::min(side - 1, y + 2); ++b)
                for (int a = std::max(0, x - 2); a <= std::min(side - 1, x + 2); ++a)
                    if (uchar& m = mark[size_t(b) * side + a]; m) {
                        clear += m == 2;
                        m = 0;
                        open.push_back(b * side + a);
                    }
        }
        if (clear * 4 >= int(all.size()) && std::max(right - left, bottom - top) >= least)
            out.insert(out.end(), all.begin(), all.end());
    }
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace

Sheet sheet(const Solid& s, const QMap<QString, double>& dials, const Cartoon& how, int side)
{
    Sheet out;
    out.side = side;
    const qsizetype all = qsizetype(side) * side;
    out.color.fill(0, all);
    out.way.fill({}, all);
    out.line.fill(0, all);
    out.ink.fill(0, all);
    QList<float> depth(all, -1e9f);
    QList<int> what(all, -1);
    const Shown shown = posed(s, dials);
    const float half = side / 2.0f, k = half * 0.94f;
    // Round light: as if the model were a ball. For heads, whose nose and cheeks would get restless shadows.
    const float round = float(std::clamp(how.round, 0.0, 1.0));
    auto pass = [&](bool clear) {
        QRgb* color = out.color.data();
        QVector3D* way = out.way.data();
        float* deep = depth.data();
        int* mine = what.data();
        bands(side, [&](int top, int bottom) {
            for (int t = 0; t < s.materialOf.size(); ++t) {
                const Solid::Material& m = s.materials[s.materialOf[t]];
                if (m.clear != clear)
                    continue;
                const int ia = s.triangles[3 * t], ib = s.triangles[3 * t + 1], ic = s.triangles[3 * t + 2];
                const QVector3D &a = shown.at[ia], &b = shown.at[ib], &c = shown.at[ic];
                const float ax = half + a.x() * k, ay = half - a.y() * k, bx = half + b.x() * k, by = half - b.y() * k, cx = half + c.x() * k, cy = half - c.y() * k;
                const int y0 = std::max(top, int(std::ceil(std::min({ay, by, cy}) - 0.5f))), y1 = std::min(bottom - 1, int(std::floor(std::max({ay, by, cy}) - 0.5f)));
                if (y0 > y1)
                    continue;
                const float size = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
                if (size == 0 || !std::isfinite(size) || (!m.both && size > 0)) // (front sides turn the other way: y points down here)
                    continue;
                const int x0 = std::max(0, int(std::ceil(std::min({ax, bx, cx}) - 0.5f))), x1 = std::min(side - 1, int(std::floor(std::max({ax, bx, cx}) - 0.5f)));
                const float inv = 1 / size;
                const float tr = float(m.color.redF()), tg = float(m.color.greenF()), tb = float(m.color.blueF()), ta = float(m.color.alphaF());
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x) {
                        const float px = x + 0.5f, py = y + 0.5f;
                        const float wa = ((bx - px) * (cy - py) - (by - py) * (cx - px)) * inv, wb = ((cx - px) * (ay - py) - (cy - py) * (ax - px)) * inv, wc = 1 - wa - wb;
                        if (wa < -1e-5f || wb < -1e-5f || wc < -1e-5f)
                            continue;
                        const float z = a.z() * wa + b.z() * wb + c.z() * wc;
                        const qsizetype i = qsizetype(y) * side + x;
                        if (z <= deep[i])
                            continue;
                        float r = tr, g = tg, bl = tb, al = ta;
                        if (!m.texture.isNull()) {
                            const QVector2D uv = s.places[ia] * wa + s.places[ib] * wb + s.places[ic] * wc;
                            const QRgb q = pick(m.texture, uv.x(), uv.y());
                            r *= qRed(q) / 255.f, g *= qGreen(q) / 255.f, bl *= qBlue(q) / 255.f, al *= qAlpha(q) / 255.f;
                        }
                        if (clear) { // over what is there already; it keeps its place and direction
                            if (al <= 0.01f)
                                continue;
                            const QRgb o = color[i];
                            auto over = [al](float v, int u) { return int(std::lround(v * al * 255 + u * (1 - al))); };
                            color[i] = qRgba(over(r, qRed(o)), over(g, qGreen(o)), over(bl, qBlue(o)), over(1, qAlpha(o)));
                            if (mine[i] >= 0)
                                continue;
                            if (al < 0.5f)
                                continue;
                        } else {
                            if (al < 0.5f)
                                continue;
                            color[i] = qRgb(int(std::lround(r * 255)), int(std::lround(g * 255)), int(std::lround(bl * 255)));
                        }
                        QVector3D n = shown.way[ia] * wa + shown.way[ib] * wb + shown.way[ic] * wc;
                        if (size > 0) // seen from behind
                            n = -n;
                        n.setY(-n.y());
                        deep[i] = z;
                        way[i] = n.normalized();
                        mine[i] = s.materialOf[t];
                    }
            }
        });
    };
    pass(false);
    if (std::any_of(s.materials.begin(), s.materials.end(), [](const auto& m) { return m.clear; }))
        pass(true);

    // Where a line goes: around the model, where something lies well in front of something else, and along sharp edges
    if (how.line > 0) {
        const float r = float(how.line) * side / kSide / 2, step = 1 / k;
        std::vector<int> edges;
        QMutex lock;
        const QVector3D* const ways = out.way.constData();
        const int* const whats = what.constData();
        const float* const deep = depth.constData();
        bands(side - 1, [&](int top, int bottom) {
            std::vector<int> here;
            auto test = [&](qsizetype i, qsizetype j, bool* faint) -> int { // the pixel the line belongs to
                const bool a = whats[i] >= 0, b = whats[j] >= 0;
                if (a != b)
                    return int(a ? i : j);
                if (!a || !how.inner)
                    return -1;
                const QVector3D &n = ways[i], &m = ways[j];
                const float d = deep[i] - deep[j];
                const float steep = std::max(std::hypot(n.x(), n.y()) / std::max(0.12f, n.z()), std::hypot(m.x(), m.y()) / std::max(0.12f, m.z()));
                const float over = std::abs(d) - steep * step * 2, same = QVector3D::dotProduct(n, m);
                if (over > 0.022f || same < 0.35f)
                    return int(over > 0.022f && d < 0 ? j : i);
                if (over > 0.006f || same < 0.7f || (whats[i] != whats[j] && over > 0)) { // may go on with a clear line, but doesn't make one
                    *faint = true;
                    return int(d < 0 ? j : i);
                }
                return -1;
            };
            for (int y = top; y < bottom; ++y)
                for (int x = 0; x + 1 < side; ++x) {
                    const qsizetype i = qsizetype(y) * side + x;
                    if (whats[i] < 0 && whats[i + 1] < 0 && whats[i + side] < 0)
                        continue;
                    for (qsizetype j : {i + 1, i + side}) {
                        bool faint = false;
                        if (const int e = test(i, j, &faint); e >= 0)
                            here.push_back(e * 2 + faint);
                    }
                }
            QMutexLocker l(&lock);
            edges.insert(edges.end(), here.begin(), here.end());
        });
        std::sort(edges.begin(), edges.end());
        edges = lines(edges, side, int(12.0 * side / kSide));
        const int wide = int(std::ceil(r + 1));
        for (const int e : edges) {
            const int ex = e % side, ey = e / side;
            for (int y = std::max(0, ey - wide); y <= std::min(side - 1, ey + wide); ++y)
                for (int x = std::max(0, ex - wide); x <= std::min(side - 1, ex + wide); ++x) {
                    const float much = std::clamp(r + 0.5f - std::hypot(float(x - ex), float(y - ey)), 0.f, 1.f);
                    const qsizetype i = qsizetype(y) * side + x;
                    if (const int v = int(much * 255); v > out.line[i]) {
                        out.line[i] = uchar(v);
                        out.ink[i] = out.color[e];
                    }
                }
        }
    }
    if (round > 0)
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
                if (const qsizetype i = qsizetype(y) * side + x; what[i] >= 0) {
                    const QVector3D ball = QVector3D((x + 0.5f - half) / k, (y + 0.5f - half) / k, depth[i] + 0.35f).normalized();
                    out.way[i] = (out.way[i] * (1 - round) + ball * round).normalized();
                }
    return out;
}

QImage finish(const Sheet& sh, const Cartoon& how)
{
    QImage out(sh.side, sh.side, QImage::Format_ARGB32_Premultiplied);
    if (out.isNull())
        return out;
    const QVector3D light = QVector3D(float(how.lightX), float(how.lightY), float(how.lightZ)).normalized();
    const double dark = std::clamp(how.dark, 0.0, 1.0);
    uchar* const bits = out.bits();
    const qsizetype stride = out.bytesPerLine();
    bands(sh.side, [&](int top, int bottom) {
        for (int y = top; y < bottom; ++y) {
            QRgb* o = reinterpret_cast<QRgb*>(bits + y * stride);
            for (int x = 0; x < sh.side; ++x) {
                const qsizetype i = qsizetype(y) * sh.side + x;
                QRgb c = sh.color[i];
                if (how.shade && qAlpha(c)) {
                    const double lit = std::clamp((QVector3D::dotProduct(sh.way[i], light) - how.edge) / 0.03 + 0.5, 0.0, 1.0), d = (1 - lit) * dark;
                    if (d > 0) {
                        // (white and grey get a cool grey shadow: with the full tint, eyes turned pink)
                        const int most = std::max({qRed(c), qGreen(c), qBlue(c)}), least = std::min({qRed(c), qGreen(c), qBlue(c)});
                        const double plain = most ? 1 - std::min(1.0, (most - least) * 4.0 / most) : 1;
                        const double r = qRed(c) * (0.74 + 0.02 * plain), g = qGreen(c) * (0.62 + 0.15 * plain), b = qBlue(c) * (0.76 + 0.10 * plain);
                        const double grey = 0.3 * r + 0.59 * g + 0.11 * b;
                        auto mix = [&](double v, int was) { return int(std::lround(was + (std::clamp(grey + (v - grey) * 1.22, 0.0, double(qAlpha(c))) - was) * d)); };
                        c = qRgba(mix(r, qRed(c)), mix(g, qGreen(c)), mix(b, qBlue(c)), qAlpha(c));
                    }
                }
                if (const int l = sh.line[i]) {
                    const QColor ink = how.ink.isValid() ? how.ink : QColor(int(qRed(sh.ink[i]) * 0.38), int(qGreen(sh.ink[i]) * 0.30), int(qBlue(sh.ink[i]) * 0.38));
                    auto over = [l](int v, int was) { return (v * l + was * (255 - l) + 127) / 255; };
                    c = qRgba(over(ink.red(), qRed(c)), over(ink.green(), qGreen(c)), over(ink.blue(), qBlue(c)), over(255, qAlpha(c)));
                }
                o[x] = c;
            }
        }
    });
    return out;
}

QImage draw(const SolidPtr& s, const QMap<QString, double>& dials, const Cartoon& how, int side)
{
    static QMutex lock;
    static QCache<QString, QImage> kept(256 * 1024); // KB
    side = std::clamp(side, 16, 4096);
    QString key = s->id + '/' + QString::number(side) + '/' + how.key();
    for (auto it = dials.begin(); it != dials.end(); ++it)
        if (it.value() != 0)
            key += '/' + it.key() + '=' + QString::number(it.value(), 'f', 4);
    {
        QMutexLocker l(&lock);
        if (const QImage* have = kept.object(key))
            return *have;
    }
    // Twice as large, then made smaller: soft edges
    const QImage img = halved(finish(sheet(*s, dials, how, side * 2), how));
    QMutexLocker l(&lock);
    kept.insert(key, new QImage(img), int(img.sizeInBytes() / 1024) + 1);
    return img;
}

DrawingPtr drawing(const Part& p, const Pose& q)
{
    return Drawing::fromImage(p.name, draw(p.solid, q.dials, p.cartoon, kSide), {}, {-kSide / 2, -kSide / 2});
}

Part part(const SolidPtr& s, const QString& name)
{
    Part p;
    p.id = newId();
    p.name = name;
    p.solid = s;
    Pose q;
    q.dials = s->start;
    p.poses = {q};
    const DrawingPtr now = drawing(p, q);
    p.drawings = {Drawing::cropped(name, now->image, now->at)}; // (its edges become the frame around the part)
    p.pivot = {0, 0};
    p.pivotSet = true;
    return p;
}

QList<std::pair<QString, QString>> jointsToTurn(const Solid& s)
{
    static const char* const known[] = {"Head", "Neck", "Eyes", "Left eye", "Right eye", "Jaw", "Upper chest", "Chest", "Spine", "Hips", "Left shoulder", "Left arm", "Left forearm", "Left hand",
                                        "Right shoulder", "Right arm", "Right forearm", "Right hand", "Left leg", "Left lower leg", "Left foot", "Right leg", "Right lower leg", "Right foot"};
    QList<std::pair<QString, QString>> out;
    for (const char* k : known)
        for (const Solid::Joint& j : s.joints)
            if (j.label == k)
                out.append({j.name, j.label});
    for (const Solid::Joint& j : s.joints)
        if (j.label.isEmpty() && j.moves)
            out.append({j.name, j.name});
    return out;
}

} // namespace Toon
} // namespace Asp

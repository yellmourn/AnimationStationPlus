#include "Morph.h"

#include <QCache>
#include <QMutex>

#include <algorithm>
#include <cmath>

namespace Asp::Morph {
namespace {

double length(const QPointF& v) { return std::hypot(v.x(), v.y()); }

QRectF boxOf(const QList<QPointF>& l)
{
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    for (const QPointF& p : l) {
        x0 = std::min(x0, p.x());
        x1 = std::max(x1, p.x());
        y0 = std::min(y0, p.y());
        y1 = std::max(y1, p.y());
    }
    return {x0, y0, std::max(1e-6, x1 - x0), std::max(1e-6, y1 - y0)};
}

// Mean value coordinates: how a spot inside or outside an outline goes along with it (smooth, and exact on the outline).
QPointF follow(const QPointF& v, const QList<QPointF>& ring, const QList<QPointF>& way)
{
    const int n = int(ring.size());
    auto half = [](const QPointF& a, const QPointF& b) { // tan of half the angle between two directions
        const double cross = a.x() * b.y() - a.y() * b.x(), dot = QPointF::dotProduct(a, b), la = length(a), lb = length(b);
        return std::abs(cross) < 1e-12 * la * lb ? 0 : (la * lb - dot) / cross;
    };
    double sum = 0;
    QPointF out;
    for (int i = 0; i < n; ++i) {
        const QPointF d = ring[i] - v, next = ring[(i + 1) % n] - v, before = ring[(i + n - 1) % n] - v;
        const double r = length(d), e = length(next - d);
        if (r < 1e-6)
            return way[i];
        // On the line between two points
        if (const double cross = d.x() * next.y() - d.y() * next.x(); std::abs(cross) < 1e-9 * std::max(1.0, e * e) && QPointF::dotProduct(d, next) < 0)
            return way[i] + (way[(i + 1) % n] - way[i]) * (r / std::max(1e-9, e));
        const double w = (half(before, d) + half(d, next)) / r;
        sum += w;
        out += way[i] * w;
    }
    return std::abs(sum) < 1e-12 ? QPointF() : out / sum;
}

struct Side {
    Bending::Mesh mesh;    // at rest
    QList<QPointF> way;    // how far every corner goes until the outline is that of the other drawing
};
struct Pair {
    Side side[2];
};

Side side(const Drawing& d, const QList<QPointF>& own, const QList<QPointF>& other)
{
    Side s;
    s.mesh = Bending::mesh(d, {}, {});
    s.way.reserve(s.mesh.src.size());
    QList<QPointF> way;
    for (int i = 0; i < own.size(); ++i)
        way.append(other[i] - own[i]);
    for (const QPointF& v : std::as_const(s.mesh.src))
        s.way.append(way.isEmpty() ? QPointF() : follow(v, own, way));
    return s;
}

std::shared_ptr<const Pair> pair(const DrawingPtr& a, const DrawingPtr& b)
{
    static QMutex lock;
    static QCache<QString, std::shared_ptr<const Pair>> kept(64 * 1024); // KB
    const QString key = a->id + '/' + b->id;
    QMutexLocker l(&lock);
    if (const auto* have = kept.object(key))
        return *have;
    const Match m = match(outline(*a, 180), outline(*b, 180));
    auto p = std::make_shared<Pair>();
    p->side[0] = side(*a, m.a, m.b);
    p->side[1] = side(*b, m.b, m.a);
    kept.insert(key, new std::shared_ptr<const Pair>(p), int((p->side[0].way.size() + p->side[1].way.size()) * 3 * sizeof(QPointF) / 1024) + 1);
    return p;
}

} // namespace

QList<QPointF> outline(const Drawing& d, int count)
{
    int level = 0;
    const QImage img = d.reduced(std::min(1.0, 400.0 / std::max({1, d.image.width(), d.image.height()})), &level);
    const int w = img.width() + 2, h = img.height() + 2;
    QList<int> piece(qsizetype(w) * h, -1); // -1 = something not looked at yet, 0 = nothing
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (x == 0 || y == 0 || x == w - 1 || y == h - 1 || qAlpha(reinterpret_cast<const QRgb*>(img.constScanLine(y - 1))[x - 1]) < 110)
                piece[y * w + x] = 0;
    int pieces = 0, best = 0, start = -1;
    qsizetype most = 0;
    for (int i = 0; i < piece.size(); ++i) {
        if (piece[i] != -1)
            continue;
        ++pieces;
        qsizetype size = 0;
        QList<int> todo{i};
        piece[i] = pieces;
        while (!todo.isEmpty()) {
            const int k = todo.takeLast();
            ++size;
            for (int n : {k - 1, k + 1, k - w, k + w, k - w - 1, k - w + 1, k + w - 1, k + w + 1})
                if (piece[n] == -1) {
                    piece[n] = pieces;
                    todo.append(n);
                }
        }
        if (size > most) {
            most = size;
            best = pieces;
            start = i; // its topmost pixel
        }
    }
    if (start < 0)
        return {};
    // Along the edges between the pixels, what is there always on the right: every edge once, also around a single pixel
    static const int dx[] = {1, 0, -1, 0}, dy[] = {0, 1, 0, -1};
    auto in = [&](int x, int y) { return piece[y * w + x] == best; };
    int x = start % w, y = start / w, dir = 0; // a corner: the top left one of that pixel
    const int x0 = x, y0 = y;
    QList<QPointF> line;
    const double k = double(1 << level);
    do {
        line.append(QPointF(x - 1, y - 1) * k + QPointF(d.at));
        x += dx[dir];
        y += dy[dir];
        // the two pixels ahead, left and right of the way
        const int lx = x + (dir == 0 || dir == 3 ? (dir == 0 ? 0 : -1) : (dir == 1 ? 0 : -1)), ly = y + (dir == 0 ? -1 : dir == 1 ? 0 : dir == 2 ? 0 : -1);
        const int rx = x + (dir == 0 ? 0 : dir == 1 ? -1 : dir == 2 ? -1 : 0), ry = y + (dir == 0 ? 0 : dir == 1 ? 0 : dir == 2 ? -1 : -1);
        if (in(lx, ly))
            dir = (dir + 3) % 4;
        else if (!in(rx, ry))
            dir = (dir + 1) % 4;
    } while ((x != x0 || y != y0 || dir != 0) && line.size() < piece.size() * 4);
    // The steps of the pixels smoothed away
    const int n = int(line.size()), reach = std::min(3, (n - 1) / 4);
    QList<QPointF> soft;
    soft.reserve(n);
    for (int i = 0; i < n; ++i) {
        QPointF s;
        for (int o = -reach; o <= reach; ++o)
            s += line[((i + o) % n + n) % n];
        soft.append(s / (2 * reach + 1));
    }
    double whole = 0;
    for (int i = 0; i < n; ++i)
        whole += length(soft[(i + 1) % n] - soft[i]);
    QList<QPointF> out;
    double gone = 0;
    for (int i = 0; i < n && out.size() < count; ++i) {
        const QPointF a = soft[i], b = soft[(i + 1) % n];
        const double step = length(b - a);
        while (out.size() < count && whole * out.size() / count <= gone + step)
            out.append(step > 0 ? a + (b - a) * ((whole * out.size() / count - gone) / step) : a);
        gone += step;
    }
    return out;
}

Match match(const QList<QPointF>& a, const QList<QPointF>& b)
{
    const int n = int(std::min(a.size(), b.size()));
    if (n < 8 || a.size() != b.size())
        return {};
    // Alike = the same place in its box and the same direction
    struct Spot {
        double x, y, dx, dy;
    };
    auto spots = [n](const QList<QPointF>& l) {
        const QRectF r = boxOf(l);
        QList<Spot> s;
        for (int i = 0; i < n; ++i) {
            const QPointF d = l[(i + 2) % n] - l[(i + n - 2) % n];
            const double len = std::max(1e-9, length(d));
            s.append({(l[i].x() - r.x()) / r.width(), (l[i].y() - r.y()) / r.height(), d.x() / len, d.y() / len});
        }
        return s;
    };
    const QList<Spot> sa = spots(a), sb = spots(b);
    auto cost = [&](int i, int j) {
        const Spot &p = sa[i % n], &q = sb[j % n];
        return (p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + 0.06 * (1 - p.dx * q.dx - p.dy * q.dy);
    };
    // Where to begin: the shift that fits best when nothing is stretched, and some around it
    QList<std::pair<double, int>> shifts;
    for (int s = 0; s < n; ++s) {
        double c = 0;
        for (int i = 0; i < n; i += 3)
            c += cost(i, i + s);
        shifts.append({c, s});
    }
    std::sort(shifts.begin(), shifts.end());
    QList<int> starts;
    for (int k = 0; k < 1; ++k)
        for (int o = -n / 10; o <= n / 10; o += 2)
            starts.append(((shifts[k].second + o) % n + n) % n);
    double best = 1e30;
    QList<std::pair<int, int>> way;
    const int band = n / 3;
    QList<double> sum((n + 1) * (n + 1));
    QList<char> from((n + 1) * (n + 1));
    for (int s : std::as_const(starts)) { // one step along one outline is one or two along the other, so no spot is used twice
        std::fill(sum.begin(), sum.end(), 1e30);
        sum[0] = cost(0, s);
        for (int i = 1; i <= n; ++i)
            for (int j = std::max(1, i - band); j <= std::min(n, i + band); ++j) {
                double c = sum[(i - 1) * (n + 1) + j - 1];
                char f = 0;
                if (i > 1)
                    if (const double d = sum[(i - 2) * (n + 1) + j - 1] + 0.004; d < c)
                        c = d, f = 1;
                if (j > 1)
                    if (const double d = sum[(i - 1) * (n + 1) + j - 2] + 0.004; d < c)
                        c = d, f = 2;
                if (c < 1e29) {
                    sum[i * (n + 1) + j] = c + cost(i, j + s) * (f ? 1.5 : 1);
                    from[i * (n + 1) + j] = f;
                }
            }
        if (const double c = sum[n * (n + 1) + n]; c < best) {
            best = c;
            way.clear();
            for (int i = n, j = n; i > 0 && j > 0;) {
                way.prepend({i % n, (j + s) % n});
                const char f = from[i * (n + 1) + j];
                i -= f == 1 ? 2 : 1;
                j -= f == 2 ? 2 : 1;
            }
        }
    }
    Match m;
    for (const auto& [i, j] : std::as_const(way)) {
        m.a.append(a[i]);
        m.b.append(b[j]);
    }
    return m;
}

Bending::Mesh mesh(const DrawingPtr& from, const DrawingPtr& to, double t, const Bend& b, const Pose& p)
{
    const bool turned = to->id < from->id; // (kept only one way around)
    const auto both = turned ? pair(to, from) : pair(from, to);
    const Side& s = both->side[turned ? 1 : 0];
    Bending::Mesh m = s.mesh;
    const bool bent = Bending::isBent(b, p);
    for (int i = 0; i < m.dst.size(); ++i) {
        const QPointF q = m.src[i] + s.way[i] * t;
        m.dst[i] = bent ? Bending::map(b, p, q) : q;
    }
    return m;
}

double second(double t)
{
    const double x = std::clamp((t - 0.42) / 0.16, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

bool on(const Part& part, const Pose& p)
{
    const auto n = part.drawings.size();
    return p.blend > 0 && p.blend < 1 && p.blendFrom >= 0 && p.blendFrom < n && p.blendTo >= 0 && p.blendTo < n && p.blendFrom != p.blendTo
        && !part.drawings[p.blendFrom]->empty() && !part.drawings[p.blendTo]->empty();
}

} // namespace Asp::Morph

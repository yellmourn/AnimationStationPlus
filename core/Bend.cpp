#include "Bend.h"

#include <QLineF>
#include <QVarLengthArray>

#include <optional>

#include <algorithm>
#include <cmath>

namespace Asp::Bending {
namespace {

QPointF turned(const QPointF& p, const QPointF& around, double degrees)
{
    const double a = degrees * M_PI / 180, c = std::cos(a), s = std::sin(a);
    const QPointF d = p - around;
    return around + QPointF(d.x() * c - d.y() * s, d.x() * s + d.y() * c);
}
double length(const QPointF& v) { return std::hypot(v.x(), v.y()); }
double angleOf(const QPointF& v) { return std::atan2(v.y(), v.x()) * 180 / M_PI; }
double shortWay(double a) { return std::remainder(a, 360.0); }

double toSegment(const QPointF& p, const QPointF& a, const QPointF& b)
{
    const QPointF d = b - a;
    const double len = QPointF::dotProduct(d, d), t = len > 0 ? std::clamp(QPointF::dotProduct(p - a, d) / len, 0.0, 1.0) : 0;
    return length(a + d * t - p);
}

bool under(const Bend& b, int i, int of) // does bone i grow from bone `of` (or is it that one)?
{
    for (int guard = 0; i > 0 && guard < 1000; ++guard) {
        if (i == of)
            return true;
        i = b.parents.value(i, -1);
    }
    return false;
}

// Every bone turns what belongs to it around the joint it starts from, the outermost first. Close to the joint a point
// belongs partly to both sides: its share goes evenly with the direction it lies in, so the inside of an elbow doesn't fold
// over and the outside doesn't collapse.
struct Near { // how near a spot is to every bone, in widths of its shape, and whether that shape lets it go along (1 = yes)
    QVarLengthArray<double, 32> dist, in;
    Near(const Bend& b, const QPointF& at) : dist(b.points.size()), in(b.points.size())
    {
        const bool shaped = b.around.size() == b.points.size();
        for (int k = 1; k < b.points.size(); ++k) {
            const QPointF a = b.points[b.parents[k]], d = b.points[k] - a, v = at - a;
            dist[k] = toSegment(at, a, b.points[k]);
            in[k] = 1;
            if (!shaped)
                continue;
            const Envelope& e = b.around[k];
            const double len = length(d), t = len > 0 ? std::clamp(QPointF::dotProduct(v, d) / (len * len), 0.0, 1.0) : 0;
            // 1 = beside it on the right, -1 = on the left; past its ends one side goes over into the other
            const double side = dist[k] > 1e-9 && len > 0 ? std::clamp((d.x() * v.y() - d.y() * v.x()) / len / dist[k], -1.0, 1.0) : 0;
            const double left = e.left[0] + (e.left[1] - e.left[0]) * t, right = e.right[0] + (e.right[1] - e.right[0]) * t;
            const double wide = left + (right - left) * (side + 1) / 2, u = dist[k] / std::max(wide, 1e-3);
            if (e.only) {
                const double x = std::clamp((1.35 - u) / 0.35, 0.0, 1.0);
                in[k] = x * x * (3 - 2 * x);
            }
            dist[k] = in[k] > 1e-6 ? std::min(1e20, u / in[k]) : 1e20;
        }
    }
    double share(const Bend& b, int i) const // how much of the turn of bone i a spot takes part in
    {
        double own = 1e30, other = 1e30, inside = 0;
        for (int k = 1; k < b.points.size(); ++k) {
            const bool mine = under(b, k, i);
            double& d = mine ? own : other;
            d = std::min(d, dist[k]);
            if (mine)
                inside = std::max(inside, in[k]);
        }
        double share = 1;
        if (other < 1e29) {
            if (own <= other)
                share = other > 0 ? 1 - std::asin(std::min(1.0, own / other)) / M_PI : 0.5;
            else
                share = own > 0 ? std::asin(std::min(1.0, other / own)) / M_PI : 0.5;
            share = std::clamp((share - 0.5) * (1 + (b.stiff - 1) / 2) + 0.5, 0.0, 1.0);
            share *= share * (3 - 2 * share); // (no crease where it begins to bend)
        }
        return share * inside;
    }
};

QPointF bones(const Bend& b, const Pose& p, const QPointF& at)
{
    QPointF q = at;
    std::optional<Near> near;
    for (int i = int(b.points.size()) - 1; i > 0; --i) {
        const double angle = p.bent(i).x();
        if (angle == 0)
            continue;
        if (!near)
            near.emplace(b, at);
        q = turned(q, b.points[b.parents[i]], angle * near->share(b, i));
    }
    return q;
}

// Moving least squares: every pin pulls, near ones more, and the picture stays as rigid as it can.
QPointF pins(const Bend& b, const Pose& p, const QPointF& v)
{
    const int n = int(b.points.size());
    if (n == 1)
        return v + p.bent(0);
    double sum = 0;
    QPointF from, to;
    QVarLengthArray<double, 64> w(n);
    for (int i = 0; i < n; ++i) {
        const QPointF d = b.points[i] - v;
        const double dd = QPointF::dotProduct(d, d);
        if (dd < 1e-8)
            return b.points[i] + p.bent(i);
        w[i] = 1 / dd;
        sum += w[i];
        from += b.points[i] * w[i];
        to += (b.points[i] + p.bent(i)) * w[i];
    }
    from /= sum;
    to /= sum;
    const QPointF d = v - from;
    QPointF r;
    for (int i = 0; i < n; ++i) {
        const QPointF a = b.points[i] - from, c = b.points[i] + p.bent(i) - to;
        const double along = QPointF::dotProduct(a, d), across = a.x() * d.y() - a.y() * d.x();
        r += QPointF(c.x() * along - c.y() * across, c.x() * across + c.y() * along) * w[i];
    }
    const double len = length(r);
    return len < 1e-12 ? to + d : to + r * (length(d) / len);
}

// A smooth surface through the points of the grid.
QPointF gridded(const Bend& b, const Pose& p, const QPointF& v)
{
    if (b.cols < 2 || b.rows < 2 || b.points.size() != b.cols * b.rows)
        return v;
    const QPointF a = b.points.first(), z = b.points.last();
    const double w = z.x() - a.x(), h = z.y() - a.y();
    if (w <= 0 || h <= 0)
        return v;
    auto weights = [](double t, int n, int* first, double* k) {
        t = std::clamp(t, 0.0, 1.0) * (n - 1);
        const int i = std::min(int(t), n - 2);
        const double u = t - i, u2 = u * u, u3 = u2 * u;
        *first = i - 1;
        k[0] = -0.5 * u3 + u2 - 0.5 * u;
        k[1] = 1.5 * u3 - 2.5 * u2 + 1;
        k[2] = -1.5 * u3 + 2 * u2 + 0.5 * u;
        k[3] = 0.5 * u3 - 0.5 * u2;
    };
    int i0, j0;
    double kx[4], ky[4];
    weights((v.x() - a.x()) / w, b.cols, &i0, kx);
    weights((v.y() - a.y()) / h, b.rows, &j0, ky);
    auto across = [&](int i, int j) -> QPointF { // past the edge it goes on straight
        if (i < 0)
            return 2 * p.bent(j * b.cols) - p.bent(j * b.cols + 1);
        if (i >= b.cols)
            return 2 * p.bent(j * b.cols + b.cols - 1) - p.bent(j * b.cols + b.cols - 2);
        return p.bent(j * b.cols + i);
    };
    auto value = [&](int i, int j) -> QPointF {
        if (j < 0)
            return 2 * across(i, 0) - across(i, 1);
        if (j >= b.rows)
            return 2 * across(i, b.rows - 1) - across(i, b.rows - 2);
        return across(i, j);
    };
    QPointF off;
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            off += value(i0 + x, j0 + y) * (kx[x] * ky[y]);
    return v + off;
}

template<typename F>
void triangles(const Mesh& m, F&& each)
{
    for (int j = 0; j < m.rows; ++j)
        for (int i = 0; i < m.cols; ++i) {
            if (!m.used[j * m.cols + i])
                continue;
            const int a = j * (m.cols + 1) + i, b = a + 1, c = a + m.cols + 1, d = c + 1;
            each(a, b, d);
            each(a, d, c);
        }
}

} // namespace

// Shoulder a, elbow b, hand e: where the elbow goes when the hand goes to t.
QPointF elbow(const QPointF& a, const QPointF& b, const QPointF& e, const QPointF& t, bool other)
{
    const double u = length(b - a), l = length(e - b);
    double d = length(t - a);
    const double cross = (b - a).x() * (e - b).y() - (b - a).y() * (e - b).x();
    double side = cross < -1e-3 * u * l ? -1 : 1;
    if (other)
        side = -side;
    const QPointF dir = d > 1e-9 ? (t - a) / d : QPointF(1, 0);
    d = std::clamp(d, std::abs(u - l) + 1e-6, std::max(std::abs(u - l) + 1e-6, u + l - 1e-6));
    const double x = (u * u - l * l + d * d) / (2 * d), y = std::sqrt(std::max(0.0, u * u - x * x));
    return a + dir * x + QPointF(-dir.y(), dir.x()) * (-side * y);
}

QPointF map(const Bend& b, const Pose& p, const QPointF& at)
{
    if (!b.any() || p.bend.isEmpty())
        return at;
    switch (b.kind) {
    case Bend::Grid: return gridded(b, p, at);
    case Bend::Pins: return pins(b, p, at);
    case Bend::Bones: return bones(b, p, at);
    default: return at;
    }
}

bool isBent(const Bend& b, const Pose& p)
{
    if (b.any())
        for (int i = 0; i < b.points.size(); ++i)
            if (!p.bent(i).isNull())
                return true;
    return false;
}

QPointF unmap(const Bend& b, const Pose& p, const QPointF& at)
{
    if (!isBent(b, p))
        return at;
    // From the best of many starting places, step by step towards the point that lands there.
    double left = at.x(), right = at.x(), top = at.y(), bottom = at.y();
    for (const QPointF& q : b.points) {
        left = std::min(left, q.x());
        right = std::max(right, q.x());
        top = std::min(top, q.y());
        bottom = std::max(bottom, q.y());
    }
    QPointF best = at;
    double far = length(map(b, p, at) - at);
    for (int j = 0; j <= 16; ++j)
        for (int i = 0; i <= 16; ++i) {
            const QPointF q(left + (right - left) * i / 16, top + (bottom - top) * j / 16);
            const double d = length(map(b, p, q) - at);
            if (d < far) {
                far = d;
                best = q;
            }
        }
    for (int k = 0; k < 40 && far > 1e-6; ++k) {
        const double h = 0.01;
        const QPointF m = map(b, p, best), dx = (map(b, p, best + QPointF(h, 0)) - m) / h, dy = (map(b, p, best + QPointF(0, h)) - m) / h, e = at - m;
        const double det = dx.x() * dy.y() - dy.x() * dx.y();
        QPointF step = std::abs(det) < 1e-9 ? e : QPointF((e.x() * dy.y() - dy.x() * e.y()) / det, (dx.x() * e.y() - e.x() * dx.y()) / det);
        bool better = false;
        for (int t = 0; t < 8 && !better; ++t) {
            const double d = length(map(b, p, best + step) - at);
            if (d < far) {
                best += step;
                far = d;
                better = true;
            }
            step /= 2;
        }
        if (!better)
            break;
    }
    return best;
}

QTransform at(const Bend& b, const Pose& p, const QPointF& spot)
{
    if (!isBent(b, p))
        return {};
    // How a small cross on the spot is turned
    const double h = 2;
    const QPointF to = map(b, p, spot);
    const QPointF x = map(b, p, spot + QPointF(h, 0)) - map(b, p, spot - QPointF(h, 0)), y = map(b, p, spot + QPointF(0, h)) - map(b, p, spot - QPointF(0, h));
    QTransform t;
    t.translate(to.x(), to.y());
    t.rotate(std::atan2(x.y() - y.x(), x.x() + y.y()) * 180 / M_PI);
    t.translate(-spot.x(), -spot.y());
    return t;
}

QList<QPointF> joints(const Bend& b, const Pose& p)
{
    QList<QPointF> out = b.points;
    if (b.kind != Bend::Bones) {
        for (int i = 0; i < out.size(); ++i)
            out[i] += p.bent(i);
        return out;
    }
    for (int i = int(out.size()) - 1; i > 0; --i) // the outermost first, around the joints as they are at rest
        for (int k = i; k < out.size(); ++k)
            if (under(b, k, i))
                out[k] = turned(out[k], b.points[b.parents[i]], p.bent(i).x());
    return out;
}

Bend grid(const QRectF& r, int cols, int rows)
{
    Bend b;
    b.kind = Bend::Grid;
    b.cols = std::clamp(cols, 2, 12);
    b.rows = std::clamp(rows, 2, 12);
    for (int j = 0; j < b.rows; ++j)
        for (int i = 0; i < b.cols; ++i)
            b.points.append(r.topLeft() + QPointF(r.width() * i / (b.cols - 1), r.height() * j / (b.rows - 1)));
    return b;
}

int addPoint(Part* part, const QPointF& rest, int parent)
{
    Bend& b = part->bend;
    const int i = int(b.points.size());
    if (b.kind == Bend::Pins && i > 0)
        for (Pose& p : part->poses)
            p.setBent(i, map(b, p, rest) - rest);
    else
        for (Pose& p : part->poses)
            if (p.bend.size() > i)
                p.bend.resize(i);
    if (!b.around.isEmpty())
        b.around.append(b.around.last());
    b.points.append(rest);
    if (b.kind == Bend::Bones)
        b.parents.append(i == 0 ? -1 : std::clamp(parent, 0, i - 1));
    return i;
}

void removePoint(Part* part, int at)
{
    Bend& b = part->bend;
    QList<int> gone;
    for (int i = 0; i < b.points.size(); ++i)
        if (i == at || (b.kind == Bend::Bones && (at == 0 || under(b, i, at))))
            gone.append(i);
    for (int k = int(gone.size()) - 1; k >= 0; --k) {
        const int i = gone[k];
        b.points.removeAt(i);
        if (i < b.around.size())
            b.around.removeAt(i);
        if (b.kind == Bend::Bones) {
            b.parents.removeAt(i);
            for (int& p : b.parents)
                if (p > i)
                    --p;
        }
        for (Pose& p : part->poses)
            if (p.bend.size() > i)
                p.bend.removeAt(i);
    }
}

Mesh mesh(const Drawing& d, const Bend& b, const Pose& p)
{
    Mesh m;
    // (one see-through pixel more on every side: the edge of the picture gets soft)
    const QRect r = d.rect().adjusted(-1, -1, 1, 1);
    const double cell = std::clamp(std::max(r.width(), r.height()) / 90.0, 4.0, 40.0);
    m.cols = std::max(1, int(std::ceil(r.width() / cell)));
    m.rows = std::max(1, int(std::ceil(r.height() / cell)));
    auto x = [&](int i) { return r.left() + int(std::lround(double(r.width()) * i / m.cols)); };
    auto y = [&](int j) { return r.top() + int(std::lround(double(r.height()) * j / m.rows)); };
    int level = 0;
    const QImage small = d.reduced(2.0 / cell, &level); // enough to see where something is
    m.used.reserve(m.cols * m.rows);
    for (int j = 0; j < m.rows; ++j)
        for (int i = 0; i < m.cols; ++i) {
            const int x0 = std::max(0, (x(i) - d.at.x() - 1) >> level), x1 = std::min(small.width() - 1, (x(i + 1) - d.at.x() + 1) >> level);
            const int y0 = std::max(0, (y(j) - d.at.y() - 1) >> level), y1 = std::min(small.height() - 1, (y(j + 1) - d.at.y() + 1) >> level);
            bool any = false;
            for (int v = y0; v <= y1 && !any; ++v) {
                const QRgb* l = reinterpret_cast<const QRgb*>(small.constScanLine(v));
                for (int u = x0; u <= x1 && !any; ++u)
                    any = qAlpha(l[u]) > 0;
            }
            m.used.append(any);
        }
    m.src.reserve((m.cols + 1) * (m.rows + 1));
    m.dst.reserve((m.cols + 1) * (m.rows + 1));
    for (int j = 0; j <= m.rows; ++j)
        for (int i = 0; i <= m.cols; ++i) {
            const QPointF s(x(i), y(j));
            m.src.append(s);
            m.dst.append(map(b, p, s));
        }
    return m;
}

bool Mesh::find(const QPointF& p, QPointF* out) const
{
    bool any = false;
    triangles(*this, [&](int a, int b, int c) {
        const QPointF A = dst[a], B = dst[b], C = dst[c];
        const double den = (B.y() - C.y()) * (A.x() - C.x()) + (C.x() - B.x()) * (A.y() - C.y());
        if (std::abs(den) < 1e-12)
            return;
        const double u = ((B.y() - C.y()) * (p.x() - C.x()) + (C.x() - B.x()) * (p.y() - C.y())) / den;
        const double v = ((C.y() - A.y()) * (p.x() - C.x()) + (A.x() - C.x()) * (p.y() - C.y())) / den, w = 1 - u - v;
        if (u < -1e-9 || v < -1e-9 || w < -1e-9)
            return;
        any = true;
        *out = src[a] * u + src[b] * v + src[c] * w;
    });
    return any;
}

QImage draw(const Drawing& d, const Mesh& m, const QTransform& to, const QRect& within, QPoint* origin)
{
    QList<QPointF> at;
    at.reserve(m.dst.size());
    double left = 1e30, top = 1e30, right = -1e30, bottom = -1e30, larger = 0;
    for (const QPointF& p : m.dst)
        at.append(to.map(p));
    triangles(m, [&](int a, int b, int c) {
        for (int i : {a, b, c}) {
            left = std::min(left, at[i].x());
            right = std::max(right, at[i].x());
            top = std::min(top, at[i].y());
            bottom = std::max(bottom, at[i].y());
        }
        const double s = QLineF(m.src[a], m.src[b]).length() + QLineF(m.src[a], m.src[c]).length();
        if (s > 0)
            larger = std::max(larger, (QLineF(at[a], at[b]).length() + QLineF(at[a], at[c]).length()) / s);
    });
    if (left > right)
        return {};
    auto whole = [](double v) { return int(std::clamp(v, -1e8, 1e8)); };
    const QRect area = QRect(QPoint(whole(std::floor(left)), whole(std::floor(top))), QPoint(whole(std::ceil(right)), whole(std::ceil(bottom)))) & within;
    if (area.isEmpty())
        return {};
    *origin = area.topLeft();
    QImage out(area.size(), QImage::Format_ARGB32_Premultiplied);
    if (out.isNull())
        return {};
    out.fill(Qt::transparent);
    int level = 0;
    const QImage pic = d.reduced(larger, &level);
    const double k = 1.0 / (1 << level);
    const int pw = pic.width(), ph = pic.height();
    const uchar* bits = pic.constBits();
    const qsizetype line = pic.bytesPerLine(), targetLine = out.bytesPerLine();
    uchar* target = out.bits();
    // Corners on a fine grid of whole numbers: triangles that share an edge never leave a gap or draw a pixel twice.
    constexpr qint64 one = 256;
    struct Corner {
        qint64 x, y;
        double u, v; // place in the picture
    };
    auto corner = [&](int i) {
        return Corner{std::llround(std::clamp(at[i].x() - area.x(), -1e6, 1e6) * one), std::llround(std::clamp(at[i].y() - area.y(), -1e6, 1e6) * one),
                      (m.src[i].x() - d.at.x()) * k, (m.src[i].y() - d.at.y()) * k};
    };
    triangles(m, [&](int ia, int ib, int ic) {
        const Corner a = corner(ia);
        Corner b = corner(ib), c = corner(ic);
        qint64 size = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (size == 0)
            return;
        if (size < 0) { // folded over
            std::swap(b, c);
            size = -size;
        }
        const int x0 = int(std::max<qint64>(0, std::min({a.x, b.x, c.x}) / one - 1)), x1 = int(std::min<qint64>(area.width() - 1, std::max({a.x, b.x, c.x}) / one + 1));
        const int y0 = int(std::max<qint64>(0, std::min({a.y, b.y, c.y}) / one - 1)), y1 = int(std::min<qint64>(area.height() - 1, std::max({a.y, b.y, c.y}) / one + 1));
        auto rule = [](const Corner& p, const Corner& q) -> qint64 { return q.y < p.y || (q.y == p.y && q.x > p.x) ? 0 : -1; };
        const qint64 ra = rule(b, c), rb = rule(c, a), rc = rule(a, b);
        const double inv = 1.0 / double(size);
        for (int y = y0; y <= y1; ++y) {
            const qint64 px = x0 * one + one / 2, py = y * one + one / 2;
            QRgb* o = reinterpret_cast<QRgb*>(target + y * targetLine);
            auto side = [&](const Corner& p, const Corner& q) { return (q.x - p.x) * (py - p.y) - (q.y - p.y) * (px - p.x); };
            qint64 wa = side(b, c), wb = side(c, a), wc = side(a, b);
            const qint64 da = -(c.y - b.y) * one, db = -(a.y - c.y) * one, dc = -(b.y - a.y) * one;
            for (int x = x0; x <= x1; ++x, wa += da, wb += db, wc += dc) {
                if (((wa + ra) | (wb + rb) | (wc + rc)) < 0)
                    continue;
                const double fa = wa * inv, fb = wb * inv, fc = wc * inv;
                const double u = a.u * fa + b.u * fb + c.u * fc - 0.5, v = a.v * fa + b.v * fb + c.v * fc - 0.5;
                const int iu = int(std::floor(u)), iv = int(std::floor(v)), fu = int((u - iu) * 256), fv = int((v - iv) * 256);
                auto pixel = [&](int xx, int yy) -> QRgb {
                    return uint(xx) < uint(pw) && uint(yy) < uint(ph) ? reinterpret_cast<const QRgb*>(bits + yy * line)[xx] : 0;
                };
                const QRgb p00 = pixel(iu, iv), p10 = pixel(iu + 1, iv), p01 = pixel(iu, iv + 1), p11 = pixel(iu + 1, iv + 1);
                if (!(p00 | p10 | p01 | p11))
                    continue;
                const uint w00 = uint((256 - fu) * (256 - fv)), w10 = uint(fu * (256 - fv)), w01 = uint((256 - fu) * fv), w11 = uint(fu * fv);
                auto mix = [&](int s) { return (((p00 >> s) & 255) * w00 + ((p10 >> s) & 255) * w10 + ((p01 >> s) & 255) * w01 + ((p11 >> s) & 255) * w11 + 32768) >> 16; };
                QRgb now = (mix(24) << 24) | (mix(16) << 16) | (mix(8) << 8) | mix(0);
                if (o[x] && qAlpha(now) < 255) { // over what a fold already put there
                    const uint keep = 255 - uint(qAlpha(now)), was = o[x];
                    auto over = [&](int s) { return std::min(255u, ((now >> s) & 255) + (((was >> s) & 255) * keep + 127) / 255); };
                    now = (over(24) << 24) | (over(16) << 16) | (over(8) << 8) | over(0);
                }
                o[x] = now;
            }
        }
    });
    return out;
}

QList<double> shares(const Bend& b, const QPointF& at)
{
    const int n = int(b.points.size());
    QList<double> w(n, 0.0);
    if (b.kind != Bend::Bones || n < 2)
        return QList<double>(std::max(1, n), 1.0);
    const Near near(b, at);
    w[0] = 1;
    for (int i = 1; i < n; ++i) { // what a bone takes along, its children take from it
        w[i] = near.share(b, i);
        const int up = b.parents[i];
        w[up] = std::max(0.0, w[up] - w[i]);
    }
    return w;
}

bool isHand(const Scene& s, int i)
{
    const Part& p = s.parts[i];
    const auto above = givesWay(s, i);
    if (above.size() < 2)
        return false;
    return above.size() == 2 || p.role.startsWith("hand") || p.role.startsWith("foot") || p.role == "head";
}

QList<int> givesWay(const Scene& s, int part)
{
    QList<int> out;
    const int most = s.parts[part].pulls;
    for (int i = s.parentOf(part), guard = 0; i >= 0 && guard < 256 && most >= 0; i = s.parentOf(i), ++guard) {
        const Part& p = s.parts[i];
        if (p.kind == Part::Base || (most > 0 && out.size() == most))
            break;
        int children = 0; // (pictures that only lie on a bone don't count)
        for (const Part& c : s.parts)
            children += c.parent == p.id && (p.kind != Part::Bone || c.kind == Part::Bone);
        // Where a body begins: a bone with several others on it, or a picture with several on it that is attached to nothing
        if (most == 0 && (p.kind == Part::Bone ? children > 1 : (s.parentOf(i) < 0 && children > 1) || out.size() == 2))
            break;
        out.append(i);
    }
    return out;
}

QPointF grip(const Scene& s, int i)
{
    const Part& p = s.parts[i];
    if (p.kind == Part::Bone)
        return isHand(s, i) ? p.pivot : p.tip;
    return p.bend.kind == Bend::Bones && !p.bend.skin() && p.bend.points.size() > 2 ? p.bend.points.last() : p.pivot;
}

double median(QList<double> v)
{
    if (v.isEmpty())
        return 0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

namespace {
// A row of joints in a plane. Every length stays as it is; only the angles change, each within its limits.
struct Arm {
    QList<QPointF> at;                // the joints, the topmost first, and then the end that is pulled
    QList<double> angle, low, high, sign; // degrees; sign -1 = this one turns the other way around (mirrored)
    int count() const { return int(angle.size()); }
    double reach() const
    {
        double d = 0;
        for (int i = 0; i + 1 < at.size(); ++i)
            d += length(at[i + 1] - at[i]);
        return d;
    }
    double turn(int k, double by) // as far as it may; returns how far
    {
        const double to = std::clamp(angle[k] + by, low[k], high[k]), done = to - angle[k];
        angle[k] = to;
        for (int i = k + 1; i < at.size(); ++i)
            at[i] = turned(at[i], at[k], done * sign[k]);
        return done;
    }
    void toward(int k, const QPointF& from, const QPointF& to) { turn(k, shortWay(angleOf(to - at[k]) - angleOf(from - at[k])) * sign[k]); }

    // Step by step: every joint turns a little, those that help most the most.
    void creep(const QPointF& goal)
    {
        const double size = std::max(1e-6, reach());
        Arm best = *this;
        double least = length(goal - at.last());
        for (int round = 0; round < 300 && least > size * 1e-5; ++round) {
            QPointF e = goal - at.last();
            if (length(e) > size / 4)
                e *= size / 4 / length(e);
            QVarLengthArray<bool, 16> stuck(count());
            std::fill(stuck.begin(), stuck.end(), false);
            QVarLengthArray<double, 16> by(count());
            for (bool again = true; again;) {
                again = false;
                double a = size * size * 2e-4, b = 0, d = a;
                for (int k = 0; k < count(); ++k)
                    if (!stuck[k]) {
                        const QPointF r = at.last() - at[k], j(-r.y(), r.x());
                        a += j.x() * j.x();
                        b += j.x() * j.y();
                        d += j.y() * j.y();
                    }
                const double det = a * d - b * b;
                const QPointF y((d * e.x() - b * e.y()) / det, (a * e.y() - b * e.x()) / det);
                for (int k = 0; k < count() && !again; ++k) {
                    const QPointF r = at.last() - at[k];
                    by[k] = stuck[k] ? 0 : std::clamp((-r.y() * y.x() + r.x() * y.y()) * 180 / M_PI * sign[k], -20.0, 20.0);
                    if (!stuck[k] && ((angle[k] >= high[k] - 1e-9 && by[k] > 0) || (angle[k] <= low[k] + 1e-9 && by[k] < 0)))
                        stuck[k] = again = true; // at its end: the others do it
                }
            }
            double moved = 0;
            for (int k = count() - 1; k >= 0; --k)
                moved += std::abs(turn(k, by[k]));
            if (const double far = length(goal - at.last()); far < least) {
                least = far;
                best = *this;
            }
            if (moved < 1e-7)
                break;
        }
        *this = best;
    }

    void pull(const QPointF& goal, bool other)
    {
        const int n = count();
        if (n == 1)
            return toward(0, at.last(), goal);
        const double size = reach();
        auto error = [&](const Arm& a) { return length(goal - a.at.last()); };
        // Nothing gets longer: past its reach it points there, as straight as its joints allow.
        const double far = length(goal - at[0]);
        double longest = 0;
        for (int i = 0; i + 1 < at.size(); ++i)
            longest = std::max(longest, length(at[i + 1] - at[i]));
        const double within = std::clamp(far, std::max(0.0, 2 * longest - size), size);
        if (n == 2) {
            auto solved = [&](bool flip) {
                Arm a = *this;
                const QPointF k = elbow(at[0], at[1], at[2], goal, flip);
                a.toward(0, a.at[1], k);
                a.toward(1, a.at[2], far > size ? k + (k - at[0]) : goal);
                return a;
            };
            for (const bool flip : {other, !other}) {
                const Arm a = solved(flip);
                if (std::abs(error(a) - std::abs(far - within)) < size * 1e-4) {
                    *this = a;
                    return;
                }
            }
        }
        Arm straight = *this;
        for (int k = 0; k < n; ++k)
            straight.toward(k, straight.at[k + 1], straight.at[k] + (goal - at[0]));
        if (far >= size) {
            straight.creep(goal);
            *this = straight;
            return;
        }
        Arm start = *this;
        double bent = 0;
        for (int k = 1; k < n; ++k) {
            const QPointF a = at[k] - at[k - 1], b = at[k + 1] - at[k];
            bent = std::max(bent, std::abs(a.x() * b.y() - a.y() * b.x()) / std::max(1e-9, length(a) * length(b)));
        }
        if (bent < 0.05) // as good as straight: it wouldn't know which way to give
            for (int k = 1; k < n; ++k)
                if (std::abs(start.turn(k, other ? -4 : 4)) < 1)
                    start.turn(k, other ? 4 : -4);
        start.creep(goal);
        if (error(start) > size * 1e-3) { // stuck at a limit: perhaps it gets closer from another side
            straight.creep(goal);
            if (error(straight) < error(start))
                start = straight;
            Arm folded = *this;
            for (int k = 1; k < n; ++k)
                folded.turn(k, (std::abs(high[k]) > std::abs(low[k]) ? high[k] : low[k]) / 2 - folded.angle[k]);
            folded.creep(goal);
            if (error(folded) < error(start))
                start = folded;
        }
        *this = start;
    }
};

double across(const QTransform& t) { return t.determinant() < 0 ? -1 : 1; }
} // namespace

// The bones of one picture. `hold` hangs on bone j (as it is at rest); target in the space of the part.
static void reachBones(const Bend& b, Pose* p, int j, const QPointF& hold, const QPointF& target, bool other, bool keepAngle)
{
    const QList<QPointF> now = joints(b, *p);
    const int up = b.parents[j], top = up > 0 ? b.parents[up] : -1;
    double angle = 0; // of bone j now, all together
    for (int i = j; i > 0; i = b.parents[i])
        angle += p->bent(i).x();
    const QPointF end = now[j] + turned(hold - b.points[j], {}, angle);
    double first = 0;
    QPointF joint = now[up];
    if (top >= 0) {
        joint = elbow(now[top], now[up], end, target, other);
        first = shortWay(angleOf(joint - now[top]) - angleOf(now[up] - now[top]));
        p->setBent(up, {p->bent(up).x() + first, 0});
    }
    const double all = shortWay(angleOf(target - joint) - angleOf(end - now[up]));
    p->setBent(j, {p->bent(j).x() + shortWay(all - first), 0});
    if (keepAngle)
        for (int c = j + 1; c < b.points.size(); ++c)
            if (b.parents[c] == j)
                p->setBent(c, {p->bent(c).x() - all, 0});
}

QList<int> reach(const Scene& scene, Stand* s, int part, const QPointF& hold, const QPointF& target, const Reach& r)
{
    QList<int> changed;
    const Part& p = scene.parts[part];
    bool ok = false;
    if (p.bend.skin())
        return {}; // (its bones are pulled, not the picture)
    auto straighten = [&] { // the hand turns back to how it stood
        const QTransform in = s->outer[part].inverted(&ok);
        if (!r.keepAngle || !ok)
            return;
        Pose q = s->pose[part];
        q.setMatrix(r.keep * in, p.pivot);
        s->pose[part].angle = p.allowed(s->pose[part].angle + shortWay(q.angle - s->pose[part].angle));
        changed.append(part);
        scene.place(s);
    };
    // 0. Bones of a skeleton, and parts with limits
    const QList<int> above = givesWay(scene, part);
    const bool skeleton = p.kind == Part::Bone || (scene.parentOf(part) >= 0 && scene.parts[scene.parentOf(part)].kind == Part::Bone);
    if (skeleton || ((p.limited || p.pulls || std::any_of(above.begin(), above.end(), [&](int i) { return scene.parts[i].limited; })) && p.bend.kind != Bend::Bones)) {
        const bool hand = isHand(scene, part);
        QList<int> chain = above;
        if (!hand)
            chain.prepend(part);
        std::reverse(chain.begin(), chain.end());
        const QTransform in = s->outer[chain.first()].inverted(&ok);
        if (!ok)
            return {};
        QPointF end = s->to[part].map(hand ? p.pivot : map(p.bend, s->pose[part], hold)), goal = target;
        if (hand) { // the joint goes as far as the spot that is held, when the hand stands as it should
            const QTransform stands = r.keepAngle ? r.keep : s->to[part];
            goal = target + stands.map(p.pivot) - stands.map(map(p.bend, s->pose[part], hold));
        }
        Arm arm;
        for (int i : std::as_const(chain)) {
            const Part& q = scene.parts[i];
            arm.at.append(in.map(s->to[i].map(q.pivot)));
            const double a = s->pose[i].angle, mid = q.restAngle() + (q.least + q.most) / 2, turns = 360 * std::round((a - mid) / 360);
            arm.angle.append(a);
            arm.low.append(q.limited ? std::min(a, q.restAngle() + q.least + turns) : -1e9);
            arm.high.append(q.limited ? std::max(a, q.restAngle() + q.most + turns) : 1e9);
            arm.sign.append(across(s->outer[i] * in));
        }
        arm.at.append(in.map(end));
        arm.pull(in.map(goal), r.other);
        for (int k = 0; k < chain.size(); ++k)
            s->pose[chain[k]].angle = arm.angle[k];
        scene.place(s);
        changed = chain;
        if (hand)
            straighten();
        return changed;
    }
    // 1. Bones of its own picture
    if (p.bend.kind == Bend::Bones && p.bend.points.size() > 1) {
        const int j = r.joint > 0 && r.joint < p.bend.points.size() ? r.joint : int(p.bend.points.size()) - 1;
        const QPointF t = s->to[part].inverted(&ok).map(target);
        if (ok)
            reachBones(p.bend, &s->pose[part], j, hold, t, r.other, r.keepAngle);
        scene.place(s);
        return {part};
    }
    const int up = scene.parentOf(part);
    // A hand that is held somewhere else than at its wrist: the wrist goes just as far.
    const QPointF wrist = target + s->to[part].map(p.pivot) - s->to[part].map(map(p.bend, s->pose[part], hold));
    // 2. Bones of the picture it is attached to
    if (up >= 0 && scene.parts[up].bend.kind == Bend::Bones && scene.parts[up].bend.points.size() > 1) {
        const Bend& b = scene.parts[up].bend;
        int j = 1;
        for (int i = 2; i < b.points.size(); ++i)
            if (length(b.points[i] - p.anchor) < length(b.points[j] - p.anchor))
                j = i;
        // Its turning point goes there. Skin near a joint doesn't move exactly like the bone, so in a few rounds.
        for (int k = 0; k < 12; ++k) {
            const QPointF is = s->to[part].map(p.pivot);
            const QTransform in = s->to[up].inverted(&ok);
            if (!ok || (k > 0 && length(is - wrist) < 0.01))
                break;
            const QList<QPointF> now = joints(b, s->pose[up]);
            double angle = 0;
            for (int i = j; i > 0; i = b.parents[i])
                angle += s->pose[up].bent(i).x();
            const QPointF onBone = now[j] + turned(p.anchor - b.points[j], {}, angle);
            reachBones(b, &s->pose[up], j, p.anchor, onBone + in.map(wrist) - in.map(is), r.other && k == 0, false);
            scene.place(s);
        }
        changed.append(up);
        straighten();
        return changed;
    }
    // 3. Parts: the joints that may turn, from the hand up. The body (with more than one thing attached) doesn't.
    QList<int> chain;
    for (int i = part, guard = 0; i >= 0 && guard < 256; i = scene.parentOf(i), ++guard) {
        int children = 0;
        for (const Part& c : scene.parts)
            children += c.parent == scene.parts[i].id;
        if (scene.parentOf(i) < 0 && children > 1)
            break;
        chain.append(i);
    }
    const bool hand = chain.size() >= 3;
    const QPointF grab = hand ? p.pivot : hold, to = hand ? wrist : target;
    const int lower = chain.value(hand ? 1 : 0, -1), upper = chain.value(hand ? 2 : 1, -1);
    if (lower < 0)
        return {};
    auto grabbed = [&] { return s->to[part].map(map(p.bend, s->pose[part], grab)); };
    if (upper >= 0) {
        const QTransform in = s->outer[upper].inverted(&ok);
        if (!ok)
            return {};
        const QPointF a = s->pose[upper].pos, b = in.map(s->to[lower].map(scene.parts[lower].pivot));
        const QPointF k = elbow(a, b, in.map(grabbed()), in.map(to), r.other);
        s->pose[upper].angle += shortWay(angleOf(k - a) - angleOf(b - a));
        scene.place(s);
        changed.append(upper);
    }
    const QTransform in = s->outer[lower].inverted(&ok);
    if (!ok)
        return changed;
    const QPointF c = s->pose[lower].pos, is = in.map(grabbed()) - c, want = in.map(to) - c;
    if (length(is) > 1e-9 && length(want) > 1e-9)
        s->pose[lower].angle += shortWay(angleOf(want) - angleOf(is));
    scene.place(s);
    changed.append(lower);
    if (hand)
        straighten();
    return changed;
}

} // namespace Asp::Bending

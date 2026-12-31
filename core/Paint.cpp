#include "Paint.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace Asp::Paint {
namespace {
QRgb times(QRgb c, uint k) // k: 0 to 255
{
    auto m = [&](int s) { return ((((c >> s) & 255) * k + 127) / 255) << s; };
    return m(24) | m(16) | m(8) | m(0);
}
QRgb plus(QRgb a, QRgb b)
{
    auto m = [&](int s) { return std::min(255u, ((a >> s) & 255) + ((b >> s) & 255)) << s; };
    return m(24) | m(16) | m(8) | m(0);
}
double grain(int x, int y) // rough paper: the same place always has the same roughness
{
    auto noise = [](int a, int b) {
        uint h = uint(a) * 374761393u + uint(b) * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return double((h ^ (h >> 16)) & 0xffff) / 65535;
    };
    return 0.6 * noise(x, y) + 0.4 * noise(x / 2 + 91, y / 2 - 17);
}
} // namespace

Stroke::Stroke(const Drawing& on, const Brush& brush) : m_brush(brush), m_at(on.at), m_base(on.image)
{
    m_brush.size = std::clamp(m_brush.size, 0.5, 4000.0);
    m_now = m_base;
    m_mask = QImage(m_base.size(), QImage::Format_Grayscale8);
    m_mask.fill(0);
}

void Stroke::reserve(const QRect& r)
{
    if (m_brush.kind == Brush::Eraser || rect().contains(r))
        return;
    // Some room to spare, so that it doesn't have to grow with every step
    const int more = std::max(64, std::max(m_now.width(), m_now.height()) / 4);
    const QRect to = rect().united(r.adjusted(-more, -more, more, more));
    if (qint64(to.width()) * to.height() > 200ll * 1000 * 1000)
        return;
    auto grown = [&](const QImage& i) {
        QImage o(to.size(), i.format());
        o.fill(0);
        for (int y = 0; y < i.height(); ++y)
            std::memcpy(o.scanLine(y + m_at.y() - to.y()) + (m_at.x() - to.x()) * (i.depth() / 8), i.constScanLine(y), size_t(i.width()) * size_t(i.depth() / 8));
        return o;
    };
    m_base = grown(m_base);
    m_now = grown(m_now);
    m_mask = grown(m_mask);
    m_at = to.topLeft();
}

Stroke::Dot Stroke::dot(const QPointF& at, double pressure) const
{
    const double p = std::clamp(pressure, 0.0, 1.0);
    double r = m_brush.size / 2, k = 1;
    if (m_brush.pressureSize)
        r *= 0.08 + 0.92 * std::pow(p, 0.8);
    if (m_brush.pressureOpacity)
        k = p;
    if (m_brush.kind == Brush::Pencil)
        k *= 0.35 + 0.65 * p;
    return {at, std::max(0.3, r), k};
}

QRect Stroke::add(const QPointF& at, double pressure)
{
    m_mouse = at;
    m_pressure = pressure;
    if (!m_any) {
        m_any = true;
        m_calm = m_input = at;
        m_inputPressure = pressure;
        m_calmPressure = pressure;
        m_last = dot(at, pressure);
        return draw(m_last, m_last);
    }
    // Calmed by distance, not by time: a fast stroke has few points far apart and would lose its corners otherwise.
    const QPointF from = m_input;
    m_input = at;
    const double was = m_inputPressure;
    m_inputPressure = pressure;
    const int n = m_brush.smooth > 0 ? std::clamp(int(std::hypot(at.x() - from.x(), at.y() - from.y()) / (3 * std::max(1e-3, m_brush.unit))), 1, 400) : 1;
    QRect all;
    for (int i = 1; i <= n; ++i)
        all |= step(from + (at - from) * i / n, was + (pressure - was) * i / n);
    return all;
}

QRect Stroke::step(const QPointF& at, double pressure)
{
    const double k = 1.0 / (1 + m_brush.smooth * 0.8);
    m_calm += (at - m_calm) * k;
    m_calmPressure += (pressure - m_calmPressure) * std::max(k, 0.3);
    const Dot next = dot(m_calm, m_calmPressure);
    if (std::hypot(next.at.x() - m_last.at.x(), next.at.y() - m_last.at.y()) < 0.4)
        return {};
    const QRect r = draw(m_last, next);
    m_last = next;
    return r;
}

QRect Stroke::finish()
{
    QRect all;
    for (int i = 0; m_any && i < 200 && std::hypot(m_mouse.x() - m_calm.x(), m_mouse.y() - m_calm.y()) > 0.4; ++i)
        all |= step(m_mouse, m_pressure);
    return all;
}

// A line between two dots of different size. Every pixel keeps the strongest value it got, so a stroke that crosses itself
// doesn't get darker.
QRect Stroke::draw(const Dot& a, const Dot& b)
{
    const double big = std::max(a.r, b.r) + 1.5;
    const QRect want = QRectF(QPointF(std::min(a.at.x(), b.at.x()) - big, std::min(a.at.y(), b.at.y()) - big),
                              QPointF(std::max(a.at.x(), b.at.x()) + big, std::max(a.at.y(), b.at.y()) + big)).toAlignedRect();
    if (std::abs(want.x()) > 100000 || std::abs(want.y()) > 100000 || want.width() > 100000 || want.height() > 100000)
        return {};
    reserve(want);
    const QRect area = want & rect();
    if (area.isEmpty())
        return {};
    const QPointF d = b.at - a.at;
    const double len = QPointF::dotProduct(d, d);
    const QRgb ink = qPremultiply(m_brush.color.rgb() | 0xff000000);
    const bool pencil = m_brush.kind == Brush::Pencil, erase = m_brush.kind == Brush::Eraser;
    const double hard = pencil ? 0.75 : std::clamp(m_brush.hardness, 0.0, 1.0);
    for (int y = area.top(); y <= area.bottom(); ++y) {
        uchar* mask = m_mask.scanLine(y - m_at.y()) - m_at.x();
        const QRgb* base = reinterpret_cast<const QRgb*>(m_base.constScanLine(y - m_at.y())) - m_at.x();
        QRgb* now = reinterpret_cast<QRgb*>(m_now.scanLine(y - m_at.y())) - m_at.x();
        for (int x = area.left(); x <= area.right(); ++x) {
            const QPointF p(x + 0.5 - a.at.x(), y + 0.5 - a.at.y());
            const double t = len > 0 ? std::clamp(QPointF::dotProduct(p, d) / len, 0.0, 1.0) : 0;
            const double r = a.r + (b.r - a.r) * t, away = std::hypot(p.x() - d.x() * t, p.y() - d.y() * t);
            if (away >= r + 0.5)
                continue;
            double v = std::min(1.0, r + 0.5 - away);
            if (hard < 1) {
                const double soft = std::max(1.0, r * (1 - hard)), k = std::clamp((r + 0.5 - away) / soft, 0.0, 1.0);
                v = std::min(v, k * k * (3 - 2 * k));
            }
            v *= a.strength + (b.strength - a.strength) * t;
            if (pencil)
                v *= std::clamp((v * 1.5 - grain(x, y) * 0.9) * 2.2 + 0.35, 0.0, 1.0);
            const int m = int(std::lround(v * 255));
            if (m <= mask[x])
                continue;
            mask[x] = uchar(m);
            const uint k = uint(std::lround(m * std::clamp(m_brush.opacity, 0.0, 1.0)));
            now[x] = erase ? times(base[x], 255 - k) : plus(times(ink, k), times(base[x], 255 - k));
        }
    }
    return area;
}

DrawingPtr Stroke::result(const QString& name) const { return Drawing::cropped(name, m_now, m_at); }

// ---------------------------------------------------------------------------------------------------------------- fill

static int apart(QRgb a, QRgb b)
{
    return std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b)), std::abs(qAlpha(a) - qAlpha(b))});
}

// Every place that is at most n away from a marked one (in a square, walked along rows and then along columns)
static void widen(std::vector<uchar>& m, int w, int h, int n)
{
    if (n <= 0)
        return;
    std::vector<uchar> o(m.size(), 0);
    auto pass = [n](const uchar* in, uchar* out, int count, int step) {
        int last = -1000000;
        for (int i = 0; i < count; ++i) {
            if (in[size_t(i) * step])
                last = i;
            if (i - last <= n)
                out[size_t(i) * step] = 1;
        }
        last = 100000000;
        for (int i = count - 1; i >= 0; --i) {
            if (in[size_t(i) * step])
                last = i;
            if (last - i <= n)
                out[size_t(i) * step] = 1;
        }
    };
    for (int y = 0; y < h; ++y)
        pass(m.data() + size_t(y) * w, o.data() + size_t(y) * w, w, 1);
    std::fill(m.begin(), m.end(), uchar(0));
    for (int x = 0; x < w; ++x)
        pass(o.data() + x, m.data() + x, h, w);
}

// Everything connected with `start` where open is set
static std::vector<uchar> flood(const std::vector<uchar>& open, int w, int h, std::vector<QPoint> next)
{
    std::vector<uchar> in(open.size(), 0);
    while (!next.empty()) {
        const QPoint p = next.back();
        next.pop_back();
        const size_t row = size_t(p.y()) * w;
        if (in[row + p.x()] || !open[row + p.x()])
            continue;
        int a = p.x(), b = p.x();
        while (a > 0 && open[row + a - 1] && !in[row + a - 1])
            --a;
        while (b + 1 < w && open[row + b + 1] && !in[row + b + 1])
            ++b;
        std::fill(in.begin() + row + a, in.begin() + row + b + 1, uchar(1));
        for (int y : {p.y() - 1, p.y() + 1}) {
            if (y < 0 || y >= h)
                continue;
            const size_t r = size_t(y) * w;
            bool run = false;
            for (int x = a; x <= b; ++x) {
                const bool ok = open[r + x] && !in[r + x];
                if (ok && !run)
                    next.push_back({x, y});
                run = ok;
            }
        }
    }
    return in;
}

DrawingPtr fill(const Drawing& d, const QPoint& at, const QRect& within, const Fill& f)
{
    const QRect area = within.united(d.rect()); // (an empty drawing is one pixel large)
    const int w = area.width(), h = area.height();
    if (!area.contains(at) || qint64(w) * h > 200ll * 1000 * 1000)
        return {};
    QImage img(area.size(), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    for (int y = 0; y < d.image.height(); ++y)
        std::memcpy(img.scanLine(y + d.at.y() - area.y()) + 4 * (d.at.x() - area.x()), d.image.constScanLine(y), size_t(d.image.width()) * 4);
    const QPoint s = at - area.topLeft();
    const QRgb seed = img.pixel(s), ink = f.color.rgb() | 0xff000000;
    if (seed == ink)
        return {};
    std::vector<uchar> open(size_t(w) * h);
    for (int y = 0; y < h; ++y) {
        const QRgb* l = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x)
            open[size_t(y) * w + x] = apart(l[x], seed) <= f.tolerance;
    }
    std::vector<uchar> in;
    const int g = (f.gap + 1) / 2;
    if (g > 0) {
        // Lines made thicker until the openings close; what is inside then grows back to the real line.
        std::vector<uchar> thick(open.size());
        for (size_t i = 0; i < open.size(); ++i)
            thick[i] = !open[i];
        widen(thick, w, h, g);
        for (uchar& c : thick)
            c = !c;
        if (thick[size_t(s.y()) * w + s.x()]) {
            in = flood(thick, w, h, {s});
            for (int k = 0; k < g + 1; ++k) { // step by step, never through a line
                std::vector<uchar> more = in;
                widen(more, w, h, 1);
                for (size_t i = 0; i < in.size(); ++i)
                    in[i] = in[i] || (more[i] && open[i]);
            }
        }
    }
    if (in.empty())
        in = flood(open, w, h, {s});
    // The soft edge of a line lies between both colors: only its share of the old color changes, so no pale seam stays.
    std::vector<uchar> edge = in;
    widen(edge, w, h, 2);
    QImage out = img;
    for (int y = 0; y < h; ++y) {
        QRgb* o = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * w + x;
            if (!edge[i])
                continue;
            const QRgb c = img.pixel(x, y);
            double t = 1;
            if (!in[i]) {
                int most = 0;
                for (int v = std::max(0, y - 2); v <= std::min(h - 1, y + 2); ++v)
                    for (int u = std::max(0, x - 2); u <= std::min(w - 1, x + 2); ++u)
                        most = std::max(most, apart(img.pixel(u, v), seed));
                t = most > 0 ? 1 - double(apart(c, seed)) / most : 0;
            } else if (qAlpha(seed) == 0) {
                t = 1 - qAlpha(c) / 255.0;
            }
            if (t <= 0)
                continue;
            auto to = [&](int s) { return uint(std::clamp(int(std::lround(int((c >> s) & 255) + t * (int((ink >> s) & 255) - int((seed >> s) & 255)))), 0, 255)); };
            const uint a = to(24);
            o[x] = (a << 24) | (std::min(a, to(16)) << 16) | (std::min(a, to(8)) << 8) | std::min(a, to(0));
        }
    }
    return Drawing::cropped(d.name, out, area.topLeft());
}

// ----------------------------------------------------------------------------------------------------------------- cut

// Fills the marked places with the colors around them: smaller and smaller pictures of what is known, then back up.
static void close(QImage& img, const std::vector<uchar>& gone)
{
    struct Level {
        int w, h;
        std::vector<float> c; // r g b a weight
    };
    std::vector<Level> l(1);
    l[0].w = img.width();
    l[0].h = img.height();
    l[0].c.assign(size_t(l[0].w) * l[0].h * 5, 0.f);
    for (int y = 0; y < img.height(); ++y) {
        const QRgb* s = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const size_t i = size_t(y) * img.width() + x;
            if (gone[i] || qAlpha(s[x]) < 200)
                continue;
            float* c = &l[0].c[i * 5];
            const QRgb p = qUnpremultiply(s[x]);
            c[0] = float(qRed(p));
            c[1] = float(qGreen(p));
            c[2] = float(qBlue(p));
            c[4] = 1;
        }
    }
    while (l.back().w > 1 || l.back().h > 1) {
        const Level& a = l.back();
        Level b;
        b.w = (a.w + 1) / 2;
        b.h = (a.h + 1) / 2;
        b.c.assign(size_t(b.w) * b.h * 5, 0.f);
        for (int y = 0; y < a.h; ++y)
            for (int x = 0; x < a.w; ++x) {
                const float* s = &a.c[(size_t(y) * a.w + x) * 5];
                float* t = &b.c[(size_t(y / 2) * b.w + x / 2) * 5];
                for (int k = 0; k < 3; ++k)
                    t[k] += s[k] * s[4];
                t[4] += s[4];
            }
        for (size_t i = 0; i < b.c.size(); i += 5)
            if (b.c[i + 4] > 0) {
                for (int k = 0; k < 3; ++k)
                    b.c[i + k] /= b.c[i + 4];
                b.c[i + 4] = std::min(1.f, b.c[i + 4]);
            }
        l.push_back(std::move(b));
    }
    for (int n = int(l.size()) - 2; n >= 0; --n) {
        Level& a = l[n];
        const Level& b = l[n + 1];
        for (int y = 0; y < a.h; ++y)
            for (int x = 0; x < a.w; ++x) {
                float* t = &a.c[(size_t(y) * a.w + x) * 5];
                if (t[4] >= 1)
                    continue;
                const float u = std::clamp((x + 0.5f) / 2 - 0.5f, 0.f, float(b.w - 1)), v = std::clamp((y + 0.5f) / 2 - 0.5f, 0.f, float(b.h - 1));
                const int u0 = int(u), v0 = int(v), u1 = std::min(u0 + 1, b.w - 1), v1 = std::min(v0 + 1, b.h - 1);
                const float fu = u - u0, fv = v - v0;
                for (int k = 0; k < 3; ++k) {
                    auto at = [&](int xx, int yy) { return b.c[(size_t(yy) * b.w + xx) * 5 + k]; };
                    const float c = (at(u0, v0) * (1 - fu) + at(u1, v0) * fu) * (1 - fv) + (at(u0, v1) * (1 - fu) + at(u1, v1) * fu) * fv;
                    t[k] = t[k] * t[4] + c * (1 - t[4]);
                }
                t[4] = 1;
            }
    }
    for (int y = 0; y < img.height(); ++y) {
        QRgb* s = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const size_t i = size_t(y) * img.width() + x;
            if (!gone[i] || !qAlpha(s[x]))
                continue;
            const float* c = &l[0].c[i * 5];
            s[x] = qPremultiply(qRgba(int(c[0] + .5f), int(c[1] + .5f), int(c[2] + .5f), qAlpha(s[x])));
        }
    }
}

bool cut(const Drawing& d, const QPolygonF& line, const Cut& how, CutResult* out)
{
    const int w = d.image.width(), h = d.image.height();
    if (line.size() < 3 || d.empty())
        return false;
    QImage mask(w, h, QImage::Format_Alpha8);
    mask.fill(0);
    {
        QPainter p(&mask);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::black);
        p.drawPolygon(line.translated(-QPointF(d.at)), Qt::WindingFill);
    }
    auto solid = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && qAlpha(reinterpret_cast<const QRgb*>(d.image.constScanLine(y))[x]) > 32; };
    auto inside = [&](int x, int y) { return mask.constScanLine(y)[x] > 127; };
    // Where the piece ends: at the rest of the picture (the seam) or in the open
    std::vector<QPoint> seam;
    size_t free = 0, in = 0, rest = 0;
    QRect box;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!solid(x, y))
                continue;
            if (!inside(x, y)) {
                ++rest;
                continue;
            }
            ++in;
            box |= QRect(x, y, 1, 1);
            bool cutHere = false, open = false;
            for (auto [u, v] : {std::pair{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}}) {
                if (!solid(u, v))
                    open = true;
                else if (!inside(u, v))
                    cutHere = true;
            }
            if (cutHere)
                seam.push_back({x, y});
            else if (open)
                ++free;
        }
    if (in < 4 || rest < 4)
        return false;
    out->closed = how.hole == Cut::Close || (how.hole == Cut::Auto && double(seam.size()) > 0.6 * double(seam.size() + free));
    out->joint = QPointF(d.at) + QRectF(box).center();
    out->round = false;

    // The longest piece of the seam is the joint: a round end as wide as the limb is there.
    QPointF middle;
    double r = 0;
    if (!seam.empty() && !out->closed) {
        std::vector<int> group(seam.size(), -1);
        std::vector<int> index(size_t(w) * h, -1);
        for (size_t i = 0; i < seam.size(); ++i)
            index[size_t(seam[i].y()) * w + seam[i].x()] = int(i);
        std::vector<size_t> best;
        for (size_t i = 0; i < seam.size(); ++i) {
            if (group[i] >= 0)
                continue;
            std::vector<size_t> now{i};
            group[i] = int(i);
            for (size_t k = 0; k < now.size(); ++k)
                for (int v = -2; v <= 2; ++v)
                    for (int u = -2; u <= 2; ++u) {
                        const int x = seam[now[k]].x() + u, y = seam[now[k]].y() + v;
                        const int j = x >= 0 && y >= 0 && x < w && y < h ? index[size_t(y) * w + x] : -1;
                        if (j >= 0 && group[size_t(j)] < 0) {
                            group[size_t(j)] = int(i);
                            now.push_back(size_t(j));
                        }
                    }
            if (now.size() > best.size())
                best = now;
        }
        // Its two ends: the points farthest from each other
        auto farthest = [&](const QPoint& from) {
            QPoint o = from;
            double most = -1;
            for (size_t i : best) {
                const QPoint v = seam[i] - from;
                const double q = double(v.x()) * v.x() + double(v.y()) * v.y();
                if (q > most) {
                    most = q;
                    o = seam[i];
                }
            }
            return o;
        };
        const QPoint a = farthest(farthest(seam[best[0]])), b = farthest(a);
        middle = (QPointF(a) + QPointF(b)) / 2 + QPointF(0.5, 0.5);
        r = std::hypot(a.x() - b.x(), a.y() - b.y()) / 2 + 1;
        out->joint = QPointF(d.at) + middle;
        out->round = how.overlap;
    }

    QImage piece = d.image, left = d.image;
    std::vector<uchar> gone;
    if (out->closed)
        gone.assign(size_t(w) * h, 0);
    for (int y = 0; y < h; ++y) {
        QRgb* a = reinterpret_cast<QRgb*>(piece.scanLine(y));
        QRgb* b = reinterpret_cast<QRgb*>(left.scanLine(y));
        const uchar* m = mask.constScanLine(y);
        for (int x = 0; x < w; ++x) {
            const uint k = m[x];
            double both = 0; // how much of this pixel belongs to the round end
            if (out->round)
                both = std::clamp(r + 0.5 - std::hypot(x + 0.5 - middle.x(), y + 0.5 - middle.y()), 0.0, 1.0);
            const uint e = uint(std::lround(both * 255));
            a[x] = times(a[x], std::max(k, e));
            if (out->closed)
                gone[size_t(y) * w + x] = k > 0;
            else
                b[x] = times(b[x], std::max(255 - k, e));
        }
    }
    if (out->closed) {
        widen(gone, w, h, 2); // (its outline often lies right on the cut)
        close(left, gone);
    }
    out->piece = Drawing::cropped(d.name, piece, d.at);
    out->rest = Drawing::cropped(d.name, left, d.at);
    return true;
}

} // namespace Asp::Paint

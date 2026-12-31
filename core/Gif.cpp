#include "Gif.h"

#include <QHash>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Asp::Gif {
namespace {

// Variable-width LZW as GIF wants it, packed into 255-byte blocks (from PhotoEditorPlus).
class LzwWriter
{
public:
    LzwWriter(QByteArray& out, int minCodeSize) : m_out(out), m_min(minCodeSize) { m_out.append(char(m_min)); }

    void encode(const std::vector<uchar>& px)
    {
        const int clear = 1 << m_min, eoi = clear + 1;
        // (next code for prefix + byte; -1 = none yet)
        std::vector<short> dict(4096 * 256, -1);
        std::vector<int> used;
        auto reset = [&] {
            for (int k : used)
                dict[size_t(k)] = -1;
            used.clear();
            m_codeSize = m_min + 1;
            m_next = eoi + 1;
        };
        reset();
        put(clear);
        int prefix = px[0];
        for (size_t i = 1; i < px.size(); ++i) {
            const int c = px[i], key = (prefix << 8) | c;
            if (dict[size_t(key)] >= 0) {
                prefix = dict[size_t(key)];
                continue;
            }
            put(prefix);
            if (m_next < 4096) {
                dict[size_t(key)] = short(m_next);
                used.push_back(key);
                if (m_next == (1 << m_codeSize) && m_codeSize < 12)
                    ++m_codeSize;
                ++m_next;
            } else {
                put(clear);
                reset();
            }
            prefix = c;
        }
        put(prefix);
        // The decoder grows its code size one code later than we do; this keeps both in step.
        if (m_next == (1 << m_codeSize) && m_codeSize < 12)
            ++m_codeSize;
        put(eoi);
        if (m_bits > 0)
            byte(uchar(m_acc & 0xff));
        flushBlock();
        m_out.append(char(0));
    }

private:
    void put(int code)
    {
        m_acc |= quint32(code) << m_bits;
        m_bits += m_codeSize;
        while (m_bits >= 8) {
            byte(uchar(m_acc & 0xff));
            m_acc >>= 8;
            m_bits -= 8;
        }
    }
    void byte(uchar b)
    {
        m_block.append(char(b));
        if (m_block.size() == 255)
            flushBlock();
    }
    void flushBlock()
    {
        if (m_block.isEmpty())
            return;
        m_out.append(char(m_block.size()));
        m_out.append(m_block);
        m_block.clear();
    }
    QByteArray& m_out;
    QByteArray m_block;
    int m_min, m_codeSize = 0, m_next = 0, m_bits = 0;
    quint32 m_acc = 0;
};

void u16(QByteArray& o, int v)
{
    o.append(char(v & 0xff));
    o.append(char((v >> 8) & 0xff));
}

// Solid pixels only (or 0 = see-through), with soft edges mixed.
QImage solid(const QImage& f, const Options& o)
{
    QImage img = f.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int er = o.edge.red(), eg = o.edge.green(), eb = o.edge.blue();
    for (int y = 0; y < img.height(); ++y) {
        QRgb* l = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const int a = qAlpha(l[x]);
            if (a == 255)
                continue;
            if (o.transparent && a < 128)
                l[x] = 0;
            else // premultiplied: the color is already weighed
                l[x] = qRgb(std::min(255, qRed(l[x]) + er * (255 - a) / 255), std::min(255, qGreen(l[x]) + eg * (255 - a) / 255),
                            std::min(255, qBlue(l[x]) + eb * (255 - a) / 255));
        }
    }
    return img;
}

struct Bin {
    double n = 0, r = 0, g = 0, b = 0;
};

// Counts colors, exactly while there are few of them, and in 32 x 32 x 32 boxes for when there are many.
class Colors
{
public:
    Colors() : m_bins(32768) {}
    void add(const QImage& img)
    {
        const int step = std::max(1, int(std::sqrt(img.width() * double(img.height()) / 250000.0)));
        for (int y = 0; y < img.height(); ++y) {
            const QRgb* l = reinterpret_cast<const QRgb*>(img.constScanLine(y));
            QRgb last = 0;
            for (int x = 0; x < img.width(); ++x) {
                const QRgb c = l[x];
                if (!qAlpha(c))
                    continue;
                if (c != last && m_exact.size() <= 256) {
                    m_exact.insert(c, true);
                    last = c;
                }
                if (y % step == 0 && x % step == 0) {
                    Bin& b = m_bins[size_t((qRed(c) >> 3) << 10 | (qGreen(c) >> 3) << 5 | qBlue(c) >> 3)];
                    b.n += 1;
                    b.r += qRed(c);
                    b.g += qGreen(c);
                    b.b += qBlue(c);
                }
            }
        }
    }
    std::vector<QRgb> palette(int max) const
    {
        if (m_exact.size() <= max) {
            std::vector<QRgb> out(m_exact.keyBegin(), m_exact.keyEnd());
            std::sort(out.begin(), out.end());
            if (out.empty())
                out.push_back(qRgb(0, 0, 0));
            return out;
        }
        std::vector<Bin> all;
        for (const Bin& b : m_bins)
            if (b.n > 0)
                all.push_back({b.n, b.r / b.n, b.g / b.n, b.b / b.n});
        // Splits the group with the largest error along its widest direction until there are enough.
        struct Group {
            size_t from, to;
            double error = 0, cut = 0;
            int axis = 0;
        };
        auto look = [&](Group g) {
            double n = 0, m[3] = {}, q[3] = {};
            for (size_t i = g.from; i < g.to; ++i) {
                const double v[3] = {all[i].r, all[i].g, all[i].b}, w = std::sqrt(all[i].n); // small things count too
                n += w;
                for (int k = 0; k < 3; ++k) {
                    m[k] += w * v[k];
                    q[k] += w * v[k] * v[k];
                }
            }
            g.error = 0;
            const double weight[3] = {0.9, 1.2, 0.7}; // eyes see green best
            for (int k = 0; k < 3; ++k) {
                const double e = (q[k] - m[k] * m[k] / n) * weight[k];
                if (e > g.error) {
                    g.error = e;
                    g.axis = k;
                    g.cut = m[k] / n;
                }
            }
            return g;
        };
        std::vector<Group> groups{look({0, all.size()})};
        while (int(groups.size()) < max) {
            auto worst = std::max_element(groups.begin(), groups.end(), [](const Group& a, const Group& b) { return a.error < b.error; });
            const Group g = *worst;
            if (g.error < 1e-6)
                break;
            auto mid = std::partition(all.begin() + qint64(g.from), all.begin() + qint64(g.to), [&](const Bin& b) {
                return (g.axis == 0 ? b.r : g.axis == 1 ? b.g : b.b) <= g.cut;
            });
            const size_t at = size_t(mid - all.begin());
            if (at == g.from || at == g.to) {
                worst->error = 0;
                continue;
            }
            *worst = look({g.from, at});
            groups.push_back(look({at, g.to}));
        }
        std::vector<QRgb> out;
        for (const Group& g : groups) {
            Bin s;
            for (size_t i = g.from; i < g.to; ++i) {
                s.n += all[i].n;
                s.r += all[i].r * all[i].n;
                s.g += all[i].g * all[i].n;
                s.b += all[i].b * all[i].n;
            }
            out.push_back(qRgb(int(s.r / s.n + 0.5), int(s.g / s.n + 0.5), int(s.b / s.n + 0.5)));
        }
        return out;
    }

private:
    QHash<QRgb, bool> m_exact;
    std::vector<Bin> m_bins;
};

class Mapper
{
public:
    Mapper(std::vector<QRgb> pal, bool blend) : m_pal(std::move(pal)), m_blend(blend) {}
    std::vector<uchar> map(const QImage& img, int empty)
    {
        // The dots follow a fixed pattern: still parts of the picture stay perfectly still.
        static const int bayer[8][8] = {{0, 32, 8, 40, 2, 34, 10, 42},   {48, 16, 56, 24, 50, 18, 58, 26}, {12, 44, 4, 36, 14, 46, 6, 38},
                                        {60, 28, 52, 20, 62, 30, 54, 22}, {3, 35, 11, 43, 1, 33, 9, 41},    {51, 19, 59, 27, 49, 17, 57, 25},
                                        {15, 47, 7, 39, 13, 45, 5, 37},   {63, 31, 55, 23, 61, 29, 53, 21}};
        std::vector<uchar> out(size_t(img.width()) * size_t(img.height()));
        size_t at = 0;
        for (int y = 0; y < img.height(); ++y) {
            const QRgb* l = reinterpret_cast<const QRgb*>(img.constScanLine(y));
            for (int x = 0; x < img.width(); ++x, ++at) {
                const QRgb c = l[x];
                if (!qAlpha(c)) {
                    out[at] = uchar(std::max(0, empty));
                    continue;
                }
                const Near n = nearest(c);
                out[at] = n.index;
                if (!m_blend || n.distance < 12) // flat colors that are in the set stay flat
                    continue;
                const double k = (bayer[y & 7][x & 7] / 63.0 - 0.5) * std::min(40.0, 2.2 * std::sqrt(double(n.distance)));
                auto v = [k](int c8) { return std::clamp(int(std::lround(c8 + k)), 0, 255); };
                out[at] = nearest(qRgb(v(qRed(c)), v(qGreen(c)), v(qBlue(c)))).index;
            }
        }
        return out;
    }

private:
    struct Near {
        uchar index;
        int distance;
    };
    Near nearest(QRgb c)
    {
        if (c == m_lastColor)
            return m_last;
        const auto it = m_known.constFind(c);
        if (it != m_known.constEnd()) {
            m_lastColor = c;
            return m_last = *it;
        }
        Near best{0, 1 << 30};
        for (size_t i = 0; i < m_pal.size(); ++i) {
            const int r = qRed(c) - qRed(m_pal[i]), g = qGreen(c) - qGreen(m_pal[i]), b = qBlue(c) - qBlue(m_pal[i]);
            const int d = (3 * r * r + 4 * g * g + 2 * b * b) / 3;
            if (d < best.distance)
                best = {uchar(i), d};
        }
        if (m_known.size() > 2000000)
            m_known.clear();
        m_known.insert(c, best);
        m_lastColor = c;
        return m_last = best;
    }
    std::vector<QRgb> m_pal;
    bool m_blend;
    QHash<QRgb, Near> m_known;
    QRgb m_lastColor = 0;
    Near m_last{0, 0};
};

bool fail(QString* error, const QString& why)
{
    if (error)
        *error = why;
    return false;
}
} // namespace

int frameStep(const Rate& rate) { return std::max(1, int(std::ceil(rate.fps() / 50.0 - 1e-6))); }

QList<int> delays(int frames, const Rate& rate)
{
    QList<int> out;
    const double cs = 100.0 / rate.fps();
    for (int i = 0; i < frames; ++i)
        out.append(int(std::lround((i + 1) * cs) - std::lround(i * cs)));
    return out;
}

bool write(const QString& path, int count, const Rate& rate, const Options& opt, const std::function<QImage(int)>& frame, QString* error)
{
    const int step = frameStep(rate);
    const int n = (count + step - 1) / step;
    Colors colors;
    const int looks = std::min(n, 60);
    QSize size;
    for (int k = 0; k < looks; ++k) {
        const QImage f = frame(int(qint64(k) * n / looks) * step);
        if (f.isNull())
            return fail(error, "Canceled.");
        size = f.size();
        colors.add(solid(f, opt));
    }
    if (size.width() > 65535 || size.height() > 65535)
        return fail(error, "The picture is too large for a GIF.");
    const std::vector<QRgb> pal = colors.palette(opt.transparent ? 255 : 256);
    const int empty = opt.transparent ? int(pal.size()) : -1;
    int bits = 1;
    while ((1 << bits) < int(pal.size()) + (opt.transparent ? 1 : 0))
        ++bits;
    Mapper mapper(pal, opt.blend);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return fail(error, file.errorString());
    QByteArray o("GIF89a");
    u16(o, size.width());
    u16(o, size.height());
    o.append(char(0x80 | ((bits - 1) << 4) | (bits - 1)));
    o.append(char(std::max(0, empty)));
    o.append(char(0));
    for (int i = 0; i < (1 << bits); ++i) {
        const QRgb c = i < int(pal.size()) ? pal[size_t(i)] : 0;
        o.append(char(qRed(c)));
        o.append(char(qGreen(c)));
        o.append(char(qBlue(c)));
    }
    if (opt.loops != 1) {
        o.append("\x21\xFF\x0BNETSCAPE2.0\x03\x01", 16);
        u16(o, opt.loops == 0 ? 0 : opt.loops - 1); // (it counts how often the animation starts over)
        o.append(char(0));
    }

    const int w = size.width(), h = size.height();
    // Hundredths of a second at which frame i starts: the last one ends when the animation does.
    auto when = [&](int i) { return int(std::lround(std::min(count, i * step) * 100.0 / rate.fps())); };
    std::vector<uchar> before, now;
    auto put = [&](int from, int to) { // `now`, shown from the start of frame `from` until the start of `to`
        QRect r(0, 0, w, h);
        if (!opt.transparent && !before.empty()) { // only what changed: a smaller file
            int x0 = w, y0 = h, x1 = -1, y1 = -1;
            for (int y = 0; y < h; ++y) {
                const uchar *a = &now[size_t(y) * size_t(w)], *b = &before[size_t(y) * size_t(w)];
                for (int x = 0; x < w; ++x)
                    if (a[x] != b[x]) {
                        x0 = std::min(x0, x);
                        x1 = std::max(x1, x);
                        y0 = std::min(y0, y);
                        y1 = y;
                    }
            }
            r = x1 < 0 ? QRect(0, 0, 1, 1) : QRect(QPoint(x0, y0), QPoint(x1, y1));
        }
        o.append("\x21\xF9\x04", 3);
        o.append(char(((opt.transparent ? 2 : 1) << 2) | (opt.transparent ? 1 : 0)));
        u16(o, std::clamp(when(to) - when(from), 1, 65535));
        o.append(char(std::max(0, empty)));
        o.append(char(0));
        o.append(char(0x2C));
        u16(o, r.x());
        u16(o, r.y());
        u16(o, r.width());
        u16(o, r.height());
        o.append(char(0));
        std::vector<uchar> sub;
        sub.reserve(size_t(r.width()) * size_t(r.height()));
        for (int y = r.top(); y <= r.bottom(); ++y)
            sub.insert(sub.end(), now.begin() + qint64(y) * w + r.left(), now.begin() + qint64(y) * w + r.right() + 1);
        LzwWriter(o, std::max(2, bits)).encode(sub);
        const bool ok = file.write(o) == o.size();
        o.clear();
        return ok;
    };
    int from = 0;
    for (int i = 0; i < n; ++i) {
        const QImage f = frame(i * step);
        if (f.isNull())
            return fail(error, "Canceled."); // (the file that was there before stays)
        std::vector<uchar> next = mapper.map(solid(f, opt), empty);
        if (i > 0) {
            if (next == now && when(i + 1) - when(from) < 60000)
                continue; // held: the picture before simply stays longer
            if (!put(from, i))
                return fail(error, file.errorString());
            before = std::move(now);
        }
        now = std::move(next);
        from = i;
    }
    if (!put(from, n))
        return fail(error, file.errorString());
    if (file.write("\x3B", 1) != 1 || !file.commit())
        return fail(error, file.errorString());
    return true;
}

} // namespace Asp::Gif

#include "Psd.h"

#include <QPainter>

#include <QHash>
#include <QSet>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace Asp::Psd {
namespace {

// Reads past the end give zeros and set `bad`, so a cut-off file can't do harm.
struct Reader {
    const QByteArray& d;
    qint64 at = 0;
    bool bad = false;
    bool has(qint64 n)
    {
        if (n < 0 || at < 0 || at + n > d.size())
            bad = true;
        return !bad;
    }
    template<typename T>
    T number()
    {
        if (!has(sizeof(T)))
            return 0;
        const T v = qFromBigEndian<T>(d.constData() + at);
        at += sizeof(T);
        return v;
    }
    quint8 u8() { return number<quint8>(); }
    quint16 u16() { return number<quint16>(); }
    qint16 i16() { return qint16(number<quint16>()); }
    quint32 u32() { return number<quint32>(); }
    qint32 i32() { return qint32(number<quint32>()); }
    qint64 size(bool wide) { return wide ? qint64(number<quint64>()) : qint64(u32()); }
    QByteArray bytes(qint64 n)
    {
        if (!has(n))
            return {};
        at += n;
        return d.mid(at - n, n);
    }
};

struct Record {
    QRect rect, maskRect;
    bool maskOff = false, maskInvert = false, clipped = false, effects = false;
    int maskOutside = 0, section = 0;
    QList<std::pair<int, qint64>> channels;
    QHash<int, QByteArray> planes; // 8 bits a pixel
    Layer layer;
    QByteArray blend;
};

// One channel as 8 bits a pixel. Empty when it can't be read.
QByteArray plane(Reader& r, int w, int h, int depth, bool wide, qint64 length)
{
    const qint64 end = r.at + length, line = qint64(w) * depth / 8, all = line * h;
    const int how = r.u16();
    QByteArray o;
    if (all <= 0 || all > 1000ll * 1000 * 1000 || r.bad)
        return {};
    if (how == 0) {
        o = r.bytes(all);
    } else if (how == 1) {
        QList<qint64> sizes(h);
        for (qint64& s : sizes)
            s = wide ? qint64(r.u32()) : qint64(r.u16());
        if (r.bad)
            return {};
        o.fill(0, all);
        for (int y = 0; y < h; ++y) {
            const QByteArray in = r.bytes(sizes[y]);
            if (r.bad)
                return {};
            char* t = o.data() + y * line;
            qint64 n = 0;
            for (qint64 i = 0; i < in.size() && n < line;) {
                const int c = qint8(in[i++]);
                if (c >= 0) {
                    const qint64 k = std::min<qint64>({c + 1, in.size() - i, line - n});
                    std::memcpy(t + n, in.constData() + i, size_t(k));
                    n += k;
                    i += c + 1;
                } else if (c != -128 && i < in.size()) {
                    const qint64 k = std::min<qint64>(1 - c, line - n);
                    std::memset(t + n, in[i++], size_t(k));
                    n += k;
                }
            }
        }
    } else if (how == 2 || how == 3) {
        QByteArray in(4, 0);
        qToBigEndian<quint32>(quint32(all), in.data());
        in += r.bytes(end - r.at);
        o = qUncompress(in);
        if (o.size() != all)
            return {};
        if (how == 3) // every value says how much it differs from the one before it
            for (int y = 0; y < h; ++y) {
                char* t = o.data() + y * line;
                if (depth == 16)
                    for (int x = 1; x < w; ++x)
                        qToBigEndian<quint16>(quint16(qFromBigEndian<quint16>(t + 2 * x) + qFromBigEndian<quint16>(t + 2 * x - 2)), t + 2 * x);
                else
                    for (int x = 1; x < w; ++x)
                        t[x] = char(t[x] + t[x - 1]);
            }
    }
    if (o.size() != all)
        return {};
    if (depth == 16) {
        QByteArray half(qsizetype(w) * h, 0);
        for (qsizetype i = 0; i < half.size(); ++i)
            half[i] = char((qFromBigEndian<quint16>(o.constData() + 2 * i) * 255u + 32767u) / 65535u);
        return half;
    }
    return o;
}

QImage picture(const QHash<int, QByteArray>& p, int w, int h, int mode)
{
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    if (img.isNull())
        return {};
    const qsizetype n = qsizetype(w) * h;
    auto channel = [&](int id) { const QByteArray b = p.value(id); return b.size() == n ? b : QByteArray(); };
    const QByteArray a = channel(-1), c0 = channel(0), c1 = channel(1), c2 = channel(2), c3 = channel(3);
    for (int y = 0; y < h; ++y) {
        QRgb* o = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const qsizetype i = qsizetype(y) * w + x;
            auto v = [i](const QByteArray& b, int none) { return b.isEmpty() ? none : int(uchar(b[i])); };
            const int alpha = v(a, 255);
            int r = v(c0, 0), g = v(c1, 0), b = v(c2, 0);
            if (mode == 1) {
                g = b = r;
            } else if (mode == 4) { // (255 = no ink)
                const int k = v(c3, 255);
                r = r * k / 255;
                g = g * k / 255;
                b = b * k / 255;
            }
            o[x] = qPremultiply(qRgba(r, g, b, alpha));
        }
    }
    return img;
}

bool readRecord(Reader& r, bool wide, Record* o)
{
    const int top = r.i32(), left = r.i32(), bottom = r.i32(), right = r.i32();
    o->rect = QRect(left, top, std::max(0, right - left), std::max(0, bottom - top));
    const int n = r.u16();
    for (int i = 0; i < n && !r.bad; ++i) {
        const int id = r.i16();
        o->channels.append({id, r.size(wide)});
    }
    if (r.bytes(4) != "8BIM")
        return false;
    o->blend = r.bytes(4);
    o->layer.opacity = r.u8() / 255.0;
    o->clipped = r.u8() != 0;
    o->layer.visible = !(r.u8() & 2);
    r.u8();
    const qint64 extra = r.u32(), end = r.at + extra;
    if (r.bad || end > r.d.size())
        return false;
    const qint64 maskLen = r.u32(), maskEnd = r.at + maskLen;
    if (maskLen >= 18) {
        const int t = r.i32(), l = r.i32(), b = r.i32(), rr = r.i32();
        o->maskRect = QRect(l, t, std::max(0, rr - l), std::max(0, b - t));
        o->maskOutside = r.u8();
        const int flags = r.u8();
        o->maskOff = flags & 2;
        o->maskInvert = flags & 4;
    }
    r.at = maskEnd;
    r.at += r.u32();
    const qint64 nameAt = r.at;
    const int len = r.u8();
    o->layer.name = QString::fromLocal8Bit(r.bytes(len));
    r.at = nameAt + (len + 1 + 3) / 4 * 4;
    static const QSet<QByteArray> large{"LMsk", "Lr16", "Lr32", "Layr", "Mt16", "Mt32", "Mtrn", "Alph", "FMsk", "lnk2", "FEid", "FXid", "PxSD"};
    while (!r.bad && r.at + 12 <= end) {
        const QByteArray sign = r.bytes(4), key = r.bytes(4);
        if (sign != "8BIM" && sign != "8B64")
            break;
        const qint64 size = r.size(wide && large.contains(key)), next = r.at + size + (size & 1);
        if (size < 0 || r.at + size > end)
            break;
        if (key == "luni") {
            const qint64 count = std::min<qint64>(r.u32(), (size - 4) / 2);
            QString s;
            for (qint64 i = 0; i < count; ++i)
                s += QChar(r.u16());
            while (s.endsWith(QChar(0)))
                s.chop(1);
            if (!s.isEmpty())
                o->layer.name = s;
        } else if (key == "lsct" || key == "lsdk") {
            if (const int type = int(r.u32()); type >= 1 && type <= 3)
                o->section = type;
        } else if (key == "iOpa") {
            o->layer.opacity *= r.u8() / 255.0;
        } else if (key == "lfx2" || key == "lrFX" || key == "lmfx") {
            o->effects = true;
        }
        r.at = next;
    }
    r.at = end;
    return !r.bad;
}

void times(QImage& img, const std::function<int(int, int)>& strength)
{
    for (int y = 0; y < img.height(); ++y) {
        QRgb* o = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const int k = strength(x, y);
            if (k < 255) {
                auto m = [&](int c) { return (c * k + 127) / 255; };
                o[x] = qRgba(m(qRed(o[x])), m(qGreen(o[x])), m(qBlue(o[x])), m(qAlpha(o[x])));
            }
        }
    }
}
} // namespace

bool isPsd(const QByteArray& start) { return start.startsWith("8BPS"); }

bool read(const QByteArray& data, File* out, QString* error)
{
    auto fail = [&](const char* why) {
        if (error)
            *error = QString::fromUtf8(why);
        return false;
    };
    Reader r{data};
    if (r.bytes(4) != "8BPS")
        return fail("This is not a Photoshop file.");
    const int version = r.u16();
    const bool wide = version == 2;
    r.at += 6;
    const int channels = r.u16();
    const qint64 h = r.u32(), w = r.u32();
    const int depth = r.u16(), mode = r.u16();
    if (r.bad || (version != 1 && version != 2) || w < 1 || h < 1 || w > 300000 || h > 300000)
        return fail("The file is damaged.");
    if (mode != 1 && mode != 3 && mode != 4)
        return fail("Its color mode can't be read. Save it as RGB color and import it again.");
    if (depth != 8 && depth != 16)
        return fail("Pictures with 32 or 1 bits a channel can't be read. Save it with 8 bits and import it again.");
    out->size = QSize(int(w), int(h));
    r.at += r.u32(); // colors
    r.at += r.u32(); // resources
    const qint64 layers = r.size(wide), layersEnd = r.at + layers;
    if (r.bad || layersEnd > data.size())
        return fail("The file is damaged or incomplete.");
    QList<Record> all;
    if (layers > 0) {
        qint64 length = r.size(wide), start = r.at;
        if (length == 0) { // with 16 bits the layers stand further back
            r.at += r.u32();
            while (!r.bad && r.at + 12 <= layersEnd) {
                const QByteArray sign = r.bytes(4), key = r.bytes(4);
                if (sign != "8BIM" && sign != "8B64")
                    break;
                const bool ours = key == "Lr16" || key == "Layr";
                const qint64 size = r.size(wide && (ours || key == "Lr32" || key == "LMsk" || key == "Mt16" || key == "Mt32" || key == "Mtrn" || key == "Alph" || key == "FMsk"
                                                    || key == "lnk2" || key == "FEid" || key == "FXid" || key == "PxSD"));
                if (ours) {
                    start = r.at;
                    length = size;
                    break;
                }
                r.at += (size + 3) / 4 * 4;
            }
        }
        if (length > 0) {
            r.at = start;
            const int count = std::abs(int(r.i16()));
            for (int i = 0; i < count; ++i) {
                Record rec;
                if (!readRecord(r, wide, &rec))
                    return fail("The file is damaged: its layers can't be read.");
                all.append(rec);
            }
            for (Record& rec : all)
                for (const auto& [id, size] : std::as_const(rec.channels)) {
                    const qint64 next = r.at + size;
                    if (size < 0 || next > data.size())
                        return fail("The file is incomplete.");
                    const QRect box = id == -2 ? rec.maskRect : rec.rect;
                    if (size > 2 && id >= -2 && !box.isEmpty() && rec.section == 0) {
                        const QByteArray p = plane(r, box.width(), box.height(), depth, wide, size);
                        if (p.isEmpty())
                            return fail("The file is damaged: a layer can't be read.");
                        rec.planes.insert(id, p);
                    }
                    r.at = next;
                    r.bad = false;
                }
        }
    }
    QSet<QString> notes;
    int without = 0;
    int base = -1; // (from the bottom up: what the layers above may be clipped to)
    for (int i = 0; i < all.size(); ++i) {
        Record& rec = all[i];
        if (rec.section != 0) {
            base = -1;
            continue;
        }
        const bool has = !rec.rect.isEmpty() && rec.planes.contains(0);
        if (has)
            rec.layer.image = picture(rec.planes, rec.rect.width(), rec.rect.height(), mode);
        else if (rec.rect.isEmpty() && rec.channels.size() > 1)
            ++without;
        rec.layer.at = rec.rect.topLeft();
        if (has && !rec.maskOff && (rec.planes.contains(-2) || (rec.maskOutside == 0 && rec.channels.contains({-2, 2})))) {
            const QByteArray m = rec.planes.value(-2);
            const QPoint by = rec.rect.topLeft() - rec.maskRect.topLeft();
            times(rec.layer.image, [&](int x, int y) {
                const int u = x + by.x(), v = y + by.y();
                const bool in = !m.isEmpty() && u >= 0 && v >= 0 && u < rec.maskRect.width() && v < rec.maskRect.height();
                const int k = in ? uchar(m[qsizetype(v) * rec.maskRect.width() + u]) : rec.maskOutside;
                return rec.maskInvert ? 255 - k : k;
            });
        }
        if (!rec.clipped) {
            base = i;
        } else if (base >= 0 && has) {
            const Layer& b = all[base].layer;
            const QPoint by = rec.layer.at - b.at;
            times(rec.layer.image, [&](int x, int y) {
                const QPoint q = QPoint(x, y) + by;
                return b.image.rect().contains(q) ? qAlpha(b.image.pixel(q)) : 0;
            });
            rec.layer.visible = rec.layer.visible && b.visible;
        }
        if (rec.effects)
            notes.insert("Layer effects such as shadows and outlines are left out. Merge them into the layer first if you need them.");
        if (rec.blend != "norm" && rec.blend != "pass" && has)
            notes.insert("Layers that mix with what is behind them in a special way (multiply, screen...) are shown as normal layers.");
    }
    if (without)
        notes.insert(without == 1 ? QString("One layer has no picture of its own (an adjustment, or empty) and is left out.")
                                  : QString("%1 layers have no picture of their own (adjustments, or empty) and are left out.").arg(without));
    QList<int> inside{-1};
    for (int i = int(all.size()) - 1; i >= 0; --i) { // front to back
        Record& rec = all[i];
        if (rec.section == 3) {
            if (inside.size() > 1)
                inside.removeLast();
            continue;
        }
        rec.layer.parent = inside.last();
        if (rec.section != 0) {
            rec.layer.group = true;
            out->layers.append(rec.layer);
            inside.append(int(out->layers.size()) - 1);
        } else if (!rec.layer.image.isNull()) {
            out->layers.append(rec.layer);
        }
    }
    if (std::none_of(out->layers.begin(), out->layers.end(), [](const Layer& l) { return !l.group; })) {
        // No layers: the finished picture at the end of the file
        out->layers.clear();
        notes.clear();
        r.at = layersEnd;
        r.bad = false;
        const int how = r.u16(), n = std::min(channels, mode == 1 ? 2 : mode == 3 ? 4 : 5);
        QByteArray head(2, 0);
        head[1] = char(how);
        QHash<int, QByteArray> planes;
        const qint64 line = w * depth / 8;
        qint64 sizes = r.at, body = r.at;
        const int each = wide ? 4 : 2;
        if (how == 1)
            body += qint64(channels) * h * each;
        for (int c = 0; c < n; ++c) {
            QByteArray one = head;
            qint64 length = line * h;
            if (how == 1) {
                r.at = sizes + qint64(c) * h * each;
                const QByteArray list = r.bytes(h * each);
                one += list;
                length = 0;
                for (qint64 y = 0; y < h && !r.bad; ++y)
                    length += wide ? qint64(qFromBigEndian<quint32>(list.constData() + y * 4)) : qint64(qFromBigEndian<quint16>(list.constData() + y * 2));
            } else if (how != 0) {
                return fail("The file can't be read.");
            }
            r.at = body;
            one += r.bytes(length);
            body += length;
            Reader in{one};
            const QByteArray p = r.bad ? QByteArray() : plane(in, int(w), int(h), depth, wide, one.size());
            if (p.isEmpty())
                return fail("The file is damaged or incomplete.");
            planes.insert(c == (mode == 1 ? 1 : mode == 3 ? 3 : 4) ? -1 : c, p);
        }
        Layer l;
        l.name = "Picture";
        l.image = picture(planes, int(w), int(h), mode);
        out->layers.append(l);
    }
    out->notes = QStringList(notes.begin(), notes.end());
    out->notes.sort();
    return true;
}

// Everything in a group as one picture
QImage flat(const File& f, int layer, QPoint* at)
{
    const auto& l = f.layers[layer];
    if (!l.group) {
        *at = l.at;
        return l.image;
    }
    QRect box;
    QList<std::pair<QImage, std::pair<QPoint, double>>> all;
    for (int i = 0; i < f.layers.size(); ++i)
        if (f.layers[i].parent == layer && f.layers[i].visible) {
            QPoint p;
            const QImage img = flat(f, i, &p);
            if (img.isNull())
                continue;
            box |= QRect(p, img.size());
            all.append({img, {p, f.layers[i].opacity}});
        }
    if (box.isEmpty())
        return {};
    QImage out(box.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter p(&out);
    for (int i = int(all.size()) - 1; i >= 0; --i) {
        p.setOpacity(all[i].second.second);
        p.drawImage(all[i].second.first - box.topLeft(), all[i].first);
    }
    *at = box.topLeft();
    return out;
}

} // namespace Asp::Psd

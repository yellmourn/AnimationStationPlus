#include "Render.h"

#include "Bend.h"
#include "Morph.h"
#include "Solid.h"

#include <QCache>
#include <QPainter>

#include <algorithm>

#include <cmath>

namespace Asp {
namespace {

double drawnScale(const QTransform& t)
{
    // The larger of both directions, or a squeezed picture would lose detail along its long side.
    return std::max(std::hypot(t.m11(), t.m12()), std::hypot(t.m21(), t.m22()));
}

QImage tinted(QImage img, const QColor& c)
{
    QPainter p(&img);
    p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    QColor k = c;
    k.setAlphaF(0.62f);
    p.fillRect(img.rect(), k);
    return img;
}

void drawPart(QPainter& p, const Drawing& d, const QTransform& t, double opacity, const QColor& tint = {})
{
    if (opacity <= 0)
        return;
    p.save();
    int level = 0;
    QImage img = d.reduced(drawnScale(t * p.transform()), &level);
    if (tint.isValid()) {
        static QMutex lock;
        static QCache<QString, QImage> cache(256 * 1024); // KB
        const QString key = d.id + '/' + QString::number(level) + '/' + tint.name();
        QMutexLocker l(&lock);
        if (const QImage* have = cache.object(key)) {
            img = *have;
        } else {
            img = tinted(img, tint);
            cache.insert(key, new QImage(img), int(img.sizeInBytes() / 1024) + 1);
        }
    }
    p.setTransform(t, true);
    p.setOpacity(p.opacity() * opacity);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setRenderHint(QPainter::Antialiasing);
    const double k = double(1 << level);
    // (Halving rounds odd sizes up: the reduced picture may cover up to a pixel more than the original.)
    p.drawImage(QRectF(d.at.x(), d.at.y(), img.width() * k, img.height() * k), img, QRectF(img.rect()));
    p.restore();
}

// One or two drawings as meshes; the second lies over the first, so much of it (they have the same outline then).
struct Sheet {
    const Drawing* d;
    Bending::Mesh mesh;
};
void drawSheets(QPainter& p, const QList<Sheet>& sheets, double second, const QTransform& t, double opacity, const QColor& tint = {})
{
    if (opacity <= 0)
        return;
    // In the pixels of the screen or picture
    const double ratio = p.device()->devicePixelRatioF();
    const QTransform pixels = p.transform() * QTransform::fromScale(ratio, ratio);
    QRectF seen(0, 0, p.device()->width() * ratio, p.device()->height() * ratio);
    if (p.hasClipping())
        seen &= pixels.mapRect(p.clipBoundingRect());
    QPoint origin;
    QImage img = Bending::draw(*sheets[0].d, sheets[0].mesh, t * pixels, seen.toAlignedRect(), &origin);
    if (sheets.size() > 1) {
        QPoint at;
        const QImage over = Bending::draw(*sheets[1].d, sheets[1].mesh, t * pixels, seen.toAlignedRect(), &at);
        if (!over.isNull()) {
            const QRect both = QRect(origin, img.size()) | QRect(at, over.size());
            QImage one(both.size(), QImage::Format_ARGB32_Premultiplied);
            one.fill(Qt::transparent);
            QPainter q(&one);
            q.drawImage(origin - both.topLeft(), img);
            q.setOpacity(second);
            q.drawImage(at - both.topLeft(), over);
            q.end();
            img = one;
            origin = both.topLeft();
        }
    }
    if (img.isNull())
        return;
    if (tint.isValid())
        img = tinted(img, tint);
    img.setDevicePixelRatio(ratio);
    p.save();
    p.resetTransform();
    p.setOpacity(p.opacity() * opacity);
    p.drawImage(QPointF(origin) / ratio, img);
    p.restore();
}

void drawAny(QPainter& p, const Part& part, const Pose& q, const QTransform& t, double strength, bool plain, const QColor& tint = {})
{
    if (q.drawing < 0 || q.drawing >= part.drawings.size() || part.drawings[q.drawing]->empty())
        return;
    const double opacity = std::clamp(q.opacity, 0.0, 1.0) * strength;
    if (part.solid) {
        if (opacity <= 0)
            return;
        if (!plain && Bending::isBent(part.bend, q)) { // put right by hand
            const DrawingPtr now = Toon::drawing(part, q);
            return drawSheets(p, {{now.get(), Bending::mesh(*now, part.bend, q)}}, 1, t, opacity, tint);
        }
        // Drawn anew in the size it is seen in
        const double ratio = p.device()->devicePixelRatioF();
        const int side = int(std::ceil(std::clamp(drawnScale(t * p.transform()) * ratio * Toon::kSide, 32.0, 4000.0) / 32)) * 32;
        QImage img = Toon::draw(part.solid, q.dials, part.cartoon, side);
        if (tint.isValid())
            img = tinted(img, tint);
        p.save();
        p.setTransform(t, true);
        p.setOpacity(p.opacity() * opacity);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(QRectF(-Toon::kSide / 2.0, -Toon::kSide / 2.0, Toon::kSide, Toon::kSide), img);
        p.restore();
        return;
    }
    const Drawing& d = *part.drawings[q.drawing];
    if (!plain && Morph::on(part, q)) {
        const DrawingPtr &a = part.drawings[q.blendFrom], &b = part.drawings[q.blendTo];
        const double second = Morph::second(q.blend);
        QList<Sheet> sheets;
        if (second < 1)
            sheets.append({a.get(), Morph::mesh(a, b, q.blend, part.bend, q)});
        if (second > 0)
            sheets.append({b.get(), Morph::mesh(b, a, 1 - q.blend, part.bend, q)});
        drawSheets(p, sheets, second, t, opacity, tint);
    } else if (!plain && Bending::isBent(part.bend, q))
        drawSheets(p, {{&d, Bending::mesh(d, part.bend, q)}}, 1, t, opacity, tint);
    else
        drawPart(p, d, t, opacity, tint);
}

bool sameLook(const Pose& a, const QTransform& ta, const Pose& b, const QTransform& tb)
{
    const double k[] = {ta.m11() - tb.m11(), ta.m12() - tb.m12(), ta.m21() - tb.m21(), ta.m22() - tb.m22()};
    for (double v : k)
        if (std::abs(v) > 1e-6)
            return false;
    return a.drawing == b.drawing && a.opacity == b.opacity && a.bend == b.bend && a.blend == b.blend && a.blendFrom == b.blendFrom && a.blendTo == b.blendTo && a.dials == b.dials
        && std::hypot(ta.dx() - tb.dx(), ta.dy() - tb.dy()) < 1e-4;
}

} // namespace

QList<Ghost> ghosts(const Scene& s, const Stand& now, int part, int frame, int before, int after)
{
    QList<Ghost> out;
    const Part& p = s.parts[part];
    auto side = [&](int step, int count) {
        QList<Ghost> found;
        for (int k = 1; k <= count; ++k) {
            const int f = frame + step * k;
            if (f < 1 || f > s.length)
                break;
            if (!p.visible(f))
                continue;
            const Stand t = s.stand(f);
            bool seen = p.visible(frame) && sameLook(now.pose[part], now.to[part], t.pose[part], t.to[part]);
            for (const Ghost& g : std::as_const(found))
                seen = seen || sameLook(g.pose, g.to, t.pose[part], t.to[part]);
            if (!seen)
                found.append({f, step < 0, 0.55 - 0.3 * (k - 1) / std::max(1, count), t.pose[part], t.to[part]});
        }
        std::reverse(found.begin(), found.end());
        out += found;
    };
    side(-1, before);
    side(1, after);
    return out;
}

void drawFrame(QPainter& p, const Scene& s, int frame, const QSize& size, const RenderOptions& o)
{
    if (o.background && o.which != RenderOptions::Above)
        p.fillRect(QRect(QPoint(0, 0), size), s.background);
    const Stand now = s.stand(frame);
    bool before = true; // still behind the one in the middle
    for (int i : s.order(now)) {
        const Part& part = s.parts[i];
        const bool middle = o.which != RenderOptions::All && part.id == o.middle;
        if (middle)
            before = false;
        if ((o.which == RenderOptions::Below && !before && !middle) || (o.which == RenderOptions::Above && (before || middle)))
            continue;
        if (part.hidden || (!o.only.isEmpty() && !o.only.contains(part.id)))
            continue;
        const bool plain = part.id == o.plain;
        if (part.onion && (o.onionBefore > 0 || o.onionAfter > 0))
            for (const Ghost& g : ghosts(s, now, i, frame, o.onionBefore, o.onionAfter)) {
                const DrawingPtr d = part.drawings.value(g.pose.drawing);
                const QTransform aside = d && !o.traced.isEmpty() ? o.traced.value(part.id + '/' + d->id) : QTransform();
                drawAny(p, part, g.pose, g.to * aside, g.strength, plain, g.before ? QColor(0x2f, 0xb8, 0x6a) : QColor(0xe5, 0x48, 0x4d));
            }
        if (part.visible(frame) && !middle)
            drawAny(p, part, now.pose[i], now.to[i], 1, plain);
    }
}

QImage renderFrame(const Scene& s, int frame, const QSize& size, const QSize& out, bool background)
{
    QImage img(out, QImage::Format_ARGB32_Premultiplied);
    if (img.isNull())
        return img;
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.scale(double(out.width()) / size.width(), double(out.height()) / size.height());
    RenderOptions o;
    o.background = background;
    drawFrame(p, s, frame, size, o);
    return img;
}

bool drawnAt(const Part& part, const Pose& p, const QPointF& at)
{
    if (p.drawing < 0 || p.drawing >= part.drawings.size() || p.opacity <= 0)
        return false;
    if (part.solid)
        return drawnAt(*Toon::drawing(part, p), part.bend, p, at);
    const Drawing& d = *part.drawings[p.drawing];
    if (!Morph::on(part, p))
        return drawnAt(d, part.bend, p, at);
    const bool second = p.drawing == p.blendTo;
    const DrawingPtr &own = part.drawings[second ? p.blendTo : p.blendFrom], &other = part.drawings[second ? p.blendFrom : p.blendTo];
    QPointF q;
    if (!Morph::mesh(own, other, second ? 1 - p.blend : p.blend, part.bend, p).find(at, &q))
        return false;
    const QPoint px = QPoint(int(std::floor(q.x())), int(std::floor(q.y()))) - own->at;
    return own->image.rect().contains(px) && qAlpha(own->image.pixel(px)) > 16;
}

bool drawnAt(const Drawing& d, const Bend& b, const Pose& p, const QPointF& at)
{
    QPointF q = at;
    if (Bending::isBent(b, p) && !Bending::mesh(d, b, p).find(at, &q))
        return false;
    const QPoint px = QPoint(int(std::floor(q.x())), int(std::floor(q.y()))) - d.at;
    return d.image.rect().contains(px) && qAlpha(d.image.pixel(px)) > 16;
}

int partAt(const Scene& s, int frame, const QPointF& at, const QSet<QString>& only)
{
    const Stand now = s.stand(frame);
    const QList<int> order = s.order(now);
    for (int k = int(order.size()) - 1; k >= 0; --k) {
        const int i = order[k];
        const Part& part = s.parts[i];
        if (part.hidden || part.locked || !part.visible(frame) || (!only.isEmpty() && !only.contains(part.id)))
            continue;
        bool ok = false;
        const QPointF q = now.to[i].inverted(&ok).map(at);
        if (ok && drawnAt(part, now.pose[i], q))
            return i;
    }
    return -1;
}

} // namespace Asp

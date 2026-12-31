#include "Render.h"

#include <QCache>
#include <QPainter>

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
    p.drawImage(QRectF(0, 0, img.width() * k, img.height() * k), img, QRectF(img.rect()));
    p.restore();
}

} // namespace

void drawFrame(QPainter& p, const Scene& s, int frame, const QSize& size, const RenderOptions& o)
{
    if (o.background)
        p.fillRect(QRect(QPoint(0, 0), size), s.background);
    for (int i = int(s.parts.size()) - 1; i >= 0; --i) {
        const Part& part = s.parts[i];
        if (part.hidden || (!o.only.isEmpty() && !o.only.contains(part.id)))
            continue;
        if (part.onion && (o.onionBefore > 0 || o.onionAfter > 0)) {
            auto ghost = [&](int f, const QColor& c, double strength) {
                if (part.visible(f))
                    if (const Drawing* d = part.drawing(f))
                        drawPart(p, *d, s.transform(i, f), s.opacity(i, f) * strength, c);
            };
            const int now = part.poseIndex(frame);
            // Held poses look the same in every frame: one copy for each pose is enough, the farthest first.
            for (int k = 0; k < now; ++k)
                if (part.poses[k + 1].frame > frame - o.onionBefore) {
                    const int f = std::max(part.poses[k].frame, frame - o.onionBefore);
                    ghost(f, QColor(0x2f, 0xb8, 0x6a), 0.55 - 0.3 * (frame - f - 1) / std::max(1, o.onionBefore));
                }
            for (int k = int(part.poses.size()) - 1; k > now; --k)
                if (part.poses[k].frame <= std::min(s.length, frame + o.onionAfter)) {
                    const int f = part.poses[k].frame;
                    ghost(f, QColor(0xe5, 0x48, 0x4d), 0.55 - 0.3 * (f - frame - 1) / std::max(1, o.onionAfter));
                }
        }
        if (part.visible(frame))
            if (const Drawing* d = part.drawing(frame))
                drawPart(p, *d, s.transform(i, frame), s.opacity(i, frame));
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

int partAt(const Scene& s, int frame, const QPointF& at, const QSet<QString>& only)
{
    for (int i = 0; i < s.parts.size(); ++i) {
        const Part& part = s.parts[i];
        if (part.hidden || part.locked || !part.visible(frame) || (!only.isEmpty() && !only.contains(part.id)))
            continue;
        const Drawing* d = part.drawing(frame);
        bool ok = false;
        const QPointF q = s.transform(i, frame).inverted(&ok).map(at);
        const QPoint px(int(std::floor(q.x())), int(std::floor(q.y())));
        if (d && ok && d->image.rect().contains(px) && qAlpha(d->image.pixel(px)) > 16)
            return i;
    }
    return -1;
}

} // namespace Asp

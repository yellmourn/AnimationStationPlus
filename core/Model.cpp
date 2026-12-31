#include "Model.h"

#include <QBuffer>
#include <QRegularExpression>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace Asp {

QString newId() { return QUuid::createUuid().toString(QUuid::Id128).left(12); }

std::shared_ptr<const Drawing> Drawing::fromImage(const QString& name, const QImage& image, const QString& id)
{
    if (image.isNull())
        return {};
    auto d = std::make_shared<Drawing>();
    d->id = id.isEmpty() ? newId() : id;
    d->name = name;
    QBuffer b(&d->png);
    b.open(QIODevice::WriteOnly);
    if (!image.save(&b, "PNG", 80))
        return {};
    d->image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    d->image.setDevicePixelRatio(1);
    return d;
}

std::shared_ptr<const Drawing> Drawing::fromPng(const QString& name, const QByteArray& png, const QString& id)
{
    QImage img;
    if (!img.loadFromData(png, "PNG"))
        return {};
    auto d = std::make_shared<Drawing>();
    d->id = id;
    d->name = name;
    d->png = png;
    d->image = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    d->image.setDevicePixelRatio(1);
    return d;
}

static QImage halved(const QImage& s)
{
    const int w = std::max(1, (s.width() + 1) / 2), h = std::max(1, (s.height() + 1) / 2);
    QImage o(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        const QRgb* a = reinterpret_cast<const QRgb*>(s.constScanLine(std::min(2 * y, s.height() - 1)));
        const QRgb* b = 2 * y + 1 < s.height() ? reinterpret_cast<const QRgb*>(s.constScanLine(2 * y + 1)) : nullptr;
        QRgb* d = reinterpret_cast<QRgb*>(o.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const int x0 = std::min(2 * x, s.width() - 1), x1 = 2 * x + 1;
            const QRgb p[4] = {a[x0], x1 < s.width() ? a[x1] : 0, b ? b[x0] : 0, b && x1 < s.width() ? b[x1] : 0};
            int r = 2, g = 2, bl = 2, al = 2;
            for (QRgb c : p) {
                r += qRed(c);
                g += qGreen(c);
                bl += qBlue(c);
                al += qAlpha(c);
            }
            d[x] = qRgba(r / 4, g / 4, bl / 4, al / 4);
        }
    }
    return o;
}

QImage Drawing::reduced(double scale, int* level) const
{
    int want = 0;
    while (scale <= 0.5 && want < 12 && (image.width() >> want) > 1 && (image.height() >> want) > 1) {
        scale *= 2;
        ++want;
    }
    *level = want;
    if (want == 0)
        return image;
    QMutexLocker l(&m_lock);
    while (m_levels.size() < want)
        m_levels.append(halved(m_levels.isEmpty() ? image : m_levels.last()));
    return m_levels[want - 1];
}

bool Pose::sameLook(const Pose& o) const
{
    return pos == o.pos && angle == o.angle && sx == o.sx && sy == o.sy && slant == o.slant && opacity == o.opacity
        && drawing == o.drawing;
}

QTransform Pose::matrix(const QPointF& pivot) const
{
    QTransform t;
    t.translate(pos.x(), pos.y());
    t.rotate(angle);
    if (slant != 0)
        t.shear(std::tan(slant * M_PI / 180), 0);
    t.scale(sx, sy);
    t.translate(-pivot.x(), -pivot.y());
    return t;
}

int Part::poseIndex(int frame) const
{
    int i = 0;
    while (i + 1 < poses.size() && poses[i + 1].frame <= frame)
        ++i;
    return i;
}

Pose& Part::poseForEdit(int frame)
{
    const int i = poseIndex(frame);
    if (poses[i].frame == frame)
        return poses[i];
    Pose p = poses[i];
    p.frame = frame;
    const int at = poses[i].frame > frame ? i : i + 1; // before the first pose
    poses.insert(at, p);
    return poses[at];
}

bool Part::removePose(int frame)
{
    const int i = poseIndex(frame);
    if (poses[i].frame != frame || poses.size() < 2)
        return false;
    poses.removeAt(i);
    return true;
}

const Drawing* Part::drawing(int frame) const
{
    const int d = pose(frame).drawing;
    return d >= 0 && d < drawings.size() ? drawings[d].get() : nullptr;
}

void Part::movePivot(const QPointF& to)
{
    for (Pose& p : poses)
        p.pos = p.matrix(pivot).map(to);
    pivot = to;
}

int Scene::indexOf(const QString& partId) const
{
    for (int i = 0; i < parts.size(); ++i)
        if (parts[i].id == partId)
            return i;
    return -1;
}

QTransform Scene::parentTransform(int part, int frame) const
{
    QTransform t;
    int p = indexOf(parts[part].parent);
    for (int guard = 0; p >= 0 && guard < 256; ++guard) { // (a damaged file could hold a circle)
        // The child's space is its parent's drawing, so that it moves, turns and grows with it.
        t = t * parts[p].pose(frame).matrix(parts[p].pivot);
        p = parts[p].parent.isEmpty() ? -1 : indexOf(parts[p].parent);
    }
    return t;
}

QTransform Scene::transform(int part, int frame) const
{
    return parts[part].pose(frame).matrix(parts[part].pivot) * parentTransform(part, frame);
}

double Scene::opacity(int part, int frame) const { return std::clamp(parts[part].pose(frame).opacity, 0.0, 1.0); }

void Scene::setLength(int frames)
{
    frames = std::clamp(frames, 1, 100000);
    const bool whole = loopStop >= length;
    length = frames;
    loopStop = whole ? frames : std::min(loopStop, frames);
    loopStart = std::clamp(loopStart, 1, loopStop);
}

QString Rate::text() const { return den == 1 ? QString::number(num) : QString::number(fps(), 'f', 3).remove(QRegularExpression("0+$")); }

Rate Rate::from(double fps)
{
    for (int n : {24, 30, 48, 60, 120})
        if (std::abs(fps - n * 1000.0 / 1001) < 0.006)
            return {n * 1000, 1001};
    fps = std::clamp(fps, 1.0, 120.0);
    if (std::abs(fps - std::round(fps)) < 0.0005)
        return {int(std::lround(fps)), 1};
    return {int(std::lround(fps * 1000)), 1000};
}

Project Project::blank(const QSize& size, const Rate& rate, int length)
{
    Project p;
    p.size = size;
    p.rate = rate;
    Scene s;
    s.id = newId();
    s.name = "Scene 1";
    s.length = s.loopStop = length;
    p.scenes.append(s);
    return p;
}

void Project::setRate(const Rate& r, bool keepTime)
{
    const double k = r.fps() / rate.fps();
    rate = r;
    if (!keepTime)
        return;
    auto start = [k](int f) { return int(std::lround((f - 1) * k)) + 1; }; // first frame of something
    auto end = [k](int f) { return std::max(1, int(std::lround(f * k))); };
    for (Scene& s : scenes) {
        for (Part& p : s.parts) {
            QList<Pose> out;
            for (Pose q : std::as_const(p.poses)) {
                q.frame = start(q.frame);
                if (!out.isEmpty() && out.last().frame == q.frame)
                    out.last() = q; // two poses in one slow frame: the later one stays
                else
                    out.append(q);
            }
            p.poses = out;
            p.first = start(p.first);
            if (p.last)
                p.last = std::max(p.first, end(p.last));
        }
        s.length = end(s.length);
        s.loopStop = std::clamp(end(s.loopStop), 1, s.length);
        s.loopStart = std::clamp(start(s.loopStart), 1, s.loopStop);
    }
}

} // namespace Asp

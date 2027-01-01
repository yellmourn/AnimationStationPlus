// Views, faces and outfits.

#include "Bend.h"
#include "Character.h"
#include "Solid.h"
#include "Lips.h"

#include <algorithm>
#include <cmath>

namespace Asp::Character {
namespace {
bool fail(QString* error, const QString& why)
{
    if (error)
        *error = why;
    return false;
}
QRectF boxOf(const Part& p)
{
    QRectF b;
    for (const DrawingPtr& d : p.drawings)
        if (!d->empty())
            b |= QRectF(d->rect());
    return b;
}
int control(Scene* s, int root, Control::Kind k)
{
    int i = s->findControl(s->parts[root].id, k);
    if (i < 0) {
        Control c;
        c.id = newId();
        c.root = s->parts[root].id;
        c.kind = k;
        s->controls.append(c);
        i = int(s->controls.size()) - 1;
    }
    return i;
}
void put(Control* c, const Look& l)
{
    for (Look& o : c->looks)
        if (o.name.compare(l.name, Qt::CaseInsensitive) == 0) {
            o.parts = l.parts;
            return;
        }
    c->looks.append(l);
}
} // namespace

bool makeTurn(Scene* s, int root, int frame, QString* error)
{
    const Part& head = s->parts[root];
    if (head.solid) { // it only has to be told how far; a whole figure turns its head
        QString on, under;
        bool body = false;
        for (const Solid::Joint& j : head.solid->joints) {
            on = j.label == "Head" ? j.name : on;
            under = j.label == "Neck" ? j.name : under;
            body = body || j.label == "Hips";
        }
        Control& c = s->controls[control(s, root, Control::Turn)];
        const struct {
            const char* name;
            QPointF at;
            double turn, tip;
        } views[] = {{"Left", {-1, 0}, -90, 0}, {"Right", {1, 0}, 90, 0}, {"Up", {0, -1}, 0, 30}, {"Down", {0, 1}, 0, -25}};
        for (const auto& v : views) {
            Look l;
            l.name = v.name;
            l.at = v.at;
            Change k;
            auto add = [&](const QString& joint, double share) {
                if (v.turn != 0)
                    k.dials.insert(joint + "turn", v.turn * share);
                if (v.tip != 0)
                    k.dials.insert(joint + "tip", v.tip * share);
            };
            if (!body || on.isEmpty())
                add({}, 1);
            else {
                add("joint:" + on + ":", under.isEmpty() ? 0.8 : 0.55);
                if (!under.isEmpty())
                    add("joint:" + under + ":", 0.35);
            }
            l.parts.insert(head.id, k);
            put(&c, l);
        }
        return true;
    }
    const Stand st = s->stand(frame, false, false);
    const QRectF box = boxOf(head);
    QList<int> on;
    for (int i : s->family(root))
        if (i != root && s->parentOf(i) == root && !boxOf(s->parts[i]).isEmpty())
            on.append(i);
    if (on.isEmpty() || box.isEmpty())
        return fail(error, "Nothing is attached to this part. Attach the eyes, nose, mouth and hair to the head first.");
    const double R = box.width() / 2, H = box.height() / 2;
    Control& c = s->controls[control(s, root, Control::Turn)];
    const struct {
        const char* name;
        QPointF at;
        double yaw, pitch;
    } views[] = {{"Left", {-1, 0}, -27, 0}, {"Right", {1, 0}, 27, 0}, {"Up", {0, -1}, 0, -13}, {"Down", {0, 1}, 0, 12}};
    for (const auto& v : views) {
        Look l;
        l.name = v.name;
        l.at = v.at;
        for (int i : std::as_const(on)) {
            const Part& p = s->parts[i];
            const QPointF mid = st.pose[i].matrix(p.pivot).map(boxOf(p).center());
            const bool front = i - st.pose[i].order < root - st.pose[root].order; // lies over the head
            const bool ear = p.role.startsWith("ear"), nose = p.role == "nose", hair = p.role == "hair";
            const double x = std::clamp((mid.x() - box.center().x()) / R, -0.96, 0.96), y = std::clamp((mid.y() - box.center().y()) / H, -0.96, 0.96);
            const double a = std::asin(x), b = std::asin(y), turn = v.yaw * M_PI / 180 * (front ? 1 : -1), tip = v.pitch * M_PI / 180 * (front ? 1 : -1);
            const double out = nose ? 1.3 : hair && front ? 0.13 : hair ? 0.45 : 1; // (hair covers the whole head: it hardly moves, or a bald spot shows)
            Change k;
            k.pos = QPointF((std::sin(a + turn) - x) * R * out, (std::sin(b + tip) - y) * H * out);
            auto narrow = [](double before, double now) { return std::clamp(std::cos(now) / std::max(0.2, std::cos(before)), 0.45, 1.2); };
            // Width as it is seen: a picture that is turned a quarter gets lower instead
            const bool lies = std::abs(std::sin(st.pose[i].angle * M_PI / 180)) > 0.7;
            double kx = ear || hair ? 1 : narrow(a, a + turn), ky = ear || hair ? 1 : narrow(b, b + tip);
            if (lies)
                std::swap(kx, ky);
            k.sx = kx;
            k.sy = ky;
            if (ear && v.yaw != 0) { // the far one hides behind the head, the near one comes to the front
                const bool far = (x > 0) == (v.yaw > 0);
                if (far && front)
                    k.order = -(root - i);
                else if (!far && !front)
                    k.order = i - root;
            }
            // (a part that grows around its turning point while its middle stays)
            Pose q = st.pose[i];
            const QPointF was = q.matrix(p.pivot).map(boxOf(p).center());
            q.sx *= k.sx;
            q.sy *= k.sy;
            k.pos += was - q.matrix(p.pivot).map(boxOf(p).center());
            if (k.any())
                l.parts.insert(p.id, k);
        }
        put(&c, l);
    }
    return true;
}

bool makeFaces(Scene* s, int root, int frame, QString* error)
{
    const int mouth = find(*s, root, "mouth");
    QList<int> eyes, brows;
    for (const char* r : {"eye-l", "eye-r", "eyes"})
        if (const int i = find(*s, root, r); i >= 0)
            eyes.append(i);
    for (const char* r : {"brow-l", "brow-r"})
        if (const int i = find(*s, root, r); i >= 0)
            brows.append(i);
    if (mouth < 0 && eyes.isEmpty() && brows.isEmpty())
        return fail(error, "No eyes, eyebrows or mouth were found. Press \"Who Is Who\" and tell which part is which.");
    if (mouth >= 0 && s->parts[mouth].bend.kind == Bend::None && !boxOf(s->parts[mouth]).isEmpty())
        s->parts[mouth].bend = Bending::grid(boxOf(s->parts[mouth]), 3, 2);
    const Stand st = s->stand(frame, false, false);
    Control& c = s->controls[control(s, root, Control::Face)];
    const double size = boxOf(s->parts[root]).height();
    const struct {
        const char* name;
        QPointF at;
        double smile, mouthX, mouthY; // corners up (in widths of the mouth), size
        double browUp, browTurn;      // in heights of the head; degrees, positive = the inner ends go up
        double eye;                   // how far open
        int shape;                    // the mouth it has when it isn't speaking
    } faces[] = {{"Happy", {0, -1}, 0.10, 1.25, 1.0, 0.02, 4, 0.9, Lips::Rest}, {"Surprised", {1, 0}, 0, 0.8, 0.9, 0.055, 3, 1.2, Lips::Round},
                 {"Sad", {0, 1}, -0.20, 0.95, 1.0, 0.012, 16, 0.85, Lips::Closed}, {"Angry", {-1, 0}, -0.15, 1.0, 1.0, -0.03, -18, 0.85, Lips::Closed},
                 {"Sleepy", {0.7071, 0.7071}, -0.02, 0.8, 0.9, -0.01, 5, 0.45, Lips::Rest}};
    for (const auto& f : faces) {
        Look l;
        l.name = f.name;
        l.at = f.at;
        auto keep = [&](int i, Change k) {
            if (k.any())
                l.parts.insert(s->parts[i].id, k);
        };
        auto grow = [&](int i, double kx, double ky) { // around the middle
            const Part& p = s->parts[i];
            Pose q = st.pose[i];
            const QPointF mid = boxOf(p).center(), was = q.matrix(p.pivot).map(mid);
            q.sx *= kx;
            q.sy *= ky;
            q.pos += was - q.matrix(p.pivot).map(mid);
            return Change::between(st.pose[i], q);
        };
        if (mouth >= 0) {
            Change k = grow(mouth, f.mouthX, f.mouthY);
            const Part& p = s->parts[mouth];
            const int rest = std::clamp(st.pose[mouth].drawing, 0, int(p.drawings.size()) - 1), own = p.mouth.isEmpty() ? -1 : p.mouth.value(f.shape, -1);
            if (own >= 0 && own != rest) {
                k.from = rest;
                k.drawing = own;
            }
            if (p.bend.kind == Bend::Grid && f.smile != 0) {
                const QRectF b = boxOf(p);
                const double wide = b.width() / std::max(1.0, double(p.drawings[k.drawing >= 0 ? k.drawing : rest]->rect().width()));
                for (const QPointF& g : p.bend.points) {
                    const double x = (g.x() - b.center().x()) / std::max(1.0, b.width() / 2);
                    k.bend.append({0, -f.smile * std::min(4.0, wide * wide) * b.width() * (x * x - 0.35)});
                }
            }
            keep(mouth, k);
        }
        for (int i : std::as_const(eyes))
            keep(i, grow(i, 1, f.eye));
        for (int i : std::as_const(brows)) {
            Change k;
            k.pos = {0, -f.browUp * size};
            k.angle = s->parts[i].role == "brow-l" ? -f.browTurn : f.browTurn; // (the inner end of the left one is its right end)
            keep(i, k);
        }
        put(&c, l);
    }
    return true;
}

QPointF freeSpot(const Control& c)
{
    static const QPointF turn[] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-0.5, 0}, {0.5, 0}, {0, -0.5}, {0, 0.5}};
    auto taken = [&](const QPointF& p) {
        for (const Look& l : c.looks)
            if (std::hypot(l.at.x() - p.x(), l.at.y() - p.y()) < 0.1)
                return true;
        return false;
    };
    if (c.kind == Control::Turn)
        for (const QPointF& p : turn)
            if (!taken(p))
                return p;
    for (int step = 90; step >= 15; step = step == 90 ? 45 : step == 45 ? 30 : 15)
        for (int a = 0; a < 360; a += step) {
            const QPointF p(std::sin(a * M_PI / 180), -std::cos(a * M_PI / 180));
            if (!taken(p))
                return p;
            if (step == 15 && a == 345)
                return p;
        }
    return {0, -1};
}

bool keepLook(Scene* s, int ci, const Scene& before, int frame, const QString& name, const QPointF& at)
{
    const int root = s->indexOf(s->controls[ci].root);
    if (root < 0)
        return false;
    Look l;
    l.name = name;
    l.at = at;
    for (int i : s->family(root)) {
        Part& p = s->parts[i];
        const int old = before.indexOf(p.id);
        if (old < 0)
            continue;
        const Part& o = before.parts[old];
        const Change k = Change::between(o.pose(frame), p.pose(frame));
        if (k.any())
            l.parts.insert(p.id, k);
        // Back to how it was in this frame; what was done elsewhere stays
        Pose was = o.pose(frame);
        if (!o.hasPose(frame) && p.hasPose(frame) && p.poses.size() > 1) {
            const int shown = p.poses[p.poseIndex(frame)].drawing;
            p.removePose(frame);
            for (int n = p.keyIndex(p.lookFrame(frame)) + 1; n < p.poses.size() && p.poses[n].drawing == shown && shown != was.drawing && o.drawingIndex(p.poses[n].frame) != shown; ++n)
                p.poses[n].drawing = o.drawingIndex(p.poses[n].frame); // (a swapped drawing runs on to later poses)
        } else if (p.hasPose(frame)) {
            Pose& q = p.poseForEdit(frame);
            was.frame = q.frame;
            was.move = q.move;
            was.pin = q.pin;
            q = was;
        }
    }
    if (l.parts.isEmpty())
        return false;
    put(&s->controls[ci], l);
    return true;
}

// ---- Outfits
namespace {
void pad(Part* p, QList<DrawingPtr>* l)
{
    while (l->size() < p->drawings.size())
        l->append(p->drawings[l->size()]); // drawn later: the same in every outfit until it is changed
}
} // namespace

void addOutfit(Scene* s, const QString& name, const QList<int>& parts)
{
    if (s->outfits.isEmpty()) {
        s->outfits.append("Standard");
        s->outfit = "Standard";
    }
    s->outfits.append(name);
    for (int i : parts) {
        Part& p = s->parts[i];
        for (const QString& o : std::as_const(s->outfits)) // every other outfit keeps what it shows now
            if (o != s->outfit && !p.wardrobe.contains(o))
                p.wardrobe.insert(o, p.drawings);
        pad(&p, &p.wardrobe[name]);
    }
    wear(s, name);
}

void wear(Scene* s, const QString& outfit)
{
    if (outfit == s->outfit || !s->outfits.contains(outfit))
        return;
    for (Part& p : s->parts) {
        if (!p.wardrobe.contains(outfit))
            continue; // the same in both
        QList<DrawingPtr> next = p.wardrobe.take(outfit);
        pad(&p, &next);
        p.wardrobe.insert(s->outfit, p.drawings);
        p.drawings = next;
    }
    s->outfit = outfit;
}

void removeOutfit(Scene* s, const QString& outfit)
{
    if (s->outfits.size() < 2 || !s->outfits.contains(outfit))
        return;
    if (s->outfit == outfit)
        wear(s, s->outfits[s->outfits[0] == outfit ? 1 : 0]);
    for (Part& p : s->parts)
        p.wardrobe.remove(outfit);
    s->outfits.removeAll(outfit);
    if (s->outfits.size() == 1) {
        s->outfits.clear();
        s->outfit.clear();
        for (Part& p : s->parts)
            p.wardrobe.clear();
    }
}

int recolor(Part* p, const QColor& from, const QColor& to, double tolerance)
{
    const double far = 20 + 200 * std::clamp(tolerance, 0.0, 1.0);
    const int fr = from.red(), fg = from.green(), fb = from.blue();
    int count = 0;
    for (DrawingPtr& d : p->drawings) {
        QImage img = d->image.convertToFormat(QImage::Format_ARGB32);
        bool any = false;
        for (int y = 0; y < img.height(); ++y) {
            QRgb* l = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < img.width(); ++x) {
                if (!qAlpha(l[x]))
                    continue;
                const double r = qRed(l[x]) - fr, g = qGreen(l[x]) - fg, b = qBlue(l[x]) - fb;
                // Lighter or darker counts less than another color
                const double light = (r + g + b) / 3, tint = std::sqrt(((r - light) * (r - light) + (g - light) * (g - light) + (b - light) * (b - light)) * 1.5);
                const double away = std::hypot(tint * 1.6, light * 0.8), share = std::clamp((far - away) / (far * 0.35), 0.0, 1.0);
                if (share <= 0)
                    continue;
                auto mix = [share](int old, double now) { return std::clamp(int(std::lround(old + (now - old) * share)), 0, 255); };
                l[x] = qRgba(mix(qRed(l[x]), to.red() + r), mix(qGreen(l[x]), to.green() + g), mix(qBlue(l[x]), to.blue() + b), qAlpha(l[x]));
                any = true;
            }
        }
        if (any) {
            d = Drawing::fromImage(d->name, img, {}, d->at);
            ++count;
        }
    }
    return count;
}

} // namespace Asp::Character

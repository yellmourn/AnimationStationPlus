#include "Turnaround.h"

#include "Character.h"

#include <algorithm>
#include <cmath>

namespace Asp::Turnaround {
namespace {

bool fail(QString* error, const QString& why)
{
    if (error)
        *error = why;
    return false;
}

QRectF boxOf(const Part& p, int frame)
{
    const Drawing* d = p.drawing(frame);
    return d && !d->empty() ? QRectF(d->rect()) : QRectF();
}
QRect seen(const Piece& p) // only where something is
{
    const auto d = Drawing::cropped({}, p.image, p.at);
    return d && !d->empty() ? d->rect() : QRect();
}

QString otherSide(const QString& s, const QString& a, const QString& b) // left <-> right, in any spelling
{
    if (const int i = s.indexOf(a, 0, Qt::CaseInsensitive); i >= 0) {
        QString to = b;
        if (s[i].isUpper())
            to[0] = to[0].toUpper();
        return s.left(i) + to + s.mid(i + a.size());
    }
    return s;
}

} // namespace

int partFor(const Scene& s, int root, const QString& name)
{
    const QList<int> all = s.family(root);
    for (int i : all)
        if (s.parts[i].name.compare(name.trimmed(), Qt::CaseInsensitive) == 0)
            return i;
    const QString role = Character::guessRole(name);
    int found = -1;
    if (!role.isEmpty())
        for (int i : all)
            if (s.parts[i].role == role) {
                if (found >= 0)
                    return -1; // two that could be meant, such as hair in front and behind
                found = i;
            }
    return found;
}

View fitted(const Scene& s, int root, int frame, const View& v, bool* wasMoved)
{
    *wasMoved = false;
    QRectF head;
    for (const Piece& p : v)
        if (v.size() == 1 || partFor(s, root, p.name) == root)
            head |= QRectF(seen(p));
    const QRectF front = boxOf(s.parts[root], frame);
    if (head.isEmpty() || front.isEmpty())
        return v;
    const double k = front.height() / head.height();
    const QPointF off = head.center() - front.center();
    if (std::abs(k - 1) < 0.12 && std::abs(off.x()) < 0.3 * front.width() && std::abs(off.y()) < 0.12 * front.height())
        return v;
    *wasMoved = true;
    View out = v;
    for (Piece& p : out) {
        const QPointF at = front.center() + (QPointF(p.at) - head.center()) * k;
        p.at = at.toPoint();
        if (std::abs(k - 1) >= 0.01)
            p.image = p.image.scaled(std::max(1, int(std::lround(p.image.width() * k))), std::max(1, int(std::lround(p.image.height() * k))), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return out;
}

View mirrored(const Scene& s, int root, int frame, const View& v)
{
    // Around the turning point of the head when it is near the middle, else around the middle of its front view
    const QRectF front = boxOf(s.parts[root], frame);
    const double x = std::abs(s.parts[root].pivot.x() - front.center().x()) < 0.12 * front.width() ? s.parts[root].pivot.x() : front.center().x();
    View out = v;
    for (Piece& p : out) {
        p.at.setX(int(std::lround(2 * x - p.at.x() - p.image.width())));
        p.image = p.image.mirrored(true, false);
        const int i = partFor(s, root, p.name);
        if (i < 0)
            continue;
        const QString& role = s.parts[i].role;
        p.name = s.parts[i].name;
        if (role.endsWith("-l") || role.endsWith("-r")) {
            const QString other = role.left(role.size() - 1) + (role.endsWith('l') ? 'r' : 'l');
            if (const int k = Character::find(s, root, other); k >= 0)
                p.name = s.parts[k].name;
        } else {
            const QString other = p.name.contains("left", Qt::CaseInsensitive) ? otherSide(p.name, "left", "right") : otherSide(p.name, "right", "left");
            if (partFor(s, root, other) >= 0)
                p.name = other;
        }
    }
    return out;
}

void clear(Scene* s, int root)
{
    if (const int c = s->findControl(s->parts[root].id, Control::Turn); c >= 0)
        s->controls[c].looks.removeIf([](const Look& l) { return std::abs(l.at.x()) >= std::abs(l.at.y()); });
}

bool add(Scene* s, int root, int frame, const QString& name, const QPointF& at, const View& v, QStringList* notes, QString* error)
{
    const Stand st = s->stand(frame, false, false);
    bool ok = false;
    const QTransform back = st.to[root].inverted(&ok);
    if (!ok)
        return fail(error, QString("\"%1\" has no size in this frame.").arg(s->parts[root].name));
    struct Found {
        int part;
        Piece piece;
    };
    QList<Found> all;
    for (const Piece& p : v) {
        const int i = v.size() == 1 ? root : partFor(*s, root, p.name);
        const bool twice = std::any_of(all.begin(), all.end(), [i](const Found& f) { return f.part == i; });
        if (i >= 0 && !twice && !p.image.isNull())
            all.append({i, p});
        else if (notes && !p.image.isNull() && partFor(*s, Character::rootOf(*s, root), p.name) < 0)
            notes->append(twice ? QString("There are two layers called \"%1\". The one in front was used.").arg(p.name)
                                : QString("The layer \"%1\" was left out: no part has that name.").arg(p.name));
    }
    if (std::none_of(all.begin(), all.end(), [root](const Found& f) { return f.part == root; }))
        return fail(error, QString("There is no layer called \"%1\" in the picture. Give its layers the same names as the parts in the timeline.").arg(s->parts[root].name));

    int ci = s->findControl(s->parts[root].id, Control::Turn);
    if (ci < 0) {
        Control c;
        c.id = newId();
        c.root = s->parts[root].id;
        c.kind = Control::Turn;
        s->controls.append(c);
        ci = int(s->controls.size()) - 1;
    }
    Look look;
    look.name = name;
    look.at = at;
    for (const Found& f : std::as_const(all)) {
        Part& p = s->parts[f.part];
        const Pose& q = st.pose[f.part];
        const int own = std::clamp(q.drawing, 0, int(p.drawings.size()) - 1);
        // From the picture of the view, which is the space of the head, into the space of the part
        const QTransform in = f.part == root ? QTransform() : (st.to[f.part] * back).inverted(&ok);
        if (!ok)
            continue;
        QImage img = f.piece.image;
        QPointF to = in.map(QPointF(f.piece.at));
        if (std::abs(in.m11() - 1) + std::abs(in.m22() - 1) + std::abs(in.m12()) + std::abs(in.m21()) > 1e-3) {
            const QTransform only(in.m11(), in.m12(), in.m21(), in.m22(), 0, 0);
            to = in.map(QPointF(f.piece.at)) + only.mapRect(QRectF(img.rect())).topLeft();
            img = img.transformed(only, Qt::SmoothTransformation);
        }
        DrawingPtr d = Drawing::cropped(name, img, to.toPoint());
        if (!d || d->empty())
            continue;
        const QRectF was = boxOf(p, frame), now = d->rect();
        Change k;
        k.gone = f.piece.gone;
        const auto place = [&](const QPointF& from, const QPointF& goes, double sx, double sy) { // `from` of the part ends up at `goes`
            Pose then = q;
            then.sx *= sx;
            then.sy *= sy;
            k.pos = q.matrix(p.pivot).map(goes) - then.matrix(p.pivot).map(from);
        };
        if (!p.mouth.isEmpty() && !was.isEmpty()) { // it has to go on speaking, so all its shapes get narrower instead
            k.sx = std::clamp(now.width() / was.width(), 0.2, 1.3);
            place(was.center(), now.center(), k.sx, 1);
        } else {
            QPoint off; // it keeps its place around its turning point, so it can blink and swing there
            if (f.part != root && !was.isEmpty())
                off = (now.center() - was.center()).toPoint();
            if (!off.isNull()) {
                d = Drawing::fromImage(d->name, d->image, {}, d->at - off);
                place(QPointF(), QPointF(off), 1, 1);
            }
            k.from = own;
            k.drawing = int(p.drawings.size());
            p.drawings.append(d);
            for (QList<DrawingPtr>& w : p.wardrobe)
                if (!w.isEmpty()) {
                    while (w.size() < k.drawing)
                        w.append(p.drawings[w.size()]);
                    w.append(d);
                }
        }
        look.parts.insert(p.id, k);
    }
    // In front of each other as in the picture: the places they have now are dealt out again
    QList<int> places;
    for (const Found& f : std::as_const(all))
        places.append(f.part - st.pose[f.part].order);
    std::sort(places.begin(), places.end());
    for (int n = 0; n < all.size(); ++n)
        look.parts[s->parts[all[n].part].id].order = all[n].part - st.pose[all[n].part].order - places[n];
    // What isn't in the picture can't be seen from there
    const Control& c = s->controls[ci];
    for (int i : s->family(root)) {
        const QString& id = s->parts[i].id;
        if (look.parts.contains(id))
            continue;
        Change k;
        for (const Look& l : c.looks) // it stays where the view next to this one has it
            if (l.parts.contains(id) && l.at.x() * at.x() > 0 && std::abs(l.at.x()) < std::abs(at.x()))
                k = l.parts.value(id);
        k.gone = true;
        look.parts.insert(id, k);
    }
    Control& put = s->controls[ci];
    put.blend = true;
    put.on = true;
    put.looks.removeIf([&](const Look& l) { return std::hypot(l.at.x() - at.x(), l.at.y() - at.y()) < 0.05 || l.name.compare(name, Qt::CaseInsensitive) == 0; });
    put.looks.append(look);
    return true;
}

} // namespace Asp::Turnaround

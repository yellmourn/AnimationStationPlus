#include "Starter.h"

#include "Character.h"
#include "Lips.h"
#include "StarterViews.h"

#include <QPainter>
#include <QPainterPath>

#include <cmath>
#include <functional>

namespace Asp::Starter {
namespace {
const QColor kLine("#2a2f3a"), kSkin("#f6cfae"), kShade("#e8b28c"), kHair("#2f8fb8"), kHairDark("#226f95"), kShirt("#f2b441"), kPants("#3f4f7a"), kShoe("#c9503f");

DrawingPtr paint(const QString& name, const QRectF& area, const std::function<void(QPainter&)>& draw)
{
    const QRect r = area.toAlignedRect();
    QImage i(r.size(), QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    QPainter p(&i);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(-r.topLeft());
    p.setPen(QPen(kLine, 7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    draw(p);
    p.end();
    return Drawing::cropped(name, i, r.topLeft());
}

QPainterPath limb(const QPointF& a, const QPointF& b, double ra, double rb) // round at both ends, so joints stay closed
{
    QPainterPath c, d, m;
    c.addEllipse(a, ra, ra);
    d.addEllipse(b, rb, rb);
    const QPointF v = b - a, n = QPointF(-v.y(), v.x()) / std::hypot(v.x(), v.y());
    m.addPolygon(QPolygonF({a + n * ra, b + n * rb, b - n * rb, a - n * ra}));
    m.closeSubpath();
    return c.united(m).united(d).simplified();
}
} // namespace

QList<DrawingPtr> mouths(const QPointF& c, double k)
{
    const QColor in("#7a2430"), tongue("#e2737c"), teeth(Qt::white);
    QList<DrawingPtr> out;
    for (int s = 0; s < Lips::kShapes; ++s)
        out.append(paint(Lips::kind(s).name, QRectF(c - QPointF(80, 70) * k, QSizeF(160, 140) * k), [&](QPainter& p) {
            p.translate(c);
            p.scale(k, k);
            p.setPen(QPen(kLine, 6.5 / std::max(0.5, k), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            auto open = [&](double w, double h, double up) { // w and h from the middle, `up` = how flat its upper edge is
                QPainterPath m;
                m.moveTo(-w, -h * up);
                m.cubicTo(-w * 0.6, -h, w * 0.6, -h, w, -h * up);
                m.cubicTo(w * 0.95, h * 1.15, -w * 0.95, h * 1.15, -w, -h * up);
                m.closeSubpath();
                return m;
            };
            auto fill = [&](const QPainterPath& m, double teethTo, double tongueFrom) {
                p.fillPath(m, in);
                p.save();
                p.setClipPath(m);
                p.setPen(Qt::NoPen);
                if (teethTo > -99) {
                    p.setBrush(teeth);
                    p.drawRect(QRectF(QPointF(-80, -70), QPointF(80, teethTo)));
                }
                if (tongueFrom < 99) {
                    p.setBrush(tongue);
                    p.drawEllipse(QPointF(0, tongueFrom + 26), 34, 26);
                }
                p.restore();
                p.setBrush(Qt::NoBrush);
                p.drawPath(m);
            };
            QPainterPath line;
            switch (s) {
            case Lips::Closed: // pressed together
                line.moveTo(-32, 0);
                line.quadTo(0, 5, 32, 0);
                p.drawPath(line);
                break;
            case Lips::Teeth: {
                const QPainterPath m = open(44, 14, 0.5);
                fill(m, 90, 200);
                p.setPen(QPen(kLine, 3));
                p.drawLine(QPointF(-38, 1), QPointF(38, 1));
                break;
            }
            case Lips::Open: fill(open(42, 25, 0.6), -14, 12); break;
            case Lips::Wide: fill(open(46, 43, 0.7), -29, 20); break;
            case Lips::Round: {
                QPainterPath m;
                m.addEllipse(QPointF(0, 2), 29, 31);
                fill(m, -19, 14);
                break;
            }
            case Lips::Pucker: {
                QPainterPath m;
                m.addEllipse(QPointF(0, 2), 15, 16);
                fill(m, -100, 200);
                break;
            }
            case Lips::Lip: { // teeth on the lower lip
                fill(open(38, 15, 0.6), 2, 200);
                line.moveTo(-20, 8);
                line.quadTo(0, 2, 20, 8);
                p.drawPath(line);
                break;
            }
            case Lips::Tongue: fill(open(40, 30, 0.6), -19, -12); break;
            default: // at rest
                line.moveTo(-38, -3);
                line.quadTo(0, 15, 38, -3);
                p.drawPath(line);
            }
        }));
    return out;
}

Part mouth(const QString& name)
{
    Part p;
    p.id = newId();
    p.name = name;
    p.role = "mouth";
    p.drawings = mouths({0, 0}, 1);
    for (int i = 0; i < Lips::kShapes; ++i)
        p.mouth.append(i);
    Pose q;
    q.drawing = Lips::Rest;
    p.poses = {q};
    return p;
}

QString addCharacter(Project* project, const QPointF& feet, double height)
{
    // Everything lies in one drawing space: a joint has the same place in both parts it connects.
    Scene& s = project->scenes[0];
    QList<Part> parts;
    auto add = [&](const QString& name, const QString& role, const QPointF& joint, const QList<DrawingPtr>& drawings) {
        Part p;
        p.id = newId();
        p.name = name;
        p.role = role;
        p.color = partColor(int(parts.size()));
        p.pivot = p.anchor = joint;
        p.drawings = drawings;
        Pose q;
        q.pos = joint;
        p.poses = {q};
        parts.append(p);
    };
    const QRectF page(0, 0, 760, 1160);
    auto one = [&](const QString& name, const std::function<void(QPainter&)>& d) { return QList<DrawingPtr>{paint(name, page, d)}; };
    auto shape = [](QPainter& p, const QPainterPath& path, const QColor& c) {
        p.setBrush(c);
        p.drawPath(path);
    };
    const QPointF middle(380, 250);

    for (int side : {-1, 1}) {
        const double x = 380 + side * 68;
        add(side < 0 ? "Left eyebrow" : "Right eyebrow", side < 0 ? "brow-l" : "brow-r", {x, 218}, one("Eyebrow", [&](QPainter& p) {
            p.setPen(QPen(kHairDark.darker(160), 12, Qt::SolidLine, Qt::RoundCap));
            QPainterPath b;
            b.moveTo(x - 27, 221 + (side < 0 ? 3 : 0));
            b.quadTo(x, 207, x + 27, 221 + (side > 0 ? 3 : 0));
            p.drawPath(b);
        }));
    }
    add("Hair front", "hair", {380, 130}, one("Hair", [&](QPainter& p) {
        QPainterPath h;
        h.moveTo(222, 250);
        h.cubicTo(200, 60, 560, 40, 540, 250);
        h.cubicTo(520, 210, 500, 180, 470, 168);
        h.cubicTo(470, 200, 455, 215, 430, 222);
        h.cubicTo(440, 200, 436, 185, 425, 172);
        h.cubicTo(380, 215, 310, 220, 262, 196);
        h.cubicTo(244, 210, 232, 228, 222, 250);
        shape(p, h, kHair);
        p.setPen(QPen(kHairDark, 5, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(290, 95, 190, 120), 60 * 16, 70 * 16);
    }));
    for (int side : {-1, 1}) {
        const QPointF c(380 + side * 68, 272);
        auto eye = [&](double open) {
            return [=](QPainter& p) {
                if (open <= 0) {
                    QPainterPath l;
                    l.moveTo(c + QPointF(-25, 6));
                    l.quadTo(c + QPointF(0, 20), c + QPointF(25, 6));
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(l);
                    return;
                }
                QPainterPath ball;
                ball.addEllipse(c, 25, 34);
                QPainterPath lid;
                lid.addRect(QRectF(c.x() - 40, c.y() + 34 - 68 * open, 80, 90));
                const QPainterPath seen = ball.intersected(lid);
                p.fillPath(seen, Qt::white);
                p.save();
                p.setClipPath(seen);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor("#2c5d73"));
                p.drawEllipse(c + QPointF(0, 4), 16, 21);
                p.setBrush(kLine);
                p.drawEllipse(c + QPointF(0, 5), 9, 12);
                p.setBrush(Qt::white);
                p.drawEllipse(c + QPointF(6, -6), 5.5, 6.5);
                p.restore();
                p.setBrush(Qt::NoBrush);
                p.drawPath(seen);
            };
        };
        add(side < 0 ? "Left eye" : "Right eye", side < 0 ? "eye-l" : "eye-r", c,
            {paint("Open", page, eye(1)), paint("Half open", page, eye(0.55)), paint("Closed", page, eye(0))});
    }
    add("Nose", "nose", {380, 308}, one("Nose", [&](QPainter& p) {
        QPainterPath n;
        n.moveTo(376, 296);
        n.quadTo(396, 314, 374, 317);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kShade.darker(115), 7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(n);
    }));
    add("Mouth", "mouth", {380, 352}, mouths({380, 352}, 0.92));
    parts.last().poses[0].drawing = Lips::Rest;
    for (int i = 0; i < Lips::kShapes; ++i)
        parts.last().mouth.append(i);
    for (int side : {-1, 1}) {
        const QPointF c(380 + side * 158, 282);
        add(side < 0 ? "Left ear" : "Right ear", side < 0 ? "ear-l" : "ear-r", c, one("Ear", [&](QPainter& p) {
            QPainterPath e;
            e.addEllipse(c, 24, 32);
            shape(p, e, kSkin);
            p.setPen(QPen(kShade, 6));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, 10, 16);
        }));
    }
    add("Head", "head", {380, 408}, one("Head", [&](QPainter& p) {
        QPainterPath h, neck;
        h.moveTo(222, 240);
        h.cubicTo(216, 60, 544, 60, 538, 240);
        h.cubicTo(540, 350, 480, 424, 380, 426);
        h.cubicTo(280, 424, 220, 350, 222, 240);
        neck.addRoundedRect(QRectF(352, 395, 56, 74), 18, 18);
        shape(p, neck, kShade);
        shape(p, h, kSkin);
    }));
    auto arm = [&](int side) {
        const QString w = side < 0 ? "Left " : "Right ", r = side < 0 ? "-l" : "-r";
        const QPointF a(380 + side * 88, 500), b(380 + side * 112, 618), c(380 + side * 118, 728);
        add(w + "hand", "hand" + r, c, one("Hand", [&](QPainter& p) {
            QPainterPath h, t;
            h.addEllipse(c + QPointF(side * 2, 20), 25, 29);
            t.addEllipse(c + QPointF(-side * 20, 16), 9, 17);
            shape(p, h.united(t), kSkin);
        }));
        add(w + "forearm", "forearm" + r, b, one("Forearm", [&](QPainter& p) { shape(p, limb(b, c, 22, 18), kSkin); }));
        add(w + "arm", "arm" + r, a, one("Arm", [&](QPainter& p) { shape(p, limb(a, b, 28, 25), kShirt); }));
    };
    arm(1);
    const int body = int(parts.size());
    add("Body", "body", {380, 720}, one("Body", [&](QPainter& p) {
        QPainterPath b, pants;
        b.moveTo(300, 470);
        b.cubicTo(330, 448, 430, 448, 460, 470);
        b.cubicTo(478, 560, 466, 660, 468, 724);
        b.quadTo(380, 744, 292, 724);
        b.cubicTo(294, 660, 282, 560, 300, 470);
        pants.moveTo(292, 712);
        pants.quadTo(380, 734, 468, 712);
        pants.lineTo(470, 764);
        pants.quadTo(380, 786, 290, 764);
        pants.closeSubpath();
        shape(p, pants, kPants);
        shape(p, b, kShirt);
        p.setPen(QPen(kShirt.darker(125), 6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(338, 500), QPointF(422, 500));
        p.drawLine(QPointF(330, 530), QPointF(430, 530));
    }));
    arm(-1);
    for (int side : {1, -1}) {
        const QString w = side < 0 ? "Left " : "Right ", r = side < 0 ? "-l" : "-r";
        const double x = 380 + side * 46;
        const QPointF a(x, 758), b(x, 912), c(x, 1060);
        add(w + "foot", "foot" + r, c, one("Shoe", [&](QPainter& p) {
            QPainterPath f;
            f.moveTo(x - 30, 1108);
            f.lineTo(x - 28, 1062);
            f.quadTo(x, 1042, x + 28, 1062);
            f.lineTo(x + 34, 1108);
            f.quadTo(x, 1116, x - 30, 1108);
            shape(p, f, kShoe);
        }));
        add(w + "lower leg", "shin" + r, b, one("Lower leg", [&](QPainter& p) { shape(p, limb(b, c, 29, 23), kPants); }));
        add(w + "leg", "thigh" + r, a, one("Leg", [&](QPainter& p) { shape(p, limb(a, b, 36, 30), kPants); }));
    }
    add("Ponytail", "hair", {500, 130}, one("Ponytail", [&](QPainter& p) {
        QPainterPath h;
        h.moveTo(482, 120);
        h.cubicTo(560, 60, 660, 120, 654, 250);
        h.cubicTo(650, 330, 690, 370, 716, 392);
        h.cubicTo(640, 408, 590, 360, 586, 280);
        h.cubicTo(582, 210, 550, 170, 482, 170);
        h.closeSubpath();
        shape(p, h, kHair);
    }));
    {
        Bend& b = parts.last().bend;
        b.kind = Bend::Bones;
        b.points = {{500, 138}, {596, 150}, {622, 256}, {668, 366}};
        b.parents = {-1, 0, 1, 2};
        b.stiff = 1.3;
    }
    // Attached: everything in the face to the head, the head to the body
    QHash<QString, int> by;
    for (int i = 0; i < parts.size(); ++i)
        by.insert(parts[i].name, i);
    const QString head = parts[by["Head"]].id;
    for (Part& p : parts) {
        const QString side = p.name.section(' ', 0, 0) + " ";
        if (p.role == "body")
            continue;
        if (p.role == "head" || p.role.startsWith("arm") || p.role.startsWith("thigh"))
            p.parent = parts[body].id;
        else if (p.role.startsWith("forearm"))
            p.parent = parts[by[side + "arm"]].id;
        else if (p.role.startsWith("hand"))
            p.parent = parts[by[side + "forearm"]].id;
        else if (p.role.startsWith("shin"))
            p.parent = parts[by[side + "leg"]].id;
        else if (p.role.startsWith("foot"))
            p.parent = parts[by[side + "lower leg"]].id;
        else
            p.parent = head;
    }
    const double k = height / (1116 - 75);
    Part& root = parts[body];
    root.anchor = {};
    root.poses[0].sx = root.poses[0].sy = k;
    root.poses[0].pos = feet + (root.pivot - QPointF(380, 1110)) * k;
    const QString id = root.id;
    for (int i = int(parts.size()) - 1; i >= 0; --i)
        s.parts.prepend(parts[i]);
    const int at = s.indexOf(head);
    Character::makeTurn(&s, at, 1, nullptr);
    Turnaround::clear(&s, at); // (up and down stay as worked out)
    for (bool side : {false, true}) {
        const Turnaround::View left = view(side);
        const QString name = side ? "Left" : "Half left";
        Turnaround::add(&s, at, 1, name, {side ? -1.0 : -0.5, 0}, left, nullptr, nullptr);
        Turnaround::add(&s, at, 1, side ? "Right" : "Half right", {side ? 1.0 : 0.5, 0}, Turnaround::mirrored(s, at, 1, left), nullptr, nullptr);
    }
    Character::makeFaces(&s, at, 1, nullptr);
    const double fps = project->rate.fps();
    for (const Part& p : parts) {
        Helper h;
        h.id = newId();
        h.root = p.id;
        if (p.role.startsWith("eye-")) {
            h.kind = Helper::Blink;
            h.every = 3.5 * fps;
            h.lasts = std::max(2, int(std::lround(0.18 * fps)));
            h.half = 1;
            h.closed = 2;
        } else if (p.name == "Ponytail") {
            h.kind = Helper::Swing;
            h.every = 0.7 * fps;
        } else if (p.role == "body") {
            h.kind = Helper::Breathe;
            h.every = 3.2 * fps;
        } else {
            continue;
        }
        s.helpers.append(h);
    }
    return id;
}

} // namespace Asp::Starter

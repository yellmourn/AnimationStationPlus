// A small scene of our own with outlines and flat colors: shows best what the styles do, and is what their lesson uses.

#include "Character.h"
#include "Starter.h"

#include <QPainter>
#include <QPainterPath>
#include <QSet>

#include <cmath>
#include <functional>

namespace Asp::Starter {
namespace {
const QColor kInk("#2a2f3a");

QPainterPath bumps(const QList<QRectF>& l)
{
    QPainterPath t;
    for (const QRectF& r : l) {
        QPainterPath e;
        e.addEllipse(r);
        t = t.united(e);
    }
    return t.simplified();
}
} // namespace

void addPark(Project* project)
{
    // Everything is drawn for 1920 x 1080 and then made as large as the picture
    Scene& s = project->scenes[0];
    const double k = std::max(project->size.width() / 1920.0, project->size.height() / 1080.0);
    const QPointF shift((project->size.width() - 1920 * k) / 2, project->size.height() - 1080 * k);
    Part base;
    base.id = newId();
    base.name = "Park";
    base.kind = Part::Base;
    base.role = "background";
    base.color = partColor(5);
    base.drawings = {Drawing::cropped("Park", QImage(1, 1, QImage::Format_ARGB32_Premultiplied), {0, 0})};
    {
        QImage none(1, 1, QImage::Format_ARGB32_Premultiplied);
        none.fill(Qt::transparent);
        base.drawings = {Drawing::cropped("Park", none, {0, 0})};
    }
    Pose stand;
    stand.pos = shift;
    stand.sx = stand.sy = k;
    base.poses = {stand};
    QList<Part> parts; // back to front
    auto add = [&](const QString& name, const QString& parent, const std::function<void(QPainter&)>& draw, QPointF pivot = {960, 540}) {
        QImage i(1960, 1120, QImage::Format_ARGB32_Premultiplied);
        i.fill(Qt::transparent);
        QPainter p(&i);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(20, 20);
        p.setPen(QPen(kInk, 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        draw(p);
        p.end();
        Part q;
        q.id = newId();
        q.name = name;
        q.parent = parent;
        q.color = partColor(int(parts.size()));
        q.pivot = q.anchor = pivot;
        q.drawings = {Drawing::cropped(name, i, {-20, -20})};
        Pose o;
        o.pos = pivot;
        q.poses = {o};
        parts.append(q);
        return int(parts.size()) - 1;
    };
    auto path = [](QPainter& p, const QPainterPath& s, const char* color) {
        p.setBrush(QColor(color));
        p.drawPath(s);
    };
    add("Sky", base.id, [](QPainter& p) { p.fillRect(-20, -20, 1960, 1120, QColor("#9fd8f2")); });
    const double clouds[][3] = {{480, 190, 1.25}, {1010, 130, .8}, {1640, 160, 1.1}};
    for (const auto& c : clouds)
        add("Cloud", base.id, [&](QPainter& p) {
            QList<QRectF> l;
            for (const QRectF& r : {QRectF(-120, -30, 110, 70), QRectF(-70, -75, 130, 115), QRectF(10, -50, 110, 90), QRectF(-110, 0, 220, 42)})
                l.append(QRectF(c[0] + r.x() * c[2], c[1] + r.y() * c[2], r.width() * c[2], r.height() * c[2]));
            path(p, bumps(l), "#ffffff");
        }, {c[0], c[1]});
    add("Hills", base.id, [&](QPainter& p) {
        QPainterPath h;
        h.moveTo(-40, 640);
        h.cubicTo(200, 430, 420, 470, 640, 590);
        h.cubicTo(860, 420, 1120, 430, 1340, 580);
        h.cubicTo(1560, 450, 1760, 470, 1960, 560);
        h.lineTo(1960, 1000);
        h.lineTo(-40, 1000);
        h.closeSubpath();
        path(p, h, "#7fbf8e");
    });
    add("Meadow", base.id, [&](QPainter& p) {
        QPainterPath h;
        h.moveTo(-40, 700);
        h.cubicTo(500, 620, 1300, 640, 1960, 720);
        h.lineTo(1960, 1140);
        h.lineTo(-40, 1140);
        h.closeSubpath();
        path(p, h, "#79c05a");
    });
    add("House", base.id, [](QPainter& p) {
        p.setBrush(QColor("#f3e3c3"));
        p.drawRect(1330, 470, 400, 270);
        p.setBrush(QColor("#a9683f"));
        p.drawRect(1590, 590, 80, 150);
        p.setBrush(QColor("#8fd0e6"));
        p.drawRect(1385, 545, 120, 90);
        p.drawLine(1445, 545, 1445, 635);
        p.drawLine(1385, 590, 1505, 590);
        p.setBrush(QColor("#b9503f"));
        p.drawRect(1620, 300, 52, 110);
        p.drawPolygon(QPolygonF({{1285, 475}, {1395, 320}, {1665, 320}, {1775, 475}}));
    });
    add("Path", base.id, [&](QPainter& p) {
        QPainterPath h;
        h.moveTo(1592, 742);
        h.cubicTo(1540, 830, 1250, 850, 900, 900);
        h.cubicTo(640, 940, 420, 1000, 330, 1130);
        h.lineTo(1250, 1130);
        h.cubicTo(1260, 980, 1560, 900, 1672, 742);
        h.closeSubpath();
        path(p, h, "#e6cf9c");
    });
    add("Fence", base.id, [](QPainter& p) {
        p.setBrush(QColor("#fdf6e6"));
        p.drawRect(620, 690, 670, 16);
        p.drawRect(620, 735, 670, 16);
        for (double x = 630; x < 1270; x += 52)
            p.drawPolygon(QPolygonF({{x, 660}, {x + 13, 645}, {x + 26, 660}, {x + 26, 785}, {x, 785}}));
    });
    add("Trunk", base.id, [&](QPainter& p) {
        QPainterPath t;
        t.moveTo(262, 860);
        t.cubicTo(300, 760, 290, 640, 270, 520);
        t.lineTo(370, 520);
        t.cubicTo(360, 650, 370, 780, 410, 860);
        t.quadTo(335, 880, 262, 860);
        path(p, t, "#9a6a45");
    });
    add("Leaves behind", base.id, [&](QPainter& p) { path(p, bumps({{60, 250, 300, 260}, {290, 260, 290, 250}, {150, 370, 330, 210}}), "#4f9a4a"); });
    add("Leaves in front", base.id, [&](QPainter& p) { path(p, bumps({{130, 130, 290, 250}, {230, 230, 250, 210}, {90, 230, 210, 190}}), "#5fb154"); });
    add("Bush", base.id, [&](QPainter& p) { path(p, bumps({{1560, 760, 180, 150}, {1660, 720, 210, 190}, {1790, 770, 170, 140}}), "#4f9a4a"); });
    for (const Part& q : std::as_const(parts))
        s.parts.prepend(q);
    s.parts.append(base);

    // The children
    auto child = [&](const QPointF& feet, double height, bool other) {
        QSet<QString> before;
        for (const Part& p : std::as_const(s.parts))
            before.insert(p.id);
        const QString id = addCharacter(project, shift + feet * k, height * k);
        for (Part& p : s.parts) {
            if (before.contains(p.id))
                continue;
            auto turn = [&](const char* role, double angle) {
                if (p.role == role)
                    for (Pose& q : p.poses)
                        q.angle += angle;
            };
            if (!other) {
                turn("arm-l", 118), turn("forearm-l", 38), turn("arm-r", -14), turn("forearm-r", -20), turn("head", -4);
                continue;
            }
            turn("arm-r", -120), turn("forearm-r", -32), turn("arm-l", 16), turn("head", 5);
            auto paint = [&](const char* from, const QColor& to) { Character::recolor(&p, QColor(from), to, .16); };
            if (p.role.startsWith("brow"))
                paint(qPrintable(QColor("#226f95").darker(160).name()), QColor("#40200f"));
            if (p.role == "hair")
                paint("#2f8fb8", QColor("#8a4b2c")), paint("#226f95", QColor("#6b3820"));
            paint("#f2b441", QColor("#58b08a"));
            paint("#3f4f7a", QColor("#7a5a8a"));
            if (p.role.startsWith("hand") || p.role.startsWith("forearm") || p.role == "head" || p.role.startsWith("ear"))
                paint("#f6cfae", QColor("#c98d62")), paint("#e8b28c", QColor("#a86f48"));
            p.hidden = p.name == "Ponytail";
        }
        return id;
    };
    const QString girl = child({820, 985}, 690, false), boy = child({1190, 1010}, 560, true);
    s.parts[s.indexOf(girl)].name = "Girl";
    s.parts[s.indexOf(boy)].name = "Boy";
    // His balloon, held in his right hand
    const Stand now = s.stand(1, true, false);
    QPointF hand(1320, 580);
    for (int i : s.family(s.indexOf(boy)))
        if (s.parts[i].role == "hand-r")
            hand = (now.to[i].map(s.parts[i].pivot + QPointF(4, 24)) - shift) / k;
    const QPointF b(hand.x() + 40, hand.y() - 245);
    const int n = add("Balloon", {}, [&](QPainter& p) {
        QPainterPath l;
        l.moveTo(hand);
        l.cubicTo(hand + QPointF(20, -60), b + QPointF(-24, 150), b + QPointF(0, 92));
        p.setPen(QPen(kInk, 3));
        p.drawPath(l);
        p.setPen(QPen(kInk, 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(QColor("#e23b3b"));
        p.drawPolygon(QPolygonF({b + QPointF(0, 84), b + QPointF(-11, 100), b + QPointF(11, 100)}));
        p.drawEllipse(b, 74, 88);
    }, hand);
    Part balloon = parts[n];
    balloon.poses[0].pos = shift + hand * k;
    balloon.poses[0].sx = balloon.poses[0].sy = k;
    s.parts.prepend(balloon);
}

} // namespace Asp::Starter

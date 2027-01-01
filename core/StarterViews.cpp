// The head of the practice character from the side: three-quarter and side view, looking to the left.

#include "StarterViews.h"

#include <QPainter>
#include <QPainterPath>

#include <cmath>
#include <functional>

namespace Asp::Starter {
namespace {

const QColor kLine("#2a2f3a"), kSkin("#f6cfae"), kShade("#e8b28c"), kHair("#2f8fb8"), kHairDark("#226f95");

struct Spot {
    double x, y;
    bool corner = false;
};
using Line = QList<Spot>;

QPainterPath through(const Line& l, bool open = false) // softly through all spots; a corner stays sharp
{
    const int n = int(l.size());
    auto at = [&](int i) { return open ? l[std::clamp(i, 0, n - 1)] : l[(i + n) % n]; };
    auto way = [&](int i) { return at(i).corner ? QPointF() : QPointF(at(i + 1).x - at(i - 1).x, at(i + 1).y - at(i - 1).y) / 6; };
    QPainterPath p(QPointF(l[0].x, l[0].y));
    for (int i = 0; i < (open ? n - 1 : n); ++i) {
        const QPointF a(at(i).x, at(i).y), b(at(i + 1).x, at(i + 1).y);
        p.cubicTo(a + way(i), b - way(i + 1), b);
    }
    if (!open)
        p.closeSubpath();
    return p;
}

QPainterPath oval(double x, double y, double a, double b)
{
    QPainterPath p;
    p.addEllipse(QPointF(x, y), a, b);
    return p;
}

} // namespace

Turnaround::View view(bool side)
{
    Turnaround::View out;
    const int s = side;
    auto paint = [&](const QString& name, const std::function<void(QPainter&)>& draw, bool gone = false) {
        QImage i(760, 520, QImage::Format_ARGB32_Premultiplied);
        i.fill(Qt::transparent);
        QPainter p(&i);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(kLine, 7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        draw(p);
        p.end();
        out.append({name, i, {}, gone});
    };
    auto shape = [](QPainter& p, const QPainterPath& path, const QColor& c) {
        p.setBrush(c);
        p.drawPath(path);
    };
    auto brow = [&](const QString& name, const Line& l, bool gone) {
        paint(name, [&](QPainter& p) {
            p.setPen(QPen(kHairDark.darker(160), 12, Qt::SolidLine, Qt::RoundCap));
            p.drawPath(through(l, true));
        }, gone);
    };
    auto eye = [&](const QString& name, const QPainterPath& ball, const QPointF& c, double w, double h, bool gone) {
        paint(name, [&](QPainter& p) {
            p.fillPath(ball, Qt::white);
            p.save();
            p.setClipPath(ball);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#2c5d73"));
            p.drawEllipse(c, w, h);
            p.setBrush(kLine);
            p.drawEllipse(c + QPointF(0, 1), w * 0.56, h * 0.57);
            p.setBrush(Qt::white);
            p.drawEllipse(c + QPointF(w * 0.35, -10), w * 0.34, 6.5);
            p.restore();
            p.setBrush(Qt::NoBrush);
            p.drawPath(ball);
        }, gone);
    };
    // Looking to the left, the left half of the face is the far one
    brow("Left eyebrow", s ? Line{{226, 218}, {230, 212}, {236, 216}} : Line{{252, 220}, {269, 208}, {292, 220}}, s);
    brow("Right eyebrow", s ? Line{{248, 218}, {276, 206}, {310, 223}} : Line{{374, 221}, {404, 207}, {434, 224}}, false);
    const Line hair[] = {{{226, 238, true}, {220, 150}, {286, 84}, {380, 72}, {480, 86}, {550, 160}, {548, 290, true}, {520, 296}, {494, 258, true}, {474, 240}, {452, 246, true}, {432, 176, true},
                          {335, 210}, {272, 196}, {244, 212}},
                         {{234, 212, true}, {224, 148}, {284, 86}, {380, 70}, {484, 86}, {560, 170}, {540, 346, true}, {492, 356}, {446, 326, true}, {440, 262}, {398, 292, true}, {386, 196, true},
                          {336, 206}, {290, 194}, {256, 200}}};
    paint("Hair front", [&](QPainter& p) {
        shape(p, through(hair[s]), kHair);
        p.setPen(QPen(kHairDark, 5, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(s ? 305 : 297, 95, 190, 120), 60 * 16, 70 * 16);
    });
    paint("Nose", [&](QPainter& p) {
        const Line l = s ? Line{{214, 270}, {189, 301}, {213, 317}} : Line{{304, 288}, {279, 312}, {301, 320}};
        if (s)
            p.fillPath(through(l, true), kSkin);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(s ? kLine : kShade.darker(115), 7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(through(l, true));
    });
    eye("Left eye", s ? oval(232, 272, 4, 27) : oval(271, 272, 17, 33), s ? QPointF(229, 276) : QPointF(265, 276), s ? 3 : 11, 20, s);
    eye("Right eye", s ? through({{308, 277}, {297, 298}, {276, 306}, {261, 297}, {256, 272}, {261, 248}, {278, 238}, {299, 251}}) : oval(404, 273, 24, 34), s ? QPointF(268, 276) : QPointF(396, 277), s ? 9 : 15, 21, false);
    paint("Mouth", [&](QPainter& p) {
        p.setBrush(Qt::NoBrush);
        p.drawPath(through(s ? Line{{213, 347}, {236, 357}, {262, 346}} : Line{{278, 350}, {308, 358}, {346, 347}}, true));
    });
    paint("Right ear", [&](QPainter& p) {
        const QPointF c = s ? QPointF(420, 290) : QPointF(494, 285);
        shape(p, oval(c.x(), c.y(), s ? 27 : 25, s ? 35 : 33), kSkin);
        p.setPen(QPen(kShade, 6));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, s ? 12 : 11, 17);
    });
    const Line head[] = {{{370, 90}, {282, 108}, {233, 172}, {222, 228}, {228, 255}, {221, 288}, {226, 314}, {238, 342}, {268, 386}, {332, 426}, {440, 394}, {508, 320}, {540, 240}, {500, 130}},
                         {{370, 90}, {278, 108}, {232, 168}, {222, 222}, {226, 252}, {204, 300}, {213, 319}, {207, 345}, {216, 362}, {222, 402}, {282, 424}, {385, 390}, {540, 260}, {510, 135}}};
    paint("Head", [&](QPainter& p) {
        QPainterPath neck;
        neck.addRoundedRect(s ? QRectF(350, 380, 70, 89) : QRectF(352, 388, 60, 81), 18, 18);
        shape(p, neck, kShade);
        shape(p, through(head[s]), kSkin);
    });
    paint("Left ear", [&](QPainter& p) { shape(p, oval(s ? 262 : 246, 284, 20, 30), kSkin); }, true); // behind the head
    const double x = s ? 42 : 24;
    paint("Ponytail", [&](QPainter& p) {
        p.translate(x, s ? 8 : 4);
        shape(p, through({{470, 122}, {562, 84}, {640, 142}, {654, 250}, {672, 334}, {716, 392, true}, {636, 384}, {592, 330}, {584, 262}, {552, 190}, {470, 172}}), kHair);
    });
    return out;
}

} // namespace Asp::Starter

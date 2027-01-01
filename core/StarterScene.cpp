// Our own background to start with: a meadow in layers, each of them goes on to the left and right without an end.

#include "Camera.h"
#include "Starter.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

#include <cmath>
#include <functional>

namespace Asp::Starter {
namespace {
constexpr double kWide = 2880; // after this it begins again

// The same numbers every time
struct Dice {
    quint32 at;
    double next(double from, double to)
    {
        at = at * 1664525u + 1013904223u;
        return from + (to - from) * ((at >> 8) % 10000) / 10000.0;
    }
};

DrawingPtr paint(const QString& name, const QRect& area, const std::function<void(QPainter&)>& draw)
{
    QImage i(area.size(), QImage::Format_ARGB32_Premultiplied);
    if (i.isNull())
        return nullptr;
    i.fill(Qt::transparent);
    QPainter p(&i);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.translate(-area.topLeft());
    draw(p);
    p.end();
    return Drawing::fromImage(name, i, {}, area.topLeft());
}

// What hangs over one end shows at the other one too
void around(QPainter& p, const std::function<void(QPainter&)>& draw)
{
    for (double by : {-kWide, 0.0, kWide}) {
        p.save();
        p.translate(by, 0);
        draw(p);
        p.restore();
    }
}

QPainterPath ridge(const std::function<double(double)>& top, double bottom, double step = 12)
{
    QPainterPath r;
    r.moveTo(0, bottom);
    for (double x = 0; x <= kWide; x += step)
        r.lineTo(x, top(x));
    r.lineTo(kWide, bottom);
    r.closeSubpath();
    return r;
}
double wave(double x, double times, double shift = 0) { return std::sin(2 * M_PI * times * x / kWide + shift); }

QPainterPath blobs(const QPointF& c, double r, int count, Dice& d, double flat = 0.6)
{
    QPainterPath b;
    b.setFillRule(Qt::WindingFill);
    for (int i = 0; i < count; ++i) {
        const double t = count == 1 ? 0 : 2.0 * i / (count - 1) - 1, s = r * (1 - 0.45 * t * t) * d.next(0.62, 0.8);
        b.addEllipse(c + QPointF(t * r * 1.25, -s * flat * d.next(0.5, 1)), s, s * 0.92);
    }
    return b.simplified();
}
} // namespace

QString addBackground(Project* p, bool locked)
{
    QList<Background::Layer> layers; // front to back
    const double fps = p->rate.fps();
    auto add = [&](const QString& name, double speed, const QRect& area, const std::function<void(QPainter&)>& draw, double drift = 0) {
        const DrawingPtr d = paint(name, area, draw);
        if (!d)
            return;
        Background::Layer l;
        l.name = name;
        l.drawing = d;
        l.speed = speed;
        l.repeat = area.width() == int(kWide) && speed > 0 ? Part::Again : Part::Once;
        l.drift = {drift / fps * p->size.height() / 1080.0, 0};
        l.front = speed > 1;
        layers.append(l);
    };
    auto down = [](double top, double bottom, const QColor& a, const QColor& b) {
        QLinearGradient g(0, top, 0, bottom);
        g.setColorAt(0, a);
        g.setColorAt(1, b);
        return g;
    };

    add("Front bushes", 1.7, QRect(0, 830, int(kWide), 500), [&](QPainter& q) {
        around(q, [&](QPainter& q) {
            Dice d{7};
            for (double x : {120.0, 1660.0, 1890.0, 2440.0}) {
                const double r = d.next(105, 150);
                q.fillPath(blobs({x, 1115}, r, 6, d), QColor("#17453f"));
                q.fillPath(blobs({x - 25, 1155}, r * 0.85, 5, d), QColor("#20594b"));
                q.setPen(QPen(QColor("#2b6f56"), 7, Qt::SolidLine, Qt::RoundCap));
                for (int i = 0; i < 9; ++i) { // blades of grass
                    const double s = x - r * 1.5 + i * r * 0.38;
                    QPainterPath b;
                    b.moveTo(s, 1140);
                    b.quadTo(s + d.next(-8, 8), 1060, s + d.next(-42, 42), 1060 - d.next(0, 90));
                    q.drawPath(b);
                }
                q.setPen(Qt::NoPen);
                q.fillRect(QRectF(x - r * 1.7, 1120, r * 3.4, 220), down(1120, 1330, QColor(0x17, 0x45, 0x3f, 0), QColor("#17453f")));
            }
        });
    });
    auto ground = [](double x) { return 812 + 9 * wave(x, 2) + 5 * wave(x, 5, 1); };
    add("Meadow", 1, QRect(0, 740, int(kWide), 760), [&](QPainter& q) {
        q.fillPath(ridge(ground, 1500), down(790, 1120, QColor("#8fc763"), QColor("#4f9650")));
        QPainterPath way = ridge([](double x) { return 948 + 10 * wave(x, 1, 2); }, 1500).subtracted(ridge([](double x) { return 1046 + 12 * wave(x, 1, 1.4); }, 1500));
        q.fillPath(way, down(940, 1060, QColor("#ecd9a0"), QColor("#d8bd7c")));
        around(q, [&](QPainter& q) {
            Dice d{21};
            for (int i = 0; i < 90; ++i) {
                const double x = d.next(0, kWide), y = i % 3 ? d.next(840, 925) : d.next(1085, 1300), s = 0.5 + (y - 800) / 350;
                q.setPen(QPen(QColor(i % 2 ? "#3f8449" : "#b3dc7c"), 3 * s, Qt::SolidLine, Qt::RoundCap));
                for (double a : {-7.0, 0.0, 7.0})
                    q.drawLine(QPointF(x + a * 0.5 * s, y), QPointF(x + a * s, y - (20 - std::abs(a)) * s));
                q.setPen(Qt::NoPen);
                if (i % 4 == 0) {
                    q.setBrush(QColor(i % 8 ? "#fff6e0" : "#f58c7a"));
                    for (int k = 0; k < 5; ++k)
                        q.drawEllipse(QPointF(x + 18 * s + 4.6 * s * std::cos(k * 1.257), y - 15 * s + 4.6 * s * std::sin(k * 1.257)), 3.6 * s, 3.6 * s);
                    q.setBrush(QColor("#f2b441"));
                    q.drawEllipse(QPointF(x + 18 * s, y - 15 * s), 3 * s, 3 * s);
                }
            }
        });
    });
    add("Trees", 0.62, QRect(0, 420, int(kWide), 820), [&](QPainter& q) {
        around(q, [&](QPainter& q) {
            Dice d{3};
            for (double x : {90.0, 430.0, 640.0, 1120.0, 1460.0, 1580.0, 2010.0, 2390.0, 2640.0}) {
                const double h = d.next(190, 285), y = 805 + 8 * wave(x, 3), r = h * 0.42;
                q.setBrush(QColor("#6d5646"));
                q.drawPolygon(QPolygonF({{x - 11, y}, {x - 6, y - h * 0.6}, {x + 6, y - h * 0.6}, {x + 11, y}}));
                Dice same = d;
                const QPainterPath crown = blobs({x, y - h * 0.62}, r, 5, d, 0.7);
                q.fillPath(crown, QColor("#3f8a5a"));
                q.save();
                q.setClipPath(crown);
                q.translate(-r * 0.22, -r * 0.24);
                q.fillPath(blobs({x, y - h * 0.62}, r, 5, same, 0.7), QColor("#5aa864"));
                q.restore();
            }
        });
        q.fillPath(ridge([](double x) { return 790 + 8 * wave(x, 3) + 4 * wave(x, 8); }, 1240), down(780, 900, QColor("#72b765"), QColor("#5a9f5b")));
    });
    add("Hills", 0.35, QRect(0, 500, int(kWide), 740), [&](QPainter& q) {
        q.fillPath(ridge([](double x) { return 655 + 42 * wave(x, 2, 0.6) + 20 * wave(x, 3, 2); }, 1240), down(600, 850, QColor("#8ccaa0"), QColor("#86c48d")));
        q.fillPath(ridge([](double x) { return 715 + 34 * wave(x, 3, 3.4) + 12 * wave(x, 5); }, 1240), down(670, 860, QColor("#79bd86"), QColor("#7fc27a")));
    });
    add("Mountains", 0.16, QRect(0, 330, int(kWide), 910), [&](QPainter& q) {
        Dice d{12};
        const int count = 24; // peaks and valleys by turns
        QList<double> tops;
        for (int i = 0; i < count; ++i)
            tops.append(i % 2 ? d.next(560, 620) : d.next(375, 500));
        auto top = [&](double x) {
            const double t = x / kWide * count;
            const int i = int(t) % count;
            return tops[i] + (tops[(i + 1) % count] - tops[i]) * (t - std::floor(t));
        };
        q.fillPath(ridge(top, 1240, kWide / count), down(380, 760, QColor("#8fb3d6"), QColor("#bddbe6")));
        for (int i = 0; i < count; i += 2) { // the side in the sun, and snow
            const double x = i * kWide / count, w = kWide / count, y = tops[i], a = tops[(i + 1) % count];
            auto sun = [&](double at) {
                q.setBrush(QColor(255, 255, 255, 46));
                q.drawPolygon(QPolygonF({{at, y}, {at + w, a}, {at + w * 0.35, a + 40}, {at + w * 0.18, y + (a - y) * 0.5}}));
                if (y < 450) {
                    const double s = 0.3, l = tops[(i + count - 1) % count];
                    q.setBrush(QColor("#f4fafc"));
                    q.drawPolygon(QPolygonF({{at, y}, {at + w * s, y + (a - y) * s}, {at + w * 0.12, y + (a - y) * 0.2}, {at + w * 0.02, y + (a - y) * 0.36},
                                             {at - w * 0.12, y + (l - y) * 0.22}, {at - w * s, y + (l - y) * s}}));
                }
            };
            sun(x);
            if (i == 0)
                sun(x + kWide);
        }
    });
    add("Clouds", 0.07, QRect(0, 0, int(kWide), 480), [&](QPainter& q) {
        around(q, [&](QPainter& q) {
            Dice d{5};
            for (const auto& [x, y] : {std::pair{260.0, 190.0}, {900.0, 300.0}, {1350.0, 130.0}, {1930.0, 260.0}, {2480.0, 160.0}}) {
                const double r = d.next(62, 98);
                const QPainterPath c = blobs({x, y}, r, 6, d, 0.55);
                q.fillPath(c, QColor("#dcebf5"));
                q.save();
                q.setClipPath(c);
                q.translate(-6, -r * 0.24);
                q.fillPath(c, Qt::white);
                q.restore();
            }
        });
    }, -14);
    add("Sky", 0, QRect(-640, -360, 3200, 1800), [&](QPainter& q) {
        q.fillRect(QRect(-640, -360, 3200, 1800), down(-60, 720, QColor("#63b4e4"), QColor("#e9f6ee")));
        QRadialGradient g(1500, 200, 330);
        g.setColorAt(0, QColor(255, 246, 205, 230));
        g.setColorAt(0.22, QColor(255, 244, 200, 110));
        g.setColorAt(1, QColor(255, 244, 200, 0));
        q.fillRect(QRect(1100, -200, 800, 800), g);
        q.setBrush(QColor("#fff7d6"));
        q.drawEllipse(QPointF(1500, 200), 64, 64);
    });
    return Background::add(p, "Meadow", layers, {1920, 1080}, locked);
}

} // namespace Asp::Starter

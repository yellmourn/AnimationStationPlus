// Scene styles: what they do to a picture, what is kept, how long they take.

#include "Check.h"
#include "ProjectFile.h"
#include "Render.h"
#include "Starter.h"
#include "Style.h"

#include <QElapsedTimer>
#include <QPainter>

#include <cmath>
#include <cstdio>

using namespace Asp;

static double different(const QImage& a, const QImage& b) // mean, 0 to 255
{
    if (a.size() != b.size())
        return 255;
    double sum = 0;
    for (int y = 0; y < a.height(); y += 2)
        for (int x = 0; x < a.width(); x += 2) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            sum += std::abs(qRed(p) - qRed(q)) + std::abs(qGreen(p) - qGreen(q)) + std::abs(qBlue(p) - qBlue(q));
        }
    return sum / 3 / ((a.width() + 1) / 2 * ((a.height() + 1) / 2));
}

static void pictures(const Project& p, const QString& shots)
{
    Project q = p;
    Scene& s = q.scenes[0];
    renderFrame(s, 1, q.size, q.size, true).save(shots + "/style-0.png");
    QElapsedTimer t;
    for (const Styles::Kind& k : Styles::all()) {
        s.style.id = k.id;
        Styles::forget();
        t.start();
        QImage i = renderFrame(s, 1, q.size, q.size, true);
        const qint64 first = t.restart();
        renderFrame(s, 2, q.size, q.size, true);
        std::printf("  %-12s first %lld ms, next %lld ms\n", k.id, first, t.elapsed());
        i.save(shots + QString("/style-%1.png").arg(k.id));
    }
    for (const Styles::Time& d : Styles::times())
        for (const char* id : {"anime-film", "silhouette", "tv"}) {
            s.style.id = id;
            s.style.time = d.id;
            renderFrame(s, 1, q.size, q.size / 2, true).save(shots + QString("/time-%1-%2.png").arg(id, d.id));
        }
}

void style(const QString& dir, const QString& shots)
{
    Q_UNUSED(dir);
    Project p = Project::blank({1920, 1080}, {24, 1}, 48);
    p.scenes[0].parts.clear();
    Starter::addPark(&p);
    if (!shots.isEmpty())
        pictures(p, shots);
    Q_UNUSED(different);
}

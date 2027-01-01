#include "Style.h"

#include "Bend.h"
#include "Render.h"

#include <QCache>
#include <QCryptographicHash>
#include <QDataStream>
#include <QIODevice>
#include <QHash>
#include <QMutex>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

namespace Asp::Styles {
namespace {

// ---- Small tools
struct V3 {
    float r = 0, g = 0, b = 0;
};
inline V3 operator*(V3 a, V3 b) { return {a.r * b.r, a.g * b.g, a.b * b.b}; }
inline V3 operator*(V3 a, float k) { return {a.r * k, a.g * k, a.b * k}; }
inline V3 operator+(V3 a, V3 b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
inline V3 mix(V3 a, V3 b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
inline float lum(V3 c) { return .299f * c.r + .587f * c.g + .114f * c.b; }
inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline float ramp(float a, float b, float x) // 0 before a, 1 after b, soft in between
{
    const float t = clamp01((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}
inline V3 colorful(V3 c, float k)
{
    const float l = lum(c);
    return {l + (c.r - l) * k, l + (c.g - l) * k, l + (c.b - l) * k};
}
V3 rgb(const QColor& q) { return {float(q.redF()), float(q.greenF()), float(q.blueF())}; }

// Work for all processor cores: f(0) ... f(n - 1), in any order.
void each(int n, const std::function<void(int)>& f)
{
    const int count = std::min(n, std::clamp(int(std::thread::hardware_concurrency()), 1, 12));
    if (count < 2) {
        for (int i = 0; i < n; ++i)
            f(i);
        return;
    }
    std::atomic<int> next{0};
    auto work = [&] {
        for (int i; (i = next++) < n;)
            f(i);
    };
    std::vector<std::thread> t;
    for (int i = 1; i < count; ++i)
        t.emplace_back(work);
    work();
    for (std::thread& x : t)
        x.join();
}

struct Plane {
    int w = 0, h = 0;
    std::vector<float> v;
    Plane() = default;
    Plane(int W, int H) : w(W), h(H), v(size_t(W) * H, 0.f) {}
    float& at(int x, int y) { return v[size_t(y) * w + x]; }
    float get(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0.f : v[size_t(y) * w + x]; }
    float soft(float x, float y) const
    {
        const int a = int(std::floor(x)), b = int(std::floor(y));
        const float u = x - a, t = y - b;
        return (get(a, b) * (1 - u) + get(a + 1, b) * u) * (1 - t) + (get(a, b + 1) * (1 - u) + get(a + 1, b + 1) * u) * t;
    }
};

void blur(Plane& p, int r) // twice a running average
{
    if (r < 1 || p.v.empty())
        return;
    const float k = 1.f / (2 * r + 1);
    for (int pass = 0; pass < 2; ++pass) {
        Plane o(p.w, p.h);
        for (int y = 0; y < p.h; ++y) {
            float s = 0;
            for (int x = -r; x <= r; ++x)
                s += p.get(x, y);
            for (int x = 0; x < p.w; ++x) {
                o.at(x, y) = s * k;
                s += p.get(x + r + 1, y) - p.get(x - r, y);
            }
        }
        std::vector<float> s(size_t(p.w), 0.f);
        for (int y = -r; y <= r; ++y)
            for (int x = 0; x < p.w; ++x)
                s[x] += o.get(x, y);
        for (int y = 0; y < p.h; ++y)
            for (int x = 0; x < p.w; ++x) {
                p.at(x, y) = s[x] * k;
                s[x] += o.get(x, y + r + 1) - o.get(x, y - r);
            }
    }
}

// Clouds and grain that repeat without a seam, 512 x 512, always the same.
struct Noise {
    static constexpr int N = 512;
    std::vector<float> cloud, grain;
    Noise() : cloud(N * N), grain(N * N)
    {
        auto hash = [](int x, int y, int seed) {
            unsigned n = unsigned(x) * 374761393u + unsigned(y) * 668265263u + unsigned(seed) * 2246822519u;
            n = (n ^ (n >> 13)) * 1274126177u;
            return ((n ^ (n >> 16)) & 0xffff) / 65535.f;
        };
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                float sum = 0, part = .5f, all = 0;
                for (int cells = 8, o = 0; o < 5; ++o, cells *= 2, part *= .55f) {
                    const float fx = float(x) * cells / N, fy = float(y) * cells / N;
                    const int a = int(fx), b = int(fy);
                    float u = fx - a, v = fy - b;
                    u = u * u * (3 - 2 * u);
                    v = v * v * (3 - 2 * v);
                    const int a1 = (a + 1) % cells, b1 = (b + 1) % cells;
                    sum += part * ((hash(a, b, o) * (1 - u) + hash(a1, b, o) * u) * (1 - v) + (hash(a, b1, o) * (1 - u) + hash(a1, b1, o) * u) * v);
                    all += part;
                }
                cloud[size_t(y) * N + x] = clamp01((sum / all - .5f) * 1.7f + .5f);
                grain[size_t(y) * N + x] = hash(x, y, 77);
            }
    }
    static float soft(const std::vector<float>& t, float x, float y)
    {
        const float fx = std::floor(x), fy = std::floor(y), u = x - fx, v = y - fy;
        const int a = int(fx) & (N - 1), b = int(fy) & (N - 1), a1 = (a + 1) & (N - 1), b1 = (b + 1) & (N - 1);
        return (t[size_t(b) * N + a] * (1 - u) + t[size_t(b) * N + a1] * u) * (1 - v) + (t[size_t(b1) * N + a] * (1 - u) + t[size_t(b1) * N + a1] * u) * v;
    }
};
const Noise& noise()
{
    static const Noise n;
    return n;
}
// One blotch is about `size` wide.
inline float clouds(float x, float y, float size) { return Noise::soft(noise().cloud, x * 64 / size, y * 64 / size); }
inline float grains(float x, float y, float size) { return Noise::soft(noise().grain, x / size, y / size); }

// Printed dots of a screen at 45 degrees. much = how dark (0 to 1); returns how much ink is here.
inline float dots(float x, float y, float cell, float much)
{
    if (much <= .03f)
        return 0;
    float u = (x + y) * .7071f / cell, v = (x - y) * .7071f / cell;
    u -= std::floor(u) + .5f;
    v -= std::floor(v) + .5f;
    const float r = .76f * std::sqrt(std::min(1.f, much)), d = std::sqrt(u * u + v * v), e = .55f / std::max(1.5f, cell);
    return 1 - ramp(r - e, r + e, d);
}

// ---- What a style does
enum Mode { Flat, Cel, Manga, Rubber, Modern, Wash, Pencil, Paper, Comic, Lineless, Noir, Silhouette };
struct Recipe {
    const char* id;
    Mode mode;
    float shade = 0, edge = .12f, soft = .03f; // how dark the shadow is, where it starts, how soft its edge is
    float deep = 0;              // a second, darker tone
    float cast = 0;              // shadows of one part on the next
    float ground = 0;
    float rim = 0, gloss = 0;    // light along the edge; the band on hair
    bool ownLine = false;        // the line is a darker shade of the color beside it
    V3 ink{.16f, .18f, .22f};    // its color, or what the color beside it is multiplied by
    float line = 1, backLine = 1, outline = 0; // figures, backgrounds, an extra outline around figures
    float colors = 1, glow = 0, haze = 0, vignette = 0, grain = 0, paper = 0;
    float mood = 0;              // how much of the time of day it takes on
    float beam = 0;              // light falling in from one side
    bool flicker = false;        // like an old film
    bool faded = false;
};
const QList<Recipe>& recipes()
{
    static const QList<Recipe> all = [] {
        QList<Recipe> l;
        auto add = [&](const char* id, Mode m, const std::function<void(Recipe&)>& f) {
            Recipe r;
            r.id = id;
            r.mode = m;
            f(r);
            l.append(r);
        };
        add("tv", Flat, [](Recipe& r) { r.colors = 1.22f, r.outline = 4.5f, r.ink = {.07f, .07f, .09f}, r.backLine = .85f, r.mood = .45f; });
        add("cel", Cel, [](Recipe& r) { r.shade = 1, r.edge = .14f, r.cast = 1, r.ground = 1, r.outline = 2.2f, r.ownLine = true, r.ink = {.20f, .17f, .22f}, r.backLine = .7f, r.colors = 1.08f, r.haze = .25f, r.mood = .8f; });
        add("anime", Cel, [](Recipe& r) { r.shade = 1, r.edge = .17f, r.soft = .022f, r.deep = .6f, r.cast = 1, r.ground = .9f, r.gloss = .9f, r.ownLine = true, r.ink = {.38f, .29f, .37f}, r.line = .95f, r.backLine = .28f, r.glow = .16f, r.haze = .5f, r.mood = 1; });
        add("anime-film", Cel, [](Recipe& r) { r.shade = 1, r.edge = .22f, r.soft = .05f, r.deep = .8f, r.cast = 1, r.ground = 1, r.rim = .85f, r.gloss = .7f, r.ownLine = true, r.ink = {.36f, .26f, .38f}, r.line = .85f, r.backLine = .12f, r.colors = 1.14f, r.glow = .34f, r.haze = .62f, r.vignette = .22f, r.beam = .27f, r.mood = 1; });
        add("anime-90s", Cel, [](Recipe& r) { r.shade = 1.12f, r.edge = .10f, r.soft = .015f, r.cast = 1, r.ground = .8f, r.gloss = .6f, r.ownLine = true, r.ink = {.15f, .12f, .17f}, r.backLine = .35f, r.colors = .86f, r.glow = .2f, r.haze = .3f, r.grain = .5f, r.vignette = .15f, r.faded = true, r.mood = .8f; });
        add("manga", Manga, [](Recipe& r) { r.shade = 1, r.edge = .05f, r.cast = 1, r.ground = .7f, r.outline = 1.6f, r.ink = {.05f, .05f, .06f}, r.backLine = .85f; });
        add("storybook", Wash, [](Recipe& r) { r.shade = 1, r.cast = .7f, r.ground = .5f, r.ownLine = true, r.ink = {.45f, .38f, .38f}, r.line = .8f, r.backLine = .5f, r.haze = .3f, r.paper = .5f, r.mood = .55f; });
        add("pencil", Pencil, [](Recipe& r) { r.shade = 1, r.edge = .14f, r.cast = 1, r.ground = .7f, r.ink = {.24f, .24f, .27f}, r.paper = .45f; });
        add("paper", Paper, [](Recipe& r) { r.line = .35f, r.backLine = .2f, r.ownLine = true, r.ink = {.6f, .55f, .55f}, r.paper = .3f, r.mood = .5f; });
        add("lineless", Lineless, [](Recipe& r) { r.shade = .8f, r.cast = .5f, r.ground = .5f, r.ownLine = true, r.ink = {.8f, .76f, .84f}, r.line = .25f, r.backLine = 0, r.colors = 1.1f, r.haze = .35f, r.mood = .8f; });
        add("modern", Modern, [](Recipe& r) { r.shade = .8f, r.edge = .2f, r.cast = .6f, r.ownLine = true, r.ink = {.7f, .62f, .62f}, r.line = .3f, r.backLine = .1f, r.grain = .15f, r.mood = .35f; });
        add("comic", Comic, [](Recipe& r) { r.shade = 1, r.edge = .1f, r.cast = 1, r.ground = 1, r.outline = 6, r.ink = {.06f, .05f, .1f}, r.colors = 1.32f, r.mood = .4f; });
        add("rubber", Rubber, [](Recipe& r) { r.shade = .5f, r.ground = .6f, r.outline = 3.5f, r.ink = {.06f, .055f, .05f}, r.backLine = .6f, r.grain = 1, r.vignette = .5f, r.glow = .1f, r.flicker = true; });
        add("noir", Noir, [](Recipe& r) { r.shade = 1, r.edge = .3f, r.cast = 1, r.ground = 1, r.rim = .9f, r.outline = 2, r.ink = {.03f, .03f, .04f}, r.backLine = .7f, r.glow = .15f, r.vignette = .55f, r.grain = .3f; });
        add("silhouette", Silhouette, [](Recipe& r) { r.rim = .5f, r.line = .5f, r.backLine = .2f, r.glow = .25f, r.vignette = .35f, r.mood = 1; });
        return l;
    }();
    return all;
}
const Recipe* recipe(const QString& id)
{
    for (const Recipe& r : recipes())
        if (id == QLatin1String(r.id))
            return &r;
    return nullptr;
}

struct Mood {
    V3 light, shadow, top, low, haze;
    float sky;      // how much of its own colors the sky gives up
    float high;     // how far above the picture the light is (toward the viewer)
};
Mood mood(const QString& time)
{
    auto h = [](const char* c) { return rgb(QColor(c)); };
    if (time == "morning")
        return {{1.05f, .97f, .90f}, {.72f, .66f, .84f}, h("#7fb4e6"), h("#ffe3c2"), h("#f6dcc8"), .75f, .5f};
    if (time == "sunset")
        return {{1.06f, .86f, .70f}, {.52f, .38f, .62f}, h("#4b3f86"), h("#ffb26b"), h("#e88a78"), 1, .42f};
    if (time == "night")
        return {{.56f, .66f, .96f}, {.26f, .29f, .52f}, h("#0d1642"), h("#3a5a98"), h("#2c4478"), 1, .5f};
    if (time == "cloudy")
        return {{.95f, .97f, 1.0f}, {.76f, .78f, .86f}, h("#8c9dab"), h("#d5dde1"), h("#c6d0d5"), .85f, .95f};
    return {{1.03f, 1.02f, .98f}, {.74f, .62f, .77f}, {}, {}, h("#bfe4f2"), 0, .62f};
}

// ---- Shapes
struct Relief { // which way a shape faces, worked out coarsely: the same in every output size
    QPointF from;   // its top left corner in the picture
    double scale = 1;
    Plane x, y, z;
};
// A mask pumped up like a balloon: solves laplace(u) = -1 inside, from coarse to fine; the height is its root.
Plane pump(const Plane& m)
{
    Plane u(m.w, m.h);
    if (m.w > 12 && m.h > 12) {
        Plane half((m.w + 1) / 2, (m.h + 1) / 2);
        for (int y = 0; y < half.h; ++y)
            for (int x = 0; x < half.w; ++x)
                half.at(x, y) = (m.get(2 * x, 2 * y) + m.get(2 * x + 1, 2 * y) + m.get(2 * x, 2 * y + 1) + m.get(2 * x + 1, 2 * y + 1)) / 4;
        const Plane k = pump(half);
        for (int y = 0; y < m.h; ++y)
            for (int x = 0; x < m.w; ++x)
                u.at(x, y) = 4 * k.soft((x - .5f) / 2, (y - .5f) / 2);
    }
    for (int i = 0; i < 20; ++i)
        for (int y = 0; y < m.h; ++y)
            for (int x = (y + i) & 1; x < m.w; x += 2) {
                const float a = m.v[size_t(y) * m.w + x];
                u.at(x, y) = a <= 0 ? 0 : a * (u.get(x - 1, y) + u.get(x + 1, y) + u.get(x, y - 1) + u.get(x, y + 1) + 1) / 4;
            }
    return u;
}
void relief(Relief* r, const Plane& mask)
{
    Plane h = pump(mask);
    for (float& v : h.v)
        v = std::sqrt(std::max(0.f, v));
    blur(h, 1);
    r->x = r->y = r->z = Plane(mask.w, mask.h);
    for (int y = 0; y < mask.h; ++y)
        for (int x = 0; x < mask.w; ++x) {
            const float a = h.get(x - 1, y) - h.get(x + 1, y), b = h.get(x, y - 1) - h.get(x, y + 1), l = 1 / std::sqrt(a * a + b * b + 1);
            r->x.at(x, y) = a * l;
            r->y.at(x, y) = b * l;
            r->z.at(x, y) = l;
        }
    for (Plane* p : {&r->x, &r->y, &r->z})
        blur(*p, 1);
}

// One part as pixels of the picture that is being made
struct Raw {
    QRect r;
    QImage color, line;
    bool has() const { return !color.isNull(); }
};
// A drawing of a part as it stands, cut to `within`.
QImage piece(const Part& part, const Pose& q, const DrawingPtr& d, const QTransform& to, const QRect& within, QPoint* at)
{
    if (!d || d->empty() || within.isEmpty())
        return {};
    if (Bending::isBent(part.bend, q))
        return Bending::draw(*d, Bending::mesh(*d, part.bend, q), to, within, at);
    if (part.repeat != Part::Once) { // without an end: fills everything that can be seen
        QImage i(within.size(), QImage::Format_ARGB32_Premultiplied);
        if (i.isNull())
            return {};
        i.fill(Qt::transparent);
        Part one = part;
        one.drawings = {d};
        Pose whole = q;
        whole.drawing = 0;
        whole.opacity = 1;
        QPainter p(&i);
        p.translate(-within.topLeft());
        drawOne(p, one, whole, to);
        *at = within.topLeft();
        return i;
    }
    const QRect r = to.mapRect(QRectF(d->rect())).toAlignedRect().adjusted(-1, -1, 1, 1) & within;
    if (r.isEmpty())
        return {};
    QImage i(r.size(), QImage::Format_ARGB32_Premultiplied);
    if (i.isNull())
        return {};
    i.fill(Qt::transparent);
    QPainter p(&i);
    p.translate(-r.topLeft());
    p.setTransform(to, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setRenderHint(QPainter::Antialiasing);
    int level = 0;
    const QImage small = d->reduced(std::max(std::hypot(to.m11(), to.m12()), std::hypot(to.m21(), to.m22())), &level);
    const double k = double(1 << level);
    p.drawImage(QRectF(d->at.x(), d->at.y(), small.width() * k, small.height() * k), small, QRectF(small.rect()));
    *at = r.topLeft();
    return i;
}
QRectF area(const Part& part, const Pose& q, const Drawing& d, const QTransform& to) // where it is, without drawing it
{
    if (!Bending::isBent(part.bend, q)) {
        const QRectF r = to.mapRect(QRectF(d.rect()));
        return part.repeat == Part::Once ? r : r.adjusted(-1e5, 0, 1e5, 0);
    }
    const Bending::Mesh m = Bending::mesh(d, part.bend, q);
    return to.map(QPolygonF(m.dst)).boundingRect();
}

// ---- Who belongs together
struct Item {
    int part = -1;
    const Recipe* look = nullptr; // nullptr = as drawn
    Part::Shape shape = Part::ShapeRound;
    bool figure = false, back = false, feature = false, head = false, hair = false, leg = false, foot = false;
    QString group, volume;
    float far = 0;   // backgrounds: 1 = the last one, 0 = right behind the figures
    float extra = 0; // the part's own setting for its shadow
};
int topOf(const Scene& s, int i)
{
    for (int k = 0, up; k < s.parts.size() && (up = s.parentOf(i)) >= 0; ++k)
        i = up;
    return i;
}
bool isFeature(const QString& role)
{
    return role.startsWith("eye") || role.startsWith("brow") || role == "mouth" || role == "nose";
}
QList<Item> sortOut(const Scene& s, const QSize& size)
{
    QList<Item> l(s.parts.size());
    QHash<int, bool> figures;
    QList<int> tops(s.parts.size());
    for (int i = 0; i < s.parts.size(); ++i) {
        const int t = tops[i] = topOf(s, i);
        const QString& r = s.parts[i].role;
        figures[t] = figures.value(t) || (s.parts[t].role != "background" && !r.isEmpty() && r != "background");
    }
    int last = -1; // the figure farthest back: what lies behind it is the background
    for (int i = 0; i < l.size(); ++i)
        if (figures.value(tops[i]))
            last = i;
    for (int i = 0; i < l.size(); ++i) {
        const Part& p = s.parts[i];
        Item& it = l[i];
        it.part = i;
        it.look = recipe(of(s, i));
        it.figure = figures.value(tops[i]);
        it.shape = shapeOf(s, i, size);
        it.back = !it.figure && (s.parts[tops[i]].role == "background" || it.shape != Part::ShapeRound || (last >= 0 && i > last));
        it.group = it.back ? p.id : s.parts[tops[i]].id;
        it.volume = p.id;
        if (!it.figure)
            continue;
        const QString& r = p.role;
        it.feature = isFeature(r);
        it.hair = r == "hair";
        it.head = r == "head" || r.startsWith("ear");
        it.leg = r.startsWith("thigh") || r.startsWith("shin") || r.startsWith("foot");
        it.foot = r.startsWith("foot") || r.startsWith("shin") || r.startsWith("thigh");
        if (it.head)
            it.volume = it.group + "/head";
        else if (r.startsWith("arm") || r.startsWith("forearm") || r.startsWith("hand"))
            it.volume = it.group + "/arm" + r.right(2);
        else if (it.leg)
            it.volume = it.group + "/leg" + r.right(2);
    }
    int behind = 0, count = 0;
    for (const Item& it : std::as_const(l))
        count += it.back && it.shape != Part::ShapeSky;
    for (Item& it : l)
        if (it.back && it.shape != Part::ShapeSky)
            it.far = float(++behind) / count;
    return l;
}

// ---- Kept between frames
struct Ready {          // one part, finished
    QImage img;
    QPoint at;
};
struct ReadyGroup {
    QHash<int, Ready> parts;       // by place in the scene
    QList<Ready> below;            // shadow on the ground, outline
};
using ReadyPtr = std::shared_ptr<ReadyGroup>;
QMutex g_lock;
QCache<QByteArray, ReadyPtr> g_ready(384 * 1024);  // KB
QCache<QString, Split> g_split(512 * 1024);

V3 snapped(V3 c) // to the nearest of a few colors from the fifties
{
    static const V3 few[] = {rgb(QColor("#f4ead4")), rgb(QColor("#e9b44c")), rgb(QColor("#d9603b")), rgb(QColor("#9c2f2f")), rgb(QColor("#2f6f73")), rgb(QColor("#8cb8a6")),
                             rgb(QColor("#274156")), rgb(QColor("#1f2326")), rgb(QColor("#8a5a3c")), rgb(QColor("#e8a98a")), rgb(QColor("#9fb04f")), rgb(QColor("#4f7a46")),
                             rgb(QColor("#a9cfd6")), rgb(QColor("#7b5b7c")), rgb(QColor("#c9bfae")), rgb(QColor("#5b3a29"))};
    float best = 1e9f;
    V3 to;
    for (const V3& f : few) {
        const float dl = lum(f) - lum(c), dr = (f.r - lum(f)) - (c.r - lum(c)), dg = (f.g - lum(f)) - (c.g - lum(c)), db = (f.b - lum(f)) - (c.b - lum(c));
        const float d = dl * dl + 1.6f * (dr * dr + dg * dg + db * db);
        if (d < best)
            best = d, to = f;
    }
    return to;
}

// Everything the shading of one part needs
struct Job {
    Item it;
    Raw raw;
    Plane inner;           // watercolor: how far inside
    const Relief* relief = nullptr;
    struct Thrower {
        const Raw* raw;
        int dx, dy;
    };
    QList<Thrower> throwers;
    QTransform stick;      // from pixels of the result to a place that moves along with the drawing, in units
    QPointF anchor;        // printed dots move along with the figure but don't turn
    QImage out;
};
struct Setup {
    SceneStyle style;
    Mood mood;
    V3 to;                 // direction to the light: x right, y down, z to the viewer
    double unit = 1;       // pixels for a 1080th of the picture's height
    QTransform toPicture;  // from pixels
    double pictureHeight = 1080, pictureWidth = 1920;
};

void shadeRows(Job& j, const Setup& s, int from, int to)
{
    const Recipe& k = *j.it.look;
    const Item& it = j.it;
    const int w = j.raw.r.width();
    const float U = float(s.unit), shadowPower = float(s.style.shadow), linePower = float(s.style.line), texture = float(s.style.texture);
    const float much = k.mood;
    const V3 light = mix({1, 1, 1}, s.mood.light, much), dark = mix({.74f, .62f, .77f}, s.mood.shadow, std::max(much, .0f));
    const float colors = k.colors * (1 + .8f * (float(s.style.color) - 1)) * (s.style.color < .01 ? 0 : 1);
    const bool sky = it.shape == Part::ShapeSky, cloud = sky && it.hair; // (`hair` of a sky = it is a cloud)
    const float onPart = float(j.raw.r.height());
    const float shade = k.shade;
    const float edge = k.edge - (it.head ? .14f : 0) + (float(s.style.shadow) - 1) * .18f;
    const float extra = it.extra;
    const float start = edge + extra * .6f;
    const float seconds = start - .46f;
    const V3 paperWhite{.985f, .965f, .92f};
    for (int y = from; y < to; ++y) {
        auto* out = reinterpret_cast<QRgb*>(j.out.scanLine(y));
        const auto* in = reinterpret_cast<const QRgb*>(j.raw.color.constScanLine(y));
        const auto* li = j.raw.line.isNull() ? nullptr : reinterpret_cast<const QRgb*>(j.raw.line.constScanLine(y));
        const int Y = y + j.raw.r.y();
        for (int x = 0; x < w; ++x) {
            const int a = qAlpha(in[x]);
            if (!a) {
                out[x] = 0;
                continue;
            }
            const int X = x + j.raw.r.x();
            const float e = 1.f / a;
            V3 f{qRed(in[x]) * e, qGreen(in[x]) * e, qBlue(in[x]) * e};
            const float m = li ? std::min(1.f, qAlpha(li[x]) * e) : 0.f;
            const QPointF pic = s.toPicture.map(QPointF(X + .5, Y + .5));
            const float high = float(pic.y() / s.pictureHeight); // 0 = top of the picture
            // Which way it faces
            float nx = 0, ny = 0, nz = 1, away = 0, round = .25f, rim = 0, dot = .5f;
            if (j.relief) {
                const Relief& r = *j.relief;
                const float u = float((pic.x() - r.from.x()) * r.scale - .5), v = float((pic.y() - r.from.y()) * r.scale - .5);
                nx = r.x.soft(u, v);
                ny = r.y.soft(u, v);
                nz = r.z.soft(u, v);
                const float l = 1 / (std::sqrt(nx * nx + ny * ny + nz * nz) + 1e-4f);
                nx *= l;
                ny *= l;
                nz *= l;
                dot = nx * s.to.r + ny * s.to.g + nz * s.to.b;
                away = extra <= -.99f ? 0 : 1 - ramp(start - k.soft, start + k.soft, dot);
                round = 1 - ramp(-.3f + extra * .5f, .75f + extra * .5f, dot);
                if (k.rim > 0)
                    rim = k.rim * ramp(.6f, .68f, nx * s.to.r + ny * s.to.g) * ramp(0, .1f, .8f - nz);
            }
            float thrown = 0;
            for (const Job::Thrower& t : j.throwers) {
                const int tx = X + t.dx - t.raw->r.x(), ty = Y + t.dy - t.raw->r.y();
                if (tx >= 0 && ty >= 0 && tx < t.raw->r.width() && ty < t.raw->r.height())
                    thrown = std::max(thrown, qAlpha(reinterpret_cast<const QRgb*>(t.raw->color.constScanLine(ty))[tx]) / 255.f);
            }
            thrown *= k.cast * (it.feature ? .8f : 1.f) * (extra <= -.99f ? 0 : 1);
            const float sh = std::max(away * (shade > 0 ? 1.f : 0.f), thrown) * std::min(1.f, shadowPower * 1.2f);
            const QPointF st = k.mode == Wash || k.mode == Pencil || k.mode == Paper || k.mode == Modern || (k.mode == Cel && it.back) ? j.stick.map(QPointF(X + .5, Y + .5)) : QPointF();
            const float sx = float(st.x()), sy = float(st.y()), px = float(X - j.anchor.x()), py = float(Y - j.anchor.y());
            V3 c;
            if (sky && k.mode != Silhouette && k.mode != Paper && k.mode != Pencil && k.mode != Manga && k.mode != Noir && k.mode != Rubber && k.mode != Modern) {
                f = colorful(f, colors);
                const float taken = s.mood.sky * std::min(1.f, much * 1.8f); // (the sky says what time it is)
                const V3 top = mix(colorful(f, 2.1f) * .86f, s.mood.top, taken), low = mix(mix(f, {1, 1, 1}, .62f), s.mood.low, taken);
                if (cloud)
                    c = mix(f * light, mix(low, top, .35f), (k.mode == Cel ? .32f : .16f) * ramp(.12f, .55f, y / onPart));
                else if (k.mode == Flat)
                    c = mix(f * light, mix(top, low, high), taken);
                else if (k.mode == Comic)
                    c = mix(mix(low, {.99f, .94f, .76f}, .5f), mix(top, f, .5f), dots(px, py, 11 * U, 1.0f * ramp(.8f, -.15f, high)));
                else
                    c = mix(top, low, ramp(0, .72f, high));
                if (k.mode == Wash) {
                    const float n = clouds(sx, sy, 300);
                    c = cloud ? mix(c, paperWhite, .6f) : mix(c, paperWhite, .6f * ramp(.35f, .8f, n));
                }
            } else {
                f = colorful(f, colors);
                switch (k.mode) {
                case Flat:
                    c = f * light;
                    break;
                case Cel: {
                    V3 d = colorful(f * mix({1, 1, 1}, dark, std::min(1.25f, shade * shadowPower)), 1.2f);
                    if (it.feature)
                        d = mix(f * light, d, .7f);
                    c = mix(f * light, d, sh);
                    if (k.deep > 0 && j.relief && !it.feature)
                        c = mix(c, colorful(d * mix({1, 1, 1}, dark, .55f), 1.1f), k.deep * shadowPower * std::min(1.f, 1 - ramp(seconds - .04f, seconds + .04f, dot)));
                    if (rim > 0)
                        c = mix(c, mix(f, s.mood.light * 1.0f + V3{.0f, .02f, .04f}, .7f), rim * (1 - thrown) * (it.back ? .5f : 1.f));
                    if (k.gloss > 0 && it.hair && j.relief) {
                        const float band = ramp(.50f, .54f, -ny) * (1 - ramp(.68f, .72f, -ny)) * ramp(-.8f, -.35f, -std::abs(nx));
                        c = mix(c, mix(f * light, {1, 1, 1}, .48f), band * (1 - sh) * k.gloss);
                    }
                    if (it.back) { // painted by hand, a little
                        c = c * (1 + texture * (.06f - .13f * y / onPart));
                        c = c * (1 + texture * .11f * (clouds(sx, sy * 2.2f, 130) - .5f));
                    } else if (k.beam > 0) {
                        c = c * (1.05f - .1f * high);
                    }
                    break;
                }
                case Manga: {
                    const float v = ramp(.02f, .98f, lum(f));
                    float tone = v > .74f ? 0 : v > .5f ? .16f : v > .3f ? .30f : .42f;
                    if (sky)
                        tone = cloud ? 0 : .34f * ramp(.62f, 0, high);
                    if (it.back)
                        tone *= .62f;
                    if (!it.feature)
                        tone += .24f * sh;
                    if (v < .16f || it.feature)
                        c = {v, v, v};
                    else {
                        const float ink = dots(px, py, 6.2f * U, tone);
                        c = mix({.99f, .99f, .985f}, {.1f, .1f, .12f}, ink);
                    }
                    break;
                }
                case Rubber: {
                    float v = .09f + .87f * ramp(-.08f, .84f, lum(f));
                    if (sky)
                        v = cloud ? .93f : .62f + .2f * high;
                    v *= 1 - .22f * shadowPower * ramp(.35f, 1, round) * (it.feature ? 0 : 1);
                    if (it.back && !sky)
                        v = .28f + .55f * v;
                    c = {v, v * .97f, v * .9f};
                    break;
                }
                case Modern: {
                    const V3 few = snapped(f);
                    c = it.feature ? mix(f, few, .4f) : mix(f, few, .85f);
                    c = c * light;
                    if (!it.feature) { // shadow as a spray of grains
                        const float g = grains(sx, sy, 1.5f), deep = .9f * std::max(ramp(.45f, 1, round) * (j.relief ? 1.f : .0f), thrown * .7f) * shadowPower;
                        c = mix(c, c * V3{.66f, .6f, .66f}, ramp(-.06f, .06f, deep - g));
                        c = c * (1 + texture * .1f * (clouds(sx, sy, 90) - .5f));
                    }
                    break;
                }
                case Wash: {
                    if (it.feature) {
                        c = f * light;
                        break;
                    }
                    const float n = clouds(sx, sy, 170);
                    c = mix(f, {.99f, .97f, .92f}, std::clamp(.20f + texture * .62f * (n - .42f) + (j.relief ? .16f * (dot - .3f) : 0.f), 0.f, .62f));
                    c = c * mix({1, 1, 1}, mix({.68f, .66f, .84f}, dark, much * .6f), std::clamp((round * .55f + thrown * .45f) * shadowPower, 0.f, 1.f)) * light;
                    c = c * (1 - .28f * texture * (1 - ramp(.5f, .93f, j.inner.get(x, y))));
                    break;
                }
                case Pencil: {
                    const V3 white{.975f, .97f, .955f};
                    if (it.feature) {
                        c = mix(white, V3{1, 1, 1} * lum(f), .85f);
                        break;
                    }
                    const float v = lum(f);
                    float tone = (it.back ? .26f : .62f) * (1 - v);
                    if (sky)
                        tone = cloud ? 0 : .16f * ramp(.8f, 0, high);
                    c = mix(white, f, .07f * float(s.style.color));
                    // Strokes lean to the right, a second set crosses them in the shadow
                    auto strokes = [&](float ux, float uy, float gap, float dark) {
                        const float wob = 3.f * clouds(ux, uy, 60), t = (ux * .8f + uy * .6f + wob) / gap, d = std::abs(t - std::floor(t) - .5f) * 2;
                        const float press = .35f + .9f * Noise::soft(noise().grain, std::floor(t) * 7.3f, (ux * .6f - uy * .8f) * .012f);
                        return dark * press * ramp(.25f, .95f, 1 - d) * (.55f + .6f * grains(ux, uy, 1.3f));
                    };
                    float ink = strokes(sx, sy, 5.5f, tone * 1.5f) + strokes(sx, sy, 5, sh * .62f) + strokes(-sx, sy, 6, sh * ramp(.1f, -.4f, dot) * .5f);
                    c = mix(c, k.ink, std::min(.9f, ink));
                    break;
                }
                case Paper: {
                    c = f * light;
                    if (sky && !cloud)
                        c = mix(c, mix(s.mood.top, s.mood.low, high), s.mood.sky * much);
                    if (!it.feature) {
                        c = c * (1 + texture * (.14f * (clouds(sx, sy, 150) - .5f) + .1f * (grains(sx, sy, 1.6f) - .5f)));
                        // The cut edge catches the light
                        const int q = std::max(1, int(std::lround(2.2 * U))), lx = x + int(std::lround(s.to.r * 1.4f * q)), ly = y + int(std::lround(s.to.g * 1.4f * q));
                        auto there = [&](int ax, int ay) { return ax >= 0 && ay >= 0 && ax < w && ay < j.raw.r.height() ? qAlpha(reinterpret_cast<const QRgb*>(j.raw.color.constScanLine(ay))[ax]) / 255.f : 0.f; };
                        c = mix(c, {1, 1, 1}, .30f * (1 - there(lx, ly)));
                        c = c * (1 - .18f * (1 - there(2 * x - lx, 2 * y - ly)));
                    }
                    break;
                }
                case Comic: {
                    c = f * light;
                    if (!it.feature) {
                        const float ink = dots(px, py, 8 * U, 1.15f * std::max(ramp(.3f, .95f, round) * .7f * (j.relief ? 1 : 0), thrown * .55f) * shadowPower);
                        const V3 d = c * mix({1, 1, 1}, {.55f, .45f, .70f}, std::min(1.2f, shadowPower));
                        c = mix(c, d, ink);
                        if (j.relief && !it.back)
                            c = mix(c, d * .8f, std::min(1.f, 1 - ramp(start - .31f, start - .25f, dot)));
                    }
                    break;
                }
                case Lineless: {
                    const float g = it.feature ? 0 : (j.relief ? round * .85f : 0);
                    c = mix(f * light * (j.relief && !it.feature ? 1.05f : 1.f), colorful(f * mix({1, 1, 1}, dark, std::min(1.2f, shade * shadowPower)), 1.15f), std::max(g, thrown));
                    if (it.shape == Part::ShapeFlat)
                        c = c * (1.05f - .14f * y / onPart);
                    break;
                }
                case Noir: {
                    float v = .24f + .72f * ramp(.08f, .92f, lum(f));
                    if (sky)
                        v = cloud ? .9f : .8f - .44f * ramp(.75f, 0, high);
                    v += (.055f - v) * sh * .93f;
                    if (!it.back)
                        v += (1 - v) * rim * (1 - thrown);
                    else if (!sky)
                        v *= .72f;
                    c = {v, v, v};
                    break;
                }
                case Silhouette: {
                    const V3 top = mix(mix(f, {.2f, .25f, .5f}, .6f), s.mood.top, s.mood.sky), low = mix(V3{1, .9f, .68f}, s.mood.low, s.mood.sky);
                    if (sky)
                        c = cloud ? mix(low, {1, 1, 1}, .25f) : mix(top, low, ramp(0, .72f, high));
                    else if (it.feature)
                        c = lum(f) > .78f ? mix(low, {1, 1, 1}, .3f) : V3{.05f, .04f, .08f};
                    else {
                        c = V3{.045f, .035f, .075f};
                        if (it.back) // farther behind = paler
                            c = mix(c, mix(low, top, .25f) * .8f, .12f + .62f * it.far);
                        else
                            c = c + V3{.02f, .02f, .03f} * (lum(f) * 2);
                        c = mix(c, low, rim * .75f);
                    }
                    break;
                }
                }
            }
            if (k.haze > 0 && it.back && !sky && it.shape == Part::ShapeFlat) // the higher up it ends, the farther away it is
                c = mix(c, mix(mix(f, {1, 1, 1}, .6f), s.mood.haze, .7f), k.haze * clamp01(1.0f - 1.9f * std::max(0.f, high - .38f)) * .8f);
            // The line
            float much = m * (it.back ? k.backLine : k.line) * (linePower < 1 ? linePower : 1.f);
            if (much > 0) {
                V3 ink = k.ownLine ? f * k.ink * mix({1, 1, 1}, light, .7f) : k.ink;
                if (linePower > 1)
                    ink = ink * (2 - linePower);
                if (it.feature && k.ownLine)
                    ink = ink * .8f;
                if (k.mode == Wash)
                    much *= .4f + .85f * ramp(.3f, .62f, clouds(sx, sy, 24));
                if (k.mode == Pencil)
                    much *= .45f + .75f * grains(sx, sy, 1.6f);
                if (k.mode == Silhouette)
                    ink = mix(s.mood.low, {.3f, .3f, .4f}, .5f) * .55f;
                c = mix(c, ink, std::min(1.f, much));
            }
            const float al = float(a);
            out[x] = qRgba(int(clamp01(c.r) * al + .5f), int(clamp01(c.g) * al + .5f), int(clamp01(c.b) * al + .5f), a);
        }
    }
}

Ready blurred(const QImage& alpha, const QPoint& at, int r, const QColor& c, double strength) // a soft shadow in the shape of a picture
{
    Plane p(alpha.width() + 2 * r + 2, alpha.height() + 2 * r + 2);
    for (int y = 0; y < alpha.height(); ++y) {
        const auto* q = reinterpret_cast<const QRgb*>(alpha.constScanLine(y));
        for (int x = 0; x < alpha.width(); ++x)
            p.at(x + r + 1, y + r + 1) = qAlpha(q[x]) / 255.f;
    }
    blur(p, std::max(1, r / 2));
    QImage o(p.w, p.h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < p.h; ++y) {
        auto* q = reinterpret_cast<QRgb*>(o.scanLine(y));
        for (int x = 0; x < p.w; ++x)
            q[x] = qPremultiply(qRgba(c.red(), c.green(), c.blue(), int(255 * clamp01(float(p.at(x, y) * strength)))));
    }
    return {o, at - QPoint(r + 1, r + 1)};
}

Ready outlined(const std::vector<Job*>& parts, double radius, V3 ink) // everything of a figure, a little larger and in one color
{
    QRect all;
    for (const Job* j : parts)
        all |= j->raw.r;
    const int r = int(std::ceil(radius)) + 1;
    all.adjust(-r, -r, r, r);
    if (all.isEmpty())
        return {};
    QImage shape(all.size(), QImage::Format_ARGB32_Premultiplied), o(all.size(), QImage::Format_ARGB32_Premultiplied);
    shape.fill(Qt::transparent);
    o.fill(Qt::transparent);
    {
        QPainter p(&shape);
        for (const Job* j : parts)
            p.drawImage(j->raw.r.topLeft() - all.topLeft(), j->raw.color);
        p.setCompositionMode(QPainter::CompositionMode_SourceIn);
        p.fillRect(shape.rect(), QColor::fromRgbF(ink.r, ink.g, ink.b));
    }
    QPainter p(&o);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const int n = std::clamp(int(std::ceil(radius * 4)), 12, 36);
    for (int i = 0; i < n; ++i)
        p.drawImage(QPointF(std::cos(i * 2 * M_PI / n) * radius, std::sin(i * 2 * M_PI / n) * radius), shape);
    p.end();
    return {o, all.topLeft()};
}

// Glow, paper, grain, dark corners. `keep` = where things are as drawn (may be null): nothing happens there.
void finish(QImage* img, const QImage& keep, const Recipe& k, const Setup& s, int frame)
{
    const int W = img->width(), H = img->height();
    const float U = float(s.unit), texture = float(s.style.texture), glow = k.glow * float(s.style.glow) * (1 + .5f * s.mood.sky * (k.mood > .5f));
    const float beam = k.beam * float(s.style.glow) * (s.style.time == "night" ? .35f : s.style.time == "cloudy" ? .1f : 1.f);
    const float grain = k.grain * texture, paper = k.paper * texture, vignette = k.vignette;
    const float pulse = k.flicker ? 1 + .035f * texture * (Noise::soft(noise().grain, frame * 3.7f, 11) - .5f) : 1;
    if (glow <= 0 && beam <= 0 && grain <= 0 && paper <= 0 && vignette <= 0 && !k.faded && pulse == 1)
        return;
    constexpr int Q = 4;
    Plane g[3];
    if (glow > 0) {
        for (Plane& p : g)
            p = Plane((W + Q - 1) / Q, (H + Q - 1) / Q);
        each(g[0].h, [&](int y) {
            for (int x = 0; x < g[0].w; ++x) {
                int r = 0, gr = 0, b = 0, n = 0;
                for (int v = y * Q; v < std::min(H, y * Q + Q); v += 2)
                    for (int u = x * Q; u < std::min(W, x * Q + Q); u += 2) {
                        const QRgb q = reinterpret_cast<const QRgb*>(img->constScanLine(v))[u];
                        r += qRed(q), gr += qGreen(q), b += qBlue(q), ++n;
                    }
                const V3 c = V3{float(r), float(gr), float(b)} * (1.f / (255 * std::max(1, n)));
                const float p = ramp(.5f, 1, lum(c));
                g[0].at(x, y) = c.r * p, g[1].at(x, y) = c.g * p, g[2].at(x, y) = c.b * p;
            }
        });
        each(3, [&](int i) { blur(g[i], std::max(1, int(std::lround(9 * U * 1.0)))); });
    }
    const V3 warm = mix({1, 1, .96f}, s.mood.light, 1);
    const QPointF source(s.pictureWidth * (.5 + .62 * s.to.r), s.pictureHeight * (.5 + .75 * s.to.g)); // where the beam comes in
    // Specks of dust and a scratch now and then
    struct Speck {
        float x, y, r;
    };
    QList<Speck> dust;
    if (k.flicker)
        for (int i = 0; i < 4; ++i) {
            const float a = Noise::soft(noise().grain, frame * 17.f + i * 5, 3), b = Noise::soft(noise().grain, frame * 29.f + i * 7, 9), c = Noise::soft(noise().grain, frame * 13.f + i, 21);
            if (c > .5f)
                dust.append({a * W, b * H, (1.5f + 5 * (c - .5f)) * U});
        }
    each((H + 31) / 32, [&](int band) {
        for (int y = band * 32; y < std::min(H, band * 32 + 32); ++y) {
            auto* line = reinterpret_cast<QRgb*>(img->scanLine(y));
            const auto* not_ = keep.isNull() ? nullptr : reinterpret_cast<const QRgb*>(keep.constScanLine(y));
            for (int x = 0; x < W; ++x) {
                const int a = qAlpha(line[x]);
                if (!a)
                    continue;
                const float e = 1.f / a;
                const V3 was{qRed(line[x]) * e, qGreen(line[x]) * e, qBlue(line[x]) * e};
                V3 c = was;
                const QPointF pic = s.toPicture.map(QPointF(x + .5, y + .5));
                if (k.faded)
                    c = V3{.045f, .035f, .04f} + c * V3{.93f, .915f, .885f};
                if (glow > 0) {
                    const float u = (x - 1.5f) / Q, v = (y - 1.5f) / Q;
                    const V3 b{std::min(1.f, g[0].soft(u, v) * glow), std::min(1.f, g[1].soft(u, v) * glow), std::min(1.f, g[2].soft(u, v) * glow)};
                    c = {1 - (1 - std::min(1.f, c.r)) * (1 - b.r), 1 - (1 - std::min(1.f, c.g)) * (1 - b.g), 1 - (1 - std::min(1.f, c.b)) * (1 - b.b)};
                }
                if (beam > 0) {
                    const double d = std::hypot(pic.x() - source.x(), pic.y() - source.y()) / (s.pictureHeight * 1.15);
                    const float b = beam * (1 - ramp(0, 1, float(d)));
                    c = {1 - (1 - std::min(1.f, c.r)) * (1 - b * warm.r), 1 - (1 - std::min(1.f, c.g)) * (1 - b * clamp01(warm.g)), 1 - (1 - std::min(1.f, c.b)) * (1 - b * clamp01(warm.b) * .85f)};
                }
                float k2 = pulse;
                const float ux = float(pic.x() * 1080 / s.pictureHeight), uy = float(pic.y() * 1080 / s.pictureHeight);
                if (vignette > 0) {
                    const float u = float(2 * pic.x() / s.pictureWidth - 1), v = float(2 * pic.y() / s.pictureHeight - 1);
                    k2 *= 1 - vignette * ramp(.5f, 2, u * u + v * v);
                }
                if (paper > 0)
                    k2 *= 1 + paper * .2f * (clouds(ux, uy, 22) - .5f) + paper * .12f * (grains(ux, uy, 1.5f) - .5f);
                if (grain > 0) // another one in every frame, like on film
                    k2 *= 1 + grain * .17f * (grains(ux + frame * 131.f, uy + frame * 71.f, 1.7f) - .5f);
                c = c * k2;
                for (const Speck& q : std::as_const(dust))
                    if (const float d = std::hypot(x - q.x, y - q.y); d < q.r)
                        c = mix(c, {.95f, .93f, .86f}, .8f * (1 - ramp(.5f, 1, d / q.r)));
                if (not_)
                    c = mix(c, was, qAlpha(not_[x]) / 255.f);
                line[x] = qRgba(int(clamp01(c.r) * a + .5f), int(clamp01(c.g) * a + .5f), int(clamp01(c.b) * a + .5f), a);
            }
        }
    });
}

} // namespace

const QList<Kind>& all()
{
    static const QList<Kind> l{
        {"tv", "TV cartoon", "Cartoon", "Flat, strong colors and a bold outline, as in TV comedies."},
        {"cel", "Cel shading", "Cartoon", "One hard-edged shadow on everything and a firm outline, as in action cartoons."},
        {"lineless", "No outlines", "Cartoon", "Smooth shapes without ink lines and with soft shading, as in many newer shows."},
        {"anime", "Anime series", "Anime", "Thin colored lines, two tones of shadow, shine on hair and a painted background."},
        {"anime-film", "Anime movie", "Anime", "Like the series, with light falling in, bright edges and a stronger glow."},
        {"anime-90s", "Anime, 1990s", "Anime", "Dark lines, one hard shadow, calmer colors and film grain, as when it was painted on clear sheets."},
        {"manga", "Manga", "Anime", "Black ink on white paper with printed dots for the shades."},
        {"storybook", "Storybook watercolor", "Painted and drawn", "Washes of color with darker edges, on paper."},
        {"pencil", "Pencil drawing", "Painted and drawn", "Pencil lines and hatching on white paper."},
        {"paper", "Cut paper", "Painted and drawn", "Every part is a piece of colored paper that throws a small shadow."},
        {"modern", "Mid-century modern", "Classic", "Few colors, no outlines and grainy shadows, as in cartoons and posters of the 1950s."},
        {"rubber", "1930s cartoon", "Classic", "Black and white film with thick ink, grain, dust and a little flicker."},
        {"comic", "Comic print", "Graphic", "Thick ink, strong colors and printed dots in the shadows."},
        {"noir", "Black and white", "Graphic", "Hard light and deep black shadows. An element left out of the style stands out in color."},
        {"silhouette", "Shadow theater", "Graphic", "Dark shapes in front of a glowing sky."},
    };
    return l;
}
const Kind* find(const QString& id)
{
    for (const Kind& k : all())
        if (id == QLatin1String(k.id))
            return &k;
    return nullptr;
}
const QList<Time>& times()
{
    static const QList<Time> l{{"morning", "Morning", 158}, {"day", "Day", 132}, {"sunset", "Sunset", 22}, {"night", "Night, moonlight", 118}, {"cloudy", "Cloudy", 92}};
    return l;
}
double lightAngle(const SceneStyle& s)
{
    if (s.ownLight)
        return s.angle;
    for (const Time& t : times())
        if (s.time == QLatin1String(t.id))
            return t.angle;
    return 132;
}

QString of(const Scene& s, int part)
{
    for (int i = part, k = 0; i >= 0 && k <= s.parts.size(); i = s.parentOf(i), ++k) {
        const QString& own = s.parts[i].style;
        if (own == "none")
            return {};
        if (own == "scene")
            break;
        if (!own.isEmpty() && find(own))
            return own;
    }
    return find(s.style.id) ? s.style.id : QString();
}
double shadeOf(const Scene& s, int part)
{
    double sum = s.parts[part].shade;
    for (int i = s.parentOf(part), k = 0; i >= 0 && k <= s.parts.size(); i = s.parentOf(i), ++k)
        sum += s.parts[i].shade; // what is set for a part counts for all that hangs on it, like its style
    return std::clamp(sum, -1.0, 1.0);
}
bool used(const Scene& s)
{
    return find(s.style.id) || std::any_of(s.parts.begin(), s.parts.end(), [](const Part& p) { return !p.style.isEmpty() && p.style != "none" && find(p.style); });
}

Part::Shape shapeOf(const Scene& s, int i, const QSize& size)
{
    const Part& p = s.parts[i];
    if (p.shape != Part::ShapeAuto)
        return p.shape;
    if (!p.role.isEmpty() && p.role != "background")
        return Part::ShapeRound;
    const QString n = " " + p.name.toLower() + " ";
    auto has = [&](std::initializer_list<const char*> l) { return std::any_of(l.begin(), l.end(), [&](const char* w) { return n.contains(QLatin1String(w)); }); };
    if (has({"sky", "cloud"}))
        return Part::ShapeSky;
    if (has({"hill", "mountain", "meadow", "grass", "ground", "floor", "wall", "house", "building", "city", "street", "road", "path", "fence", "window", "door", "roof", "water", "sea", "lake", "field", "room", "background"}))
        return Part::ShapeFlat;
    if (p.drawings.isEmpty() || p.poses.isEmpty())
        return Part::ShapeRound;
    // As wide as the picture, or a box: that is no ball
    const DrawingPtr d = p.drawings[std::clamp(p.poses.first().drawing, 0, int(p.drawings.size()) - 1)];
    if (d->image.width() * std::abs(p.poses.first().sx) > size.width() * .8)
        return Part::ShapeFlat;
    qint64 full = 0, seen = 0;
    for (int y = 0; y < d->image.height(); y += std::max(1, d->image.height() / 24))
        for (int x = 0; x < d->image.width(); x += std::max(1, d->image.width() / 24), ++seen)
            full += qAlpha(d->image.pixel(x, y)) > 128;
    return full > seen * .93 ? Part::ShapeFlat : Part::ShapeRound;
}

Split split(const DrawingPtr& d)
{
    {
        QMutexLocker l(&g_lock);
        if (const Split* have = g_split.object(d->id); have && have->color)
            return *have;
    }
    const QImage in = d->image.convertToFormat(QImage::Format_ARGB32); // (colors as they are, not multiplied)
    const int w = in.width(), h = in.height();
    Split out;
    out.color = d;
    auto keep = [&] {
        QMutexLocker l(&g_lock);
        g_split.insert(d->id, new Split(out), out.any ? int(2 * d->image.sizeInBytes() / 1024) + 1 : 1);
        return out;
    };
    if (w < 3 || h < 3)
        return keep();
    const int step = int(in.bytesPerLine() / 4);
    const auto* px = reinterpret_cast<const QRgb*>(in.constBits());
    auto alpha = [&](int x, int y) { return x < 0 || y < 0 || x >= w || y >= h ? 0 : qAlpha(px[size_t(y) * step + x]); };
    auto apart = [](QRgb a, QRgb b) { // 0 = the same color, 1 = black and white
        const float r = float(qRed(a) - qRed(b)), g = float(qGreen(a) - qGreen(b)), c = float(qBlue(a) - qBlue(b));
        return std::sqrt(r * r + g * g + c * c) / 255.f;
    };
    // The dark color that runs along the edge of the shape
    QHash<int, int> count;
    QHash<int, QRgb> example;
    int border = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (alpha(x, y) < 250 || (alpha(x - 3, y) > 20 && alpha(x + 3, y) > 20 && alpha(x, y - 3) > 20 && alpha(x, y + 3) > 20))
                continue;
            ++border;
            const QRgb q = px[size_t(y) * step + x];
            if (qGray(q) < 84) {
                const int key = (qRed(q) >> 4) << 8 | (qGreen(q) >> 4) << 4 | qBlue(q) >> 4;
                ++count[key];
                example[key] = q;
            }
        }
    int best = 0;
    QRgb ink = 0;
    for (auto it = count.begin(); it != count.end(); ++it)
        if (it.value() > best || (it.value() == best && best && example[it.key()] < ink)) {
            best = it.value();
            ink = example[it.key()];
        }
    if (!border || best < border * .12)
        return keep(); // no outline
    // How deep into the dark each spot lies. A line is thin; dark hair or a black coat isn't a line.
    const size_t all = size_t(w) * h;
    std::vector<int> depth(all, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (alpha(x, y) > 0 && apart(px[size_t(y) * step + x], ink) < .22f)
                depth[size_t(y) * w + x] = 1 << 28;
    auto relax = [&](int x, int y, int dx, int dy, int cost) {
        int& me = depth[size_t(y) * w + x];
        const int a = x + dx, b = y + dy;
        me = std::min(me, (a < 0 || b < 0 || a >= w || b >= h ? (1 << 27) : depth[size_t(b) * w + a]) + cost); // (the page may be cut off at its edge)
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (depth[size_t(y) * w + x])
                relax(x, y, -1, 0, 5), relax(x, y, 0, -1, 5), relax(x, y, -1, -1, 7), relax(x, y, 1, -1, 7);
    for (int y = h - 1; y >= 0; --y)
        for (int x = w - 1; x >= 0; --x)
            if (depth[size_t(y) * w + x])
                relax(x, y, 1, 0, 5), relax(x, y, 0, 1, 5), relax(x, y, 1, 1, 7), relax(x, y, -1, 1, 7);
    std::vector<int> ridges; // the middle of every dark strip near the edge
    for (int y = 1; y < h - 1; ++y)
        for (int x = 1; x < w - 1; ++x) {
            const int v = depth[size_t(y) * w + x];
            if (v >= 5 && v < (1 << 26) && v >= depth[size_t(y) * w + x - 1] && v >= depth[size_t(y) * w + x + 1] && v >= depth[size_t(y - 1) * w + x] && v >= depth[size_t(y + 1) * w + x])
                ridges.push_back(v);
        }
    if (ridges.empty())
        return keep();
    std::nth_element(ridges.begin(), ridges.begin() + ridges.size() / 2, ridges.end());
    const int usual = ridges[ridges.size() / 2];
    if (usual > std::max(40, std::min(w, h) * 5 / 7)) // dark all over, such as an eyebrow
        return keep();
    const int thick = usual * 5 / 2 + 5;
    // Places with a plain color of their own; every other spot takes the color of the nearest one.
    std::vector<int> from(all, -1), queue;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t k = size_t(y) * w + x;
            if (alpha(x, y) <= 250)
                continue;
            bool plain = true;
            if (depth[k])
                plain = depth[k] > thick;
            else
                for (int v = std::max(0, y - 2); v <= std::min(h - 1, y + 2) && plain; ++v)
                    for (int u = std::max(0, x - 2); u <= std::min(w - 1, x + 2); ++u)
                        if (alpha(u, v) < 250 || apart(px[size_t(v) * step + u], px[size_t(y) * step + x]) > .07f) {
                            plain = false;
                            break;
                        }
            if (plain) {
                from[k] = int(k);
                queue.push_back(int(k));
            }
        }
    if (queue.empty())
        return keep();
    for (size_t k = 0; k < queue.size(); ++k) {
        const int x = queue[k] % w, y = queue[k] / w;
        for (int v = std::max(0, y - 1); v <= std::min(h - 1, y + 1); ++v)
            for (int u = std::max(0, x - 1); u <= std::min(w - 1, x + 1); ++u)
                if (int& f = from[size_t(v) * w + u]; f < 0) {
                    f = from[queue[k]];
                    queue.push_back(v * w + u);
                }
    }
    QImage color(w, h, QImage::Format_ARGB32_Premultiplied), line(w, h, QImage::Format_ARGB32_Premultiplied);
    if (color.isNull() || line.isNull())
        return out;
    qint64 inked = 0;
    for (int y = 0; y < h; ++y) {
        auto* c = reinterpret_cast<QRgb*>(color.scanLine(y));
        auto* l = reinterpret_cast<QRgb*>(line.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb q = px[size_t(y) * step + x];
            const int a = qAlpha(q);
            const size_t k = size_t(y) * w + x;
            if (!a) {
                c[x] = l[x] = 0;
                continue;
            }
            const QRgb near = px[size_t(from[k] / w) * step + from[k] % w];
            const float far = apart(near, ink);
            const float m = from[k] == int(k) || far < .12f ? 0 : clamp01(1.15f * (1 - apart(q, ink) / far));
            c[x] = qPremultiply(m > .02f ? qRgba(qRed(near), qGreen(near), qBlue(near), a) : q);
            l[x] = qRgba(0, 0, 0, int(a * m + .5f));
            inked += m > .5f;
        }
    }
    if (inked) {
        out.color = Drawing::fromImage(d->name, color, {}, d->at);
        out.line = Drawing::fromImage(d->name, line, {}, d->at);
        out.any = true;
    }
    return keep();
}

void forget()
{
    QMutexLocker l(&g_lock);
    g_ready.clear();
    g_split.clear();
}

void draw(QPainter& p, const Scene& s, int frame, const QSize& size, const RenderOptions& o)
{
    // The part of the picture that shows, in pixels of the screen or of the finished picture
    const double ratio = p.device()->devicePixelRatioF();
    const QTransform pixels = p.transform() * QTransform::fromScale(ratio, ratio);
    QRectF seen(0, 0, p.device()->width() * ratio, p.device()->height() * ratio);
    if (p.hasClipping())
        seen &= pixels.mapRect(p.clipBoundingRect());
    const QRect target = (seen & pixels.mapRect(QRectF(QPointF(0, 0), QSizeF(size)))).toAlignedRect();
    if (target.isEmpty())
        return;
    double k = 1;
    if (const double many = double(target.width()) * target.height(); o.quick && many > 520000)
        k = std::sqrt(520000 / many);
    const QSize made(std::max(1, int(std::lround(target.width() * k))), std::max(1, int(std::lround(target.height() * k))));
    const QTransform toPx = pixels * QTransform::fromTranslate(-target.x(), -target.y())
        * QTransform::fromScale(double(made.width()) / target.width(), double(made.height()) / target.height());

    Setup set;
    set.style = s.style;
    set.mood = mood(s.style.time);
    set.pictureHeight = size.height();
    set.pictureWidth = size.width();
    const double perPicture = std::sqrt(std::abs(toPx.determinant()));
    set.unit = perPicture * size.height() / 1080.0;
    set.toPicture = toPx.inverted();
    const double angle = lightAngle(s.style) * M_PI / 180, flat = std::sqrt(1 - set.mood.high * set.mood.high);
    set.to = {float(std::cos(angle) * flat), float(-std::sin(angle) * flat), set.mood.high};

    const Stand now = s.stand(frame);
    const QList<int> order = s.order(now);
    const QList<Item> items = sortOut(s, size);
    auto shows = [&](int i) {
        const Part& q = s.parts[i];
        return !q.hidden && (o.only.isEmpty() || o.only.contains(q.id)) && q.visible(frame);
    };
    auto drawn = [&](int i) -> DrawingPtr { return s.parts[i].drawings.value(now.pose[i].drawing); };

    // What each group looks like is kept: only what moved is worked out again.
    struct Group {
        QString id;
        QList<int> parts; // in the order they are drawn
        QByteArray key;
        ReadyPtr done;
    };
    QList<Group> groups;
    QHash<QString, int> by;
    for (int i : order)
        if (items[i].look && shows(i) && drawn(i) && !drawn(i)->empty()) {
            if (!by.contains(items[i].group)) {
                by.insert(items[i].group, int(groups.size()));
                groups.append({items[i].group, {}, {}, {}});
            }
            groups[by[items[i].group]].parts.append(i);
        }
    for (Group& g : groups) {
        QByteArray b;
        QDataStream d(&b, QIODevice::WriteOnly);
        const SceneStyle& y = s.style;
        d << toPx << made << size << y.time << lightAngle(y) << y.shadow << y.line << y.color << y.texture << y.ground;
        for (int i : std::as_const(g.parts)) {
            const Part& q = s.parts[i];
            const Item& it = items[i];
            d << i << drawn(i)->id << now.to[i] << QString(it.look->id) << int(it.shape) << it.figure << it.back << it.far << it.volume << q.role << shadeOf(s, i) << int(q.repeat);
            if (q.bend.any()) {
                d << now.pose[i].bend << q.bend.points << q.bend.stiff << int(q.bend.kind) << q.bend.parents;
                for (const Envelope& e : q.bend.around)
                    d << e.left[0] << e.left[1] << e.right[0] << e.right[1] << e.only;
            }
        }
        g.key = QCryptographicHash::hash(b, QCryptographicHash::Md5);
        QMutexLocker l(&g_lock);
        if (const ReadyPtr* have = g_ready.object(g.key))
            g.done = *have;
    }

    // ---- New ones
    const QRect whole(QPoint(0, 0), made);
    const int margin = int(std::ceil(44 * set.unit)) + 2;
    const QRect wide = whole.adjusted(-margin, -margin, margin, margin);
    QList<std::shared_ptr<Job>> jobs;
    QHash<int, Job*> jobOf;
    for (Group& g : groups)
        if (!g.done)
            for (int i : std::as_const(g.parts)) {
                auto j = std::make_shared<Job>();
                j->it = items[i];
                j->it.extra = float(shadeOf(s, i));
                if (j->it.shape == Part::ShapeSky)
                    j->it.hair = s.parts[i].name.contains("cloud", Qt::CaseInsensitive) || now.to[i].mapRect(QRectF(drawn(i)->rect())).width() < size.width() * .7;
                jobs.append(j);
                jobOf.insert(i, j.get());
            }
    each(int(jobs.size()), [&](int n) {
        Job& j = *jobs[n];
        const int i = j.it.part;
        const Split apart = split(drawn(i));
        const QTransform to = now.to[i] * toPx;
        QPoint at, at2;
        j.raw.color = piece(s.parts[i], now.pose[i], apart.color, to, wide, &at);
        if (j.raw.color.isNull())
            return;
        j.raw.r = QRect(at, j.raw.color.size());
        if (apart.any) {
            j.raw.line = piece(s.parts[i], now.pose[i], apart.line, to, wide, &at2);
            if (j.raw.line.size() != j.raw.color.size() || at != at2)
                j.raw.line = {};
        }
        bool ok = false;
        const QTransform back = now.to[i].inverted(&ok);
        const double grown = std::sqrt(std::abs(now.to[i].determinant())) * 1080.0 / size.height();
        j.stick = set.toPicture * (ok ? back : QTransform()) * QTransform::fromScale(grown, grown) * QTransform::fromTranslate(i * 37.0, i * 91.0);
        if (j.it.look->mode == Wash && !j.it.feature) {
            j.inner = Plane(j.raw.r.width(), j.raw.r.height());
            for (int y = 0; y < j.inner.h; ++y) {
                const auto* q = reinterpret_cast<const QRgb*>(j.raw.color.constScanLine(y));
                for (int x = 0; x < j.inner.w; ++x)
                    j.inner.at(x, y) = qAlpha(q[x]) / 255.f;
            }
            blur(j.inner, std::max(1, int(std::lround(5 * set.unit))));
        }
    });
    // Round shapes, pumped up together with what belongs to them (an arm with its hand)
    QHash<QString, QList<int>> volumes;
    for (const auto& j : std::as_const(jobs))
        if (j->raw.has() && j->it.shape == Part::ShapeRound && !j->it.feature)
            volumes[j->it.volume].append(j->it.part);
    const QStringList names = volumes.keys();
    std::vector<Relief> reliefs(size_t(names.size()));
    each(int(names.size()), [&](int n) {
        const QList<int> parts = volumes.value(names[n]);
        QRectF box;
        for (int i : parts)
            box |= area(s.parts[i], now.pose[i], *drawn(i), now.to[i]);
        box &= QRectF(-size.width() / 2.0, -size.height() / 2.0, size.width() * 2.0, size.height() * 2.0);
        if (box.isEmpty())
            return;
        Relief& r = reliefs[size_t(n)];
        r.scale = 440.0 / size.height();
        if (const double least = std::min(box.width(), box.height()) * r.scale; least < 24) // small things need more
            r.scale *= std::min(3.0, 24 / std::max(1.0, least));
        r.from = box.topLeft() - QPointF(3, 3) / r.scale;
        Plane mask(int(std::ceil(box.width() * r.scale)) + 7, int(std::ceil(box.height() * r.scale)) + 7);
        const QTransform down = QTransform::fromTranslate(-r.from.x(), -r.from.y()) * QTransform::fromScale(r.scale, r.scale);
        for (int i : parts) {
            QPoint at;
            const QImage q = piece(s.parts[i], now.pose[i], drawn(i), now.to[i] * down, QRect(0, 0, mask.w, mask.h), &at);
            for (int y = 0; y < q.height(); ++y) {
                const auto* line = reinterpret_cast<const QRgb*>(q.constScanLine(y));
                for (int x = 0; x < q.width(); ++x)
                    if (float& v = mask.at(x + at.x(), y + at.y()); qAlpha(line[x]) / 255.f > v)
                        v = qAlpha(line[x]) / 255.f;
            }
        }
        relief(&r, mask);
    });
    for (const auto& j : std::as_const(jobs)) {
        if (!j->raw.has())
            continue;
        if (const qsizetype n = names.indexOf(j->it.volume); n >= 0 && j->it.shape == Part::ShapeRound && !j->it.feature && reliefs[size_t(n)].x.w)
            j->relief = &reliefs[size_t(n)];
        const int top = topOf(s, j->it.part);
        j->anchor = toPx.map(now.to[top].map(s.parts[top].pivot));
        j->out = QImage(j->raw.r.size(), QImage::Format_ARGB32_Premultiplied);
    }
    // Who throws a shadow on whom: what belongs to the same figure and lies in front
    for (const Group& g : std::as_const(groups))
        if (!g.done)
            for (int a = 0; a < g.parts.size(); ++a) {
                Job* j = jobOf.value(g.parts[a]);
                if (!j->raw.has() || j->it.back || j->it.look->cast <= 0)
                    continue;
                for (int b = a + 1; b < g.parts.size(); ++b) {
                    const Job* t = jobOf.value(g.parts[b]);
                    if (!t->raw.has() || t->it.feature || t->it.volume == j->it.volume || (t->it.leg && j->it.leg) || now.pose[t->it.part].opacity < .5)
                        continue;
                    const double length = (t->it.hair && (j->it.head || j->it.feature) ? 13 : t->it.head ? 30 : 12) * set.unit;
                    const int dx = int(std::lround(set.to.r * length)), dy = int(std::lround(set.to.g * length));
                    if (t->raw.r.translated(-dx, -dy).intersects(j->raw.r))
                        j->throwers.append({&t->raw, dx, dy});
                }
            }
    struct Rows {
        Job* job;
        int from, to;
    };
    std::vector<Rows> rows;
    for (const auto& j : std::as_const(jobs))
        if (j->raw.has() && !j->out.isNull()) {
            j->out.bits(); // (not shared, before several cores write into it)
            const int many = std::max(8, 40000 / std::max(1, j->raw.r.width()));
            for (int y = 0; y < j->raw.r.height(); y += many)
                rows.push_back({j.get(), y, std::min(y + many, j->raw.r.height())});
        }
    noise();
    each(int(rows.size()), [&](int n) { shadeRows(*rows[size_t(n)].job, set, rows[size_t(n)].from, rows[size_t(n)].to); });

    // What lies below a whole figure: its outline and its shadow on the ground
    QList<Group*> fresh;
    for (Group& g : groups)
        if (!g.done)
            fresh.append(&g);
    each(int(fresh.size()), [&](int n) {
        Group& g = *fresh[n];
        g.done = std::make_shared<ReadyGroup>();
        std::vector<Job*> there;
        const Recipe* look = nullptr;
        QRectF feet;
        for (int i : std::as_const(g.parts)) {
            Job* j = jobOf.value(i);
            if (!j->it.back && j->it.foot && drawn(i))
                if (const QRectF r = area(s.parts[i], now.pose[i], *drawn(i), now.to[i]); feet.isNull() || r.bottom() > feet.bottom() - 30 * size.height() / 1080.0)
                    feet = feet.isNull() || r.bottom() > feet.bottom() + 30 * size.height() / 1080.0 ? r : feet.united(r);
            if (!j->raw.has() || j->out.isNull())
                continue;
            if (!j->it.back && !look)
                look = j->it.look;
            if (!j->it.back && now.pose[i].opacity > .5)
                there.push_back(j);
            g.done->parts.insert(i, {j->out, j->raw.r.topLeft()});
            if (j->it.look->mode == Paper && !j->it.feature && j->it.shape != Part::ShapeSky) { // a sheet of its own: throws a small shadow on what is below
                // (kept as the picture of place -1 - i)
                const double d = 5 * set.unit;
                Ready sh = blurred(j->raw.color, j->raw.r.topLeft(), std::max(1, int(std::lround(5 * set.unit))), QColor(30, 22, 40), .42 * s.style.shadow);
                sh.at -= QPoint(int(std::lround(set.to.r * d)), int(std::lround(set.to.g * d)));
                g.done->parts.insert(-1 - i, sh);
            }
        }
        if (!look || there.empty())
            return;
        if (look->ground > 0 && s.style.ground && !feet.isNull()) {
            const double unit = size.height() / 1080.0, rx = feet.width() * .62 + 34 * unit, ry = std::max(9 * unit, rx * .15);
            const QPointF c(feet.center().x() - set.to.r * 46 * unit, feet.bottom() - 4 * unit);
            const QRectF e = toPx.mapRect(QRectF(c - QPointF(rx, ry), QSizeF(2 * rx, 2 * ry)));
            const QRect r = e.toAlignedRect().adjusted(-2, -2, 2, 2) & wide;
            if (!r.isEmpty()) {
                QImage i(r.size(), QImage::Format_ARGB32_Premultiplied);
                i.fill(Qt::transparent);
                QPainter q(&i);
                q.setRenderHint(QPainter::Antialiasing);
                const bool gray = look->mode == Noir || look->mode == Manga || look->mode == Rubber || look->mode == Pencil;
                const V3 d = gray ? V3{.1f, .1f, .1f} : mix({.22f, .12f, .26f}, set.mood.shadow * .4f, look->mood);
                q.setPen(Qt::NoPen);
                q.setBrush(QColor::fromRgbF(clamp01(d.r), clamp01(d.g), clamp01(d.b), float(std::min(1.0, .46 * look->ground * s.style.shadow))));
                q.drawEllipse(e.translated(-r.topLeft()));
                q.end();
                g.done->below.append({i, r.topLeft()});
            }
        }
        if (look->outline > 0 && s.style.line > 0)
            g.done->below.append(outlined(there, look->outline * set.unit * s.style.line, look->ownLine ? V3{.13f, .1f, .15f} : look->ink));
    });
    {
        QMutexLocker l(&g_lock);
        for (const Group* g : std::as_const(fresh)) {
            qint64 bytes = 1024;
            for (const Ready& r : std::as_const(g->done->parts))
                bytes += r.img.sizeInBytes();
            for (const Ready& r : std::as_const(g->done->below))
                bytes += r.img.sizeInBytes();
            g_ready.insert(g->key, new ReadyPtr(g->done), int(bytes / 1024));
        }
    }

    // ---- Everything on top of each other
    QImage img(made, QImage::Format_ARGB32_Premultiplied), keep;
    if (img.isNull())
        return;
    img.fill(Qt::transparent);
    const Recipe* main = recipe(s.style.id);
    const bool some = main && std::any_of(order.begin(), order.end(), [&](int i) { return !items[i].look && shows(i); });
    if (some) {
        keep = QImage(made, QImage::Format_ARGB32_Premultiplied);
        keep.fill(Qt::transparent);
    }
    {
        QPainter q(&img), m;
        if (some)
            m.begin(&keep);
        if (o.background) {
            V3 c = rgb(s.background);
            if (main) {
                const Mood& d = set.mood;
                if (main->mode == Silhouette) {
                    QLinearGradient sky(toPx.map(QPointF(0, 0)), toPx.map(QPointF(0, size.height() * .75)));
                    const V3 top = mix(mix(c, {.2f, .25f, .5f}, .6f), d.top, d.sky), low = mix(V3{1, .9f, .68f}, d.low, d.sky);
                    sky.setColorAt(0, QColor::fromRgbF(top.r, top.g, top.b));
                    sky.setColorAt(1, QColor::fromRgbF(low.r, low.g, low.b));
                    q.fillRect(whole, sky);
                } else {
                    c = main->mode == Noir || main->mode == Manga ? V3{1, 1, 1} * lum(c) : main->mode == Rubber ? V3{.93f, .9f, .84f} * (.25f + .75f * lum(c)) : main->mode == Pencil ? V3{.975f, .97f, .955f}
                        : mix(c, c * d.light, main->mood);
                    q.fillRect(whole, QColor::fromRgbF(clamp01(c.r), clamp01(c.g), clamp01(c.b)));
                }
            } else {
                q.fillRect(whole, s.background);
            }
        }
        QSet<int> begun;
        for (int i : order) {
            if (s.parts[i].hidden || (!o.only.isEmpty() && !o.only.contains(s.parts[i].id)))
                continue;
            if (o.onionBefore > 0 || o.onionAfter > 0) {
                q.save();
                q.setTransform(toPx);
                drawGhosts(q, s, now, i, frame, o);
                q.restore();
            }
            if (!shows(i))
                continue;
            if (!items[i].look) {
                for (QPainter* t : {&q, some ? &m : nullptr})
                    if (t) {
                        t->save();
                        t->setTransform(toPx);
                        drawOne(*t, s.parts[i], now.pose[i], now.to[i], s.parts[i].id == o.plain);
                        t->restore();
                    }
                continue;
            }
            const int g = by.value(items[i].group, -1);
            if (g < 0)
                continue;
            const ReadyGroup& r = *groups[g].done;
            auto put = [&](const Ready& x, double opacity) {
                if (x.img.isNull())
                    return;
                q.setOpacity(opacity);
                q.drawImage(x.at, x.img);
                q.setOpacity(1);
                if (some) {
                    m.setCompositionMode(QPainter::CompositionMode_DestinationOut);
                    m.setOpacity(opacity);
                    m.drawImage(x.at, x.img);
                    m.setOpacity(1);
                    m.setCompositionMode(QPainter::CompositionMode_SourceOver);
                }
            };
            if (!begun.contains(g)) {
                begun.insert(g);
                const int top = topOf(s, i);
                for (const Ready& x : r.below)
                    put(x, std::clamp(now.pose[top].opacity, 0.0, 1.0));
            }
            const double opacity = std::clamp(now.pose[i].opacity, 0.0, 1.0);
            if (r.parts.contains(-1 - i))
                put(r.parts.value(-1 - i), opacity);
            put(r.parts.value(i), opacity);
        }
    }
    if (main)
        finish(&img, keep, *main, set, frame);
    p.save();
    p.resetTransform();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    if (made == target.size()) {
        img.setDevicePixelRatio(ratio);
        p.drawImage(QPointF(target.topLeft()) / ratio, img);
    } else {
        p.drawImage(QRectF(QPointF(target.topLeft()) / ratio, QSizeF(target.size()) / ratio), img, QRectF(img.rect()));
    }
    p.restore();
}

} // namespace Asp::Styles

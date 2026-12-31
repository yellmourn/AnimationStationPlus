// Automatic checks: saving, undo, posing, GIF and video, and the window driven by a pretend mouse.
//   aspcheck [folder for pictures]

#include "Dialogs.h"
#include "Gif.h"
#include "MainWindow.h"
#include "ProjectFile.h"
#include "Recovery.h"
#include "Render.h"
#include "Splash.h"
#include "Theme.h"
#include "Timeline.h"
#include "Video.h"

#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QImageReader>
#include <QLockFile>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>

#include <cmath>
#include <cstdio>

using namespace Asp;

static int g_bad = 0, g_good = 0;
#define CHECK(x) check((x), #x, __LINE__)
static void check(bool ok, const char* what, int line)
{
    ok ? ++g_good : ++g_bad;
    if (!ok) {
        std::printf("FAILED line %d: %s\n", line, what);
        std::fflush(stdout);
    }
}
static bool near(QPointF a, QPointF b, double by = 0.01) { return std::hypot(a.x() - b.x(), a.y() - b.y()) <= by; }
static bool alike(QRgb a, QRgb b, int by = 6)
{
    return std::abs(qRed(a) - qRed(b)) <= by && std::abs(qGreen(a) - qGreen(b)) <= by && std::abs(qBlue(a) - qBlue(b)) <= by && std::abs(qAlpha(a) - qAlpha(b)) <= by;
}

static QImage plane()
{
    QImage i(240, 140, QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    QPainter p(&i);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(110, 70);
    p.setPen(QPen(QColor("#33475c"), 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::white);
    p.drawPolygon(QPolygonF({{115, 0}, {-100, -58}, {-54, 0}, {-100, 50}}));
    p.setBrush(QColor("#d5dfea"));
    p.drawPolygon(QPolygonF({{115, 0}, {-54, 0}, {-60, 56}, {-26, 20}}));
    return i;
}
static QImage block(int w, int h, QColor c)
{
    QImage i(w, h, QImage::Format_ARGB32);
    i.fill(c);
    return i;
}
static Part part(const QString& name, const QImage& img, QPointF at)
{
    Part p;
    p.id = newId();
    p.name = name;
    p.color = QColor("#e8a33d");
    p.drawings = {Drawing::fromImage(name, img)};
    p.pivot = {img.width() / 2.0, img.height() / 2.0};
    Pose q;
    q.pos = at;
    p.poses = {q};
    return p;
}
static Project sample()
{
    Project p = Project::blank({400, 300}, {12, 1}, 12);
    Part a = part("Red", block(60, 40, Qt::red), {100, 100});
    a.poseForEdit(5).pos = {200, 100};
    a.poseForEdit(9).angle = 90;
    p.scenes[0].parts = {a, part("Blue", block(400, 100, Qt::blue), {200, 250})};
    return p;
}

static void model()
{
    Project p = sample();
    Scene& s = p.scenes[0];
    Part& a = s.parts[0];
    CHECK(a.poses.size() == 3);
    CHECK(a.pose(1).pos == QPointF(100, 100) && a.pose(4).pos == QPointF(100, 100)); // held
    CHECK(a.pose(5).pos == QPointF(200, 100) && a.pose(12).angle == 90);
    // Moving the turning point leaves the picture where it is, in every frame.
    QList<QTransform> before;
    for (int f = 1; f <= 12; ++f)
        before << s.transform(0, f);
    a.movePivot({7, -20});
    for (int f = 1; f <= 12; ++f)
        CHECK(near(before[f - 1].map(QPointF(60, 40)), s.transform(0, f).map(QPointF(60, 40))));
    // Attached: moves, turns and grows with the other part
    Project q = sample();
    Scene& t = q.scenes[0];
    t.parts[1].parent = t.parts[0].id;
    t.parts[1].poses[0].pos = {30, 20}; // the middle of the red one
    CHECK(near(t.transform(1, 9).map(QPointF(200, 50)), {200, 100}));
    CHECK(near(t.transform(1, 9).map(QPointF(210, 50)), {200, 110}));
    t.parts[0].parent = t.parts[1].id; // a circle must not hang
    t.transform(1, 1);
    // Speed
    Project r = sample();
    r.setRate({24, 1}, true);
    CHECK(r.scenes[0].length == 24 && r.scenes[0].parts[0].poses[1].frame == 9 && r.scenes[0].parts[0].poses[2].frame == 17);
    r.setRate({12, 1}, true);
    CHECK(r.scenes[0].length == 12 && r.scenes[0].parts[0].poses[1].frame == 5);
    r.setRate({6, 1}, false);
    CHECK(r.scenes[0].length == 12);
    CHECK(Rate::from(23.976) == (Rate{24000, 1001}) && Rate::from(29.97) == (Rate{30000, 1001}) && Rate::from(12) == (Rate{12, 1}));
    CHECK(Rate::from(23.976).text() == "23.976" && Rate::from(12.5).text() == "12.5");
}

static void drawing()
{
    const Project p = sample();
    const QImage a = renderFrame(p.scenes[0], 1, p.size, p.size, true), b = renderFrame(p.scenes[0], 9, p.size, p.size, true);
    CHECK(alike(a.pixel(100, 100), qRgb(255, 0, 0)) && alike(a.pixel(200, 100), qRgb(255, 255, 255)) && alike(a.pixel(200, 250), qRgb(0, 0, 255)));
    CHECK(alike(b.pixel(200, 125), qRgb(255, 0, 0)) && alike(b.pixel(225, 100), qRgb(255, 255, 255))); // standing up
    const QImage big = renderFrame(p.scenes[0], 1, p.size, {1600, 1200}, false);
    CHECK(alike(big.pixel(400, 400), qRgb(255, 0, 0)) && qAlpha(big.pixel(20, 20)) == 0);
    // A large picture shown small: fine stripes become an even grey, not a pattern.
    QImage stripes(1600, 1200, QImage::Format_RGB32);
    for (int y = 0; y < 1200; ++y)
        for (int x = 0; x < 1600; ++x)
            stripes.setPixel(x, y, x % 2 ? qRgb(255, 255, 255) : qRgb(0, 0, 0));
    Project q = Project::blank({200, 150}, {12, 1}, 1);
    q.scenes[0].parts = {part("Stripes", stripes, {100, 75})};
    q.scenes[0].parts[0].poses[0].sx = q.scenes[0].parts[0].poses[0].sy = 0.125;
    const QImage g = renderFrame(q.scenes[0], 1, q.size, q.size, true);
    CHECK(alike(g.pixel(100, 75), qRgb(128, 128, 128)) && alike(g.pixel(51, 40), qRgb(128, 128, 128)));
    CHECK(partAt(p.scenes[0], 1, {100, 100}) == 0 && partAt(p.scenes[0], 1, {200, 250}) == 1 && partAt(p.scenes[0], 1, {390, 10}) == -1);
}

static void files(const QString& dir)
{
    const Project p = sample();
    QDir(dir).mkpath("One");
    QString why;
    const QString file = dir + "/One/One.asplus";
    CHECK(ProjectFile::save(p, file, &why));
    Project q;
    CHECK(ProjectFile::load(file, &q, &why));
    CHECK(q.name == "One" && q.size == p.size && q.rate == p.rate && q.scenes.size() == 1);
    CHECK(ProjectFile::sceneToBytes(q.scenes[0]) == ProjectFile::sceneToBytes(p.scenes[0])); // nothing got lost
    for (int f : {1, 6, 12})
        CHECK(renderFrame(q.scenes[0], f, q.size, q.size, true) == renderFrame(p.scenes[0], f, p.size, p.size, true));
    // Damage is noticed and named, never opened halfway.
    const QString scene = dir + "/One/scenes/" + p.scenes[0].id + ".aspscene";
    QFile f(scene);
    CHECK(f.open(QIODevice::ReadWrite));
    const QByteArray good = f.readAll();
    f.seek(good.size() / 2);
    f.write("XXXXXXXX");
    f.close();
    CHECK(!ProjectFile::load(file, &q, &why) && !why.isEmpty());
    CHECK(f.open(QIODevice::WriteOnly) && f.write(good.left(good.size() / 3)) > 0);
    f.close();
    CHECK(!ProjectFile::load(file, &q, &why));
    QFile::remove(scene);
    CHECK(!ProjectFile::load(file, &q, &why) && why.contains("whole folder"));
    CHECK(ProjectFile::save(p, file, &why));
    QFile j(file);
    CHECK(j.open(QIODevice::ReadWrite));
    QByteArray t = j.readAll();
    t.replace("\"format\": 1", "\"format\": 9");
    j.resize(0);
    j.write(t);
    j.close();
    CHECK(!ProjectFile::load(file, &q, &why) && why.contains("newer"));

    // Work that wasn't saved
    const QString root = dir + "/Recovery";
    {
        Recovery r(root);
        CHECK(r.store(p, "somewhere", &why) && r.store(p, "somewhere", &why));
        CHECK(Recovery::leftBehind(root).isEmpty()); // its owner is alive
        // What a crash leaves: the same folder without its owner
        QDir().mkpath(dir + "/Crashed/x");
        for (const QString& own : QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString from = root + "/" + own;
            QFile::copy(from + "/info.json", dir + "/Crashed/x/info.json");
            const QString copy = QDir(from).entryList({"copy-*"}).value(0);
            CHECK(QDir(from).entryList({"copy-*"}).size() == 1);
            QDir().mkpath(dir + "/Crashed/x/" + copy + "/scenes");
            QFile::copy(from + "/" + copy + "/project.asplus", dir + "/Crashed/x/" + copy + "/project.asplus");
            QFile::copy(from + "/" + copy + "/scenes/" + p.scenes[0].id + ".aspscene", dir + "/Crashed/x/" + copy + "/scenes/" + p.scenes[0].id + ".aspscene");
        }
    }
    CHECK(QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty()); // a normal end leaves nothing
    const auto found = Recovery::leftBehind(dir + "/Crashed");
    CHECK(found.size() == 1 && found[0].name == "Untitled");
    Project back;
    CHECK(!found.isEmpty() && Recovery::load(found[0], &back, &why) && back.scenes[0].parts.size() == 2);
    if (!found.isEmpty())
        Recovery::discard(found[0]);
    CHECK(Recovery::leftBehind(dir + "/Crashed").isEmpty());
}

static void gifs(const QString& dir)
{
    int sum = 0;
    for (int d : Gif::delays(24, {12, 1}))
        sum += d;
    CHECK(sum == 200);
    const Project p = sample();
    const Scene& s = p.scenes[0];
    QString why;
    const QString file = dir + "/a.gif";
    auto frame = [&](bool back) { return [&p, &s, back](int i) { return renderFrame(s, i + 1, p.size, p.size, back); }; };
    CHECK(Gif::write(file, 12, p.rate, {}, frame(true), &why));
    {
        QImageReader r(file);
        int n = 0, time = 0;
        QList<QImage> got;
        while (r.canRead()) {
            const QImage i = r.read();
            if (i.isNull())
                break;
            ++n;
            time += r.nextImageDelay();
            got << i.convertToFormat(QImage::Format_ARGB32);
        }
        CHECK(n == 3);         // held frames are kept as one
        CHECK(time == 1000);   // 12 frames at 12 a second
        if (n == 3) {
            CHECK(alike(got[0].pixel(100, 100), qRgb(255, 0, 0), 0) && alike(got[1].pixel(100, 100), qRgb(255, 255, 255), 0));
            CHECK(alike(got[2].pixel(200, 125), qRgb(255, 0, 0), 0) && alike(got[2].pixel(200, 250), qRgb(0, 0, 255), 0));
        }
    }
    Gif::Options clear;
    clear.transparent = true;
    CHECK(Gif::write(file, 12, p.rate, clear, frame(false), &why));
    {
        QImageReader r(file);
        r.read();
        const QImage second = r.read().convertToFormat(QImage::Format_ARGB32);
        CHECK(!second.isNull() && qAlpha(second.pixel(10, 10)) == 0 && qAlpha(second.pixel(100, 100)) == 0 && alike(second.pixel(200, 100), qRgb(255, 0, 0), 0));
    }
    // Many colors, moving
    auto rainbow = [](int i) {
        QImage g(320, 200, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 320; ++x)
                g.setPixel(x, y, qRgb(x * 255 / 319, y * 255 / 199, (i * 20 + x) % 256));
        return g;
    };
    CHECK(Gif::write(file, 6, {24, 1}, {}, rainbow, &why));
    {
        QImageReader r(file);
        const QImage i = r.read().convertToFormat(QImage::Format_ARGB32), o = rainbow(0);
        double off = 0; // small blocks must have the right color, single dots needn't
        for (int y = 0; y < 200; y += 8)
            for (int x = 0; x < 320; x += 8) {
                double a[3] = {};
                for (int k = 0; k < 64; ++k) {
                    const QRgb c = i.pixel(x + k % 8, y + k / 8), d = o.pixel(x + k % 8, y + k / 8);
                    a[0] += qRed(c) - qRed(d);
                    a[1] += qGreen(c) - qGreen(d);
                    a[2] += qBlue(c) - qBlue(d);
                }
                off += (std::abs(a[0]) + std::abs(a[1]) + std::abs(a[2])) / 64 / 3;
            }
        off /= 25 * 40;
        std::printf("GIF colors off by %.1f of 255\n", off);
        CHECK(off < 10);
        int n = 1;
        while (!r.read().isNull())
            ++n;
        CHECK(n == 6);
    }
    // Stopping keeps the file that was there.
    const qint64 size = QFileInfo(file).size();
    CHECK(!Gif::write(file, 12, p.rate, {}, [&](int i) { return i > 6 ? QImage() : renderFrame(s, i + 1, p.size, p.size, true); }, &why));
    CHECK(QFileInfo(file).size() == size);
}

static void video(const QString& dir)
{
    CHECK(Video::fitted({800, 600}, {1280, 720}) == QSize(960, 720) && Video::fitted({801, 599}, {}) == QSize(802, 600)
          && Video::fitted({1920, 1080}, {3840, 2160}) == QSize(3840, 2160));
    if (Video::ffmpegPath().isEmpty()) {
        std::printf("FFmpeg is not here: the video can't be checked\n");
        CHECK(qEnvironmentVariableIsEmpty("ASP_NEEDS_FFMPEG"));
        return;
    }
    const Project p = sample();
    QString why;
    const QString file = dir + "/a.mp4";
    const QSize out = Video::fitted(p.size, {1280, 720});
    auto frame = [&](int i) { return renderFrame(p.scenes[0], i + 1, p.size, out, true); };
    CHECK(Video::writeMp4(file, 12, p.rate, out, 1, frame, &why));
    if (!why.isEmpty())
        std::printf("%s\n", qPrintable(why));
    // FFmpeg reads it back: every frame, and the right colors
    QProcess f;
    f.start(Video::ffmpegPath(), {"-v", "error", "-i", file, "-f", "rawvideo", "-pix_fmt", "rgba", "-"});
    f.waitForFinished(60000);
    const QByteArray raw = f.readAllStandardOutput();
    const qint64 one = qint64(out.width()) * out.height() * 4;
    CHECK(raw.size() == one * 12);
    if (raw.size() == one * 12) {
        const QImage last(reinterpret_cast<const uchar*>(raw.constData()) + one * 11, out.width(), out.height(), QImage::Format_RGBA8888);
        CHECK(alike(last.pixel(480, 300), qRgb(255, 0, 0), 12) && alike(last.pixel(480, 600), qRgb(0, 0, 255), 12) && alike(last.pixel(20, 20), qRgb(255, 255, 255), 12));
    }
    f.start(Video::ffmpegPath(), {"-hide_banner", "-i", file});
    f.waitForFinished(30000);
    const QString said = f.readAllStandardError();
    CHECK(said.contains("Duration: 00:00:01.00") && said.contains("12 fps") && said.contains("bt709") && said.contains("960x720"));
    const qint64 size = QFileInfo(file).size();
    CHECK(!Video::writeMp4(file, 12, p.rate, out, 1, [&](int i) { return i > 3 ? QImage() : frame(i); }, &why) && QFileInfo(file).size() == size);
}

static void mouse(QWidget* w, QEvent::Type t, QPointF at, Qt::MouseButton b = Qt::LeftButton, Qt::KeyboardModifiers m = {})
{
    const Qt::MouseButtons down = t == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MouseButtons(b);
    QMouseEvent e(t, at, w->mapToGlobal(at), t == QEvent::MouseMove ? Qt::NoButton : b, down, m);
    QApplication::sendEvent(w, &e);
}
static void drag(QWidget* w, QPointF from, QPointF to, Qt::KeyboardModifiers m = {})
{
    mouse(w, QEvent::MouseButtonPress, from, Qt::LeftButton, m);
    for (int i = 1; i <= 8; ++i)
        mouse(w, QEvent::MouseMove, from + (to - from) * i / 8, Qt::LeftButton, m);
    mouse(w, QEvent::MouseButtonRelease, to, Qt::LeftButton, m);
}
static void wait(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        QApplication::processEvents();
        QThread::msleep(2);
    }
}

static void window(const QString& dir, const QString& shots)
{
    Theme::set(true);
    MainWindow w(dir + "/WindowRecovery");
    w.setWindowState(Qt::WindowNoState);
    w.resize(1600, 980);
    w.show();
    wait(200);
    auto shoot = [&](const QString& name) {
        if (!shots.isEmpty()) {
            wait(50);
            w.grab().save(shots + "/" + name + ".png");
        }
    };
    shoot("1-empty");
    Document* d = w.document();
    Canvas* c = w.canvas();
    Timeline* t = w.timeline();

    // Import: a layered little scene
    QImage sky(800, 600, QImage::Format_RGB32);
    sky.fill(QColor("#a9dcf0"));
    {
        QPainter p(&sky);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#ffd977"));
        p.drawEllipse(QPoint(670, 105), 46, 46);
        QPainterPath h;
        h.moveTo(0, 470);
        h.quadTo(180, 370, 400, 460);
        h.quadTo(620, 550, 800, 430);
        h.lineTo(800, 600);
        h.lineTo(0, 600);
        p.fillPath(h, QColor("#7cc08a"));
    }
    sky.save(dir + "/Sky.png");
    plane().save(dir + "/Paper plane.png");
    block(4000, 1000, Qt::darkGreen).save(dir + "/Large.jpg");
    QFile bad(dir + "/bad.png");
    CHECK(bad.open(QIODevice::WriteOnly));
    bad.write("not a picture");
    bad.close();
    CHECK(w.importPictures({dir + "/Sky.png", dir + "/Paper plane.png"}) == 2);
    CHECK(d->scene().parts.size() == 2 && d->scene().parts[0].name == "Paper plane" && d->selected() == 0 && d->dirty());
    QTimer::singleShot(100, &w, [] {
        if (auto* m = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            m->accept();
    });
    CHECK(w.importPictures({dir + "/Large.jpg", dir + "/bad.png"}) == 1);
    CHECK(d->scene().parts[0].poses[0].sx == 0.2); // made to fit
    w.command("undo")->trigger();
    CHECK(d->scene().parts.size() == 2);
    d->select(d->scene().parts[0].id);

    // Pose with the mouse, in frames 1, 3, 5...
    auto pose = [&]() -> const Pose& { return d->scene().parts[0].pose(d->frame()); };
    auto at = [&](QPointF p) { return c->view().map(p); };
    drag(c, at({400, 300}), at({150, 400}));
    CHECK(near(pose().pos, {150, 400}, 0.5) && d->scene().parts[0].poses.size() == 1);
    const QPointF path[] = {{250, 340}, {350, 280}, {450, 240}, {550, 230}, {640, 250}};
    for (int i = 0; i < 5; ++i) {
        d->setFrame(3 + 2 * i);
        const QPointF from = at(pose().pos);
        drag(c, from, from + at(path[i]) - at(pose().pos));
        CHECK(near(pose().pos, path[i], 0.5));
    }
    CHECK(d->scene().parts[0].poses.size() == 6);
    CHECK(near(d->scene().parts[0].pose(1).pos, {150, 400}, 0.5)); // the others stay as they were
    // Turn: a quarter around, with the handle
    d->setFrame(7);
    const QPointF mid = c->handle(9), grip = c->handle(8);
    const QPointF arm = grip - mid;
    drag(c, grip, mid + QPointF(-arm.y(), arm.x()));
    CHECK(std::abs(pose().angle - 90) < 0.5 && near(pose().pos, {450, 240}, 1));
    w.command("undo")->trigger();
    CHECK(pose().angle == 0);
    w.command("redo")->trigger();
    CHECK(std::abs(pose().angle - 90) < 0.5);
    w.command("undo")->trigger();
    drag(c, c->handle(8), c->handle(8) + QPointF(-38, 12), Qt::ShiftModifier);
    CHECK(std::abs(pose().angle + 15) < 0.01 || std::abs(pose().angle + 30) < 0.01); // steps of 15
    // Resize from the corner: the opposite one stays, the shape too
    const QPointF opposite = c->handle(0), corner = c->handle(4);
    drag(c, corner, opposite + (corner - opposite) * 1.5);
    CHECK(near(c->handle(0), opposite, 0.5) && std::abs(pose().sx - 1.5) < 0.02 && std::abs(pose().sx - pose().sy) < 1e-9);
    w.command("undo")->trigger();
    const QPointF left = c->handle(7), right = c->handle(3);
    drag(c, right, left + (right - left) * 0.5);
    CHECK(near(c->handle(7), left, 0.5) && std::abs(pose().sx - 0.5) < 0.02 && pose().sy == 1);
    w.command("undo")->trigger();
    // Turning point with its tool
    w.command("tool-pivot")->trigger();
    const QPointF still = c->handle(2);
    drag(c, c->handle(9), c->handle(9) + QPointF(30, 10));
    CHECK(near(c->handle(2), still, 0.1) && !near(d->part()->pivot, {120, 70}, 5));
    w.command("undo")->trigger();
    w.command("tool-pose")->trigger();
    // Esc takes a drag back; a click changes nothing
    const int state = d->stateId();
    mouse(c, QEvent::MouseButtonPress, at(pose().pos));
    mouse(c, QEvent::MouseMove, at(pose().pos) + QPointF(60, 60));
    QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(c, &esc);
    mouse(c, QEvent::MouseButtonRelease, at(pose().pos));
    mouse(c, QEvent::MouseButtonPress, at(pose().pos));
    mouse(c, QEvent::MouseButtonRelease, at(pose().pos));
    CHECK(d->stateId() == state && near(pose().pos, {450, 240}, 1));
    shoot("2-posing");

    // Timeline
    mouse(t, QEvent::MouseButtonPress, t->switchPoint(0, 5));
    mouse(t, QEvent::MouseButtonRelease, t->switchPoint(0, 5));
    shoot("3-open");
    drag(t, t->framePoint(0, 11), t->framePoint(0, 14));
    CHECK(d->scene().parts[0].poses.last().frame == 14 && d->frame() == 14);
    drag(t, t->framePoint(-1, 2), t->framePoint(-1, 9));
    CHECK(d->frame() == 9);
    mouse(t, QEvent::MouseButtonPress, t->switchPoint(1, 2)); // lock the sky
    mouse(t, QEvent::MouseButtonRelease, t->switchPoint(1, 2));
    CHECK(d->scene().parts[1].locked);
    mouse(c, QEvent::MouseButtonPress, at({40, 40}));
    mouse(c, QEvent::MouseButtonRelease, at({40, 40}));
    CHECK(d->selected() == -1); // locked: a click goes through it
    drag(t, QPointF(200, t->framePoint(1, 1).y()), QPointF(200, t->framePoint(0, 1).y() - 8));
    CHECK(d->scene().parts[0].name == "Sky");
    w.command("undo")->trigger();
    CHECK(d->scene().parts[0].name == "Paper plane");
    const int end = t->framePoint(0, 24).x() + t->frameWidth() / 2;
    drag(t, QPointF(end, t->framePoint(0, 1).y()), QPointF(end - 4 * t->frameWidth(), t->framePoint(0, 1).y()));
    CHECK(d->scene().parts[0].last == 20);
    w.command("undo")->trigger();
    drag(t, QPointF(end, 14), QPointF(end + 6 * t->frameWidth(), 14));
    CHECK(d->scene().length == 30 && d->scene().loopStop == 30);
    w.command("undo")->trigger();
    CHECK(d->scene().length == 24);
    d->select(d->scene().parts[0].id);
    d->setFrame(9);
    w.command("pose-remove")->trigger();
    CHECK(d->scene().parts[0].poses.size() == 5);
    w.command("undo")->trigger();
    w.command("pose-prev")->trigger();
    CHECK(d->frame() == 7);

    // Playing: by the clock, and around the loop
    d->setFrame(1);
    w.command("play")->trigger();
    wait(1000);
    const int seen = d->frame();
    CHECK(seen >= 12 && seen <= 14);
    wait(1200);
    CHECK(d->frame() <= 5);
    w.command("play")->trigger();
    const int stopped = d->frame();
    wait(150);
    CHECK(d->frame() == stopped);

    // Save, open again, look the same
    QDir(dir).mkpath("Flight");
    CHECK(w.saveTo(dir + "/Flight/Flight.asplus") && !d->dirty() && d->project().name == "Flight");
    const QImage before = renderFrame(d->scene(), 7, d->project().size, d->project().size, true);
    w.command("undo")->trigger();
    CHECK(d->dirty());
    w.command("redo")->trigger();
    CHECK(!d->dirty());
    w.openFile(dir + "/Flight/Flight.asplus");
    CHECK(d->scene().parts.size() == 2 && renderFrame(d->scene(), 7, d->project().size, d->project().size, true) == before);
    // Autosave while something is unsaved
    w.command("pose-reset")->trigger();
    w.autosaveNow();
    w.waitForAutosave();
    CHECK(QDir(dir + "/WindowRecovery").entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() == 1);
    CHECK(d->dirty());
    w.command("undo")->trigger();
    CHECK(!d->dirty());

    // Everything in light mode, and every dialog
    d->setFrame(7);
    mouse(t, QEvent::MouseButtonPress, t->switchPoint(0, 5));
    mouse(t, QEvent::MouseButtonRelease, t->switchPoint(0, 5));
    w.command("theme")->trigger();
    shoot("4-light");
    w.command("tool-pivot")->trigger();
    shoot("5-pivot");
    w.command("tool-pose")->trigger();
    w.command("theme")->trigger();
    NewDialog n(&w);
    SaveDialog s("My animation", dir, &w);
    ExportDialog e(d->project(), &w);
    SpeedDialog sp({12, 1}, &w);
    AboutDialog a(&w);
    CHECK(n.project().size == QSize(800, 600) && n.project().rate == (Rate{12, 1}));
    CHECK(!e.choice().video && e.choice().size == QSize(800, 600) && e.choice().count == 24);
    int i = 0;
    for (QDialog* g : std::initializer_list<QDialog*>{&n, &s, &e, &sp, &a}) {
        g->show();
        wait(60);
        if (!shots.isEmpty())
            g->grab().save(shots + QString("/dialog-%1.png").arg(++i));
        g->hide();
    }
    // Export the way a person does, with the progress window
    ExportDialog::Choice choice = e.choice();
    CHECK(runExport(d->project(), choice, (shots.isEmpty() ? dir : shots) + "/flight.gif", &w));
    choice.video = true;
    choice.size = {1920, 1440};
    if (!Video::ffmpegPath().isEmpty())
        CHECK(runExport(d->project(), choice, (shots.isEmpty() ? dir : shots) + "/flight.mp4", &w));
    w.command("play")->setChecked(false);
    w.close();
}

static void loading(const QString& shots)
{
    Splash s;
    bool over = false;
    QObject::connect(&s, &Splash::finished, [&] { over = true; });
    s.say("The window");
    s.show();
    QElapsedTimer t;
    t.start();
    wait(1500);
    if (!shots.isEmpty())
        s.grab().save(shots + "/loading.png");
    mouse(&s, QEvent::MouseButtonPress, {50, 50});
    CHECK(!over); // not ready yet: can't be skipped
    s.ready();
    while (!over && t.elapsed() < 6000)
        wait(20);
    CHECK(over && t.elapsed() >= 2900 && t.elapsed() < 3400); // to its end, once
    QImageReader r(":/loading.webp");
    CHECK(r.imageCount() == 30);
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("aspcheck");
    QApplication::setOrganizationName("aspcheck");
    QStandardPaths::setTestModeEnabled(true);
    QSettings().clear();
    QTemporaryDir dir;
    const QString shots = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();
    if (!shots.isEmpty())
        QDir().mkpath(shots);
    model();
    drawing();
    files(dir.path());
    gifs(dir.path());
    video(dir.path());
    window(dir.path(), shots);
    loading(shots);
    std::printf("%d checks passed, %d failed\n", g_good, g_bad);
    return g_bad ? 1 : 0;
}

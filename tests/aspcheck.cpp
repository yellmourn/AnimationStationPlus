// Automatic checks: saving, undo, posing, GIF and video, and the window driven by a pretend mouse.
//   aspcheck [folder for pictures]

#include "Check.h"
#include "Bend.h"
#include "Paint.h"
#include "Psd.h"
#include <QComboBox>
#include <QPointingDevice>
#include <QPushButton>
#include <QDoubleSpinBox>
#include <QTabletEvent>
#include <functional>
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

int g_bad = 0, g_good = 0;
void check(bool ok, const char* what, int line)
{
    ok ? ++g_good : ++g_bad;
    if (!ok) {
        std::printf("FAILED line %d: %s\n", line, what);
        std::fflush(stdout);
    }
}
bool near(QPointF a, QPointF b, double by) { return std::hypot(a.x() - b.x(), a.y() - b.y()) <= by; }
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
    t.replace("\"format\": " + QByteArray::number(ProjectFile::kFormat), "\"format\": 9");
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

void mouse(QWidget* w, QEvent::Type t, QPointF at, Qt::MouseButton b, Qt::KeyboardModifiers m)
{
    const Qt::MouseButtons down = t == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MouseButtons(b);
    QMouseEvent e(t, at, w->mapToGlobal(at), t == QEvent::MouseMove ? Qt::NoButton : b, down, m);
    QApplication::sendEvent(w, &e);
}
void drag(QWidget* w, QPointF from, QPointF to, Qt::KeyboardModifiers m)
{
    mouse(w, QEvent::MouseButtonPress, from, Qt::LeftButton, m);
    for (int i = 1; i <= 8; ++i)
        mouse(w, QEvent::MouseMove, from + (to - from) * i / 8, Qt::LeftButton, m);
    mouse(w, QEvent::MouseButtonRelease, to, Qt::LeftButton, m);
}
void wait(int ms)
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
    auto pose = [&]() -> Pose { return d->scene().parts[0].pose(d->frame()); };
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


// ------------------------------------------------------------------------------------ drawing, characters, bones: without windows

static QImage limb(int w, int h, QColor c) // a rounded bar with an outline, like an arm
{
    QImage i(w, h, QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    QPainter p(&i);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#2b2b33"), 4));
    p.setBrush(c);
    p.drawRoundedRect(QRectF(3, 3, w - 6, h - 6), std::min(w, h) / 2.0 - 3, std::min(w, h) / 2.0 - 3);
    return i;
}
static double solid(const QImage& i) // how much is painted, in pixels
{
    double n = 0;
    for (int y = 0; y < i.height(); ++y)
        for (int x = 0; x < i.width(); ++x)
            n += qAlpha(i.pixel(x, y)) / 255.0;
    return n;
}
static Asp::Pose at(int frame, QPointF pos, double angle = 0, Asp::Pose::Move move = Asp::Pose::Hold)
{
    Asp::Pose p;
    p.frame = frame;
    p.pos = pos;
    p.angle = angle;
    p.move = move;
    return p;
}

static void painting()
{
    using namespace Paint;
    QImage none(1, 1, QImage::Format_ARGB32_Premultiplied);
    none.fill(Qt::transparent);
    const auto empty = Drawing::fromImage("1", none, {}, {50, 50});
    CHECK(empty && empty->empty());
    Brush b;
    b.size = 20;
    b.smooth = 0;
    b.color = Qt::red;
    auto line = [&](const Drawing& on, QPointF from, QPointF to, double p0, double p1) {
        Stroke s(on, b);
        for (int i = 0; i <= 20; ++i)
            s.add(from + (to - from) * i / 20, p0 + (p1 - p0) * i / 20);
        s.finish();
        return s.result("1");
    };
    const auto even = line(*empty, {100, 100}, {300, 100}, 1, 1);
    CHECK(even && !even->empty() && std::abs(even->rect().height() - 20) <= 2 && std::abs(even->rect().width() - 220) <= 2);
    CHECK(std::abs(even->rect().center().y() - 100) <= 1 && even->image.pixelColor(QPoint(200, 100) - even->at) == QColor(Qt::red));
    // Pressure: thin where the pen is light
    const auto thin = line(*empty, {100, 100}, {300, 100}, 0.1, 1);
    auto thick = [](const Drawing& d, int x) {
        int n = 0;
        for (int y = 0; y < d.image.height(); ++y)
            n += qAlpha(d.image.pixel(x - d.at.x(), y)) > 127;
        return n;
    };
    CHECK(thick(*thin, 110) < 8 && thick(*thin, 290) > 16);
    // Half see-through: a stroke over itself doesn't get darker
    b.opacity = 0.5;
    Stroke twice(*empty, b);
    twice.add({100, 100}, 1);
    twice.add({200, 100}, 1);
    twice.add({100, 100}, 1);
    CHECK(std::abs(qAlpha(twice.image().pixel(QPoint(150, 100) - twice.rect().topLeft())) - 128) <= 2);
    b.opacity = 1;
    // Eraser: takes away, never makes the picture larger
    b.kind = Brush::Eraser;
    const auto gap = line(*even, {200, 60}, {200, 140}, 1, 1);
    CHECK(even->rect().contains(gap->rect()) && qAlpha(gap->image.pixel(QPoint(200, 100) - gap->at)) == 0 && qAlpha(gap->image.pixel(QPoint(150, 100) - gap->at)) == 255);
    const auto old = line(*line(*even, {80, 100}, {320, 100}, 1, 1), {80, 95}, {320, 105}, 1, 1);
    CHECK(solid(old->image) < 0.2 * solid(even->image));
    b.kind = Brush::Pencil;
    const auto soft = line(*empty, {100, 100}, {300, 100}, 0.6, 0.6);
    CHECK(solid(soft->image) > 200 && solid(soft->image) < solid(even->image));

    // Fill: an outline with an opening
    QImage ring(200, 200, QImage::Format_ARGB32_Premultiplied);
    ring.fill(Qt::transparent);
    {
        QPainter p(&ring);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Qt::black, 6));
        p.drawEllipse(QPoint(100, 100), 70, 70);
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.fillRect(96, 10, 8, 40, Qt::transparent);
    }
    const auto outline = Drawing::fromImage("1", ring);
    Fill f;
    f.color = Qt::yellow;
    const QRect page(-100, -100, 400, 400);
    const auto out = fill(*outline, {100, 100}, page, f);
    CHECK(out && out->rect() == page); // it runs out
    f.gap = 12;
    const auto in = fill(*outline, {100, 100}, page, f);
    CHECK(in && outline->rect().contains(in->rect()) && in->image.pixelColor(QPoint(100, 100) - in->at) == QColor(Qt::yellow));
    CHECK(in->image.pixelColor(QPoint(100, 140) - in->at) == QColor(Qt::yellow) && in->image.pixelColor(QPoint(30, 100) - in->at).lightness() < 40);
    int pale = 0; // no see-through seam between the line and the color
    for (int x = 34; x < 100; ++x)
        pale += qAlpha(in->image.pixel(QPoint(x, 100) - in->at)) < 250;
    CHECK(pale == 0);
    CHECK(!fill(*in, {100, 100}, page, f)); // already that color

    // Cut: an arm in the middle gets round ends on both sides
    const auto arm = Drawing::fromImage("arm", limb(300, 60, "#e0a080"));
    Cut c;
    CutResult r;
    CHECK(cut(*arm, QPolygonF(QRectF(150, -20, 200, 100)), c, &r) && r.round && !r.closed);
    CHECK(near(r.joint, {150, 30}, 2.5));
    CHECK(r.piece->rect().left() < 126 && r.piece->rect().left() > 115 && r.rest->rect().right() > 174 && r.rest->rect().right() < 185);
    c.overlap = false;
    CHECK(cut(*arm, QPolygonF(QRectF(150, -20, 200, 100)), c, &r) && std::abs(r.piece->rect().left() - 150) <= 1 && std::abs(solid(r.piece->image) + solid(r.rest->image) - solid(arm->image)) < 4);
    // An eye in the middle of a face: the hole closes with the colors around
    QImage face = block(200, 200, QColor("#f0c090"));
    {
        QPainter p(&face);
        p.setBrush(Qt::black);
        p.drawEllipse(QPoint(100, 80), 20, 20);
    }
    c.overlap = true;
    const auto head = Drawing::fromImage("head", face);
    CHECK(cut(*head, QPolygonF(QRectF(70, 50, 60, 60)), c, &r) && r.closed && alike(r.rest->image.pixel(100, 80), qRgb(0xf0, 0xc0, 0x90), 12) && r.piece->rect() == QRect(70, 50, 60, 60));
    CHECK(!cut(*head, QPolygonF(QRectF(-10, -10, 300, 300)), c, &r) && !cut(*head, QPolygonF(QRectF(300, 300, 50, 50)), c, &r));
}

static void rig()
{
    // Tween, order of poses, loops
    Part p = part("Ball", block(20, 20, Qt::red), {0, 0});
    p.poses = {at(1, {0, 0}, 0, Asp::Pose::Even), at(11, {100, 50}, 90, Asp::Pose::EaseBoth), at(21, {0, 50}, 0)};
    CHECK(near(p.pose(6).pos, {50, 25}) && std::abs(p.pose(6).angle - 45) < 1e-9 && near(p.pose(16).pos, {50, 50}) && near(p.pose(30).pos, {0, 50}));
    CHECK(p.pose(12).pos.x() > 95 && !p.hasPose(6));
    Part q = p;
    q.toFrames(1, 21);
    CHECK(q.poses.size() == 21);
    for (int f = 1; f <= 24; ++f)
        CHECK(near(q.pose(f).pos, p.pose(f).pos) && std::abs(q.pose(f).angle - p.pose(f).angle) < 1e-9);
    q = p;
    q.poseForEdit(6).pos = {50, 80}; // a pose on the way: the rest goes on as before
    CHECK(near(q.pose(6).pos, {50, 80}) && near(q.pose(11).pos, {100, 50}) && near(q.pose(1).pos, {0, 0}));
    q = p;
    q.poses = {at(1, {0, 0}), at(9, {80, 0}, 40)};
    CHECK(q.between(5, 0.25) && near(q.pose(5).pos, {20, 0}) && std::abs(q.pose(5).angle - 10) < 1e-9 && near(q.pose(9).pos, {80, 0}));
    CHECK(!q.between(12, 0.5)); // nothing after it
    // Several frames at once: later ones stay
    q.poses = {at(1, {0, 0}), at(5, {10, 0}), at(9, {20, 0})};
    Asp::Pose was = q.pose(5), is = was;
    is.pos += QPointF(0, 7);
    q.changeRange(3, 6, 24, was, is);
    CHECK(near(q.pose(2).pos, {0, 0}) && near(q.pose(3).pos, {0, 7}) && near(q.pose(5).pos, {10, 7}) && near(q.pose(7).pos, {10, 0}) && near(q.pose(9).pos, {20, 0}));
    // Taken along and laid somewhere else
    q.poses = {at(1, {0, 0}), at(3, {10, 0}), at(5, {20, 0})};
    q.lay(q.strip(1, 4), 10, 4, 24);
    CHECK(near(q.pose(10).pos, {0, 0}) && near(q.pose(12).pos, {10, 0}) && near(q.pose(14).pos, {20, 0}) && near(q.pose(9).pos, {20, 0}));
    // Drawings
    q = p;
    q.poses = {at(1, {0, 0})};
    q.drawings.append(Drawing::fromImage("2", block(10, 10, Qt::green)));
    q.drawings.append(Drawing::fromImage("3", block(10, 10, Qt::blue)));
    q.setDrawing(3, 1);
    q.setDrawing(5, 2);
    CHECK(q.drawingIndex(2) == 0 && q.drawingIndex(4) == 1 && q.drawingIndex(20) == 2 && q.usedFrom(4) == 3 && q.usedTo(4, 24) == 4);
    q.loopFrom = 3;
    q.loopTo = 6;
    CHECK(q.drawingIndex(7) == 1 && q.drawingIndex(9) == 2 && q.drawingIndex(11) == 1);
    q.loopTo = 0;
    q.removeDrawing(1);
    CHECK(q.drawings.size() == 2 && q.drawingIndex(3) != q.drawingIndex(5) + 5 && q.drawingIndex(5) == 1);

    // Attaching: nothing jumps, and then it goes along
    Scene s;
    s.id = newId();
    s.length = 24;
    Part body = part("Body", limb(80, 200, "#5aa9e6"), {400, 300}), arm = part("Arm", limb(120, 40, "#e0a080"), {470, 240}), hand = part("Hand", block(30, 30, QColor("#c08060")), {540, 240});
    body.poses[0].angle = 20;
    body.poses[0].sx = 1.5;
    s.parts = {hand, arm, body};
    const QTransform before = s.transform(1, 1), handBefore = s.transform(0, 1);
    s.attach(1, 2, 1, false);
    s.attach(0, 1, 1, false);
    const QPointF corner(12, 9);
    CHECK(near(s.transform(1, 1).map(corner), before.map(corner), 0.01) && near(s.transform(0, 1).map(corner), handBefore.map(corner), 0.01));
    CHECK(!s.canAttach(2, 0) && !s.canAttach(1, 1) && s.canAttach(0, 2) && s.family(2).size() == 3);
    const QPointF was0 = s.transform(0, 1).map(corner);
    s.parts[2].poses[0].pos += QPointF(50, 0);
    CHECK(near(s.transform(0, 1).map(corner), was0 + QPointF(50, 0), 0.01));
    const QPointF now0 = s.transform(0, 1).map(corner);
    s.removePart(1); // the hand holds on to the body
    CHECK(s.parts.size() == 2 && s.parts[0].parent == s.parts[1].id && near(s.transform(0, 1).map(corner), now0, 0.5));
    s.attach(0, -1, 1, true);
    CHECK(s.parts[0].parent.isEmpty() && near(s.transform(0, 1).map(corner), now0, 0.5));

    // In front from a frame on
    s.parts[1].poses = {at(1, {400, 300}), at(5, {400, 300})};
    s.parts[1].poses[1].order = 2;
    CHECK(s.order(s.stand(1)).last() == 0 && s.order(s.stand(5)).last() == 1);
    s.insertFrames(3, 2);
    CHECK(s.length == 26 && s.parts[1].poses[1].frame == 7);
    s.removeFrames(3, 2);
    CHECK(s.length == 24 && s.parts[1].poses[1].frame == 5);

    // Bones: the arm bends at the elbow and keeps its length and its amount of paint
    Part whole = part("Arm", limb(400, 60, "#e0a080"), {0, 0});
    whole.poses[0].pos = whole.pivot;
    whole.bend.kind = Asp::Bend::Bones;
    CHECK(Bending::addPoint(&whole, {30, 30}) == 0 && Bending::addPoint(&whole, {200, 30}, 0) == 1 && Bending::addPoint(&whole, {370, 30}, 1) == 2);
    CHECK(!Bending::isBent(whole.bend, whole.poses[0]));
    whole.poses[0].setBent(2, {90, 0});
    const auto j = Bending::joints(whole.bend, whole.poses[0]);
    CHECK(near(j[1], {200, 30}, 0.5) && near(j[2], {200, 200}, 1));
    const Bending::Mesh m = Bending::mesh(*whole.drawings[0], whole.bend, whole.poses[0]);
    QPoint o;
    const QImage bent = Bending::draw(*whole.drawings[0], m, QTransform(), QRect(-500, -500, 1500, 1500), &o);
    CHECK(std::abs(solid(bent) / solid(whole.drawings[0]->image) - 1) < 0.12);
    CHECK(qAlpha(bent.pixel(QPoint(200, 150) - o)) == 255 && !bent.rect().contains(QPoint(300, 30) - o + QPoint(60, 0)));
    int holes = 0; // no hole anywhere along the bones
    for (double t = 0.05; t < 0.95; t += 0.01)
        for (const QPointF& e : {j[0] + (j[1] - j[0]) * t, j[1] + (j[2] - j[1]) * t})
            holes += qAlpha(bent.pixel(e.toPoint() - o)) < 255;
    CHECK(holes == 0);
    const QPointF on(330, 34);
    CHECK(near(Bending::unmap(whole.bend, whole.poses[0], Bending::map(whole.bend, whole.poses[0], on)), on, 0.5));
    // Grid and pins
    Part flag = part("Flag", block(200, 100, Qt::red), {100, 50});
    flag.bend = Bending::grid(QRectF(0, 0, 200, 100), 3, 3);
    CHECK(flag.bend.points.size() == 9 && near(Bending::map(flag.bend, flag.poses[0], {70, 33}), {70, 33}));
    flag.poses[0].setBent(5, {40, 20});
    CHECK(near(Bending::map(flag.bend, flag.poses[0], {200, 50}), {240, 70}, 0.01) && near(Bending::map(flag.bend, flag.poses[0], {0, 0}), {0, 0}, 0.01));
    flag.bend = {};
    flag.poses[0].bend.clear();
    flag.bend.kind = Asp::Bend::Pins;
    Bending::addPoint(&flag, {10, 50});
    Bending::addPoint(&flag, {190, 50});
    flag.poses[0].setBent(1, {0, 60});
    CHECK(near(Bending::map(flag.bend, flag.poses[0], {190, 50}), {190, 110}, 0.1) && near(Bending::map(flag.bend, flag.poses[0], {10, 50}), {10, 50}, 0.1));
    Bending::removePoint(&flag, 0);
    CHECK(flag.bend.points.size() == 1);

    // A hand pulled: two parts above it give way
    Scene b;
    b.id = newId();
    Part upper = part("Upper arm", limb(120, 30, "#e0a080"), {0, 0}), lower = upper, palm = part("Hand", block(20, 20, Qt::red), {0, 0});
    upper.pivot = {0, 15};
    upper.poses[0].pos = {200, 200};
    lower.id = newId();
    lower.name = "Lower arm";
    lower.pivot = {0, 15};
    lower.poses[0].pos = {320, 200};
    lower.poses[0].angle = 10;
    palm.pivot = {0, 10};
    b.parts = {palm, lower, upper};
    b.parts[0].poses[0].pos = b.transform(1, 1).map(QPointF(120, 15));
    b.attach(1, 2, 1, false);
    b.attach(0, 1, 1, false);
    for (const bool other : {false, true})
        for (const QPointF& target : {QPointF(330, 300), QPointF(150, 330), QPointF(260, 80)}) {
            Stand st = b.stand(1);
            Bending::Reach r;
            r.other = other;
            r.keep = st.to[0];
            const auto changed = Bending::reach(b, &st, 0, {0, 10}, target, r);
            CHECK(changed.size() >= 2 && near(st.to[0].map(QPointF(0, 10)), target, 0.5));
            CHECK(near(st.to[2].map(QPointF(0, 15)), {200, 200}, 0.01)); // the shoulder stays
            const QPointF a = st.to[0].map(QPointF(20, 10)) - st.to[0].map(QPointF(0, 10)), k = r.keep.map(QPointF(20, 10)) - r.keep.map(QPointF(0, 10));
            CHECK(near(a, k, 0.1)); // and the hand keeps its angle
        }
    // Pinned: the body moves, the hand stays
    b.setPin(0, 3, true);
    const QPointF spot = b.transform(0, 3).map(QPointF(0, 10));
    b.parts[2].poseForEdit(5).pos = {215, 170};
    CHECK(near(b.transform(0, 5).map(QPointF(0, 10)), spot, 0.5) && near(b.transform(2, 5).map(QPointF(0, 15)), {215, 170}, 0.01));
    b.setPin(0, 8, false);
    CHECK(near(b.transform(0, 8).map(QPointF(0, 10)), spot, 1)); // it doesn't jump when the pin comes out
}

// A small layered file: two eyes in a group (only one shows), a hidden layer, one with a mask of its own opacity
static QByteArray psd(int depth, bool packed)
{
    QByteArray o;
    auto u8 = [](QByteArray& b, int v) { b.append(char(v)); };
    auto u16 = [&](QByteArray& b, int v) { u8(b, v >> 8); u8(b, v); };
    auto u32 = [&](QByteArray& b, quint32 v) { u16(b, int(v >> 16)); u16(b, int(v & 0xffff)); };
    struct L {
        QByteArray name;
        QRect r;
        QColor c;
        int opacity, section;
        bool visible;
    };
    const QList<L> layers{{"Body", {20, 40, 60, 50}, QColor(200, 60, 40), 255, 0, true}, {"</Layer group>", {}, {}, 255, 3, true}, {"closed", {40, 10, 20, 10}, QColor(10, 20, 30), 255, 0, false},
                          {"open", {38, 8, 24, 14}, QColor(0, 200, 0), 128, 0, true}, {"Eyes", {}, {}, 255, 1, true}, {"Notes", {0, 0, 10, 10}, QColor(0, 0, 255), 255, 0, false}}; // back to front
    o += "8BPS";
    u16(o, 1);
    o += QByteArray(6, 0);
    u16(o, 3);
    u32(o, 100);
    u32(o, 100);
    u16(o, depth);
    u16(o, 3);
    u32(o, 0);
    u32(o, 0);
    QByteArray info, pixels;
    u16(info, int(layers.size()));
    for (const L& l : layers) {
        for (int v : {l.r.top(), l.r.left(), l.r.top() + l.r.height(), l.r.left() + l.r.width()})
            u32(info, l.section ? 0 : quint32(v));
        u16(info, 4);
        const int n = l.section ? 0 : l.r.width() * l.r.height();
        const int values[] = {255, l.c.red(), l.c.green(), l.c.blue()};
        for (int k = 0; k < 4; ++k) {
            QByteArray c;
            u16(c, packed && n ? 1 : 0);
            if (packed && n) {
                for (int y = 0; y < l.r.height(); ++y)
                    u16(c, 2);
                for (int y = 0; y < l.r.height(); ++y) {
                    u8(c, 1 - l.r.width());
                    u8(c, values[k]);
                }
            } else {
                c += QByteArray(n * depth / 8, char(values[k]));
            }
            u16(info, k - 1);
            u32(info, quint32(c.size()));
            pixels += c;
        }
        info += "8BIMnorm";
        u8(info, l.opacity);
        u8(info, 0);
        u8(info, l.visible ? 0 : 2);
        u8(info, 0);
        QByteArray extra;
        u32(extra, 0);
        u32(extra, 0);
        QByteArray name = char(l.name.size()) + l.name;
        while (name.size() % 4)
            name += '\0';
        extra += name;
        if (l.section) {
            extra += "8BIMlsct";
            u32(extra, 4);
            u32(extra, quint32(l.section));
        }
        u32(info, quint32(extra.size()));
        info += extra;
    }
    info += pixels;
    if (info.size() % 2)
        info += '\0';
    QByteArray all;
    u32(all, quint32(info.size()));
    all += info;
    u32(all, 0);
    u32(o, quint32(all.size()));
    o += all;
    u16(o, 0);
    o += QByteArray(100 * 100 * 3 * depth / 8, char(255));
    return o;
}

QByteArray layeredFile() { return psd(8, true); }

static void layered()
{
    for (auto [depth, packed] : {std::pair{8, false}, {8, true}, {16, false}}) {
        Psd::File f;
        QString why;
        const QByteArray data = psd(depth, packed);
        CHECK(Psd::isPsd(data) && Psd::read(data, &f, &why) && f.size == QSize(100, 100));
        QStringList names;
        for (const auto& l : f.layers)
            names << l.name;
        CHECK(names == QStringList({"Notes", "Eyes", "open", "closed", "Body"}));
        if (f.layers.size() != 5)
            continue;
        CHECK(f.layers[1].group && f.layers[2].parent == 1 && f.layers[3].parent == 1 && f.layers[4].parent == -1 && !f.layers[0].visible && !f.layers[3].visible);
        CHECK(f.layers[4].at == QPoint(20, 40) && f.layers[4].image.size() == QSize(60, 50) && alike(f.layers[4].image.pixel(30, 30), qRgb(200, 60, 40), 1));
        CHECK(std::abs(f.layers[2].opacity - 0.5) < 0.01);
        Psd::File cutOff; // damaged files don't do harm
        for (int n : {10, 40, 200, int(data.size()) / 3})
            Psd::read(data.left(n), &cutOff, &why);
        CHECK(!Psd::read(data.left(40), &cutOff, &why) && !why.isEmpty());
    }
}

static void newFormat(const QString& dir)
{
    Project p = sample();
    Scene& s = p.scenes[0];
    Part& a = s.parts[0];
    a.drawings.append(Drawing::fromImage("Second", block(30, 20, Qt::green), {}, {-15, 40}));
    a.poseForEdit(3).drawing = 1;
    a.poseForEdit(3).move = Asp::Pose::EaseOut;
    a.poseForEdit(3).order = -2;
    a.loopFrom = 2;
    a.loopTo = 5;
    a.loopAll = true;
    a.bend.kind = Asp::Bend::Bones;
    a.bend.stiff = 2.2;
    Bending::addPoint(&a, {10, 10});
    Bending::addPoint(&a, {60, 20}, 0);
    a.poseForEdit(5).setBent(1, {33, 0});
    a.poseForEdit(5).pin = Asp::Pose::PinHere;
    s.attach(0, 1, 1, false);
    p.colors = {QColor("#123456"), QColor("#abcdef")};
    Project q;
    QString why;
    QDir().mkpath(dir + "/Bones");
    CHECK(ProjectFile::save(p, dir + "/Bones/Bones.asplus", &why) && ProjectFile::load(dir + "/Bones/Bones.asplus", &q, &why));
    const Part& b = q.scenes[0].parts.value(0);
    CHECK(q.colors == p.colors);
    CHECK(b.drawings.size() == s.parts[0].drawings.size() && b.drawings.last()->at == QPoint(-15, 40));
    CHECK(!b.parent.isEmpty() && b.parent == s.parts[0].parent && near(b.anchor, s.parts[0].anchor));
    CHECK(b.pose(3).order == -2 && b.pose(3).move == Asp::Pose::EaseOut && b.loopFrom == 2 && b.loopTo == 5 && b.loopAll && b.bend.kind == Asp::Bend::Bones && b.bend.parents == s.parts[0].bend.parents && b.bend.stiff == 2.2);
    CHECK(b.pose(5).bent(1).x() == 33 && b.pose(5).pin == Asp::Pose::PinHere);
    for (int f : {1, 4, 6, 12})
        CHECK(renderFrame(q.scenes[0], f, q.size, q.size, true) == renderFrame(s, f, p.size, p.size, true));
}

// ---------------------------------------------------------------------------------------------------- the same with mouse and pen

static void pen(QWidget* w, QEvent::Type t, QPointF at, double pressure)
{
    static const QPointingDevice device("Test pen", 77, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen, QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    QTabletEvent e(t, &device, at, w->mapToGlobal(at), pressure, 0, 0, 0, 0, 0, {}, t == QEvent::TabletMove ? Qt::NoButton : Qt::LeftButton, t == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton);
    QApplication::sendEvent(w, &e);
}
static void click(QWidget* w, QPointF at, Qt::MouseButton b = Qt::LeftButton, Qt::KeyboardModifiers m = {})
{
    mouse(w, QEvent::MouseButtonPress, at, b, m);
    mouse(w, QEvent::MouseButtonRelease, at, b, m);
}

static void studio(const QString& dir, const QString& shots)
{
    Theme::set(true);
    MainWindow w(dir + "/StudioRecovery");
    w.setWindowState(Qt::WindowNoState);
    w.resize(qEnvironmentVariableIsSet("ASP_SMALL") ? QSize(1366, 690) : QSize(1600, 980)); // (Windows makes it smaller on a small screen)
    w.show();
    wait(200);
    auto shoot = [&](const QString& name) {
        wait(80);
        if (!shots.isEmpty())
            w.grab().save(shots + "/" + name + ".png");
    };
    Document* d = w.document();
    Canvas* c = w.canvas();
    Timeline* t = w.timeline();
    auto go = [&](const char* id) { w.command(id)->trigger(); };
    auto at = [&](QPointF p) { return c->view().map(p); };
    auto color = [&](QPointF p) { return renderFrame(d->scene(), d->frame(), d->project().size, d->project().size, true).pixelColor(p.toPoint()); };
    auto stroke = [&](const QPolygonF& l, double p0 = 0.8, double p1 = 0.8) {
        pen(c, QEvent::TabletPress, at(l.first()), p0);
        for (int i = 1; i < l.size(); ++i)
            pen(c, QEvent::TabletMove, at(l[i]), p0 + (p1 - p0) * i / l.size());
        pen(c, QEvent::TabletRelease, at(l.last()), 0);
    };
    auto circle = [](QPointF m, double rx, double ry, double from = 0, double to = 360) {
        QPolygonF l;
        for (int i = 0; i <= 40; ++i) {
            const double a = (from + (to - from) * i / 40) * M_PI / 180;
            l << m + QPointF(rx * std::cos(a), ry * std::sin(a));
        }
        return l;
    };

    { // no key does two things
        QSet<QString> keys;
        for (QAction* a : w.findChildren<QAction*>())
            for (const QKeySequence& k : a->shortcuts()) {
                CHECK(!keys.contains(k.toString()));
                keys.insert(k.toString());
            }
    }
    // 1. A face drawn with the tablet, whose eyes keep blinking
    go("tool-brush");
    c->settings.brush[0].size = 10;
    std::printf("window %d x %d, picture area %d x %d, zoom %.2f, smallest %d x %d\n", w.width(), w.height(), c->width(), c->height(), c->zoom(), w.minimumSizeHint().width(), w.minimumSizeHint().height());
    CHECK(w.minimumSizeHint().height() <= 690 && w.minimumSizeHint().width() <= 1200); // fits on a small laptop (1366 x 768) above the task bar
    if (qEnvironmentVariableIsSet("ASP_SMALL")) // = the zoom to try it with
        c->setZoom(qEnvironmentVariable("ASP_SMALL").toDouble());
    stroke(circle({400, 300}, 150, 170));
    CHECK(d->scene().parts.size() == 1 && d->part() && d->part()->name == "Drawing 1" && !d->part()->drawings[0]->empty());
    CHECK(color({250, 300}).lightness() < 110 && color({400, 300}) == QColor(Qt::white));
    go("undo");
    CHECK(d->scene().parts.isEmpty());
    go("redo");
    d->select(d->scene().parts[0].id);
    CHECK(near(QRectF(d->part()->drawings[0]->rect()).center(), d->part()->pivot, 1)); // its turning point is in its middle
    stroke(circle({400, 340}, 70, 50, 20, 160), 0.1, 1); // the mouth, thin to thick
    c->settings.color = QColor("#f6d3b3");
    go("tool-fill");
    click(c, at({400, 250}));
    CHECK(color({400, 250}) == QColor("#f6d3b3") && color({100, 100}) == QColor(Qt::white));
    go("new-part");
    CHECK(d->scene().parts.size() == 2 && c->tool() == Canvas::Fill && d->part()->drawings[0]->empty());
    go("tool-brush");
    c->settings.color = QColor("#20262b");
    c->settings.brush[0].size = 14;
    for (double x : {340.0, 460.0})
        stroke(circle({x, 250}, 12, 20));
    shoot("6-face");
    d->setFrame(4);
    go("drawing-new");
    CHECK(d->part()->drawings.size() == 2 && d->part()->drawingIndex(3) == 0 && d->part()->drawingIndex(4) == 1);
    for (double x : {340.0, 460.0})
        stroke({{x - 20, 255}, {x, 259}, {x + 20, 255}});
    d->setFrame(5);
    go("drawing-prev");
    CHECK(d->part()->drawingIndex(5) == 0 && d->part()->drawingIndex(4) == 1);
    {
        Project p = d->project();
        p.scenes[0].parts[0].loopFrom = 1;
        p.scenes[0].parts[0].loopTo = 6;
        d->apply(p, "Repeat");
    }
    d->setFrame(10); // = frame 4
    CHECK(d->part()->drawingIndex(10) == 1);
    const QColor shut = color({340, 238});
    d->setFrame(11);
    CHECK(shut == QColor("#f6d3b3") && color({340, 230}).lightness() < 80);
    for (QDockWidget* k : w.findChildren<QDockWidget*>())
        if (k->windowTitle() == "Drawings")
            k->raise();
    shoot("7-blink");

    // 2. A ball frame by frame: every frame its own drawing, with shift and trace
    go("new-part");
    c->settings.eachFrame = true;
    c->settings.color = QColor("#e5484d");
    c->settings.brush[0].size = 40;
    const QPointF hop[] = {{60, 100}, {90, 300}, {120, 520}, {150, 320}};
    for (int i = 0; i < 4; ++i) {
        d->setFrame(1 + i);
        stroke({hop[i], hop[i] + QPointF(1, 1)});
    }
    CHECK(d->part()->drawings.size() == 4 && color(hop[3]) == QColor("#e5484d") && color(hop[2]) == QColor(Qt::white));
    d->setFrame(2);
    CHECK(color(hop[1]) == QColor("#e5484d"));
    go("tool-trace");
    const auto kept = d->stateId();
    drag(c, at(hop[0]), at({200, 100}));
    CHECK(c->traced() && d->stateId() == kept);
    shoot("8-trace");
    c->putTracedBack();
    CHECK(!c->traced());
    c->settings.eachFrame = false;
    // Eraser and eyedropper with the mouse
    go("tool-pick");
    click(c, at({400, 200}));
    CHECK(c->settings.color == QColor("#f6d3b3"));
    go("tool-eraser");
    drag(c, at(hop[1] - QPointF(40, 0)), at(hop[1] + QPointF(40, 0)));
    CHECK(color(hop[1]) == QColor(Qt::white));
    go("undo");
    CHECK(color(hop[1]) == QColor("#e5484d"));
    QDir().mkpath(dir + "/Face");
    CHECK(w.saveTo(dir + "/Face/Face.asplus"));
    shoot("9-eraser");

    // 3. A waving character from a layered file
    d->reset(Project::blank({800, 600}, {12, 1}, 24), {}, true);
    {
        QFile f(dir + "/Puppet.psd");
        CHECK(f.open(QIODevice::WriteOnly) && f.write(psd(8, true)) > 0);
    }
    CHECK(w.importLayers(dir + "/Puppet.psd", false) == 3);
    CHECK(d->scene().parts[0].name == "Notes" && d->scene().parts[0].hidden && d->scene().parts[1].name == "Eyes" && d->scene().parts[1].drawings.size() == 2 && d->scene().parts[2].name == "Body");
    d->setFrame(1);
    CHECK(alike(color({400, 400}).rgb(), qRgb(200, 60, 40), 2)); // the picture is 6 times as large now
    {
        Psd::File f;
        QString why;
        Psd::read(psd(8, true), &f, &why);
        LayersDialog l(f, "Puppet", &w);
        CHECK(l.parts(d->project()).size() == 3);
        l.setGroup(1, LayersDialog::Separate);
        CHECK(l.parts(d->project()).size() == 4);
        l.setGroup(1, LayersDialog::OnePicture);
        CHECK(l.parts(d->project()).size() == 3 && l.parts(d->project())[1].drawings.size() == 1);
        l.setGroup(1, LayersDialog::Drawings);
        l.show();
        wait(60);
        if (!shots.isEmpty())
            l.grab().save(shots + "/dialog-layers.png");
    }

    // A figure in one picture: the arm is cut off, attached, and waves
    QImage figure(500, 600, QImage::Format_ARGB32_Premultiplied);
    figure.fill(Qt::transparent);
    {
        QPainter p(&figure);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#2b2b33"), 5));
        p.setBrush(QColor("#5aa9e6"));
        p.drawRoundedRect(150, 220, 130, 230, 45, 45);
        p.setBrush(QColor("#f6d3b3"));
        p.drawEllipse(QPoint(215, 140), 75, 80);
        QPainterPath arm;
        arm.addRoundedRect(230, 250, 250, 50, 25, 25);
        p.drawPath(arm);
        p.setBrush(QColor("#3d4a5c"));
        p.drawRoundedRect(160, 430, 45, 150, 20, 20);
        p.drawRoundedRect(225, 430, 45, 150, 20, 20);
    }
    figure.save(dir + "/Figure.png");
    d->reset(Project::blank({800, 600}, {12, 1}, 24), {}, true);
    CHECK(w.importPictures({dir + "/Figure.png"}) == 1);
    const QTransform place = d->scene().transform(0, 1);
    auto fig = [&](double x, double y) { return at(place.map(QPointF(x, y))); };
    const QImage whole = renderFrame(d->scene(), 1, {800, 600}, {800, 600}, true);
    go("tool-cut");
    for (const QPointF& p : {QPointF(300, 230), QPointF(498, 230), QPointF(498, 320), QPointF(300, 320)})
        click(c, fig(p.x(), p.y()));
    shoot("10-cut");
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(c, &enter);
    CHECK(d->scene().parts.size() == 2 && d->part()->name == "Piece 1" && d->scene().parentOf(d->selected()) == 1);
    CHECK(near(d->scene().transform(0, 1).map(d->part()->pivot), place.map(QPointF(300, 275)), 4));
    { // it looks as before
        const QImage now = renderFrame(d->scene(), 1, {800, 600}, {800, 600}, true);
        int other = 0;
        for (int y = 0; y < 600; y += 3)
            for (int x = 0; x < 800; x += 3)
                other += !alike(now.pixel(x, y), whole.pixel(x, y), 40);
        CHECK(other < 12);
    }
    go("tool-pose");
    d->setFrame(6);
    drag(c, fig(440, 275), fig(400, 170)); // attached: it turns
    CHECK(near(d->part()->pose(6).pos, d->part()->pose(1).pos) && d->part()->pose(6).angle < -30 && d->part()->poses.size() == 2);
    // Wave: copy the pose of frame 1 to 11, and move evenly
    d->setFrame(1);
    go("copy");
    d->setFrame(11);
    go("paste");
    CHECK(d->part()->poses.size() == 3 && std::abs(d->part()->pose(11).angle - d->part()->pose(1).angle) < 1e-9);
    d->setRange(1, 11);
    auto* way = [&]() -> QComboBox* {
        for (QComboBox* b : w.findChildren<QComboBox*>())
            if (b->accessibleName() == "To the next pose")
                return b;
        return nullptr;
    }();
    CHECK(way);
    way->setCurrentIndex(4);
    emit way->activated(4);
    CHECK(d->part()->poses[0].move == Asp::Pose::EaseBoth && d->part()->pose(3).angle < -5 && d->part()->pose(3).angle > d->part()->pose(6).angle);
    // One change in all chosen frames
    const double wasAngle = d->part()->pose(6).angle, wasY = d->part()->pose(9).pos.y();
    d->setFrame(3);
    for (QDoubleSpinBox* b : w.findChildren<QDoubleSpinBox*>())
        if (b->accessibleName() == "Slant")
            b->setValue(10);
    CHECK(std::abs(d->part()->pose(6).slant - 10) < 0.01 && std::abs(d->part()->pose(1).slant - 10) < 0.01 && std::abs(d->part()->pose(6).angle - wasAngle) < 0.01 && std::abs(d->part()->pose(9).pos.y() - wasY) < 0.01 && std::abs(d->part()->pose(12).slant) < 0.01);
    go("undo");
    shoot("11-wave");
    go("to-frames");
    CHECK(d->part()->poses.size() == 11);
    d->setRange(0, 0);
    // Choosing with the mouse; attaching by dropping onto a part
    mouse(t, QEvent::MouseButtonPress, t->framePoint(0, 3), Qt::LeftButton, Qt::ShiftModifier);
    mouse(t, QEvent::MouseMove, t->framePoint(0, 8), Qt::LeftButton, Qt::ShiftModifier);
    mouse(t, QEvent::MouseButtonRelease, t->framePoint(0, 8), Qt::LeftButton, Qt::ShiftModifier);
    CHECK(d->rangeFrom() == 3 && d->rangeTo() == 8);
    go("choose-none");
    go("detach");
    CHECK(d->part()->parent.isEmpty());
    drag(t, QPointF(200, t->framePoint(0, 1).y()), QPointF(200, t->framePoint(1, 1).y()));
    CHECK(d->scene().parentOf(d->scene().parts[0].parent.isEmpty() ? 1 : 0) >= 0);
    const int parts = int(d->scene().parts.size());
    d->select(d->scene().parts[1].id);
    go("duplicate");
    CHECK(d->scene().parts.size() == parts * 2 && d->scene().family(d->selected()).size() == 2);
    go("undo");
    d->select(d->scene().parts[1].id);
    go("delete");
    CHECK(d->scene().parts.size() == 1 && d->scene().parts[0].parent.isEmpty());

    // 4. An uncut arm that bends at the elbow
    d->reset(Project::blank({800, 600}, {12, 1}, 24), {}, true);
    limb(500, 80, "#f6d3b3").save(dir + "/Arm.png");
    CHECK(w.importPictures({dir + "/Arm.png"}) == 1);
    const QTransform lies = d->scene().transform(0, 1);
    auto arm = [&](double x, double y) { return at(lies.map(QPointF(x, y))); };
    go("tool-bend");
    shoot("12-bend");
    auto press = [&](const QString& text) {
        for (QPushButton* b : w.findChildren<QPushButton*>())
            if (b->text().startsWith(text)) {
                b->click();
                return true;
            }
        return false;
    };
    CHECK(press("Bones") && d->part()->bend.kind == Asp::Bend::Bones && c->settings.setUp);
    for (double x : {40.0, 250.0, 460.0})
        click(c, arm(x, 40));
    CHECK(d->part()->bend.points.size() == 3 && d->part()->bend.parents == QList<int>({-1, 0, 1}) && near(d->part()->bend.points[1], {250, 40}, 1));
    shoot("13-joints");
    c->settings.setUp = false;
    d->setFrame(5);
    drag(c, c->jointAt(2), arm(250, -170));
    CHECK(std::abs(d->part()->pose(5).bent(2).x() + 90) < 2 && d->part()->pose(1).bend.isEmpty() && near(c->jointAt(2), arm(250, -170), 3));
    CHECK(alike(color(lies.map(QPointF(250, -60))).rgb(), qRgb(0xf6, 0xd3, 0xb3), 3));
    // The hand is pulled and the arm follows
    go("tool-reach");
    d->setFrame(9);
    drag(c, c->jointAt(2), arm(330, 200));
    CHECK(near(c->jointAt(2), arm(330, 200), 2) && near(c->jointAt(0), arm(40, 40), 1) && !near(c->jointAt(1), arm(250, 40), 10));
    shoot("14-pull");
    // Pinned: the body goes, the hand stays
    go("pin");
    const QPointF hand = c->jointAt(2);
    go("tool-pose");
    d->setFrame(12);
    const QPointF shoulder = c->jointAt(0);
    const QPointF step = QPointF(-40, -30) * c->zoom(); // (as far as the arm reaches, whatever the size of the window)
    drag(c, c->jointAt(1), c->jointAt(1) + step);
    CHECK(near(c->jointAt(2), hand, 1.5) && near(c->jointAt(0), shoulder + step, 2));
    QDir().mkpath(dir + "/Arm");
    const QImage pinned = renderFrame(d->scene(), 12, {800, 600}, {800, 600}, true);
    CHECK(w.saveTo(dir + "/Arm/Arm.asplus"));
    w.openFile(dir + "/Arm/Arm.asplus");
    CHECK(renderFrame(d->scene(), 12, {800, 600}, {800, 600}, true) == pinned);
    // Grid and pins
    d->select(d->scene().parts[0].id);
    d->setFrame(1);
    go("tool-bend");
    CHECK(press("Stop Bending") && d->part()->bend.kind == Asp::Bend::None && press("Grid") && d->part()->bend.points.size() == 9);
    drag(c, c->jointAt(4), c->jointAt(4) + QPointF(0, 60));
    CHECK(near(c->jointAt(4), arm(250, 40) + QPointF(0, 60), 2));
    w.command("theme")->trigger();
    shoot("15-grid-light");
    CHECK(press("Stop Bending") && press("Pins"));
    click(c, arm(60, 40));
    click(c, arm(440, 40));
    CHECK(d->part()->bend.points.size() == 2);
    drag(c, c->jointAt(1), c->jointAt(1) + QPointF(-20, -80));
    CHECK(near(c->jointAt(0), arm(60, 40), 1.5) && near(c->jointAt(1), arm(440, 40) + QPointF(-20, -80), 2));
    click(c, c->jointAt(0), Qt::RightButton);
    CHECK(d->part()->bend.points.size() == 1);
    // The pages of the options that weren't seen yet
    int n = 16;
    for (const char* id : {"tool-pencil", "tool-fill", "tool-cut", "tool-reach"}) {
        go(id);
        shoot(QString::number(n++) + "-" + QString(id).mid(5));
    }
    for (QDockWidget* k : w.findChildren<QDockWidget*>())
        if (k->windowTitle() == "Color")
            k->raise();
    shoot("20-color");
    w.command("theme")->trigger();
    CHECK(w.saveTo(dir + "/Arm/Arm.asplus"));
    w.close();
}

// Only when asked for (ASP_ONLY=speed): how long things take in a large animation
static void speed(const QString& dir)
{
    MainWindow w(dir + "/SpeedRecovery");
    w.resize(1600, 980);
    w.show();
    wait(200);
    Document* d = w.document();
    Canvas* c = w.canvas();
    d->reset(Project::blank({1920, 1080}, {24, 1}, 48), {}, true);
    QElapsedTimer t;
    auto took = [&](const char* what, int n = 1) { std::printf("%-34s %7.1f ms\n", what, t.nsecsElapsed() / 1e6 / n); };
    w.command("tool-brush")->trigger();
    auto stroke = [&](const char* name) {
        c->settings.brush[0].size = 30;
        t.start();
        pen(c, QEvent::TabletPress, c->view().map(QPointF(100, 100)), 0.5);
        QApplication::processEvents();
        took((QByteArray(name) + ": pen down").constData());
        t.start();
        for (int i = 1; i <= 100; ++i) {
            pen(c, QEvent::TabletMove, c->view().map(QPointF(100 + 17 * i, 500 + 380 * std::sin(i / 7.0))), 0.5);
            QApplication::processEvents();
        }
        took((QByteArray(name) + ": each move").constData(), 100);
        t.start();
        pen(c, QEvent::TabletRelease, c->view().map(QPointF(1800, 800)), 0);
        QApplication::processEvents();
        took((QByteArray(name) + ": pen up").constData());
    };
    stroke("first stroke");
    stroke("second stroke");
    w.command("tool-fill")->trigger();
    t.start();
    click(c, c->view().map(QPointF(20, 20)));
    took("fill");
    Project p = d->project();
    Part& a = p.scenes[0].parts[0];
    const QRectF box = a.drawings[0]->rect();
    for (const auto kind : {Asp::Bend::Bones, Asp::Bend::Pins, Asp::Bend::Grid}) {
        a.bend = kind == Asp::Bend::Grid ? Bending::grid(box, 4, 4) : Asp::Bend{};
        a.bend.kind = kind;
        if (kind != Asp::Bend::Grid)
            for (int i = 0; i < 6; ++i)
                Bending::addPoint(&a, box.topLeft() + QPointF(box.width() * (i + 0.5) / 6, box.height() / 2), i - 1);
        a.poses[0].bend.clear();
        a.poses[0].setBent(2, {30, 10});
        t.start();
        for (int i = 0; i < 5; ++i)
            renderFrame(p.scenes[0], 1, {1920, 1080}, {960, 540}, true);
        took(kind == Asp::Bend::Bones ? "bones, whole picture" : kind == Asp::Bend::Pins ? "pins, whole picture" : "grid, whole picture", 5);
    }
    w.command("undo")->trigger();
    d->reset(d->project(), {}, true);
    w.close();
}

static void loading(const QString& shots)
{
    Splash s;
    bool over = false;
    QObject::connect(&s, &Splash::finished, [&] { over = true; });
    s.show();
    QElapsedTimer t;
    t.start();
    wait(1500);
    if (!shots.isEmpty())
        s.grab().save(shots + "/loading.png");
    mouse(&s, QEvent::MouseButtonPress, {50, 50});
    CHECK(s.size() == QSize(376, 376)); // only the animation, nothing below it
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
    // One part alone: ASP_ONLY=studio
    const QStringList only = qEnvironmentVariable("ASP_ONLY").split(',', Qt::SkipEmptyParts);
    auto run = [&](const char* name, const std::function<void()>& f) {
        if (only.isEmpty() || only.contains(name))
            f();
    };
    run("model", model);
    run("drawing", drawing);
    run("painting", painting);
    run("rig", rig);
    run("layered", layered);
    run("sound", [&] { sound(dir.path(), shots); });
    run("skeleton", [&] { skeleton(dir.path(), shots); });
    run("character", [&] { character(dir.path(), shots); });
    run("creator", [&] { creator(dir.path(), shots); });
    run("files", [&] { files(dir.path()); newFormat(dir.path()); });
    run("gifs", [&] { gifs(dir.path()); });
    run("video", [&] { video(dir.path()); });
    run("window", [&] { window(dir.path(), shots); });
    run("cartoon", [&] { cartoon(dir.path(), shots); });
    run("scene", [&] { scene(dir.path(), shots); });
    run("studio", [&] { studio(dir.path(), shots); });
    run("lessons", [&] { lessons(shots); });
    if (only.contains("speed"))
        speed(dir.path());
    run("home", [&] { home(dir.path(), shots); });
    run("loading", [&] { loading(shots); });
    std::printf("%d checks passed, %d failed\n", g_good, g_bad);
    return g_bad ? 1 : 0;
}

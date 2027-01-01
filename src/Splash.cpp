#include "Splash.h"

#include <QGuiApplication>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QThread>

#include <algorithm>

namespace {
constexpr int kFrames = 30, kEach = 100; // 3 seconds
constexpr int kSide = 376;
} // namespace

Splash::Splash() : QWidget(nullptr, Qt::SplashScreen | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowTitle("AnimationStationPlus");
    resize(kSide, kSide + 74);
    if (QScreen* s = QGuiApplication::primaryScreen())
        move(s->availableGeometry().center() - rect().center());
    m_frames.resize(kFrames);
    const int side = int(kSide * devicePixelRatioF());
    auto fit = [side](const QImage& i) { return i.width() > side ? i.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied) : i.convertToFormat(QImage::Format_ARGB32_Premultiplied); };
    QImage first = QImageReader(":/loading.webp").read(); // there at once; not the icon, which has a plus the animation hasn't
    if (first.isNull())
        first = QImage(":/app.png");
    m_frames[0] = fit(first);
    m_have = 1;
    QImage* out = m_frames.data();
    m_reader = QThread::create([this, out, fit] {
        QImageReader r(":/loading.webp");
        for (int i = 0; i < kFrames && !m_stop; ++i) {
            const QImage img = r.read();
            if (img.isNull())
                break;
            if (i > 0) { // (the first place is being shown already)
                out[i] = fit(img);
                m_have = i + 1;
            }
        }
    });
    m_reader->start();
    connect(&m_timer, &QTimer::timeout, this, &Splash::tick);
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.start(20);
    m_clock.start();
}

Splash::~Splash()
{
    m_stop = true;
    m_reader->wait();
    delete m_reader;
}

void Splash::say(const QString& what)
{
    m_what = what;
    update();
}

void Splash::ready()
{
    m_ready = true;
    say("Ready");
}

void Splash::tick()
{
    int at = int(m_clock.elapsed() / kEach);
    if (at >= kFrames) {
        if (m_ready)
            return end();
        m_clock.restart();
        at = 0;
    }
    at = std::min(at, m_have.load() - 1);
    if (at != m_at) {
        m_at = at;
        update();
    }
}

void Splash::end()
{
    if (m_ended)
        return;
    m_ended = true;
    m_timer.stop();
    emit finished();
}

void Splash::mousePressEvent(QMouseEvent*)
{
    if (m_ready)
        end();
}
void Splash::keyPressEvent(QKeyEvent*)
{
    if (m_ready)
        end();
}

void Splash::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.drawImage(QRectF(0, 0, kSide, kSide), m_frames[m_at]);
    // The words on a plate of their own, readable on any desktop
    const QRectF plate(kSide / 2.0 - 140, kSide + 10, 280, 58);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(26, 34, 46, 235));
    p.drawRoundedRect(plate, 10, 10);
    QFont f = font();
    f.setPixelSize(18);
    f.setBold(true);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(plate.adjusted(0, 7, 0, -28), Qt::AlignCenter, "AnimationStationPlus");
    f.setPixelSize(12);
    f.setBold(false);
    p.setFont(f);
    p.setPen(QColor(0xb8, 0xd4, 0xe2));
    p.drawText(plate.adjusted(0, 32, 0, -7), Qt::AlignCenter, m_what);
}

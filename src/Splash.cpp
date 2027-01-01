#include "Splash.h"

#include <QGuiApplication>
#include <QImageReader>
#include <QPainter>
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
    resize(kSide, kSide);
    if (QScreen* s = QGuiApplication::primaryScreen())
        move(s->availableGeometry().center() - rect().center());
    m_frames.resize(kFrames);
    const int side = int(kSide * devicePixelRatioF());
    auto fit = [side](const QImage& i) { return i.width() > side ? i.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied) : i.convertToFormat(QImage::Format_ARGB32_Premultiplied); };
    QImage first(":/app.png"); // there at once, until the first moving picture is ready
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

void Splash::ready() { m_ready = true; }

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
}

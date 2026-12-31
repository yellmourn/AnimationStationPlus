#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QTimer>
#include <QWidget>

#include <atomic>

class QThread;

// The loading animation: the icon floating on the desktop, with the program's name and what is being loaded.
// Plays to its end once; starts over when loading takes longer. After ready() a click or a key skips the rest.
class Splash : public QWidget
{
    Q_OBJECT
public:
    Splash();
    ~Splash() override;
    void say(const QString& what);
    void ready();

signals:
    void finished();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    void tick();
    void end();
    QList<QImage> m_frames; // filled by the thread, up to m_have
    std::atomic<int> m_have{0};
    std::atomic<bool> m_stop{false};
    QThread* m_reader = nullptr;
    QTimer m_timer;
    QElapsedTimer m_clock;
    int m_at = 0;
    bool m_ready = false, m_ended = false;
    QString m_what;
};

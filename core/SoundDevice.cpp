// The sound card and the microphone, through the part of Windows that every version since Windows 95 has (winmm).

#include "Sound.h"

#include <QElapsedTimer>
#include <QStringList>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace Asp {

#ifdef Q_OS_WIN
namespace {
WAVEFORMATEX format(int channels)
{
    WAVEFORMATEX f = {};
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = WORD(channels);
    f.nSamplesPerSec = kSoundRate;
    f.wBitsPerSample = 16;
    f.nBlockAlign = WORD(2 * channels);
    f.nAvgBytesPerSec = DWORD(kSoundRate) * f.nBlockAlign;
    return f;
}
} // namespace

struct SoundOut::Inner {
    static constexpr int kPieces = 6, kLength = 1600; // 33 ms each
    HWAVEOUT out = nullptr;
    HANDLE ready = nullptr;
    std::thread work;
    std::atomic<bool> stop{false}, over{false};
    std::function<int(float*, int)> fill;
    std::vector<qint16> room[kPieces];
    WAVEHDR head[kPieces] = {};

    void run()
    {
        std::vector<float> f(kLength * 2);
        bool end = false;
        while (!stop) {
            bool waiting = false;
            for (int i = 0; i < kPieces && !stop; ++i) {
                WAVEHDR& h = head[i];
                if (h.dwFlags & WHDR_INQUEUE) {
                    waiting = true;
                    continue;
                }
                if (end)
                    continue;
                const int n = fill(f.data(), kLength);
                end = n < kLength;
                if (n <= 0)
                    continue;
                for (int k = 0; k < n * 2; ++k)
                    room[i][k] = qint16(std::lround(std::clamp(f[k], -1.f, 1.f) * 32767));
                h.dwBufferLength = DWORD(n * 4);
                waveOutWrite(out, &h, sizeof h);
                waiting = true;
            }
            if (end && !waiting) {
                over = true;
                return;
            }
            WaitForSingleObject(ready, 100);
        }
    }
};
#else
struct SoundOut::Inner {
    QElapsedTimer clock;
    std::function<int(float*, int)> fill;
};
#endif

SoundOut::SoundOut() = default;
SoundOut::~SoundOut() { stop(); }
bool SoundOut::running() const { return bool(d); }

bool SoundOut::start(std::function<int(float*, int)> fill)
{
    stop();
#ifdef Q_OS_WIN
    auto n = std::make_unique<Inner>();
    n->fill = std::move(fill);
    n->ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    const WAVEFORMATEX f = format(2);
    if (waveOutOpen(&n->out, WAVE_MAPPER, &f, DWORD_PTR(n->ready), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        CloseHandle(n->ready);
        return false; // no speaker
    }
    for (int i = 0; i < Inner::kPieces; ++i) {
        n->room[i].resize(Inner::kLength * 2);
        n->head[i].lpData = reinterpret_cast<LPSTR>(n->room[i].data());
        n->head[i].dwBufferLength = Inner::kLength * 4;
        waveOutPrepareHeader(n->out, &n->head[i], sizeof(WAVEHDR));
    }
    d = std::move(n);
    d->work = std::thread([p = d.get()] { p->run(); });
    return true;
#else
    Q_UNUSED(fill);
    return false; // (the picture runs by the clock)
#endif
}

void SoundOut::stop()
{
    if (!d)
        return;
#ifdef Q_OS_WIN
    d->stop = true;
    SetEvent(d->ready);
    d->work.join();
    waveOutReset(d->out);
    for (WAVEHDR& h : d->head)
        waveOutUnprepareHeader(d->out, &h, sizeof h);
    waveOutClose(d->out);
    CloseHandle(d->ready);
#endif
    d.reset();
}

double SoundOut::heard() const
{
#ifdef Q_OS_WIN
    if (d) {
        MMTIME t = {};
        t.wType = TIME_SAMPLES;
        if (waveOutGetPosition(d->out, &t, sizeof t) == MMSYSERR_NOERROR)
            return t.wType == TIME_SAMPLES ? double(t.u.sample) / kSoundRate : t.wType == TIME_BYTES ? double(t.u.cb) / (kSoundRate * 4) : -1;
    }
#endif
    return -1;
}

bool SoundOut::finished() const
{
#ifdef Q_OS_WIN
    return !d || d->over;
#else
    return true;
#endif
}

struct SoundIn::Inner {
    std::mutex lock;
    std::vector<qint16> got;
    std::atomic<int> loud{0};
#ifdef Q_OS_WIN
    static constexpr int kPieces = 8, kLength = 2400; // 50 ms each
    HWAVEIN in = nullptr;
    HANDLE ready = nullptr;
    std::thread work;
    std::atomic<bool> stop{false};
    std::vector<qint16> room[kPieces];
    WAVEHDR head[kPieces] = {};

    void collect(WAVEHDR& h)
    {
        const auto* s = reinterpret_cast<const qint16*>(h.lpData);
        const int n = int(h.dwBytesRecorded / 2);
        int top = 0;
        for (int i = 0; i < n; ++i)
            top = std::max(top, std::abs(int(s[i])));
        loud = top;
        std::lock_guard<std::mutex> l(lock);
        got.insert(got.end(), s, s + n);
    }
    void run()
    {
        int next = 0; // (they come back in order)
        while (!stop) {
            WaitForSingleObject(ready, 100);
            while (!stop && (head[next].dwFlags & WHDR_DONE)) {
                collect(head[next]);
                waveInAddBuffer(in, &head[next], sizeof(WAVEHDR));
                next = (next + 1) % kPieces;
            }
        }
        waveInReset(in); // hands back what is half full
        for (int i = 0; i < kPieces; ++i)
            if (WAVEHDR& h = head[(next + i) % kPieces]; (h.dwFlags & WHDR_DONE) && h.dwBytesRecorded)
                collect(h);
    }
#endif
};

SoundIn::SoundIn() = default;
SoundIn::~SoundIn() { stop(); }

QStringList SoundIn::devices()
{
    QStringList out;
#ifdef Q_OS_WIN
    for (UINT i = 0; i < waveInGetNumDevs(); ++i) {
        WAVEINCAPSW c = {};
        if (waveInGetDevCapsW(i, &c, sizeof c) == MMSYSERR_NOERROR)
            out << QString::fromWCharArray(c.szPname);
    }
#endif
    return out;
}

bool SoundIn::start(int device, QString* error)
{
    stop();
#ifdef Q_OS_WIN
    auto n = std::make_unique<Inner>();
    n->ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    const WAVEFORMATEX f = format(1);
    if (waveInOpen(&n->in, device < 0 ? WAVE_MAPPER : UINT(device), &f, DWORD_PTR(n->ready), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        CloseHandle(n->ready);
        if (error)
            *error = "The microphone can't be used. Is it plugged in? In the Windows settings, look under Privacy, Microphone: desktop apps need to be allowed to use it.";
        return false;
    }
    for (int i = 0; i < Inner::kPieces; ++i) {
        n->room[i].resize(Inner::kLength);
        n->head[i].lpData = reinterpret_cast<LPSTR>(n->room[i].data());
        n->head[i].dwBufferLength = Inner::kLength * 2;
        waveInPrepareHeader(n->in, &n->head[i], sizeof(WAVEHDR));
        waveInAddBuffer(n->in, &n->head[i], sizeof(WAVEHDR));
    }
    d = std::move(n);
    waveInStart(d->in);
    d->work = std::thread([p = d.get()] { p->run(); });
    return true;
#else
    Q_UNUSED(device);
    if (error)
        *error = "Recording only works on Windows.";
    return false;
#endif
}

QList<qint16> SoundIn::stop()
{
    QList<qint16> out;
    if (!d)
        return out;
#ifdef Q_OS_WIN
    d->stop = true;
    SetEvent(d->ready);
    d->work.join();
    for (WAVEHDR& h : d->head)
        waveInUnprepareHeader(d->in, &h, sizeof h);
    waveInClose(d->in);
    CloseHandle(d->ready);
#endif
    out.reserve(qsizetype(d->got.size()) * 2);
    for (qint16 v : d->got)
        out << v << v;
    d.reset();
    return out;
}

double SoundIn::level() { return d ? d->loud / 32767.0 : 0; }

double SoundIn::seconds() const
{
    if (!d)
        return 0;
    std::lock_guard<std::mutex> l(d->lock);
    return double(d->got.size()) / kSoundRate;
}

} // namespace Asp

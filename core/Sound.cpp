#include "Sound.h"

#include "Model.h"
#include "Video.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryFile>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Asp {
namespace {
bool fail(QString* error, const QString& why)
{
    if (error)
        *error = why;
    return false;
}
std::unique_ptr<QTemporaryFile> temporary(const QString& ending)
{
    auto f = std::make_unique<QTemporaryFile>(QDir::tempPath() + "/asp-sound-XXXXXX" + ending);
    return f->open() ? std::move(f) : nullptr;
}
bool ffmpeg(const QStringList& args, QString* error)
{
    if (Video::ffmpegPath().isEmpty())
        return fail(error, "The sound part of the program (FFmpeg) is missing. Installing AnimationStationPlus again brings it back.");
    QProcess p;
    p.start(Video::ffmpegPath(), QStringList{"-v", "error", "-nostdin", "-y"} + args);
    if (!p.waitForStarted(10000))
        return fail(error, "The sound part of the program (FFmpeg) could not be started.");
    p.waitForFinished(-1);
    if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0)
        return true;
    return fail(error, "There is no sound in this file, or it can't be read.");
}
} // namespace

Sound::~Sound() = default;

bool Sound::take(std::unique_ptr<QTemporaryFile> raw, QString* error)
{
    samples = raw->size() / 4;
    if (samples <= 0)
        return fail(error, "There is no sound in this file.");
    data = reinterpret_cast<const qint16*>(raw->map(0, samples * 4));
    if (!data)
        return fail(error, "There is not enough room to open this sound.");
    m_raw = std::move(raw);
    const int step = kSoundRate / 100;
    peaks.reserve(samples / step + 1);
    for (qint64 i = 0; i < samples; i += step) {
        int top = 0;
        for (qint64 k = i * 2, end = std::min(samples, i + step) * 2; k < end; ++k)
            top = std::max(top, std::abs(int(data[k])));
        peaks.append(quint8(std::min(255, top * 255 / 32767)));
    }
    return true;
}

bool Sound::unpack(const QString& path, QString* error)
{
    auto raw = temporary(".raw");
    if (!raw)
        return fail(error, "The folder for temporary files can't be written.");
    if (!ffmpeg({"-i", path, "-map", "0:a:0", "-vn", "-ac", "2", "-ar", QString::number(kSoundRate), "-f", "s16le", raw->fileName()}, error))
        return false;
    // (FFmpeg wrote into it from outside: look again)
    raw->close();
    if (!raw->open())
        return fail(error, "The unpacked sound can't be read.");
    return take(std::move(raw), error);
}

SoundPtr Sound::fromFile(const QString& path, QString* error, const QString& id, const QString& name)
{
    auto s = std::make_shared<Sound>();
    s->id = id.isEmpty() ? newId() : id;
    s->name = name.isEmpty() ? QFileInfo(path).completeBaseName() : name;
    if (!s->unpack(path, error))
        return {};
    const QString ending = QFileInfo(path).suffix().toLower();
    QString keep = path;
    std::unique_ptr<QTemporaryFile> packed;
    s->suffix = ending;
    if (!QStringList{"mp3", "ogg", "oga", "opus", "flac", "m4a"}.contains(ending)) {
        // Large kinds and videos: only the sound, packed without loss
        packed = temporary(".flac");
        if (!packed || !ffmpeg({"-i", path, "-map", "0:a:0", "-vn", "-map_metadata", "-1", "-sample_fmt", "s16", "-f", "flac", packed->fileName()}, error))
            return {};
        keep = packed->fileName();
        s->suffix = "flac";
    }
    QFile f(keep);
    if (!f.open(QIODevice::ReadOnly)) {
        fail(error, f.errorString());
        return {};
    }
    s->file = f.readAll();
    return s;
}

SoundPtr Sound::fromSamples(const QString& name, const QList<qint16>& stereo, QString* error)
{
    auto raw = temporary(".raw"), packed = temporary(".flac");
    const qint64 bytes = stereo.size() * qint64(sizeof(qint16));
    if (!raw || !packed || raw->write(reinterpret_cast<const char*>(stereo.constData()), bytes) != bytes || !raw->flush()) {
        fail(error, "The recording could not be kept: the disk may be full.");
        return {};
    }
    if (!ffmpeg({"-f", "s16le", "-ar", QString::number(kSoundRate), "-ac", "2", "-i", raw->fileName(), "-f", "flac", packed->fileName()}, error))
        return {};
    auto s = std::make_shared<Sound>();
    s->id = newId();
    s->name = name;
    s->suffix = "flac";
    QFile f(packed->fileName());
    if (f.open(QIODevice::ReadOnly))
        s->file = f.readAll();
    return !s->file.isEmpty() && s->take(std::move(raw), error) ? s : nullptr;
}

SoundPtr Sound::missing(const QString& id, const QString& name, const QString& suffix)
{
    auto s = std::make_shared<Sound>();
    s->id = id;
    s->name = name;
    s->suffix = suffix;
    return s;
}

QList<float> Sound::mono(double from, double secs, int rate) const
{
    const double step = double(kSoundRate) / rate;
    const qint64 first = qint64(from * kSoundRate), count = std::max<qint64>(0, qint64(secs * rate));
    QList<float> out(count, 0.f);
    for (qint64 i = 0; i < count; ++i) { // (the average of what falls together is enough of a filter for voices)
        const qint64 a = std::clamp<qint64>(first + qint64(i * step), 0, samples), b = std::clamp<qint64>(first + qint64((i + 1) * step), 0, samples);
        float sum = 0;
        for (qint64 k = a; k < b; ++k)
            sum += float(data[k * 2]) + float(data[k * 2 + 1]);
        out[i] = b > a ? sum / (float(b - a) * 65536.f) : 0.f;
    }
    return out;
}

double Clip::lasts() const
{
    const double left = sound && sound->samples ? std::max(0.0, sound->seconds() - skip) : length;
    return length > 0 ? std::min(length, left) : left;
}

int Clip::frames(const Rate& r) const { return std::max(1, int(std::ceil(lasts() * r.fps() - 1e-6))); }

bool Clip::operator==(const Clip& o) const
{
    return id == o.id && sound == o.sound && start == o.start && skip == o.skip && length == o.length && volume == o.volume && fadeIn == o.fadeIn && fadeOut == o.fadeOut;
}

namespace Mixing {
qint64 sampleAt(int frame, const Rate& r) { return qint64(frame - 1) * kSoundRate * r.den / r.num; }

std::function<int(float*, int)> feed(const QList<SoundTrack>& tracks, const Rate& r, int from, int start, int stop, bool loop)
{
    const qint64 a = sampleAt(start, r), b = sampleAt(stop + 1, r);
    return [=, at = sampleAt(from, r)](float* out, int count) mutable {
        int done = 0;
        while (done < count) {
            if (at >= b) {
                if (!loop || b <= a)
                    break;
                at = a + (at - b) % (b - a);
            }
            const int n = int(std::min<qint64>(count - done, b - at));
            mix(tracks, r, at, n, out + done * 2);
            at += n;
            done += n;
        }
        return done;
    };
}

bool audible(const QList<SoundTrack>& tracks)
{
    for (const SoundTrack& t : tracks)
        for (const Clip& c : t.clips)
            if (!t.muted && c.volume > 0 && c.sound && c.sound->samples)
                return true;
    return false;
}

void mix(const QList<SoundTrack>& tracks, const Rate& r, qint64 first, int count, float* out)
{
    std::memset(out, 0, sizeof(float) * 2 * size_t(count));
    for (const SoundTrack& t : tracks) {
        if (t.muted)
            continue;
        for (const Clip& c : t.clips) {
            if (!c.sound || !c.sound->data || c.volume <= 0)
                continue;
            const qint64 begin = sampleAt(c.start, r), skip = qint64(c.skip * kSoundRate), n = qint64(c.lasts() * kSoundRate);
            const qint64 a = std::max(first, begin), b = std::min({first + count, begin + n, begin + c.sound->samples - skip});
            const double in = c.fadeIn * kSoundRate, off = c.fadeOut * kSoundRate;
            for (qint64 i = a; i < b; ++i) {
                const qint64 k = i - begin;
                double g = c.volume / 32768;
                if (k < in)
                    g *= k / in;
                if (n - k < off)
                    g *= (n - k) / off;
                out[(i - first) * 2] += float(c.sound->data[(k + skip) * 2] * g);
                out[(i - first) * 2 + 1] += float(c.sound->data[(k + skip) * 2 + 1] * g);
            }
        }
    }
    for (int i = 0; i < count * 2; ++i)
        if (const float v = std::abs(out[i]); v > 0.9f)
            out[i] = std::copysign(0.9f + 0.1f * std::tanh((v - 0.9f) * 10), out[i]);
}

bool write(const QList<SoundTrack>& tracks, const Rate& r, int from, int count, const QString& path, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return fail(error, f.errorString());
    const qint64 end = sampleAt(from + count, r);
    QList<float> part(2 * 65536);
    QList<qint16> whole(part.size());
    for (qint64 at = sampleAt(from, r); at < end;) {
        const int n = int(std::min<qint64>(65536, end - at));
        mix(tracks, r, at, n, part.data());
        for (int i = 0; i < n * 2; ++i)
            whole[i] = qint16(std::lround(part[i] * 32767));
        if (f.write(reinterpret_cast<const char*>(whole.constData()), qint64(n) * 4) != qint64(n) * 4)
            return fail(error, "The sound could not be written: the disk may be full.");
        at += n;
    }
    return true;
}
} // namespace Mixing
} // namespace Asp

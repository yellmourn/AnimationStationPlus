#pragma once

// Sounds of a scene: music, voices and effects, each on a row of its own. A sound keeps the file it came from (small, as MP3 or
// FLAC) and unpacks it once into a file of its own on the disk, so an hour of music doesn't fill the memory.
// Places are counted in whole samples from frame 1, so voice and mouth still match at the end of a long scene.

#include <QByteArray>
#include <QList>
#include <QString>

#include <functional>
#include <memory>

class QTemporaryFile;

namespace Asp {
struct Rate;

constexpr int kSoundRate = 48000; // samples a second, left and right

class Sound
{
public:
    ~Sound();
    // Any sound file, or the sound of a video. Needs FFmpeg. `id` = of a project that is being opened.
    static std::shared_ptr<const Sound> fromFile(const QString& path, QString* error, const QString& id = {}, const QString& name = {});
    static std::shared_ptr<const Sound> fromSamples(const QString& name, const QList<qint16>& stereo, QString* error);
    // Stands in for one whose file is gone: silent, and the project keeps the place.
    static std::shared_ptr<const Sound> missing(const QString& id, const QString& name, const QString& suffix);

    QString id, name, suffix;
    QByteArray file;                  // as it is saved with the project (empty = missing)
    qint64 samples = 0;               // (one for left and right together)
    const qint16* data = nullptr;     // left, right, left...
    QList<quint8> peaks;              // the loudest spot of every 1/100 s, 0 to 255
    double seconds() const { return double(samples) / kSoundRate; }
    // The sound as one 16-bit channel, for the programs that listen to it.
    QList<float> mono(double from, double seconds, int rate) const;

private:
    bool unpack(const QString& path, QString* error);
    bool take(std::unique_ptr<QTemporaryFile> raw, QString* error);
    std::unique_ptr<QTemporaryFile> m_raw;
};
using SoundPtr = std::shared_ptr<const Sound>;

// What a listener heard: from this moment on (in seconds of the sound file) the mouth has this shape. See Lips.h.
struct Cue {
    double at = 0;
    int shape = 0;
};

// A piece of a sound in the timeline.
struct Clip {
    QString id;
    SoundPtr sound;
    int start = 1;            // frame
    double skip = 0;          // seconds left out at its beginning
    double length = 0;        // seconds; 0 = to its end
    double volume = 1;        // up to 2
    double fadeIn = 0, fadeOut = 0; // seconds
    QList<Cue> cues;          // what was heard in it, so a mouth can be made again without listening
    int span = 0;             // so many frames of a mouth were made from it
    double lasts() const;     // seconds
    int frames(const Rate& r) const; // how many it touches
    bool operator==(const Clip& o) const;
};

struct SoundTrack {
    enum Kind { Music, Voice, Effect };
    QString id, name;
    Kind kind = Music;
    bool muted = false;
    QList<Clip> clips;        // sorted by start
};

namespace Mixing {
qint64 sampleAt(int frame, const Rate& r);       // where a frame begins
// Adds everything up: `count` samples from `first`, left and right. Too loud places are rounded off instead of cracking.
void mix(const QList<SoundTrack>& tracks, const Rate& r, qint64 first, int count, float* out);
// What the speaker asks for while playing: from frame `from` on, then round and round between start and stop (or to the end of stop).
std::function<int(float* stereo, int count)> feed(const QList<SoundTrack>& tracks, const Rate& r, int from, int start, int stop, bool loop);
bool audible(const QList<SoundTrack>& tracks);
// The sound of the frames from..from+count-1 as plain samples in a file, for FFmpeg.
bool write(const QList<SoundTrack>& tracks, const Rate& r, int from, int count, const QString& path, QString* error);
} // namespace Mixing

// The sound card and the microphone (Windows; elsewhere nothing is heard and time runs by the clock).
class SoundOut
{
public:
    SoundOut();
    ~SoundOut();
    // `fill` is called from another thread with room for so many samples, and says how many it put there; fewer = the end.
    bool start(std::function<int(float* stereo, int count)> fill);
    void stop();
    bool running() const;
    double heard() const;     // seconds that have come out of the speaker; -1 = not playing
    bool finished() const;    // all of it was heard

private:
    struct Inner;
    std::unique_ptr<Inner> d;
};

class SoundIn
{
public:
    SoundIn();
    ~SoundIn();
    static QStringList devices();
    bool start(int device, QString* error); // -1 = the standard microphone
    QList<qint16> stop();     // what was recorded, left and right
    double level();           // how loud it is right now, 0 to 1
    double seconds() const;

private:
    struct Inner;
    std::unique_ptr<Inner> d;
};
} // namespace Asp

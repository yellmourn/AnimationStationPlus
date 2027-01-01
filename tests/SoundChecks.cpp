// Sounds, the mixture that goes into a video, and mouths made from a voice.

#include "Check.h"

#include "Lips.h"
#include "ProjectFile.h"
#include "Render.h"
#include "Starter.h"
#include "Video.h"

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QPainter>
#include <QProcess>
#include <QSet>

#include <cmath>

using namespace Asp;

static QList<qint16> tone(double hz, double seconds, double loud = 0.5)
{
    QList<qint16> s;
    for (int i = 0; i < int(seconds * kSoundRate); ++i) {
        const qint16 v = qint16(32767 * loud * std::sin(2 * M_PI * hz * i / kSoundRate));
        s << v << v;
    }
    return s;
}
static double power(const QList<float>& s, int from, int to) // how strong, left and right together
{
    double e = 0;
    for (int i = from * 2; i < to * 2; ++i)
        e += s[i] * s[i];
    return std::sqrt(e / std::max(1, (to - from) * 2));
}

static void mixing()
{
    const Rate film = Rate::from(23.976);
    CHECK(Mixing::sampleAt(1, film) == 0);
    CHECK(Mixing::sampleAt(1 + 24000 * 60, film) == qint64(1001) * 60 * kSoundRate); // an hour and more: not one sample off
    QString why;
    const SoundPtr s = Sound::fromSamples("Tone", tone(440, 2), &why);
    CHECK(s && s->samples == 2 * kSoundRate && !s->file.isEmpty() && s->suffix == "flac" && s->peaks.size() == 200);
    if (!s)
        return;
    const Rate r{12, 1};
    Clip c;
    c.id = newId();
    c.sound = s;
    c.start = 13; // after one second
    c.fadeIn = 0.5;
    CHECK(c.frames(r) == 24 && std::abs(c.lasts() - 2) < 1e-9);
    SoundTrack t{newId(), "Effects", SoundTrack::Effect, false, {c}};
    QList<float> out(4 * kSoundRate * 2);
    Mixing::mix({t}, r, 0, 4 * kSoundRate, out.data());
    CHECK(power(out, 0, kSoundRate - 1) == 0 && power(out, 3 * kSoundRate + 1, 4 * kSoundRate) == 0);
    const double full = power(out, 2 * kSoundRate, 3 * kSoundRate);
    CHECK(std::abs(full - 0.5 / std::sqrt(2)) < 0.02);
    CHECK(power(out, kSoundRate, kSoundRate + 4800) < full * 0.25); // fades in
    // In pieces it is the same as in one go
    QList<float> bits(out.size());
    for (int at = 0; at < 4 * kSoundRate; at += 7001)
        Mixing::mix({t}, r, at, std::min(7001, 4 * kSoundRate - at), bits.data() + at * 2);
    CHECK(bits == out);
    t.clips[0].volume = 2;
    QList<float> loud(out.size());
    Mixing::mix({t, t, t}, r, 0, 4 * kSoundRate, loud.data());
    float most = 0;
    for (float v : loud)
        most = std::max(most, std::abs(v));
    CHECK(most <= 1 && most > 0.8); // too loud gets round, not cut off
    t.muted = true;
    CHECK(!Mixing::audible({t}));
}

static Scene speaking(const SoundPtr& voice, int* mouth)
{
    Scene s;
    s.id = newId();
    s.length = 60;
    s.parts = {Starter::mouth("Mouth")};
    Clip c;
    c.id = newId();
    c.sound = voice;
    c.start = 5;
    s.sounds = {{newId(), "Voice", SoundTrack::Voice, false, {c}}};
    *mouth = 0;
    return s;
}

static void mouths(const QString& shots)
{
    const Part m = Starter::mouth("Mouth");
    CHECK(m.drawings.size() == Lips::kShapes && Lips::guess(m) == m.mouth);
    Part few = m; // only three drawings: every shape still finds one
    few.drawings = {m.drawings[0], m.drawings[3], m.drawings[4]};
    few.mouth = Lips::guess(few);
    for (int i = 0; i < Lips::kShapes; ++i)
        CHECK(Lips::drawingFor(few.mouth, i) >= 0 && Lips::drawingFor(few.mouth, i) < 3);
    if (!shots.isEmpty()) {
        QImage sheet(3 * 200, 3 * 180, QImage::Format_ARGB32_Premultiplied);
        sheet.fill(QColor("#f6cfae"));
        QPainter p(&sheet);
        for (int i = 0; i < m.drawings.size(); ++i) {
            p.drawImage(QPoint(100 + i % 3 * 200, 80 + i / 3 * 180) + m.drawings[i]->at, m.drawings[i]->image);
            p.drawText(QPoint(20 + i % 3 * 200, 170 + i / 3 * 180), m.drawings[i]->name);
        }
        p.end();
        sheet.save(shots + "/mouths.png");
    }
    const QList<Cue> read = Lips::parse("0.00\tX\n0.10\tA\n0.25\tD\n0.60\tF\n1.00\tX\n");
    CHECK(read.size() == 5 && read[2].shape == Lips::Wide && read[3].shape == Lips::Pucker && std::abs(read[2].at - 0.25) < 1e-9);
    // Loud and quiet in turn: open and closed in turn
    QList<qint16> babble;
    for (int i = 0; i < 4; ++i)
        babble += tone(250, 0.25, 0.5) + tone(250, 0.25, 0);
    QString why;
    const SoundPtr v = Sound::fromSamples("Babble", babble, &why);
    CHECK(v != nullptr);
    if (!v)
        return;
    const QList<Cue> heard = Lips::simple(v->mono(0, 2, 16000), 16000);
    auto shapeAt = [&](double t) {
        int shape = Lips::Rest;
        for (const Cue& c : heard)
            if (c.at <= t)
                shape = c.shape;
        return shape;
    };
    const auto shut = [](int s) { return s == Lips::Closed || s == Lips::Rest; };
    for (int i = 0; i < 4; ++i)
        CHECK(!shut(shapeAt(i * 0.5 + 0.13)) && shut(shapeAt(i * 0.5 + 0.4)));
    int mi = 0;
    Scene s = speaking(v, &mi);
    const Rate r{12, 1};
#ifndef Q_OS_WIN
    { // a listener that fails: ours does it instead, and says so
        const QByteArray was = qgetenv("ASP_LIPS");
        qputenv("ASP_LIPS", "/bin/false");
        QList<Cue> out;
        QString note;
        CHECK(Lips::listen(s.sounds[0].clips[0], true, {}, &out, &note) && out.size() == heard.size() && !note.isEmpty());
        was.isEmpty() ? qunsetenv("ASP_LIPS") : qputenv("ASP_LIPS", was);
    }
#endif
    Lips::write(&s, mi, s.sounds[0].clips[0], heard, r);
    CHECK(s.parts[mi].voice == s.sounds[0].clips[0].id && s.sounds[0].clips[0].span == 24 && s.sounds[0].clips[0].cues.size() == heard.size());
    CHECK(s.parts[mi].drawingIndex(6) != Lips::Rest && shut(s.parts[mi].drawingIndex(2)) && shut(s.parts[mi].drawingIndex(40)));
    const Scene before = s;
    s.moveClip(0, 0, 15); // the mouth goes along
    CHECK(s.sounds[0].clips[0].start == 15);
    for (int f = 0; f < 24; ++f)
        CHECK(s.parts[mi].drawingIndex(15 + f) == before.parts[mi].drawingIndex(5 + f));
    Lips::write(&s, mi, s.sounds[0].clips[0], heard, r);
    for (int f = 0; f < 24; ++f) // again: the same
        CHECK(s.parts[mi].drawingIndex(15 + f) == before.parts[mi].drawingIndex(5 + f));
}

// Rhubarb itself with a real sentence ("My mother made five blue boats."): on Windows at GitHub, spoken by Windows.
static void listener()
{
    const QString spoken = qEnvironmentVariable("ASP_VOICE");
    if (Lips::listenerPath().isEmpty() || spoken.isEmpty()) {
        std::printf("the listener or a voice is not here: not checked\n");
        CHECK(qEnvironmentVariableIsEmpty("ASP_NEEDS_LIPS"));
        return;
    }
    QString why;
    const SoundPtr v = Sound::fromFile(spoken, &why);
    CHECK(v != nullptr);
    if (!v)
        return;
    Clip c;
    c.sound = v;
    for (int way = 0; way < 3; ++way) { // English, English with the words, any language
        QList<Cue> out;
        double most = 0;
        const bool ok = Lips::listen(c, way < 2, way == 1 ? "My mother made five blue boats." : "", &out, &why, [&](double d) { most = std::max(most, d); return true; }) && why.isEmpty();
        int closed = 0;
        QSet<int> kinds;
        QByteArray shapes;
        for (const Cue& q : out) {
            kinds.insert(q.shape);
            closed += q.shape == Lips::Closed;
            shapes += *Lips::kind(q.shape).letter;
        }
        std::printf("listener %d: %s %s\n", way, shapes.constData(), ok ? "" : qPrintable(why));
        CHECK(ok && out.size() >= 8 && kinds.size() >= 4 && most > 0);
        CHECK(closed >= 2); // (the M's and B's)
        CHECK(way == 2 || kinds.contains(Lips::Lip)); // (the F and V of "five")
    }
}

static void saved(const QString& dir)
{
    QString why;
    const SoundPtr v = Sound::fromSamples("Hello", tone(300, 1), &why);
    CHECK(v != nullptr);
    if (!v)
        return;
    Project p = Project::blank({320, 240}, {12, 1}, 24);
    int m = 0;
    Scene s = speaking(v, &m);
    s.sounds[0].clips[0].cues = {{0, 8}, {0.25, 3}};
    s.sounds[0].clips[0].volume = 0.5;
    s.sounds[0].clips[0].fadeOut = 0.2;
    p.scenes = {s};
    const QString file = dir + "/talk/talk.asplus";
    QDir().mkpath(dir + "/talk");
    CHECK(ProjectFile::save(p, file, &why));
    const QString on = dir + "/talk/sounds/" + v->id + ".flac";
    CHECK(QFile::exists(on));
    const QDateTime first = QFileInfo(on).lastModified();
    wait(30);
    CHECK(ProjectFile::save(p, file, &why) && QFileInfo(on).lastModified() == first); // not written again
    Project q;
    QStringList notes;
    CHECK(ProjectFile::load(file, &q, &why, &notes) && notes.isEmpty());
    const Clip& c = q.scenes[0].sounds[0].clips[0];
    CHECK(c == s.sounds[0].clips[0] || (c.cues.size() == 2 && c.cues[1].shape == 3 && c.volume == 0.5 && c.fadeOut == 0.2));
    CHECK(c.sound->samples == v->samples && std::memcmp(c.sound->data, v->data, size_t(v->samples * 4)) == 0);
    CHECK(q.scenes[0].parts[0].mouth == s.parts[0].mouth);
    QFile::remove(on); // gone: everything else opens, and it can be saved again
    CHECK(ProjectFile::load(file, &q, &why, &notes) && notes.size() == 1 && q.scenes[0].sounds[0].clips.size() == 1);
    CHECK(ProjectFile::save(q, file, &why));
}

static void intoVideo(const QString& dir)
{
    QString why;
    const SoundPtr v = Sound::fromSamples("Tone", tone(440, 1), &why);
    CHECK(v != nullptr);
    if (!v)
        return;
    Clip c;
    c.id = newId();
    c.sound = v;
    c.start = 13;
    const QList<SoundTrack> tracks{{newId(), "Music", SoundTrack::Music, false, {c}}};
    const Rate r{12, 1};
    const QString raw = dir + "/mix.raw", mp4 = dir + "/with-sound.mp4";
    CHECK(Mixing::write(tracks, r, 1, 36, raw, &why) && QFileInfo(raw).size() == 3 * kSoundRate * 4);
    QImage white(320, 240, QImage::Format_ARGB32_Premultiplied);
    white.fill(Qt::white);
    CHECK(Video::writeMp4(mp4, 36, r, QSize(320, 240), 1, [&](int) { return white; }, &why, raw));
    const SoundPtr back = Sound::fromFile(mp4, &why); // and the sound of a video can be imported
    CHECK(back && std::abs(back->seconds() - 3) < 0.05);
    if (!back)
        return;
    auto loud = [&](double from, double to) {
        int most = 0;
        for (int i = int(from * 100); i < int(to * 100); ++i)
            most = std::max<int>(most, back->peaks.value(i));
        return most;
    };
    CHECK(loud(0, 0.9) < 8 && loud(1.1, 1.9) > 90 && loud(2.1, 2.9) < 8); // in the right second
    QFile bad(dir + "/bad.mp3");
    CHECK(bad.open(QIODevice::WriteOnly) && bad.write("no sound at all") > 0);
    bad.close();
    CHECK(!Sound::fromFile(bad.fileName(), &why) && !why.isEmpty());
}

void sound(const QString& dir, const QString& shots)
{
    mixing();
    mouths(shots);
    listener();
    saved(dir);
    intoVideo(dir);
}

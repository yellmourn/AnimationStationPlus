#include "Lips.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>
#include <vector>

namespace Asp::Lips {

const Kind& kind(int s)
{
    static const Kind all[] = {{"Closed", "M, B, P", "A"}, {"Teeth", "S, T, K, EE", "B"}, {"Open", "E, A as in bed, cat", "C"},
                               {"Wide open", "A as in father", "D"}, {"Round", "O, ER", "E"}, {"Pucker", "OO, W", "F"},
                               {"Lip", "F, V", "G"}, {"Tongue", "L", "H"}, {"Rest", "silence", "X"}};
    return all[std::clamp(s, 0, int(kShapes) - 1)];
}

QList<int> guess(const Part& m)
{
    QList<int> out(kShapes, -1);
    static const char* const words[kShapes] = {"closed|close|shut|mbp|bmp|m", "teeth|ee|s|t|clenched|consonant", "open|half|eh|ae|mid", "wide|wide open|aa|ah|big",
                                               "round|oh|o|er", "pucker|oo|uw|w|u|kiss", "lip|fv|f|v|ff", "tongue|l|th", "rest|silence|silent|idle|neutral|normal|sil|x"};
    for (int i = 0; i < m.drawings.size(); ++i) {
        const QString n = m.drawings[i]->name.trimmed().toLower();
        const QStringList parts = n.split(QRegularExpression("[^a-z]+"), Qt::SkipEmptyParts);
        int best = -1;
        for (int s = 0; s < kShapes && best < 0; ++s) // one letter alone is the cartoonists' name for it
            if (!parts.isEmpty() && parts.last() == QString(kind(s).letter).toLower())
                best = s;
        for (int s = 0; s < kShapes && best < 0; ++s)
            if (QString(words[s]).split('|').contains(n))
                best = s;
        for (int s : {Wide, Closed, Teeth, Open, Round, Pucker, Lip, Tongue, Rest})
            if (best < 0)
                for (const QString& w : QString(words[s]).split('|'))
                    if (w.size() > 1 && parts.contains(w))
                        best = s;
        if (best >= 0 && out[best] < 0)
            out[best] = i;
    }
    return out;
}

int drawingFor(const QList<int>& m, int shape)
{
    static const QList<int> next[kShapes] = {{Closed, Rest, Teeth}, {Teeth, Open, Closed, Rest}, {Open, Wide, Teeth, Round}, {Wide, Open, Round}, {Round, Open, Pucker, Wide},
                                             {Pucker, Round, Teeth, Open}, {Lip, Teeth, Closed, Rest}, {Tongue, Open, Teeth, Wide}, {Rest, Closed, Teeth}};
    for (int s : next[std::clamp(shape, 0, int(kShapes) - 1)])
        if (s < m.size() && m[s] >= 0)
            return m[s];
    for (int i : m)
        if (i >= 0)
            return i;
    return -1;
}

QString listenerPath()
{
#ifdef Q_OS_WIN
    const QString exe = QDir(QCoreApplication::applicationDirPath()).filePath("lips/rhubarb.exe");
#else
    const QString exe = qEnvironmentVariable("ASP_LIPS"); // (developer checks)
#endif
    return !exe.isEmpty() && QFileInfo::exists(exe) ? exe : QString();
}

QList<Cue> parse(const QByteArray& tsv)
{
    QList<Cue> out;
    for (const QByteArray& line : tsv.split('\n')) {
        const QList<QByteArray> f = line.trimmed().split('\t');
        bool ok = false;
        const double at = f.value(0).toDouble(&ok);
        const int shape = int(QByteArray("ABCDEFGHX").indexOf(f.value(1)));
        if (ok && f.size() == 2 && f[1].size() == 1 && shape >= 0)
            out.append({at, shape});
    }
    return out;
}

namespace {
void transform(std::vector<std::complex<float>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j |= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<float> step = std::polar(1.f, float(-2 * M_PI / double(len)));
        for (size_t i = 0; i < n; i += len) {
            std::complex<float> w = 1;
            for (size_t k = 0; k < len / 2; ++k, w *= step) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}

QByteArray wav(const QList<float>& s, int rate)
{
    QByteArray b(44 + s.size() * 2, '\0');
    auto* u = reinterpret_cast<uchar*>(b.data());
    std::memcpy(u, "RIFF", 4);
    qToLittleEndian<quint32>(quint32(b.size() - 8), u + 4);
    std::memcpy(u + 8, "WAVEfmt ", 8);
    qToLittleEndian<quint32>(16, u + 16);
    qToLittleEndian<quint16>(1, u + 20);
    qToLittleEndian<quint16>(1, u + 22);
    qToLittleEndian<quint32>(quint32(rate), u + 24);
    qToLittleEndian<quint32>(quint32(rate * 2), u + 28);
    qToLittleEndian<quint16>(2, u + 32);
    qToLittleEndian<quint16>(16, u + 34);
    std::memcpy(u + 36, "data", 4);
    qToLittleEndian<quint32>(quint32(s.size() * 2), u + 40);
    for (qsizetype i = 0; i < s.size(); ++i)
        qToLittleEndian<qint16>(qint16(std::lround(std::clamp(s[i], -1.f, 1.f) * 32767)), u + 44 + i * 2);
    return b;
}
} // namespace

// Every hundredth of a second: how loud it is, and where in the spectrum the sound sits. A mouth that opens lifts the low
// hump of a vowel; round lips pull the whole sound down; hissing lies high above everything.
QList<Cue> simple(const QList<float>& v, int rate)
{
    const int hop = rate / 100, size = 512;
    const int n = int(v.size() / hop);
    if (n < 1)
        return {{0, Rest}};
    struct Look {
        double loud = 0, high = 0, open = 0, front = 0;
    };
    std::vector<Look> all(static_cast<size_t>(n));
    std::vector<std::complex<float>> a(size);
    double top = 0;
    for (int i = 0; i < n; ++i) {
        const qsizetype from = qsizetype(i) * hop + hop / 2 - size / 2;
        for (int k = 0; k < size; ++k) {
            const qsizetype at = from + k;
            a[size_t(k)] = at >= 0 && at < v.size() ? v[at] * float(0.5 - 0.5 * std::cos(2 * M_PI * k / (size - 1))) : 0.f;
        }
        transform(a);
        auto band = [&](double lo, double hi) {
            double sum = 0;
            for (int k = std::max(1, int(lo * size / rate)); k < std::min(size / 2, int(hi * size / rate)); ++k)
                sum += std::norm(a[size_t(k)]);
            return sum;
        };
        const double low = band(150, 480), mid = band(480, 1100), up = band(1100, 2700), hiss = band(3200, rate / 2.0), sum = low + mid + up + hiss + 1e-9;
        Look& l = all[size_t(i)];
        l.loud = std::sqrt(sum);
        l.high = hiss / sum;
        l.open = mid / (low + mid + 1e-9);
        l.front = up / (low + mid + up + 1e-9);
        top = std::max(top, l.loud);
    }
    std::vector<double> sorted;
    for (const Look& l : all)
        sorted.push_back(l.loud);
    std::sort(sorted.begin(), sorted.end());
    const double strong = std::max(1e-3, sorted[size_t(n * 0.9)]), noise = sorted[size_t(n * 0.05)];
    if (top < 0.02)
        return {{0, Rest}};
    const double quiet = std::max(strong * 0.045, std::min(noise * 2.5, strong * 0.2));
    std::vector<int> shape(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const Look& l = all[size_t(i)];
        int s;
        if (l.loud < quiet)
            s = Rest;
        else if (l.high > 0.45)
            s = l.loud < strong * 0.16 ? Lip : Teeth;
        else if (l.loud < strong * 0.22)
            s = Closed;
        else if (l.open > 0.62)
            s = l.loud > strong * 0.6 ? Wide : Open;
        else if (l.open > 0.33)
            s = l.front > 0.08 ? Open : Round;
        else
            s = l.front > 0.035 ? Teeth : Pucker;
        shape[size_t(i)] = s;
    }
    // A short pause inside a word is a mouth that closes (P, B, T), not a rest.
    for (int i = 0; i < n;) {
        int e = i;
        while (e < n && shape[size_t(e)] == shape[size_t(i)])
            ++e;
        if (shape[size_t(i)] == Rest && i > 0 && e < n && e - i < 14)
            std::fill(shape.begin() + i, shape.begin() + e, int(Closed));
        i = e;
    }
    // The most frequent one around each moment: mouths don't flutter.
    QList<Cue> out;
    for (int i = 0; i < n; ++i) {
        int count[kShapes] = {};
        for (int k = std::max(0, i - 3); k <= std::min(n - 1, i + 3); ++k)
            ++count[shape[size_t(k)]];
        const int s = int(std::max_element(count, count + kShapes) - count);
        if (out.isEmpty() || (out.last().shape != s && i / 100.0 - out.last().at >= 0.05))
            out.append({i / 100.0, s});
    }
    return out;
}

bool listen(const Clip& c, bool english, const QString& words, QList<Cue>* out, QString* error, const std::function<bool(double)>& progress)
{
    auto fail = [&](const QString& why) {
        if (error)
            *error = why;
        return false;
    };
    if (!c.sound || !c.sound->samples)
        return fail("This sound is missing.");
    const QList<float> voice = c.sound->mono(c.skip, c.lasts(), 16000);
    // The better listener can fail on a strange PC or voice: then ours does the work, and the answer says so.
    auto instead = [&] {
        *out = simple(voice, 16000);
        if (error)
            *error = "The better listener didn't work here, so a simple one of ours was used.";
    };
    const QString exe = listenerPath();
    if (exe.isEmpty()) {
        *out = simple(voice, 16000);
    } else {
        QTemporaryDir dir;
        QFile w(dir.filePath("voice.wav")), t(dir.filePath("words.txt"));
        if (!dir.isValid() || !w.open(QIODevice::WriteOnly) || w.write(wav(voice, 16000)) < 0)
            return fail("The folder for temporary files can't be written.");
        w.close();
        QStringList args{"-f", "tsv", "-r", english ? "pocketSphinx" : "phonetic", "--machineReadable", "--extendedShapes", "GHX", "-o", "mouth.tsv"};
        if (english && !words.trimmed().isEmpty() && t.open(QIODevice::WriteOnly)) {
            t.write(words.toUtf8());
            t.close();
            args << "-d" << "words.txt";
        }
        QProcess p;
        p.setWorkingDirectory(dir.path()); // (plain names: no trouble with letters in the path)
        p.start(exe, args << "voice.wav");
        if (!p.waitForStarted(10000)) {
            qWarning("The listener could not be started: %s", qPrintable(p.errorString()));
            instead();
        }
        QByteArray said;
        while (p.state() != QProcess::NotRunning) {
            p.waitForFinished(80);
            said += p.readAllStandardError();
            p.readAllStandardOutput();
            double done = 0;
            for (const QByteArray& line : said.split('\n'))
                if (const QJsonObject o = QJsonDocument::fromJson(line).object(); o["type"] == "progress")
                    done = o["value"].toDouble();
            if (progress && !progress(done)) {
                p.kill();
                p.waitForFinished(3000);
                return fail("Canceled.");
            }
        }
        QFile r(dir.filePath("mouth.tsv"));
        if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 || !r.open(QIODevice::ReadOnly)) {
            qWarning("The listener ended with %d: %s", p.exitCode(), said.right(1500).constData());
            instead();
        } else {
            *out = parse(r.readAll());
        }
    }
    for (Cue& q : *out)
        q.at += c.skip;
    return !out->isEmpty() || fail("No voice was heard.");
}

void write(Scene* s, int mouth, const Clip& c, const QList<Cue>& cues, const Rate& r)
{
    Part& p = s->parts[mouth];
    const int from = c.start, to = std::min(s->length, c.start + c.frames(r) - 1);
    if (cues.isEmpty() || p.mouth.isEmpty() || from > s->length)
        return;
    if (p.loopTo && p.loopTo < to)
        p.loopFrom = p.loopTo = 0;
    const int rest = drawingFor(p.mouth, Rest);
    const bool goesOn = to < s->length && p.poses[p.keyIndex(to + 1)].frame == to + 1;
    bool smooth = false;
    for (const Pose& q : std::as_const(p.poses))
        smooth = smooth || (q.move != Pose::Hold && q.frame <= to);
    if (smooth)
        p.toFrames(from, to); // (or a new drawing in the middle would change how it moves)
    for (int i = int(p.poses.size()) - 1; i > 0; --i) { // what only swapped the drawing before is made new
        Pose q = p.poses[i];
        q.drawing = p.poses[i - 1].drawing;
        if (q.frame >= from && q.frame <= to && q.move == Pose::Hold && q.pin != Pose::PinHere && q.sameLook(p.poses[i - 1]))
            p.poses.removeAt(i);
    }
    // For every frame the shape that lasts longest in it. A closed mouth counts double: without it an M looks wrong.
    int last = -1;
    for (int f = from; f <= to; ++f) {
        const double a = (f - from) / r.fps() + c.skip, b = a + 1 / r.fps();
        double longest = 0;
        int shape = Rest;
        for (int i = 0; i < cues.size(); ++i) {
            const double end = i + 1 < cues.size() ? cues[i + 1].at : 1e9;
            double t = std::min(b, end) - std::max(a, cues[i].at);
            if (cues[i].shape == Closed)
                t *= 2;
            if (t > longest) {
                longest = t;
                shape = cues[i].shape;
            }
        }
        const int d = drawingFor(p.mouth, shape);
        if (d == last && p.poses[p.keyIndex(f)].frame != f)
            continue;
        p.poseForEdit(f).drawing = d;
        last = d;
    }
    if (to < s->length && !goesOn)
        p.poseForEdit(to + 1).drawing = rest;
    if (!p.voice.split(' ').contains(c.id))
        p.voice = (p.voice + " " + c.id).trimmed();
    if (int t, k; s->findClip(c.id, &t, &k)) {
        s->sounds[t].clips[k].cues = cues;
        s->sounds[t].clips[k].span = c.frames(r);
    }
}

} // namespace Asp::Lips

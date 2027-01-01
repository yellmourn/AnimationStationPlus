#include "Video.h"

#include "SafeFile.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

namespace Asp::Video {

QString ffmpegPath()
{
#ifdef Q_OS_WIN
    const QString exe = QDir(QCoreApplication::applicationDirPath()).filePath("ffmpeg/ffmpeg.exe");
    return QFileInfo::exists(exe) ? exe : QString();
#else
    return QStandardPaths::findExecutable("ffmpeg"); // (developer checks)
#endif
}

QSize fitted(const QSize& picture, const QSize& box)
{
    const double k = box.isEmpty() ? 1 : std::min(double(box.width()) / picture.width(), double(box.height()) / picture.height());
    auto even = [k](int v) { return std::max(2, int(std::lround(v * k / 2)) * 2); };
    return {even(picture.width()), even(picture.height())};
}

static bool encode(const QString& path, int count, const Rate& rate, const QSize& size, int quality, const std::function<QImage(int)>& frame,
                   QString* error, const QString& sound)
{
    auto fail = [&](const QString& why) {
        if (error)
            *error = why;
        return false;
    };
    const char* crf[] = {"26", "19", "14"};
    QProcess p;
    // The colors are marked as what they are (BT.709), or players show them slightly off.
    QStringList args{"-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba", "-s", QString("%1x%2").arg(size.width()).arg(size.height()),
                     "-r", QString("%1/%2").arg(rate.num).arg(rate.den), "-i", "-"};
    if (!sound.isEmpty())
        args << QStringList{"-f", "s16le", "-ar", QString::number(kSoundRate), "-ac", "2", "-i", sound, "-map", "0:v", "-map", "1:a", "-c:a", "aac", "-b:a", "192k"};
    args << QStringList{"-vf", "scale=in_range=full:out_range=tv:out_color_matrix=bt709:flags=accurate_rnd+full_chroma_int", "-colorspace", "bt709",
                        "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv", "-c:v", "libx264", "-preset", "medium", "-crf",
                        crf[std::clamp(quality, 0, 2)], "-pix_fmt", "yuv420p", "-movflags", "+faststart", path};
    p.start(ffmpegPath(), args);
    if (!p.waitForStarted(10000))
        return fail("The video part of the program (FFmpeg) could not be started.");
    auto died = [&] {
        p.waitForFinished(3000);
        const QString said = QString::fromUtf8(p.readAllStandardError()).trimmed().section('\n', -1);
        return fail(said.isEmpty() ? QString("The video could not be written. The disk may be full.") : said);
    };
    for (int i = 0; i < count; ++i) {
        const QImage img = frame(i).convertToFormat(QImage::Format_RGBA8888);
        if (img.isNull()) {
            p.kill();
            p.waitForFinished(5000);
            return fail("Canceled.");
        }
        for (int y = 0; y < size.height(); ++y)
            if (p.write(reinterpret_cast<const char*>(img.constScanLine(y)), qint64(size.width()) * 4) < 0)
                return died();
        while (p.bytesToWrite() > (8 << 20))
            if (!p.waitForBytesWritten(120000))
                return died();
    }
    p.closeWriteChannel();
    p.waitForFinished(-1);
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0 ? true : died();
}

bool writeMp4(const QString& path, int count, const Rate& rate, const QSize& size, int quality, const std::function<QImage(int)>& frame, QString* error,
              const QString& sound)
{
    if (ffmpegPath().isEmpty()) {
        if (error)
            *error = "The video part of the program (FFmpeg) is missing. Installing AnimationStationPlus again brings it back.";
        return false;
    }
    return SafeFile::replace(path, [&](const QString& file) { return encode(file, count, rate, size, quality, frame, error, sound); }, error);
}

} // namespace Asp::Video

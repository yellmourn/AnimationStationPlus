#include "Import.h"

#include "Dialogs.h"

#include <QColorSpace>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMessageBox>

#include <algorithm>

using namespace Asp;

const char* const kPictureFiles = "Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.psd *.psb)";

QImage readPicture(const QString& file, QString* problem)
{
    QImageReader r(file);
    r.setAutoTransform(true); // photos know which way is up
    r.setDecideFormatFromContent(true);
    QImage img = r.read();
    if (img.isNull())
        *problem = QFileInfo(file).fileName() + ": " + r.errorString();
    else if (img.colorSpace().isValid() && img.colorSpace() != QColorSpace(QColorSpace::SRgb))
        img.convertToColorSpace(QColorSpace::SRgb);
    return img;
}

Part picturePart(const QString& name, const QImage& img, const Project& into)
{
    Part p;
    p.id = newId();
    p.name = name;
    p.color = partColor(int(into.scenes[0].parts.size()));
    const DrawingPtr d = Drawing::fromImage(name, img);
    if (!d)
        return p;
    p.drawings = {d};
    p.pivot = {d->image.width() / 2.0, d->image.height() / 2.0};
    Pose q;
    q.pos = {into.size.width() / 2.0, into.size.height() / 2.0};
    q.sx = q.sy = std::min({1.0, double(into.size.width()) / d->image.width(), double(into.size.height()) / d->image.height()});
    p.poses = {q};
    return p;
}

QList<Part> partsFromFiles(const QStringList& files, const Project& into, QWidget* parent, bool ask)
{
    QList<Part> out;
    QStringList problems;
    for (const QString& file : files) {
        const QFileInfo info(file);
        QString why;
        QFile f(file);
        if (f.open(QIODevice::ReadOnly) && Psd::isPsd(f.peek(4))) {
            Psd::File psd;
            if (!Psd::read(f.readAll(), &psd, &why)) {
                problems << info.fileName() + ": " + why;
                continue;
            }
            LayersDialog d(psd, info.completeBaseName(), parent);
            if (!ask || psd.layers.size() < 2 || d.exec() == QDialog::Accepted)
                out += d.parts(into);
            continue;
        }
        const QImage img = readPicture(file, &why);
        Part p = img.isNull() ? Part() : picturePart(info.completeBaseName(), img, into);
        if (p.drawings.isEmpty()) {
            problems << (img.isNull() ? why : info.fileName() + ": not enough memory");
            continue;
        }
        p.color = partColor(int(into.scenes[0].parts.size() + out.size()));
        out.prepend(p);
    }
    if (!problems.isEmpty())
        QMessageBox::warning(parent, "Import Picture", "This could not be opened:\n\n" + problems.join('\n'));
    return out;
}

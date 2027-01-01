#include "BackgroundDialog.h"

#include "Dialogs.h"
#include "Render.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QImageReader>
#include <QColorSpace>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Asp;

BackgroundDialog::BackgroundDialog(const Project& into, QWidget* parent) : QDialog(parent), m_into(into)
{
    setWindowTitle("New Background");
    m_into.scenes[0].camera = {};
    m_into.scenes[0].camera.middle = QPointF(into.size.width(), into.size.height()) / 2;
    auto* all = new QHBoxLayout;
    auto* left = new QVBoxLayout;
    auto* about = new QLabel("Choose the pictures of your background: sky, mountains, trees... Or choose one layered file (.psd).");
    about->setProperty("muted", true);
    about->setWordWrap(true);
    left->addWidget(about);
    m_list = new QListWidget;
    m_list->setDragDropMode(QAbstractItemView::InternalMove);
    m_list->setIconSize({64, 36});
    m_list->setAccessibleName("Layers, the front one first");
    m_list->setMinimumSize(250, 200);
    left->addWidget(m_list, 1);
    auto* row = new QHBoxLayout;
    auto* add = new QPushButton("Add Pictures…");
    connect(add, &QPushButton::clicked, this, [this] {
        QSettings s;
        const QString where = s.value("paths/pictures", QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)).toString();
        const QStringList f = QFileDialog::getOpenFileNames(this, "Pictures of the Background", where, "Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.psd *.psb)");
        if (f.isEmpty())
            return;
        s.setValue("paths/pictures", QFileInfo(f[0]).absolutePath());
        addFiles(f);
    });
    auto* gone = new QPushButton("Remove");
    connect(gone, &QPushButton::clicked, this, [this] {
        const int i = m_list->currentRow();
        if (i < 0)
            return;
        m_layers.removeAt(i);
        changed();
        setRow(std::min(i, count() - 1));
    });
    row->addWidget(add);
    row->addWidget(gone);
    left->addLayout(row);
    all->addLayout(left);

    auto* right = new QVBoxLayout;
    m_picture = new QLabel;
    m_picture->setFixedSize(480, 270);
    m_picture->setAlignment(Qt::AlignCenter);
    m_picture->setAccessibleName("Preview");
    right->addWidget(m_picture);
    m_settings = new QWidget;
    auto* form = new QFormLayout(m_settings);
    form->setContentsMargins(0, 4, 0, 0);
    m_speed = new QDoubleSpinBox;
    m_speed->setRange(0, 400);
    m_speed->setDecimals(0);
    m_speed->setSuffix("%");
    m_speed->setAccessibleName("Speed of the layer");
    m_speed->setToolTip("0% stands still like the sky, 100% is where characters stand, more is right in front of the camera");
    form->addRow("Passes at", m_speed);
    m_repeat = new QComboBox;
    m_repeat->addItems({"Once", "Over and over", "Over and over, mirrored"});
    m_repeat->setAccessibleName("Sideways");
    form->addRow("Sideways", m_repeat);
    m_front = new QCheckBox("In front of the characters");
    form->addRow(QString(), m_front);
    right->addWidget(m_settings);
    m_note = new QLabel;
    m_note->setProperty("muted", true);
    m_note->setWordWrap(true);
    right->addWidget(m_note);
    right->addStretch();
    all->addLayout(right);

    auto* v = new QVBoxLayout(this);
    v->addLayout(all, 1);
    auto* last = new QHBoxLayout;
    m_name = new QLineEdit("Background");
    m_name->setAccessibleName("Name of the background");
    m_name->setMaximumWidth(220);
    last->addWidget(new QLabel("Name"));
    last->addWidget(m_name);
    m_lock = new QCheckBox("Lock it, so it can't be moved by accident");
    m_lock->setChecked(true);
    last->addSpacing(12);
    last->addWidget(m_lock);
    last->addStretch();
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText("Add Background");
    box->button(QDialogButtonBox::Ok)->setProperty("primary", true);
    m_ok = box->button(QDialogButtonBox::Ok);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    last->addWidget(box);
    v->addLayout(last);

    connect(m_list, &QListWidget::currentRowChanged, this, [this] { refresh(); });
    connect(m_list->model(), &QAbstractItemModel::rowsMoved, this, [this] {
        QList<Background::Layer> next;
        for (int i = 0; i < m_list->count(); ++i)
            next.append(m_layers[m_list->item(i)->data(Qt::UserRole).toInt()]);
        const int row = m_list->currentRow();
        m_layers = next;
        QTimer::singleShot(0, this, [this, row] { // (not while the list is still moving it)
            changed();
            setRow(row);
        });
    });
    auto set = [this](const std::function<void(Background::Layer&)>& change) {
        const int i = m_list->currentRow();
        if (m_filling || i < 0 || i >= count())
            return;
        change(m_layers[i]);
        refresh();
    };
    connect(m_speed, &QDoubleSpinBox::valueChanged, this, [=](double x) {
        set([&](Background::Layer& l) {
            l.speed = x / 100;
            m_own = true;
        });
    });
    connect(m_repeat, &QComboBox::activated, this, [set](int r) { set([&](Background::Layer& l) { l.repeat = Part::Repeat(r); }); });
    connect(m_front, &QCheckBox::toggled, this, [=](bool on) {
        set([&](Background::Layer& l) {
            l.front = on;
            l.speed = on ? std::max(l.speed, 1.5) : std::min(l.speed, 1.0);
            m_own = true;
        });
    });
    connect(&m_timer, &QTimer::timeout, this, [this] { // from side to side
        if (m_try.scenes.isEmpty() || m_layers.isEmpty())
            return;
        m_at += 0.05;
        Scene& s = m_try.scenes[0];
        s.camera.keys = {Camera::Key{1, {std::sin(m_at) * m_try.size.width() * 0.35, 0}, 1, 0, Pose::Hold}};
        m_picture->setPixmap(QPixmap::fromImage(renderFrame(s, 1, m_try.size, m_try.size.scaled(m_picture->size(), Qt::KeepAspectRatio), true)));
    });
    fill();
}

void BackgroundDialog::addFiles(const QStringList& files)
{
    QStringList problems;
    const bool first = m_layers.isEmpty();
    const QSet<QString> known = m_single;
    for (const QString& file : files) {
        const QString name = QFileInfo(file).completeBaseName();
        QFile f(file);
        if (f.open(QIODevice::ReadOnly) && Psd::isPsd(f.peek(4))) {
            Psd::File psd;
            QString why;
            if (!Psd::read(f.readAll(), &psd, &why)) {
                problems << QFileInfo(file).fileName() + ": " + why;
                continue;
            }
            LayersDialog d(psd, name); // (every layer or group becomes one picture)
            for (int i = 0; i < psd.layers.size(); ++i)
                if (psd.layers[i].group)
                    d.setGroup(i, LayersDialog::OnePicture);
            for (const Part& p : d.parts(m_into)) {
                Background::Layer l;
                l.name = p.name;
                l.drawing = p.drawings.value(0);
                l.opacity = p.poses[0].opacity;
                l.hidden = p.hidden;
                if (l.drawing && l.drawing->image.width() >= psd.size.width() * 0.9)
                    l.repeat = Part::Mirrored;
                if (l.drawing)
                    m_layers.append(l);
            }
            m_size = m_size.expandedTo(psd.size);
            if (first)
                m_name->setText(name);
            continue;
        }
        QImageReader r(file);
        r.setAutoTransform(true);
        QImage img = r.read();
        if (img.isNull()) {
            problems << QFileInfo(file).fileName() + ": " + r.errorString();
            continue;
        }
        if (img.colorSpace().isValid())
            img.convertToColorSpace(QColorSpace::SRgb);
        Background::Layer l;
        l.name = name;
        l.drawing = Drawing::fromImage(name, img);
        if (l.drawing) {
            m_layers.append(l);
            m_single.insert(l.drawing->id);
        }
        m_size = m_size.expandedTo(img.size());
    }
    for (Background::Layer& l : m_layers) // (or its end would show as soon as the camera moves)
        if (!known.contains(l.drawing->id) && m_single.contains(l.drawing->id) && l.drawing->image.width() > m_size.width() * 0.6)
            l.repeat = Part::Mirrored;
    changed();
    setRow(0);
    if (!problems.isEmpty())
        QMessageBox::warning(this, "New Background", "This could not be opened:\n\n" + problems.join('\n'));
}

void BackgroundDialog::changed()
{
    for (Background::Layer& l : m_layers) { // different sizes: all stand on the lower edge, in the middle
        const QPoint at((m_size.width() - l.drawing->image.width()) / 2, m_size.height() - l.drawing->image.height());
        if (m_single.contains(l.drawing->id) && l.drawing->at != at)
            l.drawing = Drawing::fromImage(l.drawing->name, l.drawing->image, l.drawing->id, at);
    }
    if (!m_own) { // evenly from the front to the back
        const QList<double> s = Background::speeds(count());
        for (int i = 0; i < count(); ++i)
            m_layers[i].speed = s[i];
    }
    fill();
}

void BackgroundDialog::fill()
{
    m_filling = true;
    m_list->clear();
    for (int i = 0; i < count(); ++i) {
        const Background::Layer& l = m_layers[i];
        auto* item = new QListWidgetItem(QIcon(QPixmap::fromImage(l.drawing->image.scaled(128, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation))), l.name);
        item->setData(Qt::UserRole, i);
        item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
        m_list->addItem(item);
    }
    m_filling = false;
    refresh();
}

void BackgroundDialog::setRow(int row) { m_list->setCurrentRow(row); }

void BackgroundDialog::refresh()
{
    if (m_filling)
        return;
    m_filling = true;
    const int i = m_list->currentRow();
    const bool any = i >= 0 && i < count();
    for (int k = 0; k < m_list->count() && k < count(); ++k)
        m_list->item(k)->setText(QString("%1\n%2%").arg(m_layers[k].name).arg(std::lround(m_layers[k].speed * 100)));
    m_settings->setEnabled(any);
    if (any) {
        m_speed->setValue(m_layers[i].speed * 100);
        m_repeat->setCurrentIndex(m_layers[i].repeat);
        m_front->setChecked(m_layers[i].front);
    }
    m_ok->setEnabled(count() > 0);
    m_note->setText(count() == 0 ? QString("The first one in the list is in front.") : "Drag in the list to change what is in front. All of this can be changed later in the Scene panel.");
    m_filling = false;
    if (count() == 0) {
        m_timer.stop();
        m_picture->setPixmap({});
        m_picture->setText("The preview shows here");
        return;
    }
    m_try = m_into;
    put(&m_try);
    m_timer.start(40);
}

QString BackgroundDialog::put(Project* p) const
{
    return Background::add(p, m_name->text().trimmed().isEmpty() ? QString("Background") : m_name->text().trimmed(), m_layers, m_size, m_lock->isChecked());
}

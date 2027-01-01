#include "TurnDialog.h"

#include "Character.h"
#include "Psd.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

using namespace Asp;

static QLabel* text(const QString& t, bool muted)
{
    auto* l = new QLabel(t);
    l->setWordWrap(true);
    l->setProperty("muted", muted);
    return l;
}

TurnDialog::TurnDialog(const Scene& s, int part, const QString& folder, QWidget* parent) : QDialog(parent), m_folder(folder)
{
    setWindowTitle("Turnaround from Drawings");
    setMinimumWidth(520);
    auto* v = new QVBoxLayout(this);
    v->setSpacing(10);
    v->addWidget(text("Your character is drawn from the front. Add the same head as it looks turned halfway and from the side, and the drawings turn into each other.", false));
    auto* form = new QFormLayout;
    m_part = new QComboBox;
    m_part->setAccessibleName("What turns");
    const int root = Character::rootOf(s, part), head = Character::find(s, root, "head");
    for (int i : s.family(root))
        if (!s.parts[i].solid)
            m_part->addItem(s.parts[i].name, s.parts[i].id);
    m_part->setCurrentIndex(std::max(0, m_part->findData(s.parts[head >= 0 ? head : part].id)));
    form->addRow("What turns", m_part);
    v->addLayout(form);
    auto* row = new QHBoxLayout;
    for (int i = 0; i < 2; ++i) {
        auto* c = new QVBoxLayout;
        auto* title = new QLabel(i ? "From the side" : "Turned halfway");
        QFont bold = font();
        bold.setBold(true);
        title->setFont(bold);
        c->addWidget(title);
        m_picture[i] = new QLabel;
        m_picture[i]->setFixedHeight(150);
        m_picture[i]->setAlignment(Qt::AlignCenter);
        m_picture[i]->setFrameShape(QFrame::StyledPanel);
        c->addWidget(m_picture[i]);
        m_name[i] = text("", true);
        c->addWidget(m_name[i]);
        auto* b = new QPushButton("Choose Picture…");
        b->setAccessibleName(i ? "Choose side picture" : "Choose halfway picture");
        c->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, i] {
            const QString f = QFileDialog::getOpenFileName(this, i ? "From the Side" : "Turned Halfway", m_folder, "Pictures (*.psd *.psb *.png *.webp *.bmp *.jpg *.jpeg)");
            if (f.isEmpty())
                return;
            m_folder = QFileInfo(f).absolutePath();
            QSettings().setValue("paths/pictures", m_folder);
            setFile(i, f);
        });
        row->addLayout(c, 1);
    }
    v->addLayout(row);
    auto* more = new QFormLayout;
    m_way = new QComboBox;
    m_way->addItems({"to the left", "to the right"});
    m_way->setAccessibleName("In these pictures it looks");
    more->addRow("In these pictures it looks", m_way);
    v->addLayout(more);
    m_both = new QCheckBox("Mirror them for the other side");
    m_both->setChecked(true);
    v->addWidget(m_both);
    v->addWidget(text("Best is a layered file (.psd) whose layers have the same names as the parts in the timeline: head, left eye, mouth... Then it can still blink and speak. "
                      "A plain picture with a see-through background works too: then the whole head is one drawing. One of the two pictures is enough to start with.", true));
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_ok = box->button(QDialogButtonBox::Ok);
    m_ok->setText("Make the Turn");
    m_ok->setProperty("primary", true);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(box);
    setFile(0, {});
    setFile(1, {});
}

QString TurnDialog::part() const { return m_part->currentData().toString(); }
bool TurnDialog::toTheLeft() const { return m_way->currentIndex() == 0; }
bool TurnDialog::bothSides() const { return m_both->isChecked(); }

void TurnDialog::setFile(int view, const QString& file)
{
    m_file[view] = file;
    m_name[view]->setText(file.isEmpty() ? QString("No picture yet") : QFileInfo(file).fileName());
    m_ok->setEnabled(!m_file[0].isEmpty() || !m_file[1].isEmpty());
    m_picture[view]->clear();
    if (file.isEmpty())
        return;
    QImage all;
    QFile f(file);
    if (f.open(QIODevice::ReadOnly) && Psd::isPsd(f.peek(4))) {
        Psd::File psd;
        QString why;
        if (Psd::read(f.readAll(), &psd, &why)) {
            all = QImage(psd.size, QImage::Format_ARGB32_Premultiplied);
            all.fill(Qt::transparent);
            QPainter p(&all);
            for (int i = int(psd.layers.size()) - 1; i >= 0; --i)
                if (psd.layers[i].parent < 0 && psd.layers[i].visible) {
                    QPoint at;
                    const QImage img = Psd::flat(psd, i, &at);
                    p.setOpacity(psd.layers[i].opacity);
                    p.drawImage(at, img);
                }
        }
    } else {
        all = QImage(file);
    }
    if (!all.isNull()) {
        const qreal r = devicePixelRatioF();
        QPixmap pix = QPixmap::fromImage(all.scaled(QSize(220, 140) * r, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pix.setDevicePixelRatio(r);
        m_picture[view]->setPixmap(pix);
    }
}

#include "Dialogs.h"

#include "Render.h"
#include "Theme.h"
#include "Video.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTabWidget>
#include <QTextBrowser>
#include <QThread>
#include <QTimer>
#include <QValidator>
#include <QVBoxLayout>

#include <atomic>
#include <cmath>
#include <limits>

using namespace Asp;

namespace {
QSpinBox* spin(int min, int max, int value, const QString& suffix = {})
{
    auto* s = new QSpinBox;
    s->setRange(min, max);
    s->setValue(value);
    s->setSuffix(suffix);
    return s;
}
QLabel* muted(const QString& text)
{
    auto* l = new QLabel(text);
    l->setProperty("muted", true);
    l->setWordWrap(true);
    return l;
}
QDialogButtonBox* buttons(QDialog* d, const QString& ok)
{
    auto* b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    b->button(QDialogButtonBox::Ok)->setText(ok);
    b->button(QDialogButtonBox::Ok)->setProperty("primary", true);
    b->button(QDialogButtonBox::Ok)->setIcon({});
    b->button(QDialogButtonBox::Cancel)->setIcon({});
    QObject::connect(b, &QDialogButtonBox::accepted, d, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, d, &QDialog::reject);
    return b;
}
QString seconds(double s) { return s < 60 ? QString::number(s, 'f', 2) + " seconds" : QString("%1 min %2 s").arg(int(s) / 60).arg(int(s) % 60); }
} // namespace

QComboBox* rateBox(const Rate& r)
{
    auto* b = new QComboBox;
    b->setEditable(true);
    b->addItems({"8", "10", "12", "15", "23.976", "24", "25", "29.97", "30", "50", "60"});
    auto* v = new QDoubleValidator(1, 120, 3, b);
    v->setLocale(QLocale::c());
    b->setValidator(v);
    b->setCurrentText(r.text());
    return b;
}
Rate rateOf(const QComboBox* b)
{
    const double v = b->currentText().toDouble();
    return Rate::from(v > 0 ? v : 12);
}

NewDialog::NewDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle("New Animation");
    m_gif = new QRadioButton("GIF or short clip");
    m_video = new QRadioButton("Video");
    m_size = new QComboBox;
    m_size->addItem("800 × 600", QSize(800, 600));
    m_size->addItem("720p  (1280 × 720)", QSize(1280, 720));
    m_size->addItem("1080p  (1920 × 1080)", QSize(1920, 1080));
    m_size->addItem("4K  (3840 × 2160)", QSize(3840, 2160));
    m_size->addItem("Square  (1080 × 1080)", QSize(1080, 1080));
    m_size->addItem("Phone  (1080 × 1920)", QSize(1080, 1920));
    m_size->addItem("Own size", QSize());
    m_w = spin(16, 8192, 800);
    m_h = spin(16, 8192, 600);
    m_len = spin(1, 100000, 24, " frames");
    m_rate = rateBox({12, 1});
    m_time = muted("");
    auto* kind = new QHBoxLayout;
    kind->addWidget(m_gif);
    kind->addWidget(m_video);
    kind->addStretch();
    auto* wh = new QHBoxLayout;
    wh->addWidget(m_w);
    wh->addWidget(new QLabel("×"));
    wh->addWidget(m_h);
    wh->addWidget(new QLabel("pixels"));
    wh->addStretch();
    auto* f = new QFormLayout;
    f->setVerticalSpacing(10);
    f->addRow("For", kind);
    f->addRow("Size", m_size);
    f->addRow("", wh);
    f->addRow("Frames per second", m_rate);
    f->addRow("Length", m_len);
    f->addRow("", m_time);
    auto* v = new QVBoxLayout(this);
    v->addLayout(f);
    v->addWidget(buttons(this, "Create"));
    connect(m_size, &QComboBox::activated, this, [this] {
        const QSize s = m_size->currentData().toSize();
        if (s.isValid()) {
            m_w->setValue(s.width());
            m_h->setValue(s.height());
        }
    });
    auto own = [this] {
        const int i = m_size->findData(QSize(m_w->value(), m_h->value()));
        m_size->setCurrentIndex(i >= 0 ? i : m_size->count() - 1);
    };
    connect(m_w, &QSpinBox::valueChanged, this, own);
    connect(m_h, &QSpinBox::valueChanged, this, own);
    auto time = [this] { m_time->setText("Plays for " + seconds(m_len->value() / rateOf(m_rate).fps()) + ". You can change all of this later."); };
    connect(m_len, &QSpinBox::valueChanged, this, time);
    connect(m_rate, &QComboBox::currentTextChanged, this, time);
    connect(m_gif, &QRadioButton::toggled, this, [this](bool gif) { preset(!gif); });
    m_gif->setChecked(true);
    time();
}

void NewDialog::preset(bool video)
{
    m_rate->setCurrentText(video ? "24" : "12");
    m_len->setValue(video ? 120 : 24);
    m_w->setValue(video ? 1920 : 800);
    m_h->setValue(video ? 1080 : 600);
}

Project NewDialog::project() const { return Project::blank({m_w->value(), m_h->value()}, rateOf(m_rate), m_len->value()); }

SaveDialog::SaveDialog(const QString& name, const QString& where, QWidget* parent) : QDialog(parent)
{
    setWindowTitle("Save Project");
    m_name = new QLineEdit(name);
    m_where = new QLineEdit(QDir::toNativeSeparators(where));
    m_note = muted("");
    m_note->setMinimumWidth(420);
    m_note->setMinimumHeight(54);
    m_note->setAlignment(Qt::AlignTop);
    auto* browse = new QPushButton("Browse…");
    browse->setAutoDefault(false);
    auto* row = new QHBoxLayout;
    row->addWidget(m_where);
    row->addWidget(browse);
    auto* f = new QFormLayout;
    f->addRow("Name", m_name);
    f->addRow("Save in", row);
    auto* v = new QVBoxLayout(this);
    v->addLayout(f);
    v->addWidget(m_note);
    auto* b = buttons(this, "Save");
    m_ok = b->button(QDialogButtonBox::Ok);
    v->addWidget(b);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, "Save in", m_where->text());
        if (!d.isEmpty())
            m_where->setText(QDir::toNativeSeparators(d));
    });
    connect(m_name, &QLineEdit::textChanged, this, &SaveDialog::check);
    connect(m_where, &QLineEdit::textChanged, this, &SaveDialog::check);
    m_name->selectAll();
    check();
}

QString SaveDialog::file() const
{
    const QString n = m_name->text().trimmed();
    return QDir::cleanPath(QDir::fromNativeSeparators(m_where->text().trimmed()) + "/" + n + "/" + n + ".asplus");
}

void SaveDialog::check()
{
    const QString n = m_name->text().trimmed(), dir = QFileInfo(file()).absolutePath();
    static const QRegularExpression bad(R"([<>:"/\\|?*\x00-\x1f]|\.$|^(con|prn|aux|nul|com\d|lpt\d)(\..*)?$)", QRegularExpression::CaseInsensitiveOption);
    QString why;
    if (n.isEmpty())
        why = "Give your project a name.";
    else if (n.contains(bad))
        why = "This name can't be used for a folder. Leave out characters such as : / \\ ? * and a dot at the end.";
    else if (!QDir::isAbsolutePath(QDir::fromNativeSeparators(m_where->text().trimmed())))
        why = "Choose a folder to save in.";
    else if (QFileInfo::exists(dir) && !QDir(dir).isEmpty())
        why = "There is already a folder with this name here. Choose another name.";
    m_ok->setEnabled(why.isEmpty());
    m_note->setText(why.isEmpty() ? "The project gets a folder of its own: " + QDir::toNativeSeparators(dir) + "\nTo give it to someone, send the whole folder." : why);
}

void SaveDialog::accept()
{
    if (!QDir().mkpath(QFileInfo(file()).absolutePath())) {
        QMessageBox::warning(this, "Save Project", "The folder can't be made there. Choose another place, for example your Documents folder.");
        return;
    }
    QDialog::accept();
}

SizeDialog::SizeDialog(const QSize& s, QWidget* parent) : QDialog(parent)
{
    setWindowTitle("Picture Size");
    m_w = spin(16, 8192, s.width(), " pixels");
    m_h = spin(16, 8192, s.height(), " pixels");
    auto* f = new QFormLayout;
    f->addRow("Width", m_w);
    f->addRow("Height", m_h);
    auto* v = new QVBoxLayout(this);
    v->addLayout(f);
    v->addWidget(muted("Room is added or cut off evenly on all sides. The parts keep their size."));
    v->addWidget(buttons(this, "Change"));
}
QSize SizeDialog::size() const { return {m_w->value(), m_h->value()}; }

SpeedDialog::SpeedDialog(const Rate& r, QWidget* parent) : QDialog(parent)
{
    setWindowTitle("Speed");
    m_rate = rateBox(r);
    m_keep = new QCheckBox("Keep the movement the same length");
    m_keep->setChecked(true);
    auto* f = new QFormLayout;
    f->addRow("Frames per second", m_rate);
    auto* v = new QVBoxLayout(this);
    v->addLayout(f);
    v->addWidget(m_keep);
    v->addWidget(muted("On: poses move to other frames, and everything still takes as long as before. With fewer frames per second, poses that are very close together can become one.\n"
                       "Off: poses stay in their frames, and the animation plays faster or slower."));
    v->addWidget(buttons(this, "Change"));
    setMinimumWidth(400);
}
Rate SpeedDialog::rate() const { return rateOf(m_rate); }
bool SpeedDialog::keepTime() const { return m_keep->isChecked(); }

ExportDialog::ExportDialog(const Project& p, QWidget* parent) : QDialog(parent), m_p(p)
{
    setWindowTitle("Save GIF or Video");
    const Scene& s = p.scenes[0];
    m_gif = new QRadioButton("Animated GIF");
    m_mp4 = new QRadioButton("Video (MP4)");
    auto* kind = new QHBoxLayout;
    kind->addWidget(m_gif);
    kind->addWidget(m_mp4);
    kind->addStretch();
    m_size = new QComboBox;
    m_frames = new QComboBox;
    m_frames->addItem(QString("Whole animation (%1 frames)").arg(s.length));
    if (s.loopStart > 1 || s.loopStop < s.length)
        m_frames->addItem(QString("Only frames %1 to %2").arg(s.loopStart).arg(s.loopStop));
    m_quality = new QComboBox;
    m_quality->addItems({"Smaller file", "Good", "Best"});
    m_quality->setCurrentIndex(1);
    m_loops = new QComboBox;
    m_loops->addItem("Forever", 0);
    m_loops->addItem("Once", 1);
    m_loops->addItem("3 times", 3);
    m_clear = new QCheckBox("Leave out the background");
    m_edge = new QPushButton("Edge color…");
    m_edge->setToolTip("A GIF can't hold soft edges on a see-through background. They are mixed with this color:\nchoose the color of the page the GIF will be on.");
    m_blend = new QCheckBox("Smooth color blends with fine dots");
    m_blend->setChecked(true);
    m_note = muted("");
    m_note->setMinimumWidth(400);
    m_note->setMinimumHeight(56);
    m_note->setAlignment(Qt::AlignTop);
    auto* clear = new QHBoxLayout;
    clear->addWidget(m_clear);
    clear->addWidget(m_edge);
    clear->addStretch();
    auto* f = new QFormLayout;
    f->setVerticalSpacing(10);
    f->addRow("Save as", kind);
    f->addRow("Size", m_size);
    f->addRow("Frames", m_frames);
    auto* lq = new QLabel("Quality");
    f->addRow(lq, m_quality);
    auto* ll = new QLabel("Plays");
    f->addRow(ll, m_loops);
    f->addRow("", clear);
    f->addRow("", m_blend);
    m_gifOnly = {ll, m_loops, m_clear, m_edge, m_blend};
    m_mp4Only = {lq, m_quality};
    auto* v = new QVBoxLayout(this);
    v->addLayout(f);
    v->addWidget(m_note);
    v->addWidget(buttons(this, "Save…"));
    connect(m_gif, &QRadioButton::toggled, this, [this] {
        m_size->clear();
        const QSize s = m_p.size;
        auto add = [&](const QString& name, QSize size) { m_size->addItem(QString("%1  (%2 × %3)").arg(name).arg(size.width()).arg(size.height()), size); };
        if (m_gif->isChecked()) {
            add("As in the project", s);
            for (int pc : {75, 50, 25})
                add(QString("%1%").arg(pc), {std::max(1, s.width() * pc / 100), std::max(1, s.height() * pc / 100)});
        } else {
            add("As in the project", Video::fitted(s, {}));
            const bool tall = s.height() > s.width();
            for (auto [name, a, b] : {std::tuple{"720p", 1280, 720}, {"1080p", 1920, 1080}, {"4K", 3840, 2160}})
                add(name, Video::fitted(s, tall ? QSize(b, a) : QSize(a, b)));
        }
        refresh();
    });
    connect(m_size, &QComboBox::currentIndexChanged, this, &ExportDialog::refresh);
    connect(m_frames, &QComboBox::currentIndexChanged, this, &ExportDialog::refresh);
    connect(m_clear, &QCheckBox::toggled, this, &ExportDialog::refresh);
    connect(m_edge, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_edgeColor, this, "Edge color");
        if (c.isValid())
            m_edgeColor = c;
        refresh();
    });
    m_edgeColor = s.background;
    // What the project was made for comes first: up to 15 frames a second counts as a GIF.
    (p.rate.fps() <= 15 ? m_gif : m_mp4)->setChecked(true);
    if (!m_size->count())
        emit m_gif->toggled(m_gif->isChecked());
}

ExportDialog::Choice ExportDialog::choice() const
{
    const Scene& s = m_p.scenes[0];
    Choice c;
    c.video = m_mp4->isChecked();
    c.size = m_size->currentData().toSize();
    const bool part = m_frames->currentIndex() == 1;
    c.from = part ? s.loopStart : 1;
    c.count = part ? s.loopStop - s.loopStart + 1 : s.length;
    c.quality = m_quality->currentIndex();
    c.gif.transparent = m_clear->isChecked();
    c.gif.edge = c.gif.transparent ? m_edgeColor : s.background;
    c.gif.blend = m_blend->isChecked();
    c.gif.loops = m_loops->currentData().toInt();
    return c;
}

void ExportDialog::refresh()
{
    const bool gif = m_gif->isChecked();
    for (QWidget* w : m_gifOnly)
        w->setVisible(gif);
    for (QWidget* w : m_mp4Only)
        w->setVisible(!gif);
    m_edge->setEnabled(m_clear->isChecked());
    QPixmap swatch(14, 14);
    swatch.fill(m_edgeColor);
    m_edge->setIcon(swatch);
    const Choice c = choice();
    const double time = c.count / m_p.rate.fps();
    QString t = "Plays for " + seconds(time) + ".";
    if (gif && double(c.size.width()) * c.size.height() * c.count > 400e6)
        t += " This will be a very large GIF. A video would be much smaller and look better.";
    else if (gif && Gif::frameStep(m_p.rate) > 1)
        t += " Browsers slow down GIFs above 50 frames per second, so only some of the frames are saved. The length stays the same.";
    if (!gif)
        t += " A video can't have a see-through background.";
    m_note->setText(t);
}

bool runExport(const Project& project, const ExportDialog::Choice& c, const QString& file, QWidget* parent)
{
    QDialog d(parent);
    d.setWindowTitle(c.video ? "Saving Video" : "Saving GIF");
    d.setWindowModality(Qt::ApplicationModal);
    auto* v = new QVBoxLayout(&d);
    auto* label = new QLabel("Drawing frames…");
    auto* bar = new QProgressBar;
    bar->setMinimumWidth(380);
    auto* stop = new QPushButton("Cancel");
    v->addWidget(label);
    v->addWidget(bar);
    v->addWidget(stop, 0, Qt::AlignRight);

    std::atomic<int> done{0};
    std::atomic<bool> cancel{false}, ok{false};
    QString error;
    const Scene scene = project.scenes[0];
    const int total = c.video ? c.count : c.count + std::min(60, c.count); // (a GIF looks at some frames twice)
    bar->setRange(0, total);
    auto frame = [&](int i) {
        if (cancel)
            return QImage();
        const QImage img = renderFrame(scene, c.from + i, project.size, c.size, c.video || !c.gif.transparent);
        ++done;
        return img;
    };
    QThread* work = QThread::create([&] {
        ok = c.video ? Video::writeMp4(file, c.count, project.rate, c.size, c.quality, frame, &error)
                     : Gif::write(file, c.count, project.rate, c.gif, frame, &error);
    });
    QTimer tick;
    QObject::connect(&tick, &QTimer::timeout, &d, [&] {
        bar->setValue(std::min<int>(done, total));
        if (done >= c.count && c.video)
            label->setText("Finishing the video…");
    });
    QObject::connect(stop, &QPushButton::clicked, &d, &QDialog::reject);
    QObject::connect(&d, &QDialog::rejected, &d, [&] { cancel = true; });
    QObject::connect(work, &QThread::finished, &d, &QDialog::accept);
    tick.start(100);
    work->start();
    d.exec();
    work->wait();
    delete work;
    if (!ok && !cancel)
        QMessageBox::warning(parent, "Save GIF or Video", "The file could not be saved.\n\n" + error);
    return ok;
}

AboutDialog::AboutDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle("About AnimationStationPlus");
    resize(640, 520);
    auto* icon = new QLabel;
    QPixmap pix(":/app.png");
    pix = pix.scaled(QSize(96, 96) * devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    pix.setDevicePixelRatio(devicePixelRatioF());
    icon->setPixmap(pix);
    auto* text = new QLabel(QString("<p style='font-size:18px'><b>AnimationStationPlus</b></p><p>Version %1</p><p>Created by Jason P<br>Coding by Claude AI by Anthropic</p>"
                                    "<p>Free and open source: <a href='https://github.com/yellmourn/AnimationStationPlus'>github.com/yellmourn/AnimationStationPlus</a></p>")
                                .arg(QCoreApplication::applicationVersion()));
    text->setOpenExternalLinks(true);
    text->setWordWrap(true);
    auto* top = new QHBoxLayout;
    top->addWidget(icon, 0, Qt::AlignTop);
    top->addSpacing(12);
    top->addWidget(text, 1);
    auto* tabs = new QTabWidget;
    auto page = [&](const QString& title, const QString& file, bool html) {
        auto* b = new QTextBrowser;
        QFile f(file);
        if (f.open(QIODevice::ReadOnly)) {
            const QString t = QString::fromUtf8(f.readAll());
            html ? b->setHtml(t) : b->setPlainText(t);
        }
        b->setOpenExternalLinks(true);
        tabs->addTab(b, title);
    };
    page("Parts by others", ":/licenses/others.html", true);
    page("This program (GPL 3.0)", ":/licenses/gpl-3.0.txt", false);
    page("LGPL 3.0", ":/licenses/lgpl-3.0.txt", false);
    auto* close = new QPushButton("Close");
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    auto* v = new QVBoxLayout(this);
    v->addLayout(top);
    v->addWidget(tabs, 1);
    v->addWidget(close, 0, Qt::AlignRight);
}

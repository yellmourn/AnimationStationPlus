#include "SoundPanel.h"

#include "Character.h"
#include "Lips.h"
#include "Starter.h"
#include "Theme.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QThread>
#include <QToolButton>
#include <QVBoxLayout>

#include <atomic>
#include <cmath>

using namespace Asp;

namespace {
QLabel* muted(const QString& t)
{
    auto* l = new QLabel(t);
    l->setProperty("muted", true);
    l->setWordWrap(true);
    return l;
}
QString time(double s) { return QString("%1:%2").arg(int(s) / 60).arg(std::fmod(s, 60), 4, 'f', 1, '0'); }
} // namespace

bool runWork(QWidget* parent, const QString& title, const std::function<void(const std::function<bool(double)>&)>& work)
{
    QDialog d(parent);
    d.setWindowTitle(title);
    d.setWindowModality(Qt::ApplicationModal);
    auto* v = new QVBoxLayout(&d);
    auto* bar = new QProgressBar;
    bar->setMinimumWidth(360);
    bar->setRange(0, 0);
    bar->setTextVisible(false);
    auto* stop = new QPushButton("Cancel");
    v->addWidget(new QLabel(title + "…"));
    v->addWidget(bar);
    v->addWidget(stop, 0, Qt::AlignRight);
    std::atomic<bool> cancel{false};
    std::atomic<int> far{0};
    QThread* t = QThread::create([&] {
        work([&](double p) {
            far = int(p * 1000);
            return !cancel;
        });
    });
    QTimer tick;
    QObject::connect(&tick, &QTimer::timeout, &d, [&] {
        if (far > 0) {
            bar->setRange(0, 1000);
            bar->setValue(far);
        }
    });
    QObject::connect(stop, &QPushButton::clicked, &d, [&] { cancel = true; stop->setEnabled(false); });
    QObject::connect(&d, &QDialog::rejected, &d, [&] { cancel = true; });
    QObject::connect(t, &QThread::finished, &d, &QDialog::accept);
    tick.start(100);
    t->start();
    d.exec();
    t->wait();
    delete t;
    return !cancel;
}

int mouthOf(const Document& doc)
{
    const Scene& s = doc.scene();
    const int i = doc.selected();
    auto is = [&](int k) { return !s.parts[k].mouth.isEmpty(); };
    if (i >= 0) {
        if (is(i))
            return i;
        for (int k : s.family(Character::rootOf(s, i)))
            if (is(k))
                return k;
    }
    int only = -1;
    for (int k = 0; k < s.parts.size(); ++k)
        if (is(k)) {
            if (only >= 0)
                return -1; // whose?
            only = k;
        }
    return only;
}

QPixmap mouthPicture(const Drawing& d, const QSize& size, qreal ratio)
{
    QPixmap pix(size * ratio);
    pix.setDevicePixelRatio(ratio);
    pix.fill(QColor("#e9ebed"));
    if (d.empty())
        return pix;
    const double k = std::min({(size.width() - 6.0) / d.image.width(), (size.height() - 4.0) / d.image.height(), 2.0});
    int level = 0;
    const QImage small = d.reduced(k * ratio, &level);
    QPainter q(&pix);
    q.setRenderHint(QPainter::SmoothPixmapTransform);
    const QSizeF s = QSizeF(d.image.size()) * k;
    q.drawImage(QRectF(QPointF((size.width() - s.width()) / 2, (size.height() - s.height()) / 2), s), small);
    return pix;
}

// ------------------------------------------------------------------------------------------------------------- panel

SoundPanel::SoundPanel(Document* doc, const std::function<QAction*(const QString&)>& command, QWidget* parent) : QWidget(parent), m_doc(doc)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(12, 10, 12, 10);
    v->setSpacing(7);
    auto row = [&](const QStringList& ids, QBoxLayout* to, bool text = true) {
        auto* h = new QHBoxLayout;
        h->setSpacing(4);
        for (const QString& id : ids) {
            auto* b = new QToolButton;
            b->setDefaultAction(command(id));
            b->setToolButtonStyle(text ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
            h->addWidget(b);
        }
        h->addStretch();
        to->addLayout(h);
    };
    row({"sound-import", "sound-record"}, v);
    m_title = new QLabel;
    m_title->setWordWrap(true);
    v->addWidget(m_title);
    m_some = new QWidget;
    auto* some = new QVBoxLayout(m_some);
    some->setContentsMargins(0, 0, 0, 0);
    some->setSpacing(6);
    auto* g = new QGridLayout;
    g->setVerticalSpacing(5);
    m_kind = new QComboBox;
    m_kind->addItems({"Music", "Voice", "Effect"});
    m_kind->setAccessibleName("Kind of sound");
    m_muted = new QCheckBox("Mute");
    g->addWidget(new QLabel("This row is"), 0, 0);
    g->addWidget(m_kind, 0, 1);
    g->addWidget(m_muted, 0, 2);
    m_volume = new QSlider(Qt::Horizontal);
    m_volume->setRange(0, 200);
    m_volume->setPageStep(10);
    m_volume->setAccessibleName("Volume");
    m_loud = new QLabel;
    m_loud->setMinimumWidth(38);
    g->addWidget(new QLabel("Volume"), 1, 0);
    g->addWidget(m_volume, 1, 1);
    g->addWidget(m_loud, 1, 2);
    auto fade = [](const QString& name) {
        auto* s = new QDoubleSpinBox;
        s->setRange(0, 600);
        s->setDecimals(1);
        s->setSingleStep(0.1);
        s->setSuffix(" s");
        s->setKeyboardTracking(false);
        s->setAccessibleName(name);
        return s;
    };
    m_in = fade("Gets louder at the start");
    m_out = fade("Gets quieter at the end");
    auto* fades = new QHBoxLayout;
    fades->addWidget(m_in);
    fades->addWidget(new QLabel(" out "));
    fades->addWidget(m_out);
    fades->addStretch();
    g->addWidget(new QLabel("Fade in"), 2, 0);
    g->addLayout(fades, 2, 1, 1, 2);
    g->setColumnStretch(1, 1);
    some->addLayout(g);
    row({"sound-split", "sound-delete", "sound-length"}, some);
    v->addWidget(m_some);
    auto* line = new QFrame;
    line->setObjectName("toolLine");
    line->setFixedHeight(1);
    v->addWidget(line);
    m_mouthTitle = new QLabel;
    m_mouthTitle->setWordWrap(true);
    v->addWidget(m_mouthTitle);
    row({"lips"}, v);
    m_shapes = new QWidget;
    auto* sh = new QVBoxLayout(m_shapes);
    sh->setContentsMargins(0, 0, 0, 0);
    sh->setSpacing(5);
    auto* grid = new QGridLayout;
    grid->setSpacing(3);
    for (int i = 0; i < Lips::kShapes; ++i) {
        auto* b = new QToolButton;
        b->setCheckable(true);
        b->setIconSize({46, 32});
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setText(Lips::kind(i).name);
        b->setToolTip(QString("%1: %2").arg(Lips::kind(i).name, Lips::kind(i).sounds));
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(b, &QToolButton::clicked, this, [this, i] { shape(i); });
        grid->addWidget(b, i / 3, i % 3);
        m_mouths.append(b);
    }
    sh->addLayout(grid);
    m_next = new QCheckBox("Then go to the next frame");
    sh->addWidget(m_next);
    v->addWidget(m_shapes);
    v->addStretch();

    connect(m_kind, &QComboBox::activated, this, [this](int k) { edit("Kind of Sound", {}, [k](SoundTrack& t, Clip&) {
            const char* const names[] = {"Music", "Voice", "Effect"};
            if (t.name.startsWith(names[t.kind])) // (it got its name from that)
                t.name.replace(0, int(qstrlen(names[t.kind])), names[k]);
            t.kind = SoundTrack::Kind(k);
        }); });
    connect(m_muted, &QCheckBox::toggled, this, [this](bool on) { edit(on ? "Mute Sound" : "Hear Sound", {}, [on](SoundTrack& t, Clip&) { t.muted = on; }); });
    connect(m_volume, &QSlider::valueChanged, this, [this](int x) { edit("Volume", "volume", [x](SoundTrack&, Clip& c) { c.volume = x / 100.0; }); });
    connect(m_in, &QDoubleSpinBox::valueChanged, this, [this](double x) { edit("Fade In", "fade-in", [x](SoundTrack&, Clip& c) { c.fadeIn = std::min(x, c.lasts()); }); });
    connect(m_out, &QDoubleSpinBox::valueChanged, this, [this](double x) { edit("Fade Out", "fade-out", [x](SoundTrack&, Clip& c) { c.fadeOut = std::min(x, c.lasts()); }); });
    for (auto signal : {&Document::changed, &Document::frameChanged, &Document::selectionChanged})
        connect(doc, signal, this, &SoundPanel::refresh);
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
        m_shown.clear();
        refresh();
    });
    refresh();
}

QSize SoundPanel::minimumSizeHint() const
{
    const QSize s = layout()->minimumSize();
    return {s.width(), std::max(s.height(), layout()->totalHeightForWidth(std::max(width(), s.width())))};
}

bool SoundPanel::event(QEvent* e)
{
    const bool done = QWidget::event(e);
    if (e->type() == QEvent::LayoutRequest || e->type() == QEvent::Resize) // (the scroll area doesn't notice by itself)
        QTimer::singleShot(0, this, &SoundPanel::fit);
    return done;
}

// As high as its rows need, or as the room there is
void SoundPanel::fit()
{
    layout()->activate(); // (or a row that just appeared may not count yet)
    const int high = std::max(minimumSizeHint().height(), parentWidget() ? parentWidget()->height() : 0);
    if (height() != high)
        resize(width(), high);
}

void SoundPanel::edit(const QString& name, const QString& key, const std::function<void(SoundTrack&, Clip&)>& change)
{
    if (m_filling)
        return;
    Project next = m_doc->project();
    int t = 0, c = 0;
    if (!next.scenes[0].findClip(m_doc->clip(), &t, &c))
        return;
    change(next.scenes[0].sounds[t], next.scenes[0].sounds[t].clips[c]);
    m_doc->apply(next, name, key.isEmpty() ? key : key + m_doc->clip());
}

void SoundPanel::shape(int which)
{
    const int i = mouthOf(*m_doc), f = m_doc->frame();
    if (i < 0 || m_doc->scene().parts[i].locked)
        return refresh();
    const int d = Lips::drawingFor(m_doc->scene().parts[i].mouth, which);
    if (d >= 0 && m_doc->scene().parts[i].drawingIndex(f) != d) {
        Project next = m_doc->project();
        next.scenes[0].parts[i].setDrawing(f, d);
        m_doc->apply(next, "Mouth Shape");
    }
    if (m_next->isChecked())
        m_doc->setFrame(f + 1);
    refresh();
}

void SoundPanel::refresh()
{
    if (m_paused)
        return;
    m_filling = true;
    const Scene& s = m_doc->scene();
    int t = 0, k = 0;
    const bool some = !m_doc->clip().isEmpty() && s.findClip(m_doc->clip(), &t, &k);
    m_some->setVisible(some);
    if (some) {
        const Clip& c = s.sounds[t].clips[k];
        const int a = c.start, z = a + c.frames(m_doc->project().rate) - 1;
        m_title->setText(QString("<b>%1</b>&nbsp;&nbsp;%2, frame %3 to %4%5").arg(c.sound->name.toHtmlEscaped(), time(c.lasts())).arg(a).arg(z)
                             .arg(!c.sound->data ? "<br>The file is missing, so nothing is heard." : z > s.length ? "<br>It is longer than the animation: the rest isn't heard." : ""));
        m_kind->setCurrentIndex(s.sounds[t].kind);
        m_muted->setChecked(s.sounds[t].muted);
        m_volume->setValue(int(std::lround(c.volume * 100)));
        m_loud->setText(QString::number(std::lround(c.volume * 100)) + "%");
        m_in->setValue(c.fadeIn);
        m_out->setValue(c.fadeOut);
    } else {
        m_title->setText(s.sounds.isEmpty() ? "No sound yet. Add a file, drop one on the timeline, or record your voice." : "Click a sound in the timeline to change it.");
    }
    const int m = mouthOf(*m_doc);
    m_shapes->setVisible(m >= 0);
    m_mouthTitle->setText(m >= 0 ? QString("<b>%1</b>&nbsp;&nbsp;in this frame").arg(s.parts[m].name.toHtmlEscaped())
                                 : QString("<b>Mouth</b><br>Let a mouth speak by itself, or click its shapes frame by frame."));
    if (m >= 0) {
        const Part& p = s.parts[m];
        QString now = QString::number(Theme::dark());
        for (int i = 0; i < Lips::kShapes; ++i)
            if (const int d = Lips::drawingFor(p.mouth, i); d >= 0 && d < p.drawings.size())
                now += p.drawings[d]->id;
        if (now != m_shown) {
            m_shown = now;
            for (int i = 0; i < Lips::kShapes; ++i)
                if (const int d = Lips::drawingFor(p.mouth, i); d >= 0 && d < p.drawings.size())
                    m_mouths[i]->setIcon(mouthPicture(*p.drawings[d], {46, 32}, devicePixelRatioF()));
        }
        const int d = p.drawingIndex(m_doc->frame());
        bool found = false;
        for (int i = 0; i < Lips::kShapes; ++i) {
            const bool on = !found && p.mouth.value(i, -1) == d;
            m_mouths[i]->setChecked(on);
            m_mouths[i]->setEnabled(!p.locked);
            found = found || on;
        }
    }
    m_filling = false;
    QTimer::singleShot(0, this, &SoundPanel::fit);
}

// ------------------------------------------------------------------------------------------------------------- record

RecordDialog::RecordDialog(const Rate& rate, QWidget* parent) : QDialog(parent), m_rate(rate)
{
    setWindowTitle("Record Your Voice");
    auto* v = new QVBoxLayout(this);
    v->setSpacing(10);
    m_device = new QComboBox;
    m_device->addItem("Standard microphone", -1);
    const QStringList all = SoundIn::devices();
    for (int i = 0; i < all.size(); ++i)
        m_device->addItem(all[i], i);
    m_device->setAccessibleName("Microphone");
    auto* f = new QFormLayout;
    f->addRow("Microphone", m_device);
    v->addLayout(f);
    m_big = new QLabel("0:00.0");
    m_big->setAlignment(Qt::AlignCenter);
    QFont big = font();
    big.setPixelSize(38);
    m_big->setFont(big);
    m_big->setMinimumHeight(56);
    v->addWidget(m_big);
    m_level = new QProgressBar;
    m_level->setRange(0, 100);
    m_level->setTextVisible(false);
    m_level->setFixedHeight(12);
    m_level->setAccessibleName("How loud it is");
    v->addWidget(m_level);
    m_wait = new QCheckBox("Count down from three first");
    m_wait->setChecked(true);
    m_along = new QCheckBox("Play the animation while I speak");
    m_along->setChecked(true);
    v->addWidget(m_wait);
    v->addWidget(m_along);
    m_note = muted("If the animation has music, wear headphones, or the microphone hears it too.");
    m_note->setMinimumWidth(380);
    m_note->setMinimumHeight(38);
    v->addWidget(m_note);
    auto* h = new QHBoxLayout;
    m_record = new QPushButton("Record");
    m_listen = new QPushButton("Listen");
    m_use = new QPushButton("Use It");
    m_use->setProperty("primary", true);
    auto* no = new QPushButton("Cancel");
    for (QPushButton* b : {m_record, m_listen})
        h->addWidget(b);
    h->addStretch();
    h->addWidget(m_use);
    h->addWidget(no);
    v->addLayout(h);
    m_listen->setEnabled(false);
    m_use->setEnabled(false);
    m_record->setDefault(true);
    connect(m_record, &QPushButton::clicked, this, [this] { m_recording || m_count ? finish() : begin(); });
    connect(m_listen, &QPushButton::clicked, this, [this] {
        if (m_trying) {
            m_out.stop();
            m_trying = false;
        } else if (m_sound) {
            Clip c;
            c.sound = m_sound;
            const int frames = c.frames(m_rate);
            m_trying = m_out.start(Mixing::feed({{"", "", SoundTrack::Voice, false, {c}}}, m_rate, 1, 1, frames, false));
            if (!m_trying)
                m_note->setText("No speaker was found.");
        }
        m_listen->setText(m_trying ? "Stop" : "Listen");
    });
    connect(m_use, &QPushButton::clicked, this, &QDialog::accept);
    connect(no, &QPushButton::clicked, this, &QDialog::reject);
    connect(&m_timer, &QTimer::timeout, this, &RecordDialog::tick);
    m_timer.start(50);
}

RecordDialog::~RecordDialog()
{
    m_out.stop();
    m_in.stop();
}

void RecordDialog::done(int r)
{
    if (m_recording || m_count)
        finish();
    m_out.stop();
    QDialog::done(r);
}

void RecordDialog::begin()
{
    m_out.stop();
    m_trying = false;
    m_listen->setText("Listen");
    if (m_wait->isChecked() && m_count == 0) {
        m_count = 60; // in steps of the timer
        m_record->setText("Stop");
        return;
    }
    m_count = 0;
    QString why;
    if (!m_in.start(m_device->currentData().toInt(), &why)) {
        m_note->setText(why);
        m_record->setText("Record");
        return;
    }
    m_recording = true;
    m_record->setText("Stop");
    m_listen->setEnabled(false);
    m_use->setEnabled(false);
    if (m_along->isChecked())
        emit play(true);
}

void RecordDialog::finish()
{
    const bool was = m_recording;
    m_recording = false;
    m_count = 0;
    m_record->setText("Record");
    m_big->setText("0:00.0");
    emit play(false);
    if (was)
        take(m_in.stop());
}

void RecordDialog::take(const QList<qint16>& s)
{
    QString why;
    if (s.size() < kSoundRate / 5) {
        m_note->setText("Nothing was recorded. Is the microphone plugged in and allowed in the Windows settings?");
        return;
    }
    int most = 0;
    for (qint16 x : s)
        most = std::max(most, std::abs(int(x)));
    m_sound = Sound::fromSamples("Recording", s, &why);
    m_note->setText(!m_sound ? why : most < 300 ? QString("It is almost silent. Is this the right microphone?") : most > 32700 ? QString("It was too loud in places. Move back a little if it crackles.")
                                                                                                                 : QString("Recorded. Listen to it, use it, or record again."));
    m_listen->setEnabled(m_sound != nullptr);
    m_use->setEnabled(m_sound != nullptr);
    if (m_sound) {
        m_record->setText("Record Again");
        m_big->setText(time(m_sound->seconds()));
    }
}

void RecordDialog::tick()
{
    if (m_count > 0) {
        m_big->setText(QString::number((m_count + 19) / 20));
        if (--m_count == 0) {
            m_count = -1; // (begin() shouldn't count again)
            begin();
        }
        return;
    }
    if (m_recording) {
        m_level->setValue(int(std::sqrt(m_in.level()) * 100));
        m_big->setText(time(m_in.seconds()));
    } else {
        m_level->setValue(0);
    }
    if (m_trying && m_out.finished()) {
        m_out.stop();
        m_trying = false;
        m_listen->setText("Listen");
    }
}

// --------------------------------------------------------------------------------------------------------------- lips

LipsDialog::LipsDialog(const Document& doc, QWidget* parent) : QDialog(parent), m_p(doc.project())
{
    setWindowTitle("Make the Mouth Speak");
    const Scene& s = doc.scene();
    m_clip = new QComboBox;
    m_clip->setAccessibleName("Voice");
    for (bool voices : {true, false})
        for (const SoundTrack& t : s.sounds)
            if ((t.kind == SoundTrack::Voice) == voices)
                for (const Clip& c : t.clips)
                    if (c.sound->data)
                        m_clip->addItem(QString("%1  (frame %2)").arg(c.sound->name).arg(c.start), c.id);
    if (const int i = m_clip->findData(doc.clip()); i >= 0)
        m_clip->setCurrentIndex(i);
    m_mouth = new QComboBox;
    m_mouth->setAccessibleName("Mouth");
    const int now = mouthOf(doc);
    for (int pass = 0; pass < 2; ++pass) // mouths first
        for (const Part& p : s.parts)
            if ((p.role == "mouth" || !p.mouth.isEmpty() || Character::guessRole(p.name) == "mouth") == (pass == 0) && (pass == 0 || p.drawings.size() > 1)) {
                const int up = p.parent.isEmpty() ? -1 : s.indexOf(p.parent);
                m_mouth->addItem(up >= 0 ? p.name + "  (" + s.parts[up].name + ")" : p.name, p.id);
            }
    m_mouth->addItem("A new mouth, drawn by us", QString());
    if (now >= 0)
        m_mouth->setCurrentIndex(std::max(0, m_mouth->findData(s.parts[now].id)));
    m_table = new QWidget;
    auto* g = new QGridLayout(m_table);
    g->setContentsMargins(0, 0, 0, 0);
    g->setHorizontalSpacing(10);
    for (int i = 0; i < Lips::kShapes; ++i) {
        auto* b = new QComboBox;
        b->setIconSize({40, 28});
        b->setMinimumWidth(130);
        b->setAccessibleName(Lips::kind(i).name);
        m_boxes.append(b);
        auto* l = new QLabel(QString("<b>%1</b>  %2").arg(Lips::kind(i).name, QString(Lips::kind(i).sounds).toHtmlEscaped()));
        g->addWidget(l, i / 3 * 2, i % 3);
        g->addWidget(b, i / 3 * 2 + 1, i % 3);
    }
    m_english = new QRadioButton("English");
    m_other = new QRadioButton("Another language");
    m_english->setChecked(true);
    auto* lang = new QHBoxLayout;
    lang->addWidget(m_english);
    lang->addWidget(m_other);
    lang->addStretch();
    m_words = new QPlainTextEdit;
    m_words->setPlaceholderText("What is said, word for word. You can leave this empty, but it helps.");
    m_words->setFixedHeight(54);
    m_words->setTabChangesFocus(true);
    m_note = muted("");
    auto* f = new QFormLayout;
    f->setVerticalSpacing(9);
    f->addRow("Voice", m_clip);
    f->addRow("Mouth", m_mouth);
    f->addRow("Language", lang);
    f->addRow("Words", m_words);
    auto* v = new QVBoxLayout(this);
    v->addLayout(f);
    v->addWidget(new QLabel("Which drawing is which shape? One drawing can stand for several."));
    v->addWidget(m_table);
    v->addWidget(m_note);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText("Make It Speak");
    box->button(QDialogButtonBox::Ok)->setProperty("primary", true);
    for (QAbstractButton* b : box->buttons())
        b->setIcon({});
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(box);
    auto note = [this] {
        m_words->setEnabled(m_english->isChecked());
        m_note->setText(Lips::listenerPath().isEmpty() ? "The better listener isn't installed, so a simple one of ours is used. It opens and closes the mouth with the voice."
                                                       : "It works best with one clear voice without music. Every shape can be corrected by hand afterwards.");
    };
    connect(m_english, &QRadioButton::toggled, this, note);
    note();
    connect(m_mouth, &QComboBox::currentIndexChanged, this, &LipsDialog::fillShapes);
    fillShapes();
}

void LipsDialog::fillShapes()
{
    const int i = m_p.scenes[0].indexOf(mouth());
    m_table->setEnabled(i >= 0);
    const Part p = i >= 0 ? m_p.scenes[0].parts[i] : Starter::mouth("Mouth");
    const QList<int> set = p.mouth.isEmpty() ? Lips::guess(p) : p.mouth;
    for (int k = 0; k < Lips::kShapes; ++k) {
        QComboBox* b = m_boxes[k];
        b->clear();
        b->addItem("(the nearest one)", -1);
        for (int d = 0; d < p.drawings.size(); ++d)
            b->addItem(mouthPicture(*p.drawings[d], {40, 28}, devicePixelRatioF()), p.drawings[d]->name, d);
        b->setCurrentIndex(std::max(0, b->findData(set.value(k, -1))));
    }
}

QString LipsDialog::clip() const { return m_clip->currentData().toString(); }
QString LipsDialog::mouth() const { return m_mouth->currentData().toString(); }
bool LipsDialog::english() const { return m_english->isChecked(); }
QString LipsDialog::words() const { return english() ? m_words->toPlainText().trimmed() : QString(); }
QList<int> LipsDialog::shapes() const
{
    QList<int> out;
    for (QComboBox* b : m_boxes)
        out.append(b->currentData().toInt());
    return out;
}

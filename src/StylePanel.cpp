#include "StylePanel.h"

#include "Render.h"
#include "Style.h"
#include "Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

using namespace Asp;

namespace {
constexpr int kThumb = 124;

QLabel* muted(const QString& t = {})
{
    auto* l = new QLabel(t);
    l->setProperty("muted", true);
    l->setWordWrap(true);
    return l;
}
// As high as there is room for, at least two rows and a bit, so the settings below are never far away
class Grid : public QListWidget
{
public:
    Grid()
    {
        setViewMode(IconMode);
        setMovement(Static);
        setResizeMode(Adjust);
        setUniformItemSizes(true);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollMode(ScrollPerPixel);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        setSpacing(0);
        setFrameShape(NoFrame);
    }
    int high() const
    {
        const int across = std::max(1, (viewport()->width() - 6) / gridSize().width());
        return (count() + across - 1) / across * gridSize().height() + 6;
    }

protected:
    void resizeEvent(QResizeEvent* e) override // two next to each other, or more when it is wide
    {
        QListWidget::resizeEvent(e);
        const int room = viewport()->width() - 6, wide = std::min(kThumb + 12, room / std::max(2, room / (kThumb + 12)));
        if (wide > 40 && wide != gridSize().width()) {
            const int icon = wide - 8;
            setIconSize({icon, icon * 9 / 16});
            setGridSize({wide, icon * 9 / 16 + 26});
        }
    }
};
} // namespace

// A sun on a circle: where the light comes from.
class LightDial : public QWidget
{
public:
    LightDial(StylePanel* p) : QWidget(p), m_panel(p)
    {
        setFixedSize(64, 64);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName("Where the light comes from");
        setToolTip("Where the light comes from: drag the sun around");
    }
    double angle = 130;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto& k = Theme::c();
        const QPointF c(32, 32);
        p.setPen(QPen(k.line, 1.5));
        p.setBrush(k.field);
        p.drawEllipse(c, 23, 23);
        const double a = angle * M_PI / 180;
        const QPointF to(std::cos(a), -std::sin(a));
        // A ball lit from there
        QRadialGradient g(c + to * 5, 13);
        g.setColorAt(0, k.text);
        g.setColorAt(1, k.muted.darker(170));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(c, 10, 10);
        p.setPen(QPen(hasFocus() ? k.text : k.panel, 1.5));
        p.setBrush(QColor("#f2b441"));
        p.drawEllipse(c + to * 23, 6.5, 6.5);
    }
    void mousePressEvent(QMouseEvent* e) override { mouseMoveEvent(e); }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!(e->buttons() & Qt::LeftButton))
            return;
        const QPointF d = e->position() - QPointF(32, 32);
        if (std::hypot(d.x(), d.y()) < 4)
            return;
        double a = std::atan2(-d.y(), d.x()) * 180 / M_PI;
        if (e->modifiers() & Qt::ShiftModifier)
            a = std::round(a / 15) * 15;
        set(a);
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        const int by = e->key() == Qt::Key_Left || e->key() == Qt::Key_Up ? 5 : e->key() == Qt::Key_Right || e->key() == Qt::Key_Down ? -5 : 0;
        by ? set(angle + by) : QWidget::keyPressEvent(e);
    }

private:
    void set(double a)
    {
        a = std::fmod(a + 360, 360);
        m_panel->edit("Move Light", "style-light", [a](SceneStyle& s) {
            s.ownLight = true;
            s.angle = a;
        });
    }
    StylePanel* m_panel;
};

StylePanel::StylePanel(Document* doc, QWidget* parent) : QWidget(parent), m_doc(doc)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(10, 10, 10, 10);
    v->setSpacing(7);
    m_list = new Grid;
    m_list->setIconSize({kThumb, kThumb * 9 / 16});
    m_list->setGridSize({kThumb + 12, kThumb * 9 / 16 + 30});
    m_list->setFixedHeight(m_list->gridSize().height() * 23 / 10);
    m_list->setAccessibleName("Styles");
    auto add = [this](const QString& id, const QString& name, const QString& tip) {
        auto* i = new QListWidgetItem(name, m_list);
        i->setData(Qt::UserRole, id);
        i->setToolTip(tip);
        i->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        QPixmap empty(kThumb, kThumb * 9 / 16);
        empty.fill(Theme::c().field);
        i->setIcon(empty);
    };
    add({}, "As drawn", "No style: the picture as you drew it.");
    for (const Styles::Kind& k : Styles::all())
        add(k.id, k.name, QString("%1. %2").arg(k.group, k.note));
    connect(m_list, &QListWidget::itemSelectionChanged, this, [this] {
        if (m_filling)
            return;
        if (const auto l = m_list->selectedItems(); !l.isEmpty())
            choose(l.first()->data(Qt::UserRole).toString());
    });
    v->addWidget(m_list);
    m_note = muted();
    v->addWidget(m_note);

    auto slider = [this](const QString& name, const QString& tip, const QString& key, double SceneStyle::* to) {
        auto* s = new QSlider(Qt::Horizontal);
        s->setRange(0, 200);
        s->setPageStep(10);
        s->setAccessibleName(name);
        s->setToolTip(tip + " The middle is how the style is meant.");
        connect(s, &QSlider::valueChanged, this, [this, key, name, to, s](int value) {
            if (!m_filling) {
                if (std::abs(value - 100) < 5) // (holds on to the middle)
                    value = 100;
                edit("Change Style", "style-" + key, [to, value](SceneStyle& y) { y.*to = value / 100.0; });
            }
        });
        return s;
    };
    m_settings = new QWidget;
    auto* sv = new QVBoxLayout(m_settings);
    sv->setContentsMargins(0, 0, 0, 0);
    auto* row = new QHBoxLayout;
    auto* form = new QFormLayout;
    form->setSpacing(6);
    m_time = new QComboBox;
    m_time->setAccessibleName("Time of day");
    for (const Styles::Time& t : Styles::times())
        m_time->addItem(t.name, QString(t.id));
    connect(m_time, &QComboBox::currentIndexChanged, this, [this] {
        edit("Time of Day", {}, [this](SceneStyle& s) {
            s.time = m_time->currentData().toString();
            s.ownLight = false; // the sun goes along
        });
    });
    form->addRow("Time", m_time);
    m_ground = new QCheckBox("Shadow on the ground");
    connect(m_ground, &QCheckBox::toggled, this, [this](bool on) { edit("Shadow on the Ground", {}, [on](SceneStyle& s) { s.ground = on; }); });
    form->addRow(m_ground);
    row->addLayout(form, 1);
    m_dial = new LightDial(this);
    row->addWidget(m_dial, 0, Qt::AlignTop);
    sv->addLayout(row);
    auto* more = new QFormLayout;
    more->setSpacing(5);
    more->addRow("Shadows", m_shadow = slider("Shadows", "How strong the shadows are.", "shadow", &SceneStyle::shadow));
    more->addRow("Lines", m_line = slider("Lines", "How strong the outlines are.", "line", &SceneStyle::line));
    more->addRow("Colors", m_color = slider("Colors", "From gray to very strong.", "color", &SceneStyle::color));
    more->addRow("Glow", m_glow = slider("Glow", "How much bright places shine. Not every style has it.", "glow", &SceneStyle::glow));
    more->addRow("Texture", m_texture = slider("Texture", "Paper, grain and brush strokes. Not every style has them.", "texture", &SceneStyle::texture));
    sv->addLayout(more);
    v->addWidget(m_settings);

    m_part = new QWidget;
    auto* pv = new QVBoxLayout(m_part);
    pv->setContentsMargins(0, 6, 0, 0);
    m_partTitle = new QLabel;
    m_partTitle->setTextFormat(Qt::PlainText);
    m_partTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pv->addWidget(m_partTitle);
    auto* pf = new QFormLayout;
    pf->setSpacing(6);
    m_own = new QComboBox;
    m_own->setAccessibleName("Style of this part");
    m_own->setToolTip("Counts for everything attached to it too");
    connect(m_own, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_filling && m_doc->part())
            choosePart(m_doc->part()->id, m_own->currentData().toString());
    });
    pf->addRow("Style", m_own);
    m_shape = new QComboBox;
    m_shape->setAccessibleName("Shape of this part");
    m_shape->setToolTip("How the light falls on it");
    for (const char* n : {"By itself", "Round", "Flat", "Sky"})
        m_shape->addItem(n);
    connect(m_shape, &QComboBox::currentIndexChanged, this, [this](int i) { editPart("Shape for Shadows", {}, [i](Part& p) { p.shape = Part::Shape(i); }); });
    pf->addRow("Shape", m_shape);
    m_shade = new QSlider(Qt::Horizontal);
    m_shade->setRange(-100, 100);
    m_shade->setPageStep(10);
    m_shade->setAccessibleName("Shadow on this part");
    m_shade->setToolTip("Less or more of this part lies in shadow. All the way to the left: no shadow at all.");
    connect(m_shade, &QSlider::valueChanged, this, [this](int value) {
        if (!m_filling)
            editPart("Shadow on Part", "shade", [v = std::abs(value) < 6 ? 0 : value](Part& p) { p.shade = v / 100.0; });
    });
    pf->addRow("Shadow", m_shade);
    pv->addLayout(pf);
    m_partNote = muted();
    pv->addWidget(m_partNote);
    v->addWidget(m_part);
    v->addStretch();

    m_wait.setSingleShot(true);
    m_wait.setInterval(700);
    connect(&m_wait, &QTimer::timeout, this, [this] {
        if (!isVisible() || m_paused || m_doc->previewing())
            return;
        m_old = false;
        m_next = 0;
        m_work.start(30);
    });
    connect(&m_work, &QTimer::timeout, this, &StylePanel::paintNext);
    auto again = [this] {
        m_old = true;
        m_work.stop();
        m_wait.start();
    };
    connect(doc, &Document::changed, this, [this, again] {
        refresh();
        again();
    });
    connect(doc, &Document::frameChanged, this, again);
    connect(doc, &Document::selectionChanged, this, &StylePanel::refresh);
    refresh();
}

void StylePanel::setPaused(bool on)
{
    m_paused = on;
    if (on)
        m_work.stop();
    else
        m_wait.start();
}

void StylePanel::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (m_old)
        m_wait.start();
}

void StylePanel::fitList()
{
    auto* g = static_cast<Grid*>(m_list);
    const int row = g->gridSize().height(), room = parentWidget() ? parentWidget()->height() : 0;
    const int rest = layout()->totalHeightForWidth(std::max(width(), layout()->minimumSize().width())) - g->minimumHeight();
    const int want = std::clamp(room - rest, std::min(row * 23 / 10, g->high()), g->high());
    if (g->minimumHeight() != want)
        g->setFixedHeight(want);
}

QSize StylePanel::minimumSizeHint() const
{
    const QSize s = layout()->minimumSize();
    return {s.width(), std::max(s.height(), layout()->totalHeightForWidth(std::max(width(), s.width())))};
}

bool StylePanel::event(QEvent* e)
{
    const bool done = QWidget::event(e);
    if (e->type() == QEvent::LayoutRequest || e->type() == QEvent::Resize) // (the scroll area doesn't notice by itself)
        QTimer::singleShot(0, this, [this] {
            fitList();
            const int high = std::max(minimumSizeHint().height(), parentWidget() ? parentWidget()->height() : 0);
            if (height() != high)
                resize(width(), high);
        });
    return done;
}

void StylePanel::paintNext() // one small picture at a time, so the window never waits
{
    if (!isVisible() || m_paused || m_next >= m_list->count()) {
        m_work.stop();
        return;
    }
    QListWidgetItem* i = m_list->item(m_next++);
    Scene s = m_doc->scene();
    s.style.id = i->data(Qt::UserRole).toString();
    for (Part& p : s.parts) // (shows the style itself, also where parts have one of their own)
        if (p.style != "none")
            p.style.clear();
    const QSize size = m_doc->project().size;
    const double ratio = devicePixelRatioF();
    const QSize room = QSize(kThumb, kThumb * 9 / 16) * ratio;
    const QImage small = renderFrame(s, m_doc->frame(), size, size.scaled(room, Qt::KeepAspectRatio).expandedTo({1, 1}), true);
    QPixmap pix(room);
    pix.fill(Theme::c().field);
    {
        QPainter p(&pix);
        p.drawImage((room.width() - small.width()) / 2, (room.height() - small.height()) / 2, small);
    }
    pix.setDevicePixelRatio(ratio);
    QIcon icon;
    icon.addPixmap(pix, QIcon::Normal);
    icon.addPixmap(pix, QIcon::Selected); // (not tinted)
    i->setIcon(icon);
}

void StylePanel::edit(const QString& name, const QString& key, const std::function<void(SceneStyle&)>& change)
{
    if (m_filling)
        return;
    Project next = m_doc->project();
    change(next.scenes[0].style);
    m_doc->apply(next, name, key);
}

void StylePanel::editPart(const QString& name, const QString& key, const std::function<void(Part&)>& change)
{
    const int i = m_doc->selected();
    if (m_filling || i < 0)
        return;
    Project next = m_doc->project();
    change(next.scenes[0].parts[i]);
    m_doc->apply(next, name, key.isEmpty() ? key : key + m_doc->part()->id);
}

void StylePanel::choose(const QString& id)
{
    if (id != m_doc->scene().style.id)
        edit("Scene Style", {}, [&](SceneStyle& s) { s.id = id; });
}

void StylePanel::choosePart(const QString& partId, const QString& style)
{
    Project next = m_doc->project();
    const int i = next.scenes[0].indexOf(partId);
    if (i < 0 || next.scenes[0].parts[i].style == style)
        return;
    next.scenes[0].parts[i].style = style;
    m_doc->apply(next, "Style of Part");
}

void StylePanel::refresh()
{
    if (m_paused)
        return;
    m_filling = true;
    const Scene& s = m_doc->scene();
    const SceneStyle& y = s.style;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->data(Qt::UserRole).toString() == y.id && m_list->currentRow() != i)
            m_list->setCurrentRow(i);
    const Styles::Kind* k = Styles::find(y.id);
    m_note->setText(k ? k->note : "Choose how the whole scene is drawn. Your drawings stay as they are, so you can change your mind at any time.");
    m_settings->setVisible(k || Styles::used(s));
    m_time->setCurrentIndex(std::max(0, m_time->findData(y.time)));
    m_ground->setChecked(y.ground);
    m_dial->angle = Styles::lightAngle(y);
    m_dial->update();
    for (auto [w, v] : {std::pair{m_shadow, y.shadow}, {m_line, y.line}, {m_color, y.color}, {m_glow, y.glow}, {m_texture, y.texture}})
        if (!w->isSliderDown())
            w->setValue(int(std::lround(v * 100)));
    const int i = m_doc->selected();
    m_part->setVisible(i >= 0 && (k || Styles::used(s)));
    if (i >= 0) {
        const Part& p = s.parts[i];
        m_partTitle->setText("Only for: " + p.name);
        m_partTitle->setToolTip(p.name);
        const int up = s.parentOf(i);
        m_own->clear();
        m_own->addItem(up >= 0 ? "Like " + s.parts[up].name : QString("Like the scene"), QString());
        if (up >= 0)
            m_own->addItem("Like the scene", "scene");
        m_own->addItem("None: as drawn", "none");
        m_own->insertSeparator(m_own->count());
        for (const Styles::Kind& q : Styles::all())
            m_own->addItem(q.name, QString(q.id));
        m_own->setCurrentIndex(std::max(0, m_own->findData(p.style)));
        static const char* const names[] = {"", "round", "flat", "sky"};
        m_shape->setItemText(0, p.shape == Part::ShapeAuto ? QString("By itself (%1)").arg(names[Styles::shapeOf(s, i, m_doc->project().size)]) : QString("By itself"));
        m_shape->setCurrentIndex(p.shape);
        m_shape->setEnabled(p.kind == Part::Picture);
        if (!m_shade->isSliderDown())
            m_shade->setValue(int(std::lround(p.shade * 100)));
        m_partNote->setText(Styles::of(s, i).isEmpty() ? "It stays as you drew it, so it stands out."
                            : p.kind != Part::Picture ? "Counts for everything below it."
                                                      : "");
        m_partNote->setVisible(!m_partNote->text().isEmpty());
    }
    m_filling = false;
}

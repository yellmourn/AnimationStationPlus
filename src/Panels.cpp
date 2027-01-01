#include "Panels.h"

#include "Theme.h"

#include <QAction>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Asp;

QList<QColor> paletteOf(const Project& p)
{
    if (!p.colors.isEmpty())
        return p.colors;
    static const QList<QColor> first{"#20262b", "#5c4033", "#8a5a3c", "#c98d5e", "#f2c9a1", "#ffe5cc", "#ffffff", "#b9bfc5", "#c0392b", "#ef6f5e", "#f39c3d", "#ffd977",
                                     "#58b27a", "#a5d6a0", "#2f6fb0", "#5aa9e6", "#a9dcf0", "#6b52a5", "#b79be8", "#e57a8c"};
    return first;
}

// ------------------------------------------------------------------------------------------------------------ colors

class ColorField : public QWidget
{
public:
    explicit ColorField(ColorPanel* p) : QWidget(p), m_panel(p)
    {
        setMinimumSize(160, 110);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setCursor(Qt::CrossCursor);
        setAccessibleName("Color");
    }
    QSize sizeHint() const override { return {240, 160}; }

protected:
    QRect field() const { return rect().adjusted(0, 0, 0, -22); }
    QRect bar() const { return QRect(0, height() - 15, width(), 15); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const QRect f = field(), b = bar();
        QLinearGradient across(f.topLeft(), f.topRight()), down(f.topLeft(), f.bottomLeft());
        across.setColorAt(0, Qt::white);
        across.setColorAt(1, QColor::fromHsvF(float(m_panel->m_hue), 1, 1));
        down.setColorAt(0, QColor(0, 0, 0, 0));
        down.setColorAt(1, Qt::black);
        p.fillRect(f, across);
        p.fillRect(f, down);
        QLinearGradient hues(b.topLeft(), b.topRight());
        for (int i = 0; i <= 12; ++i)
            hues.setColorAt(i / 12.0, QColor::fromHsvF(i == 12 ? 0.f : i / 12.f, 1, 1));
        p.fillRect(b, hues);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor c = m_panel->m_color;
        const QPointF at(f.x() + c.hsvSaturationF() * f.width(), f.y() + (1 - c.valueF()) * f.height());
        p.setBrush(c);
        p.setPen(QPen(Qt::white, 3.5));
        p.drawEllipse(at, 6, 6);
        p.setPen(QPen(QColor(30, 30, 30), 1.2));
        p.drawEllipse(at, 7, 7);
        const double x = b.x() + m_panel->m_hue * b.width();
        p.setPen(QPen(QColor(30, 30, 30), 1));
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(x - 3, b.y() - 2, 6, b.height() + 3), 2, 2);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        m_bar = e->position().y() > field().bottom() + 3;
        mouseMoveEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        const QRect f = field();
        const double x = std::clamp(e->position().x() / std::max(1, width()), 0.0, 1.0);
        const QColor c = m_panel->m_color;
        if (m_bar) {
            m_panel->m_hue = std::min(x, 0.9999);
            m_panel->choose(QColor::fromHsvF(float(m_panel->m_hue), c.hsvSaturationF(), c.valueF()));
        } else {
            m_panel->choose(QColor::fromHsvF(float(m_panel->m_hue), float(x), float(1 - std::clamp((e->position().y() - f.y()) / std::max(1, f.height()), 0.0, 1.0))));
        }
        update();
    }

private:
    ColorPanel* m_panel;
    bool m_bar = false;
};

ColorPanel::ColorPanel(Document* doc, QWidget* parent) : QWidget(parent), m_doc(doc)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(12, 10, 12, 10);
    v->setSpacing(8);
    v->addWidget(m_field = new ColorField(this), 1);
    auto* row = new QHBoxLayout;
    auto* now = new QLabel;
    now->setFixedSize(34, 24);
    now->setObjectName("now");
    row->addWidget(now);
    m_code = new QLineEdit;
    m_code->setMaxLength(7);
    m_code->setFixedWidth(84);
    m_code->setAccessibleName("Color code");
    row->addWidget(m_code);
    auto* keep = new QPushButton("Add to Palette");
    row->addWidget(keep);
    row->addStretch();
    v->addLayout(row);
    auto* s = new Swatches(doc, true);
    m_swatches = s;
    v->addWidget(s);
    connect(s, &Swatches::picked, this, [this](const QColor& c) {
        show(c);
        emit changed(c);
    });
    connect(m_code, &QLineEdit::editingFinished, this, [this] {
        QString t = m_code->text().trimmed();
        if (!t.startsWith('#'))
            t.prepend('#');
        const QColor c(t);
        if (c.isValid() && c != m_color) {
            show(c);
            emit changed(c);
        } else {
            m_code->setText(m_color.name());
        }
    });
    connect(keep, &QPushButton::clicked, this, [this] {
        Project next = m_doc->project();
        next.colors = paletteOf(next);
        if (next.colors.contains(m_color))
            return;
        next.colors.append(m_color);
        m_doc->apply(next, "Add Color");
    });
    show(m_color);
}

void ColorPanel::show(const QColor& c)
{
    m_color = c.toRgb();
    m_color.setAlpha(255);
    if (m_color.hsvHueF() >= 0 && m_color.hsvSaturationF() > 0.001f)
        m_hue = m_color.hsvHueF();
    m_code->setText(m_color.name());
    findChild<QLabel*>("now")->setStyleSheet(QString("background: %1; border: 1px solid %2; border-radius: 3px;").arg(m_color.name(), Theme::c().muted.name()));
    static_cast<Swatches*>(m_swatches)->setCurrent(m_color);
    m_field->update();
}

void ColorPanel::setColor(const QColor& c)
{
    if (c != m_color)
        show(c);
}

void ColorPanel::choose(const QColor& c)
{
    const double hue = m_hue;
    show(c);
    m_hue = hue;
    emit changed(m_color);
}

Swatches::Swatches(Document* doc, bool canChange, QWidget* parent) : QWidget(parent), m_doc(doc), m_change(canChange)
{
    QSizePolicy p(QSizePolicy::Expanding, QSizePolicy::Fixed);
    p.setHeightForWidth(true);
    setSizePolicy(p);
    setToolTip(canChange ? "Click to draw with this color. Right-click to take it out of the palette." : "Click to draw with this color");
    connect(doc, &Document::changed, this, [this] {
        updateGeometry();
        update();
    });
}

void Swatches::setCurrent(const QColor& c)
{
    m_current = c;
    update();
}

int Swatches::heightForWidth(int w) const
{
    const int n = std::max(1, w / 24);
    return (int(paletteOf(m_doc->project()).size()) + n - 1) / n * 24;
}

QRect Swatches::box(int i) const
{
    const int n = std::max(1, width() / 24);
    return QRect(i % n * 24, i / n * 24, 22, 22);
}

void Swatches::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const auto all = paletteOf(m_doc->project());
    for (int i = 0; i < all.size(); ++i) {
        const bool on = all[i].rgb() == m_current.rgb();
        p.setPen(QPen(on ? Theme::c().accent : Theme::c().line, on ? 2 : 1));
        p.setBrush(all[i]);
        p.drawRect(on ? box(i).adjusted(1, 1, -1, -1) : box(i).adjusted(0, 0, -1, -1));
    }
}

void Swatches::mousePressEvent(QMouseEvent* e)
{
    const auto all = paletteOf(m_doc->project());
    for (int i = 0; i < all.size(); ++i)
        if (box(i).contains(e->position().toPoint())) {
            if (e->button() == Qt::LeftButton) {
                emit picked(all[i]);
            } else if (m_change && e->button() == Qt::RightButton && all.size() > 1) {
                Project next = m_doc->project();
                next.colors = all;
                next.colors.removeAt(i);
                m_doc->apply(next, "Remove Color");
            }
            return;
        }
}

// ---------------------------------------------------------------------------------------------------------- drawings

DrawingsPanel::DrawingsPanel(Document* doc, const QList<QAction*>& commands, QWidget* parent) : QWidget(parent), m_doc(doc)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(12, 10, 12, 10);
    v->setSpacing(7);
    m_title = new QLabel;
    v->addWidget(m_title);
    m_slider = new QSlider(Qt::Horizontal);
    m_slider->setPageStep(1);
    m_slider->setToolTip("Slide to swap the drawing in this frame");
    m_slider->setAccessibleName("Drawing in this frame");
    v->addWidget(m_slider);
    m_list = new QListWidget;
    m_list->setViewMode(QListView::IconMode);
    m_list->setIconSize({64, 48});
    m_list->setGridSize({78, 74});
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setWordWrap(false);
    m_list->setTextElideMode(Qt::ElideRight);
    m_list->setMinimumHeight(84);
    m_list->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored); // (takes the room that is left)
    m_list->setAccessibleName("Drawings of this part");
    v->addWidget(m_list, 1);
    auto* row = new QHBoxLayout;
    row->setSpacing(2);
    for (QAction* a : commands) {
        auto* b = new QToolButton;
        b->setDefaultAction(a);
        row->addWidget(b);
    }
    row->addStretch();
    v->addLayout(row);
    m_note = new QLabel;
    m_note->setProperty("muted", true);
    m_note->setWordWrap(true);
    v->addWidget(m_note);
    auto* again = new QHBoxLayout;
    again->setSpacing(5);
    m_loop = new QCheckBox("Repeat frames");
    m_loop->setToolTip("These frames repeat by themselves until the end, such as a blink");
    m_from = new QSpinBox;
    m_to = new QSpinBox;
    m_from->setAccessibleName("Repeat from frame");
    m_to->setAccessibleName("Repeat to frame");
    for (QSpinBox* s : {m_from, m_to}) {
        s->setRange(1, 100000);
        s->setButtonSymbols(QAbstractSpinBox::NoButtons);
        s->setAlignment(Qt::AlignCenter);
        s->setKeyboardTracking(false);
        s->setFixedWidth(46);
        connect(s, &QSpinBox::valueChanged, this, &DrawingsPanel::loop);
    }
    again->addWidget(m_loop);
    again->addWidget(m_from);
    again->addWidget(new QLabel("to"));
    again->addWidget(m_to);
    again->addStretch();
    v->addLayout(again);
    m_all = new QCheckBox("The movement repeats too");
    v->addWidget(m_all);
    connect(m_loop, &QCheckBox::toggled, this, &DrawingsPanel::loop);
    connect(m_all, &QCheckBox::toggled, this, &DrawingsPanel::loop);
    connect(m_slider, &QSlider::valueChanged, this, [this](int i) {
        if (!m_filling)
            use(i);
    });
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* i) { use(m_list->row(i)); });
    connect(doc, &Document::changed, this, &DrawingsPanel::refresh);
    connect(doc, &Document::frameChanged, this, &DrawingsPanel::refresh);
    connect(doc, &Document::selectionChanged, this, &DrawingsPanel::refresh);
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
        m_shown.clear();
        refresh();
    });
    refresh();
}

void DrawingsPanel::use(int d)
{
    const Part* p = m_doc->part();
    if (!p || p->locked || d < 0 || d >= p->drawings.size() || p->drawingIndex(m_doc->frame()) == d)
        return refresh();
    Project next = m_doc->project();
    next.scenes[0].parts[m_doc->selected()].setDrawing(m_doc->frame(), d);
    m_doc->apply(next, "Swap Drawing", QString("swap%1/%2").arg(m_doc->selected()).arg(m_doc->frame()));
}

void DrawingsPanel::loop()
{
    const int i = m_doc->selected();
    if (m_filling || i < 0 || m_doc->part()->locked)
        return;
    Project next = m_doc->project();
    Part& p = next.scenes[0].parts[i];
    if (sender() == m_loop && m_loop->isChecked() && m_doc->rangeFrom()) { // the frames chosen in the timeline
        p.loopFrom = m_doc->rangeFrom();
        p.loopTo = m_doc->rangeTo();
    } else {
        p.loopTo = m_loop->isChecked() ? std::max(m_from->value(), m_to->value()) : 0;
        p.loopFrom = p.loopTo ? std::min(m_from->value(), m_to->value()) : 0;
    }
    p.loopAll = m_all->isChecked();
    m_doc->apply(next, p.loopTo ? "Repeat Frames" : "Stop Repeating");
}

void DrawingsPanel::refresh()
{
    if (m_paused)
        return;
    const Part* p = m_doc->part();
    const int f = m_doc->frame(), n = m_doc->scene().length;
    m_filling = true;
    QStringList now;
    if (p)
        for (const DrawingPtr& d : p->drawings)
            now << d->id + d->name;
    if (now != m_shown) {
        m_shown = now;
        m_list->clear();
        for (int i = 0; p && i < p->drawings.size(); ++i) {
            const Drawing& d = *p->drawings[i];
            const qreal r = devicePixelRatioF();
            QPixmap pix(QSize(64, 48) * r);
            pix.setDevicePixelRatio(r);
            pix.fill(QColor("#e9ebed"));
            if (!d.empty()) {
                const double k = std::min({60.0 / d.image.width(), 44.0 / d.image.height(), 4.0});
                int level = 0;
                const QImage small = d.reduced(k * r, &level);
                QPainter q(&pix);
                q.setRenderHint(QPainter::SmoothPixmapTransform);
                const QSizeF s = QSizeF(d.image.size()) * k;
                q.drawImage(QRectF(QPointF(32 - s.width() / 2, 24 - s.height() / 2), s), small);
            }
            QIcon icon(pix);
            icon.addPixmap(pix, QIcon::Selected); // (no tint over the colors)
            auto* item = new QListWidgetItem(icon, d.name);
            item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
            item->setSizeHint({76, 72});
            m_list->addItem(item);
        }
    }
    const int at = p ? p->drawingIndex(f) : -1;
    m_list->setCurrentRow(at);
    m_slider->setRange(0, p ? std::max(0, int(p->drawings.size()) - 1) : 0);
    m_slider->setValue(std::max(0, at));
    const bool free = p && !p->locked && !p->solid;
    m_slider->setEnabled(free && p->drawings.size() > 1);
    m_list->setEnabled(free);
    m_title->setText(p ? QString("<b>%1</b>&nbsp;&nbsp;drawing %2 of %3").arg(p->name.toHtmlEscaped()).arg(at + 1).arg(p->drawings.size()) : QString("Click a part to see its drawings"));
    if (p && p->solid) {
        m_note->setText("This is a 3D model. Turn it in the 3D panel.");
    } else if (p) {
        const int a = p->usedFrom(f), b = p->usedTo(f, p->loopTo ? p->loopTo : n);
        m_note->setText(p->loopTo && f > p->loopTo ? QString("Repeats frame %1").arg(p->drawingFrame(f))
                        : a == b ? QString("Only in frame %1. What you draw here changes nothing else.").arg(a)
                                 : QString("The same drawing from frame %1 to %2. What you draw shows in all of them.").arg(a).arg(b));
    } else {
        m_note->clear();
    }
    m_loop->setEnabled(free);
    const bool loops = p && p->loopTo > 0;
    m_loop->setChecked(loops);
    m_all->setChecked(p && p->loopAll);
    for (QWidget* w : std::initializer_list<QWidget*>{m_from, m_to, m_all})
        w->setEnabled(free && loops);
    m_from->setMaximum(n);
    m_to->setMaximum(n);
    m_from->setValue(loops ? p->loopFrom : 1);
    m_to->setValue(loops ? p->loopTo : n);
    m_filling = false;
}

#include "ModelPanel.h"

#include "Solid.h"
#include "Theme.h"

#include <QAction>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Asp;

// A ball to take hold of: turns the model, or tells where the light comes from.
class Ball : public QWidget
{
public:
    Ball(bool light, const std::function<void(const QPointF&)>& moved) : m_light(light), m_moved(moved)
    {
        setFixedSize(light ? QSize(64, 64) : QSize(132, 132));
        setCursor(Qt::OpenHandCursor);
        setAccessibleName(light ? "Where the light comes from" : "Turn ball");
        setToolTip(light ? "Drag the light around" : "Drag to turn it. Double-click to look straight ahead again.");
    }
    void show(const QPointF& at) // turn and tip in degrees; for the light its direction
    {
        m_at = at;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto& k = Theme::c();
        const double r = width() / 2.0 - 5;
        p.translate(width() / 2.0, height() / 2.0);
        if (!isEnabled())
            p.setOpacity(0.4);
        if (m_light) {
            QRadialGradient g(m_at * r, r * 1.7);
            g.setColorAt(0, QColor("#fff3c9"));
            g.setColorAt(0.5, QColor("#d9b25c"));
            g.setColorAt(1, QColor("#5d4a63"));
            p.setPen(QPen(k.line, 1));
            p.setBrush(g);
            p.drawEllipse(QPointF(), r, r);
            p.setPen(QPen(k.accent, 2.5));
            p.setBrush(Qt::white);
            p.drawEllipse(m_at * r, 4.5, 4.5);
            return;
        }
        p.setPen(QPen(k.grid, 1));
        p.setBrush(k.field);
        p.drawEllipse(QPointF(), r, r);
        // Lines around it, as on a globe
        const double a = m_at.x() * M_PI / 180, b = m_at.y() * M_PI / 180;
        auto spot = [&](double lon, double lat) { // x, y and how much it faces us
            const double x = std::cos(lat) * std::sin(lon), y = std::sin(lat), z = std::cos(lat) * std::cos(lon);
            const double ty = y * std::cos(b) + z * std::sin(b), tz = z * std::cos(b) - y * std::sin(b); // tip up, then turn
            return std::array<double, 3>{x * std::cos(a) + tz * std::sin(a), ty, tz * std::cos(a) - x * std::sin(a)};
        };
        auto curve = [&](bool along, double fixed, const QPen& pen) {
            p.setPen(pen);
            QPointF last;
            bool had = false;
            for (int i = 0; i <= 72; ++i) {
                const double t = i * M_PI / 36;
                const auto q = along ? spot(t, fixed) : spot(fixed, t);
                const QPointF now(q[0] * r, -q[1] * r);
                if (had && q[2] > 0)
                    p.drawLine(last, now);
                last = now;
                had = q[2] > 0;
            }
        };
        for (int i = 1; i < 6; ++i)
            curve(false, i * M_PI / 6, QPen(k.grid, 1));
        for (int i : {-2, -1, 1, 2})
            curve(true, i * M_PI / 6, QPen(k.grid, 1));
        curve(false, 0, QPen(k.muted, 1.5));
        curve(true, 0, QPen(k.muted, 1.5));
        const auto nose = spot(0, 0);
        p.setPen(QPen(k.accent, 2.5));
        p.setBrush(nose[2] >= 0 ? k.accent : QColor(Qt::transparent));
        p.drawEllipse(QPointF(nose[0] * r, -nose[1] * r), 6.5, 6.5);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton)
            return;
        m_down = true;
        m_from = e->position();
        m_was = m_at;
        setCursor(Qt::ClosedHandCursor);
        if (m_light)
            mouseMoveEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!m_down)
            return;
        const double r = width() / 2.0 - 5;
        if (m_light) {
            QPointF q = (e->position() - QPointF(width(), height()) / 2) / r;
            if (const double d = std::hypot(q.x(), q.y()); d > 0.97)
                q *= 0.97 / d;
            return m_moved(q);
        }
        QPointF d = e->position() - m_from;
        if (e->modifiers() & Qt::ShiftModifier)
            (std::abs(d.x()) > std::abs(d.y()) ? d.ry() : d.rx()) = 0;
        QPointF to(m_was.x() + d.x() * 90 / r, std::clamp(m_was.y() - d.y() * 90 / r, -90.0, 90.0));
        for (int a = -720; a <= 720; a += 45) // straight ahead and from the side are easy to hit
            if (std::abs(to.x() - a) < 2.5)
                to.setX(a);
        if (std::abs(to.y()) < 2.5)
            to.setY(0);
        m_moved(to);
    }
    void mouseReleaseEvent(QMouseEvent*) override
    {
        m_down = false;
        setCursor(Qt::OpenHandCursor);
    }
    void mouseDoubleClickEvent(QMouseEvent*) override
    {
        if (!m_light)
            m_moved({});
    }

private:
    bool m_light, m_down = false;
    std::function<void(const QPointF&)> m_moved;
    QPointF m_at, m_from, m_was;
};

ModelPanel::ModelPanel(Document* doc, const std::function<QAction*(const QString&)>& command, const EditPose& editPose, QWidget* parent) : QWidget(parent), m_doc(doc), m_editPose(editPose)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(12, 10, 12, 10);
    v->setSpacing(7);
    m_title = new QLabel;
    m_title->setWordWrap(true);
    v->addWidget(m_title);
    m_none = new QLabel("A 3D model can turn all the way around and still looks drawn, with flat colors and ink lines. Bring in a model (.glb, .vrm, .fbx, .obj), or try it with the practice head.");
    m_none->setWordWrap(true);
    m_none->setProperty("muted", true);
    v->addWidget(m_none);
    auto* row = new QHBoxLayout;
    row->setSpacing(2);
    for (const char* id : {"model-import", "model-practice"}) {
        auto* b = new QToolButton;
        b->setDefaultAction(command(id));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        row->addWidget(b);
    }
    row->addStretch();
    m_all = new QWidget;
    auto* a = new QVBoxLayout(m_all);
    a->setContentsMargins(0, 0, 0, 0);
    a->setSpacing(7);
    v->addWidget(m_all);
    v->addLayout(row);
    v->addStretch();
    auto line = [&] {
        auto* l = new QFrame;
        l->setObjectName("toolLine");
        l->setFixedHeight(1);
        a->addWidget(l);
    };
    auto form = [&] {
        auto* f = new QFormLayout;
        f->setContentsMargins(0, 0, 0, 0);
        f->setVerticalSpacing(5);
        a->addLayout(f);
        return f;
    };
    auto slider = [](const QString& name, int from, int to, const QString& tip) {
        auto* s = new QSlider(Qt::Horizontal);
        s->setRange(from, to);
        s->setAccessibleName(name);
        s->setToolTip(tip);
        return s;
    };

    // Turning
    m_what = new QComboBox;
    m_what->setAccessibleName("What turns");
    m_what->setToolTip("The whole model, or one of its joints");
    m_what->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    form()->addRow("What turns", m_what);
    auto* turn = new QHBoxLayout;
    turn->setSpacing(10);
    m_ball = new Ball(false, [this](const QPointF& to) {
        const QString t = dial(0), u = dial(1);
        m_editPose("Turn Model", "model/ball/" + t, [&](Asp::Pose& p) {
            p.dials[t] = to.x();
            p.dials[u] = to.y();
        });
    });
    turn->addWidget(m_ball, 0, Qt::AlignTop);
    auto* numbers = new QFormLayout;
    numbers->setVerticalSpacing(5);
    const char* const names[] = {"Turn", "Tip", "Lean"};
    const char* const tips[] = {"90 looks to the right of the picture, -90 to the left, 180 shows the back", "Up and down", "To the side, like a clock hand"};
    for (int i = 0; i < 3; ++i) {
        auto* s = m_angle[i] = new QDoubleSpinBox;
        s->setRange(-1080, 1080);
        s->setDecimals(0);
        s->setSingleStep(5);
        s->setSuffix("°");
        s->setAccessibleName(names[i]);
        s->setToolTip(tips[i]);
        numbers->addRow(names[i], s);
        connect(s, &QDoubleSpinBox::valueChanged, this, [this, i](double x) { setDial(i, x); });
    }
    turn->addLayout(numbers, 1);
    a->addLayout(turn);
    connect(m_what, &QComboBox::activated, this, &ModelPanel::refresh);

    // Expressions
    m_faceRow = new QWidget;
    auto* fr = new QHBoxLayout(m_faceRow);
    fr->setContentsMargins(0, 0, 0, 0);
    m_face = new QComboBox;
    m_face->setAccessibleName("Expression");
    m_face->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_face->setMinimumContentsLength(9);
    m_much = slider("How much of the expression", 0, 100, "How much of it");
    fr->addWidget(new QLabel("Expression"));
    fr->addWidget(m_face, 1);
    fr->addWidget(m_much, 1);
    a->addWidget(m_faceRow);
    connect(m_face, &QComboBox::activated, this, &ModelPanel::refresh);
    connect(m_much, &QSlider::valueChanged, this, [this](int x) {
        const QString key = "face:" + m_face->currentText();
        if (!m_filling)
            m_editPose("Expression", "model/" + key, [&](Asp::Pose& p) { p.dials[key] = x / 100.0; });
    });

    // How it is drawn
    line();
    a->addWidget(new QLabel("<b>How it is drawn</b>"));
    auto* light = new QHBoxLayout;
    light->setSpacing(10);
    m_light = new Ball(true, [this](const QPointF& to) {
        look("light", [&](Cartoon& c) {
            c.lightX = to.x();
            c.lightY = to.y();
            c.lightZ = std::sqrt(std::max(0.0, 1 - to.x() * to.x() - to.y() * to.y()));
        });
    });
    light->addWidget(m_light, 0, Qt::AlignTop);
    auto* lf = new QFormLayout;
    lf->setVerticalSpacing(4);
    m_shade = new QCheckBox("Shadow");
    lf->addRow(m_shade);
    m_edge = slider("Size of the shadow", -60, 80, "How far the shadow reaches");
    m_dark = slider("Strength of the shadow", 0, 100, "How dark the shadow is");
    lf->addRow("Size", m_edge);
    lf->addRow("Strength", m_dark);
    light->addLayout(lf, 1);
    a->addLayout(light);
    auto* f = form();
    m_round = slider("Simple shadow", 0, 100, "Shades it like a plain ball: calmer on faces, without small shadows from nose and cheeks");
    f->addRow("Simpler", m_round);
    m_line = slider("Width of the lines", 0, 30, "How wide the ink lines are; all the way to the left = no lines");
    f->addRow("Lines", m_line);
    m_inner = new QCheckBox("Lines inside it too");
    m_inner->setToolTip("Lines where one thing lies in front of another, not only around the whole");
    f->addRow(QString(), m_inner);
    m_ink = new QComboBox;
    m_ink->addItems({"Dark", "From the colors", "Another color…"});
    m_ink->setAccessibleName("Color of the lines");
    f->addRow("Line color", m_ink);
    m_hold = new QComboBox;
    m_hold->addItem("in every frame", 1);
    m_hold->addItem("every 2 frames", 2);
    m_hold->addItem("every 3 frames", 3);
    m_hold->addItem("every 4 frames", 4);
    m_hold->setAccessibleName("It moves");
    m_hold->setToolTip("Drawn cartoons show each drawing for two or three frames. A model that does the same looks more like one.");
    f->addRow("It moves", m_hold);
    connect(m_shade, &QCheckBox::clicked, this, [this](bool on) { look({}, [&](Cartoon& c) { c.shade = on; }); });
    connect(m_inner, &QCheckBox::clicked, this, [this](bool on) { look({}, [&](Cartoon& c) { c.inner = on; }); });
    connect(m_edge, &QSlider::valueChanged, this, [this](int x) { look("edge", [&](Cartoon& c) { c.edge = x / 100.0; }); });
    connect(m_dark, &QSlider::valueChanged, this, [this](int x) { look("dark", [&](Cartoon& c) { c.dark = x / 100.0; }); });
    connect(m_round, &QSlider::valueChanged, this, [this](int x) { look("round", [&](Cartoon& c) { c.round = x / 100.0; }); });
    connect(m_line, &QSlider::valueChanged, this, [this](int x) { look("line", [&](Cartoon& c) { c.line = x; }); });
    connect(m_hold, &QComboBox::activated, this, [this] { look({}, [&](Cartoon& c) { c.hold = m_hold->currentData().toInt(); }); });
    connect(m_ink, &QComboBox::activated, this, [this](int i) {
        QColor to = i == 0 ? Cartoon().ink : QColor();
        if (i == 2) {
            const Part* p = m_doc->part();
            to = QColorDialog::getColor(p && p->cartoon.ink.isValid() ? p->cartoon.ink : Cartoon().ink, this, "Line Color");
            if (!to.isValid())
                return refresh();
        }
        look({}, [&](Cartoon& c) { c.ink = to; });
    });

    for (auto signal : {&Document::changed, &Document::frameChanged, &Document::selectionChanged})
        connect(doc, signal, this, &ModelPanel::refresh);
    refresh();
}

QSize ModelPanel::minimumSizeHint() const
{
    const QSize s = layout()->minimumSize();
    return {s.width(), std::max(s.height(), layout()->totalHeightForWidth(std::max(width(), s.width())))};
}

bool ModelPanel::event(QEvent* e)
{
    const bool done = QWidget::event(e);
    if (e->type() == QEvent::LayoutRequest || e->type() == QEvent::Resize) // (the scroll area doesn't notice by itself)
        QTimer::singleShot(0, this, [this] {
            const int high = std::max(minimumSizeHint().height(), parentWidget() ? parentWidget()->height() : 0);
            if (height() != high)
                resize(width(), high);
        });
    return done;
}

QString ModelPanel::dial(int i) const
{
    static const char* const ways[] = {"turn", "tip", "roll"};
    const QString joint = m_what->currentData().toString();
    return (joint.isEmpty() ? QString() : "joint:" + joint + ":") + ways[i];
}

void ModelPanel::setDial(int i, double v)
{
    if (m_filling)
        return;
    const QString d = dial(i);
    m_editPose("Turn Model", "model/" + d, [&](Asp::Pose& p) { p.dials[d] = v; });
}

void ModelPanel::look(const QString& key, const std::function<void(Cartoon&)>& change)
{
    const int i = m_doc->selected();
    if (m_filling || i < 0 || !m_doc->part()->solid || m_doc->part()->locked)
        return;
    Project next = m_doc->project();
    change(next.scenes[0].parts[i].cartoon);
    m_doc->apply(next, "Look of 3D Model", key.isEmpty() ? key : QString("cartoon/%1/%2").arg(key, m_doc->part()->id));
}

void ModelPanel::refresh()
{
    if (m_paused)
        return;
    const Part* p = m_doc->part();
    const Solid* s = p ? p->solid.get() : nullptr;
    m_all->setVisible(s);
    m_none->setVisible(!s);
    m_title->setText(s ? "<b>" + p->name.toHtmlEscaped() + "</b>" : p ? "\"" + p->name.toHtmlEscaped() + "\" is no 3D model" : QString("No 3D model is selected"));
    if (!s)
        return;
    m_filling = true;
    if (m_shownOf != p->id) {
        m_shownOf = p->id;
        m_what->clear();
        m_what->addItem("The whole model", "");
        for (const auto& [name, label] : Toon::jointsToTurn(*s))
            m_what->addItem(label, name);
        m_face->clear();
        for (const Solid::Face& f : s->faces)
            m_face->addItem(f.name);
    }
    m_all->setEnabled(!p->locked);
    m_faceRow->setVisible(!s->faces.isEmpty());
    const Asp::Pose q = p->pose(m_doc->frame());
    for (int i = 0; i < 3; ++i)
        m_angle[i]->setValue(q.dials.value(dial(i)));
    m_ball->show({q.dials.value(dial(0)), q.dials.value(dial(1))});
    m_much->setValue(int(std::lround(100 * q.dials.value("face:" + m_face->currentText()))));
    const Cartoon& c = p->cartoon;
    const double far = std::hypot(c.lightX, c.lightY, c.lightZ);
    m_light->show(QPointF(c.lightX, c.lightY) / (far > 0 ? far : 1));
    m_shade->setChecked(c.shade);
    for (QWidget* w : std::initializer_list<QWidget*>{m_light, m_edge, m_dark, m_round})
        w->setEnabled(c.shade);
    m_edge->setValue(int(std::lround(c.edge * 100)));
    m_dark->setValue(int(std::lround(c.dark * 100)));
    m_round->setValue(int(std::lround(c.round * 100)));
    m_line->setValue(int(std::lround(c.line)));
    m_inner->setChecked(c.inner);
    m_inner->setEnabled(c.line > 0);
    m_ink->setCurrentIndex(!c.ink.isValid() ? 1 : c.ink == Cartoon().ink ? 0 : 2);
    m_hold->setCurrentIndex(std::max(0, m_hold->findData(c.hold)));
    m_filling = false;
}

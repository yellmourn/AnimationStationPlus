#include "LessonCoach.h"

#include "Theme.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace {
constexpr int kGlow = 8;
const QColor kAmber(255, 182, 48);

// Clicks go through it.
class Ring : public QWidget
{
public:
    explicit Ring(QWidget* parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setObjectName("lessonRing");
        hide();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(kGlow, kGlow, -kGlow, -kGlow);
        for (int i = 0; i < 3; ++i) {
            p.setPen(QPen(QColor(kAmber.red(), kAmber.green(), kAmber.blue(), 40 + i * 30), 2 + (2 - i) * 4));
            p.drawRoundedRect(r, 6, 6);
        }
        p.setPen(QPen(kAmber, 2.5));
        p.drawRoundedRect(r, 6, 6);
    }
};
} // namespace

LessonCoach::LessonCoach(QWidget* window, const Host& host) : QWidget(window), m_host(host)
{
    setObjectName("lessonCard");
    setFixedWidth(350);
    hide();
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(16, 12, 16, 12);
    v->setSpacing(8);
    auto* top = new QHBoxLayout;
    m_title = new QLabel;
    m_title->setWordWrap(true);
    m_title->setStyleSheet("font-weight: 600;");
    m_count = new QLabel;
    m_count->setProperty("muted", true);
    auto* close = new QToolButton;
    close->setIcon(Theme::icon("close"));
    close->setIconSize({12, 12});
    close->setToolTip("End this lesson");
    close->setAccessibleName("End this lesson");
    close->setFocusPolicy(Qt::NoFocus);
    connect(Theme::notifier(), &Theme::Notifier::changed, close, [close] { close->setIcon(Theme::icon("close")); });
    connect(close, &QToolButton::clicked, this, &LessonCoach::stop);
    top->addWidget(m_title, 1);
    top->addWidget(m_count);
    top->addWidget(close);
    v->addLayout(top);
    m_text = new QLabel;
    m_text->setTextFormat(Qt::RichText);
    m_text->setWordWrap(true);
    v->addWidget(m_text);
    m_ok = new QLabel("✓ Well done");
    m_ok->setStyleSheet("color: #4caf75; font-weight: 600;");
    QSizePolicy keep = m_ok->sizePolicy();
    keep.setRetainSizeWhenHidden(true);
    m_ok->setSizePolicy(keep);
    m_back = new QPushButton("Back");
    m_show = new QPushButton("Show Me");
    m_show->setToolTip("Takes the tool, or opens the menu for you");
    m_project = new QPushButton;
    m_next = new QPushButton;
    m_next->setProperty("primary", true);
    auto* row = new QHBoxLayout;
    row->setSpacing(6);
    row->addWidget(m_ok, 1);
    for (QPushButton* b : {m_project, m_back, m_show, m_next}) {
        b->setFocusPolicy(Qt::NoFocus); // (keys stay with the picture)
        row->addWidget(b);
    }
    v->addLayout(row);
    connect(m_back, &QPushButton::clicked, this, [this] { go(m_step - 1); });
    connect(m_next, &QPushButton::clicked, this, [this] { go(m_step + 1); });
    connect(m_show, &QPushButton::clicked, this, [this] {
        if (m_step < m_lesson.steps.size())
            m_host.show(m_lesson.steps[m_step].spot);
    });
    connect(m_project, &QPushButton::clicked, this, [this] {
        stop();
        emit backWanted();
    });
    m_ring = new Ring(window);
    m_timer.setInterval(200);
    connect(&m_timer, &QTimer::timeout, this, &LessonCoach::look);
    m_advance.setSingleShot(true);
    m_advance.setInterval(1000);
    connect(&m_advance, &QTimer::timeout, this, [this] { go(m_step + 1); });
}

LessonCoach::~LessonCoach() { delete m_ring; }

void LessonCoach::start(const Lesson& lesson)
{
    m_lesson = lesson;
    m_moved = m_done = false;
    show();
    go(0);
    m_timer.start();
}

void LessonCoach::moveTo(QWidget* window)
{
    if (window == parentWidget())
        return;
    const bool was = isVisibleTo(parentWidget());
    setParent(window);
    if (m_ring)
        m_ring->setParent(window);
    m_moved = false;
    m_before.change = m_host.state().change; // (each window counts its own steps)
    if (m_done)
        m_at.change = m_before.change;
    if (!was)
        return;
    show();
    place(true);
    look();
}

void LessonCoach::stop()
{
    const bool was = m_timer.isActive();
    m_timer.stop();
    m_advance.stop();
    if (m_ring)
        m_ring->hide();
    hide();
    if (was)
        emit stopped();
}

void LessonCoach::go(int step)
{
    m_advance.stop();
    const int count = int(m_lesson.steps.size());
    if (step < 0)
        return;
    if (step > count) { // the last page's button
        stop();
        emit anotherWanted();
        return;
    }
    // What was done since the last step counted as done already belongs to this one: some people are quick.
    m_before = m_done && step == m_step + 1 ? m_at : m_host.state();
    m_step = step;
    m_done = false;
    m_ok->hide();
    m_title->setText(m_lesson.title);
    m_back->setVisible(step > 0 && step < count);
    m_project->hide();
    if (step == count) {
        Lessons::setDone(m_lesson.id);
        emit finished(m_lesson.id);
        m_count->clear();
        m_text->setText("That's it. You can keep playing with this, or go on with another lesson.");
        m_show->hide();
        m_next->setText("More Lessons");
        const QString back = m_host.back();
        m_project->setVisible(!back.isEmpty());
        m_project->setText("Back to My Project");
        m_project->setToolTip("Opens \"" + back + "\" again");
    } else {
        const LessonStep& s = m_lesson.steps[step];
        m_count->setText(QString("%1 of %2").arg(step + 1).arg(count));
        m_host.open(s.spot); // it has to be seen to be pointed at
        m_text->setText(text(s.text));
        m_show->setVisible(s.spot.startsWith("tool:") || s.spot.startsWith("menu:") || s.spot.startsWith("command:"));
        m_next->setText(step + 1 == count && s.done.isEmpty() ? "Done" : s.done.isEmpty() ? "Next" : "Skip");
    }
    m_text->setMinimumHeight(m_text->heightForWidth(width() - 32)); // the text decides the height
    layout()->activate();
    adjustSize();
    place(true);
    placeRing();
}

QString LessonCoach::text(const QString& raw) const
{
    static const QRegularExpression re("\\{(\\w+):([^}]*)\\}|\\*([^*]+)\\*");
    QString out;
    qsizetype from = 0;
    auto it = re.globalMatch(raw);
    while (it.hasNext()) {
        const auto m = it.next();
        out += raw.mid(from, m.capturedStart() - from).toHtmlEscaped();
        out += "<b>" + (m.captured(1).isEmpty() ? m.captured(3) : m_host.word(m.captured(1), m.captured(2))).toHtmlEscaped() + "</b>";
        from = m.capturedEnd();
    }
    return out + raw.mid(from).toHtmlEscaped();
}

bool LessonCoach::isDone(const QString& done, const State& a, const State& b)
{
    const QString kind = done.section(':', 0, 0), what = done.section(':', 1);
    if (kind == "change")
        return b.change != a.change && !b.redo && (what.isEmpty() || what.split('|').contains(b.step));
    if (kind == "undo")
        return b.change != a.change && b.redo;
    if (kind == "frame")
        return what.isEmpty() ? b.frame != a.frame : b.frame == what.toInt();
    if (kind == "tool")
        return b.tool == what;
    if (kind == "select")
        return what.isEmpty() ? b.part != a.part : b.part == what;
    if (kind == "clip")
        return what.isEmpty() ? !b.clip.isEmpty() : b.clip == what;
    if (kind == "range")
        return b.range;
    if (kind == "playing")
        return b.playing;
    if (kind == "stopped")
        return !b.playing;
    if (kind == "zoom")
        return std::abs(b.zoom - a.zoom) > 1e-6;
    if (kind == "view")
        return (b.pan - a.pan).manhattanLength() > 1;
    if (kind == "color")
        return b.color != a.color;
    if (kind == "command" || kind == "event")
        return b.happened.value(done) != a.happened.value(done);
    return false;
}

void LessonCoach::look()
{
    if (m_ring)
        m_ring->raise();
    raise(); // (panels that were moved come in front)
    place();
    placeRing();
    if (m_step >= m_lesson.steps.size() || m_done || QApplication::mouseButtons() != Qt::NoButton)
        return;
    const State now = m_host.state();
    if (!isDone(m_lesson.steps[m_step].done, m_before, now))
        return;
    m_done = true;
    m_at = now;
    m_ok->show();
    m_next->setText("Next");
    m_advance.start();
}

// In the corner of the picture that covers least of what the step is about and of the part in use. It stays there during a step.
void LessonCoach::place(bool choose)
{
    const QRect all = parentWidget()->rect().adjusted(4, 4, -4, -4);
    QRect r(pos(), size());
    if (!m_moved) {
        const auto inside = [this](const QRect& s) { return s.isEmpty() ? QRect() : QRect(parentWidget()->mapFromGlobal(s.topLeft()), s.size()); };
        const QRect home = inside(m_host.rect("panel:home")); // there, away from its buttons and projects
        const QRect c = (home.isEmpty() ? inside(m_host.rect("canvas")) : home).adjusted(12, 12, -12, -12);
        if (c.isEmpty())
            return;
        const auto corner = [&](int i) {
            r.moveTopLeft({i / 2 ? c.right() - r.width() + 1 : c.left(), i % 2 ? c.bottom() - r.height() + 1 : c.top()});
            return r;
        };
        if (!home.isEmpty()) {
            m_corner = 3;
        } else if (choose) {
            const QString about = m_step < m_lesson.steps.size() ? m_lesson.steps[m_step].spot : QString();
            const QRect spot = about == "canvas" ? QRect() : inside(m_host.rect(about)), part = inside(m_host.rect("part:" + m_host.state().part));
            const auto covers = [&](const QRect& q) {
                const QRect a = corner(m_corner) & q;
                return qint64(a.width()) * a.height() * !a.isEmpty();
            };
            qint64 least = -1;
            int best = 0;
            for (int i = 0; i < 4; ++i) {
                m_corner = i;
                const qint64 much = covers(spot) * 4 + covers(part);
                if (least < 0 || much < least) {
                    least = much;
                    best = i;
                }
            }
            m_corner = best;
        }
        r = corner(m_corner);
        // A window that is narrow already has a place beside its picture: the picture stays free
        if (const QRect aside = inside(m_host.rect("aside")); !aside.isEmpty()) {
            QRect there(QPoint(aside.left(), aside.bottom() - r.height() + 1), r.size());
            const QString about = m_step < m_lesson.steps.size() ? m_lesson.steps[m_step].spot : QString();
            if (about == "canvas" || !there.intersects(inside(m_host.rect(about))))
                r = there;
        }
    }
    r.moveLeft(std::clamp(r.left(), all.left(), std::max(all.left(), all.right() - r.width())));
    r.moveTop(std::clamp(r.top(), all.top(), std::max(all.top(), all.bottom() - r.height())));
    if (r.topLeft() != pos())
        move(r.topLeft());
}

void LessonCoach::placeRing()
{
    if (!m_ring)
        return;
    const QString spot = m_step < m_lesson.steps.size() ? m_lesson.steps[m_step].spot : QString();
    const QRect r = spot.isEmpty() || spot == "canvas" ? QRect() : m_host.rect(spot);
    if (r.isEmpty()) {
        m_ring->hide();
        return;
    }
    const QRect g = QRect(parentWidget()->mapFromGlobal(r.topLeft()), r.size()).adjusted(-kGlow - 2, -kGlow - 2, kGlow + 2, kGlow + 2);
    if (m_ring->geometry() != g)
        m_ring->setGeometry(g);
    m_ring->show();
}

void LessonCoach::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.fillRect(rect(), Theme::c().panel);
    p.setPen(QPen(kAmber, 2));
    p.drawRect(QRectF(rect()).adjusted(1, 1, -1, -1));
}

void LessonCoach::mousePressEvent(QMouseEvent* e) { m_grab = e->position().toPoint(); }

void LessonCoach::mouseMoveEvent(QMouseEvent* e)
{
    if (!(e->buttons() & Qt::LeftButton))
        return;
    m_moved = true;
    move(mapToParent(e->position().toPoint()) - m_grab);
    place();
}

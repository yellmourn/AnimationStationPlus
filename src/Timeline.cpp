#include "Timeline.h"

#include "Theme.h"

#include <QColorDialog>
#include <QDragEnterEvent>
#include <QHelpEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QToolTip>
#include <QUrl>

#include <algorithm>
#include <cmath>

using namespace Asp;

namespace {
constexpr int kHead = 26, kRow = 25, kLeft = 330, kIcon = 22;
const char* const kValues[] = {"Position", "Size", "Angle"};
} // namespace

Timeline::Timeline(Document* doc, QWidget* parent) : QWidget(parent), m_doc(doc), m_h(new QScrollBar(Qt::Horizontal, this)), m_v(new QScrollBar(Qt::Vertical, this))
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
    setAccessibleName("Timeline");
    connect(m_h, &QScrollBar::valueChanged, this, qOverload<>(&QWidget::update));
    connect(m_v, &QScrollBar::valueChanged, this, qOverload<>(&QWidget::update));
    connect(doc, &Document::changed, this, &Timeline::rebuild);
    connect(doc, &Document::frameChanged, this, [this] {
        showFrame(m_doc->frame());
        update();
    });
    connect(doc, &Document::selectionChanged, this, qOverload<>(&QWidget::update));
    connect(doc, &Document::rangeChanged, this, qOverload<>(&QWidget::update));
    connect(Theme::notifier(), &Theme::Notifier::changed, this, qOverload<>(&QWidget::update));
    rebuild();
}

void Timeline::setOnion(bool on, int before, int after)
{
    m_onion = on;
    m_before = before;
    m_after = after;
    update();
}

void Timeline::setFrameWidth(int px)
{
    px = std::clamp(px, 4, 60);
    if (px == m_fw)
        return;
    const int f = m_doc->frame(), x = xOf(f);
    m_fw = px;
    updateScroll();
    m_h->setValue((f - 1) * m_fw - (x - kLeft)); // the current frame stays where it is
    update();
    emit frameWidthChanged(px);
}

void Timeline::rebuild()
{
    m_rows.clear();
    const auto& parts = m_doc->scene().parts;
    for (int i = 0; i < parts.size(); ++i) {
        m_rows.append({i, -1});
        if (m_open.contains(parts[i].id))
            for (int v = 0; v < 3; ++v)
                m_rows.append({i, v});
    }
    updateScroll();
    update();
}

void Timeline::updateScroll()
{
    const int bar = m_h->sizeHint().height();
    m_h->setGeometry(kLeft, height() - bar, std::max(0, width() - kLeft - bar), bar);
    m_v->setGeometry(width() - bar, kHead, bar, std::max(0, height() - kHead - bar));
    const int seen = std::max(1, width() - kLeft - bar), rows = std::max(1, height() - kHead - bar);
    m_h->setPageStep(seen);
    m_h->setSingleStep(m_fw);
    m_h->setRange(0, std::max(0, (m_doc->scene().length + 12) * m_fw - seen));
    m_v->setPageStep(rows);
    m_v->setSingleStep(kRow);
    m_v->setRange(0, std::max(0, int(m_rows.size()) * kRow - rows));
}

void Timeline::resizeEvent(QResizeEvent*) { updateScroll(); }

int Timeline::xOf(int frame) const { return kLeft + (frame - 1) * m_fw - m_h->value(); }
int Timeline::yOf(int row) const { return kHead + row * kRow - m_v->value(); }
int Timeline::frameAt(int x) const { return int(std::floor(double(x - kLeft + m_h->value()) / m_fw)) + 1; }
int Timeline::rowAt(int y) const
{
    if (y < kHead)
        return -1;
    const int r = (y - kHead + m_v->value()) / kRow;
    return r < m_rows.size() ? r : -1;
}

QPoint Timeline::framePoint(int part, int frame) const
{
    if (part < 0)
        return {xOf(frame) + m_fw / 2, kHead - 8};
    for (int r = 0; r < m_rows.size(); ++r)
        if (m_rows[r].part == part && m_rows[r].value < 0)
            return {xOf(frame) + m_fw / 2, yOf(r) + kRow / 2};
    return {};
}

QPoint Timeline::switchPoint(int part, int which) const { return {4 + kIcon * which + kIcon / 2, framePoint(part, 1).y()}; }

void Timeline::showFrame(int f)
{
    const int seen = m_h->pageStep(), x = (f - 1) * m_fw;
    if (x < m_h->value())
        m_h->setValue(x);
    else if (x + m_fw > m_h->value() + seen)
        m_h->setValue(x + m_fw - seen + (m_drag == None ? seen / 2 : 0));
}

void Timeline::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const auto& k = Theme::c();
    const Scene& s = m_doc->scene();
    const int right = m_v->x(), bottom = m_h->y(), now = m_doc->frame();
    const qreal ratio = devicePixelRatioF();
    p.fillRect(rect(), k.panel);
    const int first = std::max(1, frameAt(kLeft)), last = frameAt(right);
    auto grid = [&](int y, int h) {
        const int end = xOf(s.length + 1);
        if (end < right)
            p.fillRect(QRect(QPoint(std::max(kLeft, end), y), QPoint(right, y + h - 1)), k.off);
        p.setPen(k.grid);
        const int every = m_fw >= 8 ? 1 : 5;
        for (int f = first; f <= last; ++f)
            if (f % every == 0)
                p.drawLine(xOf(f + 1) - 1, y, xOf(f + 1) - 1, y + h - 1);
    };
    auto icon = [&](const char* name, int column, int y, bool on, bool strong = false) {
        QColor c = strong ? k.accent : k.text;
        if (!on)
            c.setAlphaF(0.32f);
        p.drawPixmap(4 + column * kIcon + 3, y + (kRow - 16) / 2, Theme::pixmap(name, 16, c, ratio));
    };
    auto shown = [](double v) { return QString::number(std::round(v * 10) / 10); };

    p.save();
    p.setClipRect(0, kHead, right, bottom - kHead);
    for (int r = std::max(0, rowAt(kHead)); r < m_rows.size() && yOf(r) < bottom; ++r) {
        const int y = yOf(r);
        const Part& part = s.parts[m_rows[r].part];
        const int value = m_rows[r].value;
        const bool sel = m_rows[r].part == m_doc->selected();
        p.setClipRect(kLeft, kHead, right - kLeft, bottom - kHead);
        grid(y, kRow);
        const int from = xOf(part.first), to = xOf((part.last ? std::min(part.last, s.length) : s.length) + 1);
        if (value < 0 && to > from) {
            QColor bar = k.exposure;
            if (part.hidden)
                bar.setAlphaF(0.4f);
            p.fillRect(QRect(from, y + 3, to - from - 1, kRow - 7), bar);
            p.fillRect(QRect(from, y + 3, 4, kRow - 7), part.color);
            if (part.last)
                p.fillRect(QRect(to - 3, y + 3, 2, kRow - 7), k.muted);
            if (part.loopTo && xOf(part.loopTo + 1) < to) { // from here on it repeats by itself
                const QRect again = QRect(QPoint(std::max(from, xOf(part.loopTo + 1)), y + 3), QPoint(to - 2, y + kRow - 5));
                QColor c = k.panel;
                c.setAlphaF(0.45f);
                p.fillRect(again, QBrush(c, Qt::BDiagPattern));
                const QColor mark = part.loopAll ? k.accent : k.text;
                for (int f = part.loopFrom; f <= s.length; f += part.loopTo - part.loopFrom + 1)
                    p.fillRect(QRect(xOf(f), y + kRow - 6, 2, 3), mark);
                p.fillRect(QRect(QPoint(xOf(part.loopFrom), y + kRow - 4), QPoint(xOf(part.loopTo + 1) - 2, y + kRow - 4)), mark);
            }
        }
        if (value < 0 && part.drawings.size() > 1) { // which drawing, where it changes
            QFont tiny = font();
            tiny.setPixelSize(10);
            p.setFont(tiny);
            p.setPen(k.text);
            for (int i = 0; i < part.poses.size(); ++i) {
                const Pose& q = part.poses[i];
                if (i > 0 && part.poses[i - 1].drawing == q.drawing)
                    continue;
                int next = s.length + 1;
                for (int n = int(part.poses.size()) - 1; n > i; --n)
                    if (part.poses[n].drawing != part.poses[n - 1].drawing)
                        next = part.poses[n].frame;
                const QRect box(QPoint(xOf(q.frame) + m_fw - 1, y + 3), QPoint(xOf(next) - 3, y + kRow - 5));
                if (box.width() > 8 && q.drawing < part.drawings.size() && box.left() < right && box.right() > kLeft)
                    p.drawText(box, Qt::AlignVCenter, p.fontMetrics().elidedText(part.drawings[q.drawing]->name, Qt::ElideRight, box.width()));
            }
            p.setFont(font());
        }
        for (int i = 0; i + 1 < part.poses.size(); ++i) // on its way to the next pose
            if (part.poses[i].move != Pose::Hold && part.poses[i + 1].frame > part.poses[i].frame + 1) {
                const int a = xOf(part.poses[i].frame) + m_fw / 2 + 5, b = xOf(part.poses[i + 1].frame) + m_fw / 2 - 6, m = y + kRow / 2 - 1;
                p.setPen(QPen(k.key, 1.4));
                p.drawLine(a, m, b, m);
                p.drawLine(b - 3, m - 3, b, m);
                p.drawLine(b - 3, m + 3, b, m);
            }
        for (int i = 0; i < part.poses.size(); ++i) {
            const Pose& q = part.poses[i];
            if (q.frame < first || q.frame > last)
                continue;
            if (value >= 0 && i > 0) { // a value has a square where it changes
                const Pose& b = part.poses[i - 1];
                if (value == 0 ? b.pos == q.pos : value == 1 ? (b.sx == q.sx && b.sy == q.sy) : b.angle == q.angle)
                    continue;
            }
            const int d = std::clamp(m_fw - 4, 3, 9);
            p.setPen(k.keyEdge);
            p.setBrush(k.key);
            p.drawRect(xOf(q.frame) + (m_fw - d) / 2 - 1, y + (kRow - d) / 2 - 1, d, d);
        }
        // Left side
        p.setClipRect(0, kHead, kLeft - 2, bottom - kHead);
        p.fillRect(0, y, kLeft, kRow, sel ? k.accentSoft : k.panel);
        if (value < 0) {
            icon(part.hidden ? "eye-off" : "eye", 0, y, !part.hidden);
            icon("solo", 1, y, m_doc->solo.contains(part.id), true);
            icon(part.locked ? "lock" : "unlock", 2, y, part.locked);
            icon("onion", 3, y, part.onion);
            p.setPen(k.line);
            p.setBrush(part.color);
            p.drawRect(4 + 4 * kIcon + 5, y + 6, 12, 12);
            const int ax = 4 + 5 * kIcon + 10, ay = y + kRow / 2;
            p.setPen(Qt::NoPen);
            p.setBrush(k.text);
            p.setRenderHint(QPainter::Antialiasing);
            p.drawPolygon(m_open.contains(part.id) ? QPolygon({{ax - 4, ay - 2}, {ax + 4, ay - 2}, {ax, ay + 3}}) : QPolygon({{ax - 2, ay - 4}, {ax - 2, ay + 4}, {ax + 3, ay}}));
            p.setRenderHint(QPainter::Antialiasing, false);
            p.setPen(part.locked || part.hidden ? k.muted : k.text);
            const QRect box(4 + 6 * kIcon, y, kLeft - 4 - 6 * kIcon - 8, kRow);
            const int up = s.parentOf(m_rows[r].part);
            const QString name = p.fontMetrics().elidedText(part.name, Qt::ElideRight, up >= 0 ? box.width() - 60 : box.width());
            p.drawText(box, Qt::AlignVCenter, name);
            if (up >= 0) { // what it is attached to
                const int x = box.x() + p.fontMetrics().horizontalAdvance(name) + 8;
                p.drawPixmap(x, y + (kRow - 12) / 2, Theme::pixmap("link", 12, k.muted, ratio));
                p.setPen(k.muted);
                p.drawText(QRect(x + 15, y, box.right() - x - 15, kRow), Qt::AlignVCenter, p.fontMetrics().elidedText(s.parts[up].name, Qt::ElideRight, box.right() - x - 15));
            }
            if (m_drag == Reorder && m_dropOn == m_rows[r].part) {
                p.setPen(QPen(k.accent, 2));
                p.setBrush(Qt::NoBrush);
                p.drawRect(QRect(1, y + 1, kLeft - 5, kRow - 3));
            }
        } else {
            const Pose& q = part.pose(now);
            const QString v = value == 0 ? shown(q.pos.x()) + ", " + shown(q.pos.y())
                            : value == 1 ? shown(q.sx * 100) + "%, " + shown(q.sy * 100) + "%"
                                         : shown(q.angle) + QChar(0x00b0);
            p.setPen(k.muted);
            p.drawText(QRect(4 + 6 * kIcon + 10, y, 90, kRow), Qt::AlignVCenter, kValues[value]);
            p.setPen(k.text);
            p.drawText(QRect(kLeft - 130, y, 120, kRow), Qt::AlignVCenter | Qt::AlignRight, v);
        }
        p.setClipRect(0, kHead, right, bottom - kHead);
        p.setPen(k.line);
        p.drawLine(0, y + kRow - 1, right, y + kRow - 1);
    }
    if (m_doc->rangeFrom()) { // chosen frames, for the selected part
        for (int r = 0; r < m_rows.size(); ++r)
            if (m_rows[r].part == m_doc->selected() && m_rows[r].value < 0) {
                p.setClipRect(kLeft, kHead, right - kLeft, bottom - kHead);
                const QRect box(QPoint(xOf(m_doc->rangeFrom()), yOf(r)), QPoint(xOf(m_doc->rangeTo() + 1) - 2, yOf(r) + kRow - 2));
                QColor c = k.accent;
                c.setAlphaF(0.3f);
                p.fillRect(box, c);
                p.setPen(QPen(k.accent, 1));
                p.setBrush(Qt::NoBrush);
                p.drawRect(box);
                p.setClipRect(0, kHead, right, bottom - kHead);
            }
    }
    if (m_drag == Reorder && m_dropAt >= 0 && m_dropOn < 0) {
        int y = yOf(int(m_rows.size()));
        for (int r = 0; r < m_rows.size(); ++r)
            if (m_rows[r].part == m_dropAt && m_rows[r].value < 0)
                y = yOf(r);
        p.fillRect(0, y - 2, kLeft, 3, k.accent);
    }
    p.restore();

    // The numbers above the frames
    p.fillRect(0, 0, width(), kHead, k.panel);
    p.setClipRect(kLeft, 0, right - kLeft, bottom);
    grid(0, kHead);
    if (m_onion) {
        QColor g("#2fb86a"), r("#e5575e");
        p.fillRect(QRect(QPoint(xOf(std::max(1, now - m_before)), 0), QPoint(xOf(now) - 1, 5)), g);
        p.fillRect(QRect(QPoint(xOf(now + 1), 0), QPoint(xOf(std::min(s.length, now + m_after) + 1) - 1, 5)), r);
        // Grips, also when nothing is shown on that side
        p.fillRect(xOf(std::max(1, now - m_before)) - 3, 0, 5, 9, g);
        p.fillRect(xOf(std::min(s.length, now + m_after) + 1) - 3, 0, 5, 9, r);
    }
    QFont small = font();
    small.setPixelSize(11);
    p.setFont(small);
    int every = 5;
    while (every * m_fw < 34)
        every *= 2;
    for (int f = first; f <= last; ++f)
        if ((f % every == 0 || f == 1) && std::abs(f - now) * m_fw > 22) {
            p.setPen(f <= s.length ? k.muted : k.grid.lighter(Theme::dark() ? 140 : 80));
            p.drawText(QRect(xOf(f) - 20, 7, m_fw + 40, kHead - 7), Qt::AlignCenter, QString::number(f));
        }
    if (s.loopStart > 1 || s.loopStop < s.length)
        p.fillRect(QRect(QPoint(xOf(s.loopStart), kHead - 3), QPoint(xOf(s.loopStop + 1) - 1, kHead - 1)), k.accent);
    const QColor red("#e5484d");
    const QString number = QString::number(now);
    const int nw = std::max(m_fw, p.fontMetrics().horizontalAdvance(number) + 8);
    p.fillRect(xOf(now) + (m_fw - nw) / 2, 7, nw, kHead - 7, red);
    p.setPen(Qt::white);
    p.drawText(QRect(xOf(now) + (m_fw - nw) / 2, 7, nw, kHead - 7), Qt::AlignCenter, number);
    QColor soft = red;
    soft.setAlphaF(0.2f);
    p.fillRect(xOf(now), kHead, m_fw, bottom - kHead, soft);
    p.fillRect(xOf(now), kHead, 2, bottom - kHead, red);
    p.fillRect(xOf(s.length + 1) - 2, 0, 3, bottom, k.accent);

    p.setClipping(false);
    p.setFont(font());
    p.fillRect(0, 0, kLeft - 2, kHead, k.header);
    for (int i = 0; i < 4; ++i) {
        const char* names[] = {"eye", "solo", "unlock", "onion"};
        p.drawPixmap(4 + i * kIcon + 3, 5, Theme::pixmap(names[i], 16, k.muted, ratio));
    }
    p.setPen(k.muted);
    p.drawText(QRect(4 + 6 * kIcon, 0, 100, kHead), Qt::AlignVCenter, "Parts");
    p.drawText(QRect(kLeft - 110, 0, 100, kHead), Qt::AlignVCenter | Qt::AlignRight, "Values");
    p.setPen(k.line);
    p.drawLine(0, kHead - 1, right, kHead - 1);
    p.fillRect(kLeft - 2, 0, 2, height(), k.line);
    if (s.parts.isEmpty()) {
        p.setPen(k.muted);
        p.drawText(QRect(0, kHead, kLeft, bottom - kHead), Qt::AlignCenter, "No parts yet.\nImport a picture, or draw one.");
    }
}

void Timeline::toggle(int part, int which)
{
    const Part& now = m_doc->scene().parts[part];
    if (which == 1) {
        if (!m_doc->solo.remove(now.id))
            m_doc->solo.insert(now.id);
        return m_doc->soloChanged();
    }
    if (which == 5) {
        if (!m_open.remove(now.id))
            m_open.insert(now.id);
        return rebuild();
    }
    Project next = m_doc->project();
    Part& p = next.scenes[0].parts[part];
    if (which == 0) {
        p.hidden = !p.hidden;
        m_doc->apply(next, p.hidden ? "Hide Part" : "Show Part");
    } else if (which == 2) {
        p.locked = !p.locked;
        m_doc->apply(next, p.locked ? "Lock Part" : "Unlock Part");
    } else if (which == 3) {
        p.onion = !p.onion;
        m_doc->apply(next, "Faint Copies of Part");
    } else if (which == 4) {
        const QColor c = QColorDialog::getColor(p.color, this, "Mark in the timeline");
        if (!c.isValid())
            return;
        p.color = c;
        m_doc->apply(next, "Part Color");
    }
}

void Timeline::mousePressEvent(QMouseEvent* e)
{
    if (m_drag != None)
        return;
    const QPoint at = e->position().toPoint();
    const int f = std::clamp(frameAt(at.x()), 1, m_doc->scene().length);
    m_from = at;
    m_fromFrame = f;
    m_moved = false;
    m_start = m_doc->project();
    m_part.clear();
    if (at.y() < kHead) {
        if (e->button() != Qt::LeftButton || at.x() < kLeft)
            return;
        const int now = m_doc->frame(), n = m_doc->scene().length;
        if (m_onion && at.y() <= 9 && std::abs(at.x() - xOf(std::max(1, now - m_before))) <= 5)
            m_drag = Before;
        else if (m_onion && at.y() <= 9 && std::abs(at.x() - xOf(std::min(n, now + m_after) + 1)) <= 5)
            m_drag = After;
        else if (std::abs(at.x() - xOf(n + 1)) <= 4)
            m_drag = Length;
        else if (e->modifiers() & Qt::ShiftModifier) {
            m_drag = Range;
            m_doc->setRange(f, f);
        } else {
            m_drag = Scrub;
            m_doc->setRange(0, 0);
            m_doc->setFrame(f);
        }
        return;
    }
    const int r = rowAt(at.y());
    if (r < 0) {
        if (at.x() >= kLeft && e->button() == Qt::LeftButton) {
            m_drag = Scrub;
            m_doc->setFrame(f);
        }
        return;
    }
    const int part = m_rows[r].part;
    const Part& p = m_doc->scene().parts[part];
    if (at.x() < kLeft) {
        const int column = (at.x() - 4) / kIcon;
        if (e->button() == Qt::LeftButton && m_rows[r].value < 0 && column < 6)
            return toggle(part, column);
        m_doc->select(p.id);
        if (e->button() == Qt::LeftButton && m_rows[r].value < 0) {
            m_drag = Reorder;
            m_dropAt = m_dropOn = -1;
            m_part = p.id;
        }
        return;
    }
    if (e->button() == Qt::LeftButton && (e->modifiers() & Qt::ShiftModifier)) {
        // From where it was looked at up to here, or from here on
        const bool more = m_doc->part() && m_doc->part()->id == p.id;
        m_doc->select(p.id);
        m_fromFrame = more ? (m_doc->rangeFrom() ? (f < m_doc->rangeFrom() ? m_doc->rangeTo() : m_doc->rangeFrom()) : m_doc->frame()) : f;
        m_drag = Range;
        m_doc->setRange(m_fromFrame, f);
        return;
    }
    m_doc->select(p.id);
    if (e->button() != Qt::LeftButton) {
        m_doc->setFrame(f);
        return;
    }
    if (!m_doc->inRange(f))
        m_doc->setRange(0, 0);
    m_part = p.id;
    if (m_rows[r].value < 0 && !p.locked) {
        const int end = p.last ? std::min(p.last, m_doc->scene().length) : m_doc->scene().length;
        if (std::abs(at.x() - xOf(p.first)) <= 4)
            m_drag = First;
        else if (std::abs(at.x() - xOf(end + 1)) <= 4)
            m_drag = Last;
    }
    if (m_drag == None) {
        m_drag = p.hasPose(f) && p.lookFrame(f) == f && !p.locked ? MovePose : Scrub;
        m_doc->setFrame(f);
    }
}

void Timeline::mouseMoveEvent(QMouseEvent* e)
{
    const QPoint at = e->position().toPoint();
    if (m_drag == None) {
        const int now = m_doc->frame(), n = m_doc->scene().length, r = rowAt(at.y());
        bool edge = false;
        if (at.x() >= kLeft && at.y() < kHead)
            edge = std::abs(at.x() - xOf(n + 1)) <= 4
                || (m_onion && at.y() <= 9 && (std::abs(at.x() - xOf(std::max(1, now - m_before))) <= 5 || std::abs(at.x() - xOf(std::min(n, now + m_after) + 1)) <= 5));
        else if (at.x() >= kLeft && r >= 0 && m_rows[r].value < 0) {
            const Part& p = m_doc->scene().parts[m_rows[r].part];
            edge = !p.locked && (std::abs(at.x() - xOf(p.first)) <= 4 || std::abs(at.x() - xOf((p.last ? std::min(p.last, n) : n) + 1)) <= 4);
        }
        return setCursor(edge ? Qt::SizeHorCursor : Qt::ArrowCursor);
    }
    const int f = std::clamp(frameAt(at.x()), 1, m_doc->scene().length);
    if (m_drag == Scrub)
        return m_doc->setFrame(f);
    if (m_drag == Range)
        return m_doc->setRange(m_fromFrame, f);
    const int edge = int(std::lround(double(at.x() - kLeft + m_h->value()) / m_fw)) + 1; // nearest line: the one before this frame
    if (m_drag == Before || m_drag == After) {
        const int now = m_doc->frame();
        if (m_drag == Before)
            m_before = std::clamp(now - edge, 0, 48);
        else
            m_after = std::clamp(edge - 1 - now, 0, 48);
        emit onionChanged(m_before, m_after);
        return update();
    }
    if (!m_moved && (at - m_from).manhattanLength() < 4)
        return;
    m_moved = true;
    if (m_drag == Reorder) {
        const int r = rowAt(std::max(kHead, at.y()));
        m_dropOn = -1;
        m_dropAt = r < 0 ? int(m_doc->scene().parts.size()) : m_rows[r].part;
        if (r >= 0 && m_rows[r].value < 0 && std::abs(at.y() - yOf(r) - kRow / 2) <= 6 && m_doc->scene().parts[m_rows[r].part].id != m_part) {
            m_dropOn = m_rows[r].part; // right on another part: attach
            return update();
        }
        if (r >= 0) { // the lower half of a part (with its open values) means after it
            int top = r, rows = 1;
            while (top > 0 && m_rows[top - 1].part == m_rows[r].part)
                --top;
            while (top + rows < m_rows.size() && m_rows[top + rows].part == m_rows[r].part)
                ++rows;
            if (at.y() > yOf(top) + rows * kRow / 2)
                ++m_dropAt;
        }
        return update();
    }
    Project next = m_start;
    Scene& s = next.scenes[0];
    if (m_drag == Length) {
        s.setLength(std::max(1, edge - 1));
        return m_doc->preview(next);
    }
    const int i = s.indexOf(m_part);
    if (i < 0)
        return cancelDrag();
    Part& p = s.parts[i];
    if (m_drag == First) {
        p.first = std::clamp(edge, 1, p.last ? std::min(p.last, s.length) : s.length);
    } else if (m_drag == Last) {
        const int end = std::clamp(edge - 1, p.first, s.length);
        p.last = end >= s.length ? 0 : end;
    } else if (m_drag == MovePose) {
        // Over another pose it takes that one's place.
        Pose q = p.poses[p.keyIndex(m_fromFrame)];
        p.poses.removeAt(p.keyIndex(m_fromFrame));
        q.frame = f;
        p.poses.removeIf([f](const Pose& o) { return o.frame == f; });
        p.poses.insert(std::lower_bound(p.poses.begin(), p.poses.end(), q, [](const Pose& a, const Pose& b) { return a.frame < b.frame; }), q);
        m_doc->preview(next);
        return m_doc->setFrame(f);
    }
    m_doc->preview(next);
}

void Timeline::cancelDrag()
{
    m_drag = None;
    m_doc->cancelPreview();
    update();
}

void Timeline::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton)
        return;
    const Drag was = m_drag;
    m_drag = None;
    if (was == Reorder && m_moved && m_dropOn >= 0) {
        const int from = m_doc->scene().indexOf(m_part);
        Project next = m_doc->project();
        if (from >= 0 && next.scenes[0].canAttach(from, m_dropOn)) {
            if (next.scenes[0].parentOf(from) != m_dropOn) {
                next.scenes[0].attach(from, m_dropOn, m_doc->frame(), false);
                m_doc->apply(next, "Attach Part");
                emit say("Attached. It now moves and turns with \"" + next.scenes[0].parts[m_dropOn].name + "\".");
            }
        } else {
            emit say("That part is attached to this one already, so it can't go the other way around.");
        }
    } else if (was == Reorder && m_moved && m_dropAt >= 0) {
        Project next = m_doc->project();
        auto& parts = next.scenes[0].parts;
        const int from = next.scenes[0].indexOf(m_part);
        const int to = m_dropAt > from ? m_dropAt - 1 : m_dropAt;
        if (from >= 0 && to != from) {
            parts.move(from, to);
            m_doc->apply(next, "Change Order");
        }
    } else if (m_doc->previewing()) {
        const char* names[] = {"", "", "", "", "Length of Animation", "Move Pose", "Part Appears", "Part Disappears", "", ""};
        if (m_moved)
            m_doc->apply(m_doc->project(), names[was]);
    }
    m_dropAt = m_dropOn = -1;
    updateScroll();
    update();
}

void Timeline::mouseDoubleClickEvent(QMouseEvent* e)
{
    const QPoint at = e->position().toPoint();
    const int r = rowAt(at.y());
    if (r >= 0 && at.x() < kLeft && at.x() >= 4 + 6 * kIcon && m_rows[r].value < 0) {
        m_drag = None;
        renamePart(m_rows[r].part);
    } else {
        mousePressEvent(e);
    }
}

void Timeline::renamePart(int part)
{
    if (part < 0 || part >= m_doc->scene().parts.size())
        return;
    delete m_edit;
    m_edit = new QLineEdit(m_doc->scene().parts[part].name, this);
    const QString id = m_doc->scene().parts[part].id;
    m_edit->setGeometry(4 + 6 * kIcon - 6, framePoint(part, 1).y() - kRow / 2, kLeft - 6 * kIcon - 4, kRow);
    m_edit->selectAll();
    m_edit->show();
    m_edit->setFocus();
    connect(m_edit, &QLineEdit::editingFinished, this, [this, id] {
        if (!m_edit)
            return;
        const QString name = m_edit->text().trimmed();
        m_edit->deleteLater();
        m_edit = nullptr;
        const int i = m_doc->scene().indexOf(id);
        if (i < 0 || name.isEmpty() || name == m_doc->scene().parts[i].name)
            return;
        Project next = m_doc->project();
        next.scenes[0].parts[i].name = name;
        m_doc->apply(next, "Rename Part");
    });
}

void Timeline::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape && m_drag != None)
        return cancelDrag();
    const int n = int(m_doc->scene().parts.size());
    switch (e->key()) {
    case Qt::Key_Left: return m_doc->setFrame(m_doc->frame() - 1);
    case Qt::Key_Right: return m_doc->setFrame(m_doc->frame() + 1);
    case Qt::Key_Up:
    case Qt::Key_Down:
        if (n)
            m_doc->select(m_doc->scene().parts[std::clamp(m_doc->selected() + (e->key() == Qt::Key_Up ? -1 : 1), 0, n - 1)].id);
        return;
    case Qt::Key_F2: return renamePart(m_doc->selected());
    default: QWidget::keyPressEvent(e);
    }
}

void Timeline::contextMenuEvent(QContextMenuEvent* e)
{
    cancelDrag();
    emit menuWanted(e->globalPos(), e->pos().x() >= kLeft);
}

void Timeline::wheelEvent(QWheelEvent* e)
{
    const int d = e->angleDelta().y() ? e->angleDelta().y() : e->angleDelta().x();
    if (e->modifiers() & Qt::ControlModifier)
        setFrameWidth(m_fw + (d > 0 ? std::max(1, m_fw / 6) : -std::max(1, m_fw / 6)));
    else if ((e->modifiers() & Qt::ShiftModifier) || e->angleDelta().y() == 0)
        m_h->setValue(m_h->value() - d);
    else
        m_v->setValue(m_v->value() - d / 2);
    e->accept();
}

void Timeline::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void Timeline::dropEvent(QDropEvent* e)
{
    QStringList files;
    for (const QUrl& u : e->mimeData()->urls())
        if (u.isLocalFile())
            files << u.toLocalFile();
    if (!files.isEmpty())
        emit filesDropped(files);
}

bool Timeline::event(QEvent* e)
{
    if (e->type() == QEvent::ToolTip) {
        auto* h = static_cast<QHelpEvent*>(e);
        const int r = rowAt(h->y()), column = (h->x() - 4) / kIcon;
        QString t;
        if (h->x() < 4 + 6 * kIcon && (h->y() < kHead || (r >= 0 && m_rows[r].value < 0))) {
            const char* tips[] = {"Show or hide. Hidden parts are also left out of the GIF or video.", "Show only this part while you work", "Lock: can't be changed by accident",
                                  "Faint copies of this part", "Color of its mark", "Show its position, size and angle"};
            t = tips[std::clamp(column, 0, 5)];
        } else if (h->y() < 10 && m_onion && h->x() > kLeft) {
            t = "Drag the green or red end to see more or fewer faint copies";
        } else if (r >= 0 && h->x() < kLeft) {
            t = "Drag between two parts to change what is in front, or onto another part to attach it. Double-click to rename.";
        } else if (r >= 0 && m_rows[r].value < 0) {
            t = "Squares are poses. Hold Shift and drag to choose several frames.";
        }
        if (t.isEmpty())
            QToolTip::hideText();
        else
            QToolTip::showText(h->globalPos(), t, this);
        return true;
    }
    return QWidget::event(e);
}

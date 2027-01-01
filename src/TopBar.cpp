#include "TopBar.h"

#include "Theme.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QWindow>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>
#endif

namespace {
constexpr int kHeight = 30;

class CaptionButton : public QToolButton
{
public:
    enum Kind { Minimize, Maximize, Close };
    CaptionButton(Kind kind, QWidget* parent) : QToolButton(parent), m_kind(kind)
    {
        const char* names[] = {"Minimize", "Maximize", "Close"};
        setObjectName(QString("window-") + names[kind]);
        setToolTip(names[kind]);
        setAccessibleName(names[kind]);
        setFixedSize(46, kHeight);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const bool hot = underMouse() || isDown(), close = m_kind == Close;
        QColor wash = Theme::c().text;
        wash.setAlpha(isDown() ? 50 : 28);
        if (hot)
            p.fillRect(rect(), close ? QColor(isDown() ? 0xf1707a : 0xe81123) : wash);
        p.setPen(QPen(hot && close ? QColor(Qt::white) : Theme::c().text, 1));
        p.setRenderHint(QPainter::Antialiasing, close);
        const QPoint c = rect().center();
        if (m_kind == Minimize)
            p.drawLine(c + QPoint(-5, 0), c + QPoint(5, 0));
        else if (close) {
            p.drawLine(c + QPoint(-5, -5), c + QPoint(5, 5));
            p.drawLine(c + QPoint(-5, 5), c + QPoint(5, -5));
        } else if (window()->isMaximized()) {
            p.drawRect(QRect(c + QPoint(-5, -3), QSize(8, 8)));
            p.drawPolyline(QPolygon({c + QPoint(-3, -3), c + QPoint(-3, -5), c + QPoint(5, -5), c + QPoint(5, 3), c + QPoint(3, 3)}));
        } else
            p.drawRect(QRect(c + QPoint(-5, -5), QSize(10, 10)));
    }

private:
    Kind m_kind;
};
} // namespace

bool TopBar::slim()
{
#ifdef Q_OS_WIN
    return true;
#else
    return qEnvironmentVariableIsSet("ASP_SLIM_BAR");
#endif
}

TopBar::TopBar(QMainWindow* window) : QWidget(window), m_window(window), m_menus(new QMenuBar(this)), m_icon(new QLabel(this)), m_title(new QLabel(this))
{
    setObjectName("topBar");
    setAttribute(Qt::WA_StyledBackground);
    window->setMenuWidget(this);
    m_icon->setPixmap(QIcon(":/app.ico").pixmap(QSize(18, 18), devicePixelRatioF()));
    m_icon->setContentsMargins(9, 0, 5, 0);
    m_title->setProperty("muted", true);
    m_title->setAlignment(Qt::AlignCenter);
    m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_menus->setNativeMenuBar(false);
    m_menus->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    row->addWidget(m_icon);
    row->addWidget(m_menus);
    row->addWidget(m_title, 1);
    if (!slim()) {
        m_title->hide();
        row->addStretch(1);
        return;
    }
    setFixedHeight(kHeight);
    auto button = [&](CaptionButton::Kind k) {
        auto* b = new CaptionButton(k, this);
        row->addWidget(b);
        return b;
    };
    connect(button(CaptionButton::Minimize), &QToolButton::clicked, window, &QWidget::showMinimized);
    m_maximize = button(CaptionButton::Maximize);
    connect(m_maximize, &QToolButton::clicked, this, &TopBar::toggle);
    connect(button(CaptionButton::Close), &QToolButton::clicked, window, &QWidget::close);
    connect(window, &QWidget::windowTitleChanged, this, &TopBar::showTitle);
    window->installEventFilter(this);
}

void TopBar::takeFrame()
{
    if (!slim())
        return;
#ifdef Q_OS_WIN
    // Windows has to ask again how large the frame is (see nativeEvent)
    SetWindowPos(reinterpret_cast<HWND>(m_window->winId()), nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
#else
    m_window->setWindowFlag(Qt::FramelessWindowHint);
#endif
}

void TopBar::toggle() { m_window->isMaximized() ? m_window->showNormal() : m_window->showMaximized(); }

void TopBar::showTitle()
{
    QString t = m_window->windowTitle();
    t.replace("[*]", m_window->isWindowModified() ? "*" : "");
    const int room = std::max(0, m_title->width() - 24);
    const QFontMetrics m = m_title->fontMetrics();
    if (m.horizontalAdvance(t) > room) // the name of the project matters more
        t.remove(QString::fromUtf8(" – AnimationStationPlus"));
    m_title->setText(m.elidedText(t, Qt::ElideRight, room));
}

void TopBar::showState()
{
    if (m_maximize)
        m_maximize->setToolTip(m_window->isMaximized() ? "Restore" : "Maximize");
    update();
}

bool TopBar::eventFilter(QObject* o, QEvent* e)
{
    if (o == m_window && e->type() == QEvent::ModifiedChange)
        showTitle();
    if (o == m_window && e->type() == QEvent::WindowStateChange)
        showState();
    return QWidget::eventFilter(o, e);
}

void TopBar::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    layout()->activate(); // (the name needs its new width)
    showTitle();
}

bool TopBar::isCaption(const QPoint& at) const
{
    if (!slim() || !rect().contains(at))
        return false;
    const QWidget* w = childAt(at);
    return !w || w == m_title || w == m_icon || (w == m_menus && !m_menus->actionAt(m_menus->mapFrom(this, at)));
}

// (On Windows these two never come here: there the spots count as a title bar.)
void TopBar::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton && isCaption(e->position().toPoint()) && m_window->windowHandle())
        m_window->windowHandle()->startSystemMove();
}

void TopBar::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton && isCaption(e->position().toPoint()))
        toggle();
}

bool TopBar::nativeEvent(const QByteArray& type, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    if (type != "windows_generic_MSG")
        return false;
    const MSG* m = static_cast<MSG*>(message);
    if (m->message != WM_NCCALCSIZE && m->message != WM_NCHITTEST)
        return false;
    const UINT dpi = GetDpiForWindow(m->hwnd);
    const int pad = GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
    const int fx = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + pad, fy = GetSystemMetricsForDpi(SM_CYFRAME, dpi) + pad;
    if (m->message == WM_NCCALCSIZE) {
        if (!m->wParam)
            return false;
        // Borders at the sides and below stay, the title bar goes.
        RECT& r = reinterpret_cast<NCCALCSIZE_PARAMS*>(m->lParam)->rgrc[0];
        r.left += fx;
        r.right -= fx;
        r.bottom -= fy;
        if (IsZoomed(m->hwnd)) {
            r.top += fy; // (a maximized window hangs over the edge of the screen by its frame)
            // A taskbar that hides itself only comes back when a line of the screen is left free for it.
            MONITORINFO screen{};
            screen.cbSize = sizeof screen;
            GetMonitorInfoW(MonitorFromWindow(m->hwnd, MONITOR_DEFAULTTONEAREST), &screen);
            for (UINT edge : {ABE_LEFT, ABE_TOP, ABE_RIGHT, ABE_BOTTOM}) {
                APPBARDATA bar{};
                bar.cbSize = sizeof bar;
                bar.uEdge = edge;
                bar.rc = screen.rcMonitor;
                if (!SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &bar))
                    continue;
                if (edge == ABE_LEFT)
                    r.left += 1;
                else if (edge == ABE_TOP)
                    r.top += 1;
                else if (edge == ABE_RIGHT)
                    r.right -= 1;
                else
                    r.bottom -= 1;
            }
        }
        *result = 0;
        return true;
    }
    *result = DefWindowProcW(m->hwnd, m->message, m->wParam, m->lParam);
    if (*result != HTCLIENT)
        return true;
    POINT pt{GET_X_LPARAM(m->lParam), GET_Y_LPARAM(m->lParam)};
    ScreenToClient(m->hwnd, &pt);
    if (!IsZoomed(m->hwnd) && pt.y >= 0 && pt.y < fy) {
        *result = HTTOP; // the upper edge, for resizing, lies inside the window now
        return true;
    }
    const qreal scale = m_window->devicePixelRatioF();
    if (!isVisible() || !isCaption(mapFrom(m_window, QPoint(int(pt.x / scale), int(pt.y / scale)))))
        return false;
    *result = HTCAPTION;
    return true;
#else
    Q_UNUSED(type);
    Q_UNUSED(message);
    Q_UNUSED(result);
    return false;
#endif
}

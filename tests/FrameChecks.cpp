// The line at the top (icon, menus, name, window buttons) and the colors of light mode.

#include "Check.h"
#include "Canvas.h"
#include "MainWindow.h"
#include "Theme.h"
#include "TopBar.h"

#include <QAction>
#include <QCloseEvent>
#include <QLabel>
#include <QMenuBar>
#include <QSettings>
#include <QToolButton>

#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

static double brightness(const QColor& c)
{
    auto f = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
}
static double contrast(const QColor& a, const QColor& b)
{
    const double x = brightness(a), y = brightness(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

void frame(const QString& dir, const QString& shots)
{
    QSettings().remove("window");
    Theme::set(false);
    const Theme::Colors k = Theme::c();
    // Light, but nothing glaring, and everything easy to read
    for (const QColor& c : {k.window, k.panel, k.header, k.field, k.desk})
        CHECK(c.lightness() > 150 && c.lightness() < 240);
    CHECK(k.field.lightness() > k.panel.lightness() && k.panel.lightness() > k.header.lightness());
    for (const QColor& back : {k.panel, k.header, k.field, k.accentSoft})
        CHECK(contrast(k.text, back) >= 7);
    for (const QColor& back : {k.panel, k.header, k.field})
        CHECK(contrast(k.muted, back) >= 4.5);
    CHECK(contrast(k.onAccent, k.accent) >= 4.5);

    auto w = std::make_unique<MainWindow>(dir + "/FrameRecovery");
    w->setWindowState(Qt::WindowNoState);
    w->setGeometry(40, 50, 960, 650);
    w->show();
    wait(200);
    TopBar* top = w->topBar();
    QMenuBar* menus = w->menuBar();
    CHECK(w->menuWidget() == top && menus->parentWidget() == top && menus->actions().size() >= 10);
    CHECK(top->mapTo(w.get(), QPoint()) == QPoint() && top->height() <= 32 && top->width() == w->width());
    auto* close = w->findChild<QToolButton*>("window-Close");
    auto* most = w->findChild<QToolButton*>("window-Maximize");
    auto* least = w->findChild<QToolButton*>("window-Minimize");
    CHECK(close && most && least);
    if (!close || !most || !least)
        return;
    CHECK(close->geometry().right() == top->width() - 1 && most->x() < close->x() && least->x() < most->x());
    // Every menu can be seen, and only empty spots move the window
    for (QAction* a : menus->actions()) {
        const QRect r = menus->actionGeometry(a).translated(menus->pos());
        CHECK(r.left() > 20 && r.right() < least->x() && !top->isCaption(r.center()));
    }
    CHECK(top->isCaption({8, 15}) && top->isCaption({least->x() - 5, 15}) && !top->isCaption(close->geometry().center()));
    bool named = false;
    for (QLabel* l : top->findChildren<QLabel*>())
        named = named || l->text().contains(w->document()->project().name);
    CHECK(named);
    for (bool dark : {false, true}) {
        Theme::set(dark);
        wait(50);
        CHECK(w->canvas()->grab().toImage().pixelColor(2, 2) == Theme::c().desk); // the switch reaches the space around the page
        if (!shots.isEmpty())
            w->grab().save(shots + (dark ? "/frame-dark.png" : "/frame-light.png"));
    }
#ifdef Q_OS_WIN
    const HWND h = reinterpret_cast<HWND>(w->winId());
    auto inside = [&] { // where the contents lie on the screen, and the whole window
        RECT c{}, f{};
        GetClientRect(h, &c);
        MapWindowPoints(h, nullptr, reinterpret_cast<POINT*>(&c), 2);
        GetWindowRect(h, &f);
        return QPair<RECT, RECT>(c, f);
    };
    auto hit = [&](QPoint at) {
        const qreal s = w->devicePixelRatioF();
        POINT p{LONG(at.x() * s), LONG(at.y() * s)};
        ClientToScreen(h, &p);
        return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y));
    };
    CHECK(inside().first.top == inside().second.top); // no title bar above it
    CHECK(hit({least->x() - 5, 20}) == HTCAPTION && hit({8, 20}) == HTCAPTION);
    CHECK(hit(close->geometry().center() + QPoint(0, 5)) == HTCLIENT);
    CHECK(hit(menus->actionGeometry(menus->actions().first()).translated(menus->pos()).center() + QPoint(0, 5)) == HTCLIENT);
    CHECK(hit({least->x() - 5, 1}) == HTTOP && hit({300, 300}) == HTCLIENT);
    CHECK(GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME);
#endif
    const QRect before = w->geometry();
    CHECK(before == QRect(40, 50, 960, 650));
    std::printf("smallest height %d\n", w->minimumSizeHint().height());
    most->click();
    wait(400);
    CHECK(w->isMaximized() && most->toolTip() == "Restore");
#ifdef Q_OS_WIN
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
    const RECT c = inside().first;
    CHECK(c.top == mi.rcWork.top && c.left == mi.rcWork.left && c.right == mi.rcWork.right && c.bottom == mi.rcWork.bottom); // nothing cut off
#endif
    most->click();
    wait(400);
    CHECK(!w->isMaximized() && most->toolTip() == "Maximize");
    std::printf("window %d,%d %dx%d, after maximize and back %d,%d %dx%d\n", before.x(), before.y(), before.width(), before.height(), w->x(), w->y(), w->width(), w->height());
    CHECK(w->geometry() == before);
    // Closed by its button, it comes back at the same place and size, as often as you like
    for (int i = 0; i < 2; ++i) {
        w->findChild<QToolButton*>("window-Close")->click();
        wait(100);
        CHECK(!w->isVisible());
        w = std::make_unique<MainWindow>(dir + "/FrameRecovery");
        w->show();
        wait(200);
        std::printf("opened again: %d,%d %dx%d\n", w->x(), w->y(), w->width(), w->height());
        CHECK(w->geometry() == before);
    }
    w->close();
    QSettings().remove("window");
}

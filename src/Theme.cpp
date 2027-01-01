#include "Theme.h"

#include <QApplication>
#include <QHash>
#include <QPainter>
#include <QPalette>
#include <QPixmapCache>
#include <QStyle>
#include <QStyleFactory>
#include <QSvgRenderer>
#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

namespace Theme {
namespace {
bool g_dark = true;

const Colors kDark{"#252627", "#313234", "#2a2b2c", "#1c1d1e", "#dcdddf", "#9da0a4", "#1f2021", "#2fb7c2", "#23545a",
                   "#4a4b4d", "#6d7075", "#292a2b", "#3b3d3f", "#f4f5f6", "#17181a", "#04252a"};
const Colors kLight{"#d3d5d8", "#f1f2f3", "#dfe1e4", "#bdc1c5", "#212427", "#5c6166", "#ffffff", "#0b8f9a", "#bfe5e8",
                    "#b5b8bb", "#b9bfc5", "#dcdee1", "#d2d5d8", "#1d2023", "#ffffff", "#ffffff"};

const QHash<QString, QString>& paths()
{
    static const QHash<QString, QString> p{
        {"new", "M6 3h8l4 4v14H6zM14 3v4h4"},
        {"open", "M3 19V6h6l2 2h9v11z"},
        {"save", "M5 4h11l3 3v13H5zM8 4v5h7V4M8 20v-6h8v6"},
        {"undo", "M8 5L4 9l4 4M4 9h9a6 6 0 0 1 0 11H9"},
        {"redo", "M16 5l4 4-4 4M20 9h-9a6 6 0 0 0 0 11h4"},
        {"import", "M4 5h16v14H4zM4 16l5-5 4 4 2-2 5 4M15.5 9h.01"},
        {"pose", "M5 3l6 16 2.5-6.5L20 10z"},
        {"pivot", "M12 3v18M3 12h18M12 7a5 5 0 1 0 .01 0"},
        {"hand", "M7 12V6.5a1.5 1.5 0 0 1 3 0V11V4.5a1.5 1.5 0 0 1 3 0V11V5.5a1.5 1.5 0 0 1 3 0V12V8.5a1.5 1.5 0 0 1 3 0V15a6 6 0 0 1-6 6h-1c-3 0-4-1.5-5.5-4L4 13.5c1-1.5 2-1 3 .5"},
        {"zoom", "M10.5 4a6.5 6.5 0 1 0 .01 0M15.500 15.500L21 21M8 10.500h5M10.500 8v5"},
        {"play", "M7 4l12 8-12 8z"},
        {"pause", "M7 5v14M17 5v14"},
        {"first", "M6 5v14M19 5L9 12l10 7z"},
        {"last", "M18 5v14M5 5l10 7-10 7z"},
        {"prev", "M16 5L7 12l9 7z"},
        {"next", "M8 5l9 7-9 7z"},
        {"loop", "M4 12V9a3 3 0 0 1 3-3h12l-3-3M20 12v3a3 3 0 0 1-3 3H5l3 3"},
        {"onion", "M9 5a7 7 0 1 0 .01 0M15 5a7 7 0 0 1 0 14"},
        {"eye", "M2 12s4-6 10-6 10 6 10 6-4 6-10 6S2 12 2 12zM12 9.5a2.5 2.500 0 1 0 .01 0"},
        {"eye-off", "M4 10c2 3 5 4.500 8 4.500S18 13 20 10M7 13.500L5.500 16M12 14.500V17.500M17 13.500L18.500 16"},
        {"lock", "M6 11h12v9H6zM8.500 11V8a3.500 3.500 0 0 1 7 0v3"},
        {"unlock", "M6 11h12v9H6zM8.500 11V8a3.500 3.500 0 0 1 6.800-1"},
        {"solo", "M12 4a8 8 0 1 0 .01 0M12 9a3 3 0 1 0 .01 0"},
        {"plus", "M12 5v14M5 12h14"},
        {"minus", "M5 12h14"},
        {"key", "M12 5l7 7-7 7-7-7z"},
        {"key-prev", "M14 6l6 6-6 6-6-6zM5 6v12"},
        {"key-next", "M10 6l6 6-6 6-6-6zM19 6v12"},
        {"move", "M12 3v18M3 12h18M9 6l3-3 3 3M9 18l3 3 3-3M6 9l-3 3 3 3M18 9l3 3-3 3"},
        {"turn", "M19 12a7 7 0 1 1-2-5M17 3v4h-4"},
        {"resize", "M4 20h7v-7H4zM14 4h6v6M20 4l-8 8"},
        {"light", "M12 8a4 4 0 1 0 .01 0M12 2v2M12 20v2M2 12h2M20 12h2M5 5l1.500 1.500M17.500 17.500L19 19M19 5l-1.500 1.500M6.500 17.500L5 19"},
        {"brush", "M20 4L10 14M10 14c-3-1-5 1-5 3s-1 3-2 3c5 1 9-1 9-4zM18 3l3 3"},
        {"pencil", "M4 20l1-5L16 4l4 4L9 19zM14 6l4 4"},
        {"eraser", "M9 20l-5-5L14 5l6 6-9 9zM9 10l6 6M9 20h11"},
        {"fill", "M10 4l9 9-8 7-8-8zM10 4L8 2M5 11h12M20 15c1.500 2 2 3 2 4a2 2 0 0 1-4 0c0-1 .5-2 2-4z"},
        {"pick", "M14 7l3 3M12 5l7 7M15 8L6 17l-2 3 3-2 9-9M15 6l2-2a2 2 0 0 1 3 3l-2 2"},
        {"cut", "M20 4L8 16M20 20L8 8M6 5a2.500 2.500 0 1 0 .01 0M6 14a2.500 2.500 0 1 0 .01 0"},
        {"trace", "M4 4h11v11H4zM9 9h11v11H9"},
        {"bend", "M5 21V13c0-6 4-9 13-9M10 21v-6c0-4 2-6 8-6M18 2v9"},
        {"reach", "M4 4l7 6-1 8 8 2M4 4h.01M11 10a1.500 1.500 0 1 0 .01 0M18 18a2 2 0 1 0 .01 0"},
        {"grid", "M4 4h16v16H4zM4 12h16M12 4v16"},
        {"bones", "M6 5a2 2 0 1 0 .01 0M12 12a2 2 0 1 0 .01 0M18 17a2 2 0 1 0 .01 0M7.500 8.500l3 4M13.500 15l3 3"},
        {"bone", "M7.500 5a2 2 0 0 0-3 2.500 2 2 0 0 0 1.500 3c.8 0 1.300-.3 2-.3l6 6c0 .7-.3 1.200-.3 2a2 2 0 0 0 3.500.8 2 2 0 0 0 1.800-3.500c-.8 0-1.300.3-2 .3l-6-6c0-.7.3-1.200.3-2A2 2 0 0 0 7.500 5z"},
        {"joint", "M4 20l5-5M15 9l5-5M12 9a3 3 0 1 0 .01 0"},
        {"weights", "M12 4v16M12 4c-5 2-7 5-7 8s2 6 7 8M12 7c3 1 4 3 4 5s-1 4-4 5"},
        {"tree", "M10 3h5v4h-5zM3 17h5v4H3zM16 17h5v4h-5zM12.500 7v5M5.500 17v-5h13v5"},
        {"base", "M12 4v10M8 10l4 4 4-4M12 15a8 3 0 1 0 .01 0"},
        {"mirror", "M12 3v18M9 7L3 17h6zM15 7l6 10h-6z"},
        {"try", "M4 20c6 0 5-9 9-11M13 9a2 2 0 1 0 .01 0M15 5l3-2M17 8h4M16 12l3 2"},
        {"file-in", "M6 3h8l4 4v14H6zM12 9v7M9 13l3 3 3-3"},
        {"up", "M6 15l6-6 6 6"},
        {"down", "M6 9l6 6 6-6"},
        {"pin", "M12 21v-7M8 14h8l-2-4V5h1V3H9v2h1v5z"},
        {"link", "M10 14a4 4 0 0 0 6 0l3-3a4 4 0 0 0-6-6l-1 1M14 10a4 4 0 0 0-6 0l-3 3a4 4 0 0 0 6 6l1-1"},
        {"page", "M6 3h8l4 4v14H6zM14 3v4h4M12 11v6M9 14h6"},
        {"copy", "M8 8h12v12H8zM16 8V4H4v12h4"},
        {"sound", "M4 9v6h4l5 4V5L8 9zM16 9a4 4 0 0 1 0 6M18.500 6a8 8 0 0 1 0 12"},
        {"sound-off", "M4 9v6h4l5 4V5L8 9zM16 9.500l5 5M21 9.500l-5 5"},
        {"mic", "M12 3a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3zM6 11a6 6 0 0 0 12 0M12 17v4M9 21h6"},
        {"face", "M12 3a9 9 0 1 0 .01 0M8.500 9.500h.01M15.500 9.500h.01M8 14c2 3 6 3 8 0"},
        {"turn-head", "M12 5a7 7 0 1 0 .01 0M9 11h.01M13 11h.01M8 2L5 4.500 8 7M16 2l3 2.500L16 7"},
        {"walk", "M13 3.500a1.500 1.500 0 1 0 .01 0M12.500 8l-1 6 4 3 1 4M11.500 14L9 17l-3 3M12.500 8L8 10v3M12.500 8l2 3 3 1"},
        {"person", "M12 3a3.500 3.500 0 1 0 .01 0M5 21c0-6 2-9 7-9s7 3 7 9"},
        {"mouth", "M3 12c4-5 7-4 9-3 2-1 5-2 9 3-3 5-6 6-9 6s-6-1-9-6zM5 12h14"},
        {"camera", "M3 7h12v10H3zM15 11l6-3.500v9L15 13M6.500 4.500a1.800 1.800 0 1 0 .01 0M11.500 4.500a1.800 1.800 0 1 0 .01 0"},
        {"landscape", "M3 19l6-9 4 5.500 2.500-3L21 19zM17 5a2 2 0 1 0 .01 0"},
        {"branches", "M6 4v14h5M6 10h5M14 8h6v4h-6zM14 16h6v4h-6zM3 4h6"},
        {"home", "M4 11l8-7 8 7M6 9.500V20h12V9.500M10 20v-6h4v6"},
        {"lessons", "M2 9l10-5 10 5-10 5zM6 11.500V17c3 2.500 9 2.500 12 0v-5.500M22 9v6"},
        {"back", "M11 5l-7 7 7 7M4 12h16"},
        {"tiles", "M4 4h6v6H4zM14 4h6v6h-6zM4 14h6v6H4zM14 14h6v6h-6z"},
        {"rows", "M4 6h.01M9 6h11M4 12h.01M9 12h11M4 18h.01M9 18h11"},
        {"order", "M7 4v16M3.500 16L7 20l3.500-4M17 20V4M13.500 8L17 4l3.500 4"},
        {"close", "M7 7l10 10M17 7L7 17"},
    };
    return p;
}

QString sheet(const Colors& k)
{
    QString s = R"(
QToolTip { background: @field; color: @text; border: 1px solid @grid; padding: 4px; }
QMainWindow, QMenuBar { background: @header; }
QMenuBar { color: @text; padding: 2px 4px; }
QMenuBar::item { padding: 4px 9px; background: transparent; }
QMenuBar::item:selected { background: @accentSoft; }
QMenu { background: @panel; color: @text; border: 1px solid @line; padding: 4px; }
QMenu::item { padding: 5px 26px 5px 22px; }
QMenu::item:selected { background: @accentSoft; }
QMenu::item:disabled { color: @muted; }
QMenu::separator { height: 1px; background: @grid; margin: 4px 6px; }
QToolBar { background: @panel; border: none; border-bottom: 1px solid @line; spacing: 3px; padding: 4px 8px; }
QToolBar::separator { width: 1px; background: @grid; margin: 4px 7px; }
QToolButton { background: transparent; color: @text; border: 1px solid transparent; border-radius: 4px; padding: 4px; }
QToolButton:hover { background: @grid; }
QToolButton:checked { background: @accentSoft; border-color: @accent; }
QToolButton:focus { border-color: @accent; }
QToolButton::menu-indicator { image: none; }
QPushButton { background: @field; color: @text; border: 1px solid @grid; border-radius: 4px; padding: 5px 13px; }
QPushButton:hover, QPushButton:focus { border-color: @accent; }
QPushButton:pressed { background: @accentSoft; }
QPushButton:disabled { color: @muted; }
QPushButton[primary="true"] { background: @accent; color: @onAccent; border-color: @accent; font-weight: 600; }
QPushButton[primary="true"]:hover, QPushButton[primary="true"]:focus { border-color: @text; }
QSpinBox, QDoubleSpinBox, QLineEdit, QComboBox { background: @field; color: @text; border: 1px solid @grid; border-radius: 3px; padding: 3px 6px; selection-background-color: @accent; selection-color: @onAccent; min-height: 18px; }
QSpinBox:focus, QDoubleSpinBox:focus, QLineEdit:focus, QComboBox:focus { border-color: @accent; }
QSpinBox:disabled, QDoubleSpinBox:disabled { color: @muted; }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { width: 14px; border: none; background: transparent; }
QAbstractSpinBox::up-button:hover, QAbstractSpinBox::down-button:hover { background: @grid; }
QAbstractSpinBox::up-arrow { image: url(:/ui/up.svg); width: 8px; height: 5px; }
QAbstractSpinBox::down-arrow { image: url(:/ui/down.svg); width: 8px; height: 5px; }
QComboBox::drop-down { width: 20px; border: none; }
QComboBox::down-arrow { image: url(:/ui/down.svg); width: 8px; height: 5px; }
QComboBox QAbstractItemView { background: @panel; color: @text; selection-background-color: @accentSoft; selection-color: @text; border: 1px solid @grid; }
QCheckBox, QRadioButton { spacing: 7px; }
QCheckBox::indicator, QRadioButton::indicator { width: 13px; height: 13px; border: 1px solid @muted; background: @field; }
QCheckBox::indicator { border-radius: 3px; }
QRadioButton::indicator { border-radius: 7px; }
QCheckBox::indicator:checked { background: @accent; border-color: @accent; image: url(:/ui/check-@mode.svg); }
QRadioButton::indicator:checked { border-color: @accent; background: qradialgradient(cx:0.5, cy:0.5, radius:0.5, fx:0.5, fy:0.5, stop:0 @accent, stop:0.55 @accent, stop:0.65 @field, stop:1 @field); }
QCheckBox::indicator:hover, QRadioButton::indicator:hover, QCheckBox::indicator:focus, QRadioButton::indicator:focus { border-color: @text; }
QDockWidget { color: @text; }
QMainWindow::separator { background: @line; width: 3px; height: 3px; }
QMainWindow::separator:hover { background: @accent; }
QTabBar { qproperty-drawBase: 0; }
#toolLine { background: @grid; border: none; }
QTabBar::tab { background: @header; color: @muted; padding: 5px 13px; border: none; border-top: 2px solid transparent; }
QTabBar::tab:selected { background: @panel; color: @text; border-top-color: @accent; }
#panel { background: @panel; }
#header { background: @header; }
#tab { background: @panel; border-top: 2px solid @accent; }
QLabel[muted="true"] { color: @muted; }
QTextBrowser, QListWidget, QTreeWidget { background: @field; color: @text; border: 1px solid @grid; }
QListWidget::item:selected, QTreeWidget::item:selected { background: @accentSoft; color: @text; }
QTreeWidget::branch:selected { background: @accentSoft; }
QListWidget::indicator { width: 13px; height: 13px; border: 1px solid @muted; border-radius: 3px; background: @field; }
QListWidget::indicator:checked { background: @accent; border-color: @accent; image: url(:/ui/check-@mode.svg); }
)";
    const QHash<QString, QColor> map{{"@header", k.header}, {"@panel", k.panel}, {"@line", k.line}, {"@text", k.text}, {"@muted", k.muted},
                                     {"@field", k.field}, {"@grid", k.grid}, {"@onAccent", k.onAccent}};
    s.replace("@mode", g_dark ? "dark" : "light");
    s.replace("@accentSoft", k.accentSoft.name());
    s.replace("@accent", k.accent.name());
    for (auto it = map.begin(); it != map.end(); ++it)
        s.replace(it.key(), it.value().name());
    return s;
}
} // namespace

const Colors& c() { return g_dark ? kDark : kLight; }
bool dark() { return g_dark; }

Notifier* notifier()
{
    static Notifier n;
    return &n;
}

void set(bool on)
{
    g_dark = on;
    const Colors& k = c();
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QPalette p;
    p.setColor(QPalette::Window, k.panel);
    p.setColor(QPalette::WindowText, k.text);
    p.setColor(QPalette::Base, k.field);
    p.setColor(QPalette::AlternateBase, k.panel);
    p.setColor(QPalette::Text, k.text);
    p.setColor(QPalette::Button, k.panel);
    p.setColor(QPalette::ButtonText, k.text);
    p.setColor(QPalette::Highlight, k.accent);
    p.setColor(QPalette::HighlightedText, k.onAccent);
    p.setColor(QPalette::PlaceholderText, k.muted);
    p.setColor(QPalette::Link, k.accent);
    for (auto r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, r, k.muted);
    QApplication::setPalette(p);
    qApp->setStyleSheet(sheet(k));
    for (QWidget* w : QApplication::topLevelWidgets())
        titleBar(w);
    emit notifier()->changed();
}

void titleBar(QWidget* w)
{
#ifdef Q_OS_WIN
    if (!w->isWindow() || !w->testAttribute(Qt::WA_WState_Created))
        return;
    const BOOL on = g_dark;
    const HWND h = reinterpret_cast<HWND>(w->winId());
    if (FAILED(DwmSetWindowAttribute(h, 20, &on, sizeof(on)))) // (19 on Windows 10 before 20H1)
        DwmSetWindowAttribute(h, 19, &on, sizeof(on));
#else
    Q_UNUSED(w);
#endif
}

QPixmap pixmap(const QString& name, int size, const QColor& color, qreal ratio)
{
    const QString key = QString("asp/%1/%2/%3/%4").arg(name).arg(size).arg(color.name(QColor::HexArgb)).arg(ratio);
    QPixmap out;
    if (QPixmapCache::find(key, &out))
        return out;
    const QString svg = QString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><path d='%1' fill='none' stroke='%2' stroke-width='1.7' "
                                "stroke-linecap='round' stroke-linejoin='round'/></svg>").arg(paths().value(name), color.name());
    QSvgRenderer r(svg.toUtf8());
    out = QPixmap(QSize(size, size) * ratio);
    out.setDevicePixelRatio(ratio);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setOpacity(color.alphaF());
    r.render(&p, QRectF(0, 0, size, size));
    p.end();
    QPixmapCache::insert(key, out);
    return out;
}

QIcon icon(const QString& name, const QColor& color)
{
    QIcon i;
    QColor off = c().muted;
    off.setAlphaF(0.45f);
    for (qreal r : {1.0, 1.5, 2.0, 3.0}) {
        i.addPixmap(pixmap(name, 18, color.isValid() ? color : c().text, r));
        i.addPixmap(pixmap(name, 18, off, r), QIcon::Disabled);
    }
    return i;
}

} // namespace Theme

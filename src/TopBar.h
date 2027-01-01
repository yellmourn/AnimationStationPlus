#pragma once

#include <QByteArray>
#include <QWidget>

class QLabel;
class QMainWindow;
class QMenuBar;
class QToolButton;

// The one line at the top of the main window: icon, menus, the project's name, and the buttons for minimize, maximize and close.
// Its empty parts move the window (double-click = maximize). On Windows the real frame stays, so that resizing, snapping and the
// shadow keep working; only its title bar is taken away. Elsewhere the system's title bar stays, unless ASP_SLIM_BAR=1.
class TopBar : public QWidget
{
    Q_OBJECT
public:
    explicit TopBar(QMainWindow* window); // becomes its menu widget
    static bool slim();
    // Once the window passes its messages to nativeEvent, and before it gets its size: otherwise Qt goes on counting the title
    // bar, and the window comes back a little taller after every start.
    void takeFrame();

    QMenuBar* menus() const { return m_menus; }
    void showTitle();                         // from the title of the window
    void showState();                         // maximized or not
    bool isCaption(const QPoint& at) const;   // an empty spot that moves the window
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result); // true = dealt with

protected:
    void resizeEvent(QResizeEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void toggle();

    QMainWindow* m_window;
    QMenuBar* m_menus;
    QLabel *m_icon, *m_title;
    QToolButton* m_maximize = nullptr;
};

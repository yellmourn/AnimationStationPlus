#pragma once

#include <QColor>
#include <QIcon>
#include <QObject>

class QWidget;

// Dark and light mode: colors for everything we draw ourselves, and the look of the ordinary controls.
namespace Theme {
struct Colors {
    QColor window, panel, header, line, text, muted, field, accent, accentSoft, desk, exposure, off, grid, key, keyEdge, onAccent;
};
const Colors& c();
bool dark();
void set(bool dark); // for the whole program, right away
void titleBar(QWidget* w);

// Our own icons, drawn from lines in the text color (or `color`). Names: see Theme.cpp.
QIcon icon(const QString& name, const QColor& color = {});
QPixmap pixmap(const QString& name, int size, const QColor& color, qreal ratio);

class Notifier : public QObject
{
    Q_OBJECT
signals:
    void changed();
};
Notifier* notifier();
} // namespace Theme

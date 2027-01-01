#pragma once

#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QThread;
class QToolButton;

// The start screen: a new or an existing animation, lessons, and the projects opened lately with a picture of each.
// It only shows and asks; MainWindow does the work (showHome).
class HomePage : public QWidget
{
    Q_OBJECT
public:
    explicit HomePage(QWidget* parent = nullptr);
    ~HomePage() override;

    void setRecent(const QStringList& files, const QHash<QString, QDateTime>& times); // what is gone is left out
    void setBack(const QString& project); // the project that is open behind it, "" = none
    void setLessons(bool there);
    // A small picture of a project: the one saved with it, or its first frame.
    static QImage preview(const QString& file, int width);

signals:
    void newWanted();
    void openWanted();
    void lessonsWanted();
    void backWanted();
    void projectWanted(const QString& file);
    void forgetWanted(const QString& file); // only from the list, never the files
    void forgetAllWanted();
    void filesDropped(const QStringList& files);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void showEvent(QShowEvent* e) override;

private:
    struct Entry {
        QString file, name, key; // key = which picture: another one after every save
        QDateTime opened;
    };
    void look();
    void fill();
    void showCross(QListWidgetItem* i);
    void nextPicture();

    QList<Entry> m_entries;
    QHash<QString, QImage> m_pictures;
    QThread* m_work = nullptr;
    QPushButton *m_new = nullptr, *m_open = nullptr, *m_lessons = nullptr, *m_back = nullptr, *m_forgetAll = nullptr;
    QToolButton *m_grid = nullptr, *m_rows = nullptr, *m_order = nullptr, *m_cross = nullptr;
    QComboBox* m_sort = nullptr;
    QLineEdit* m_filter = nullptr;
    QListWidget* m_list = nullptr;
    QListWidgetItem* m_crossed = nullptr;
    QLabel* m_empty = nullptr;
    bool m_up = false;
};

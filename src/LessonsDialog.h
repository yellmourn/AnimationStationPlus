#pragma once

#include "Lessons.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

// The list of lessons, with a picture of what each one is practiced on.
class LessonsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit LessonsDialog(QWidget* parent = nullptr);
    const Lesson* chosen() const;
    void choose(const QString& id);

private:
    void filter(const QString& words);
    void showCurrent();
    QListWidget* m_list;
    QLineEdit* m_search;
    QLabel *m_picture, *m_title, *m_about, *m_info;
    QPushButton* m_start;
};

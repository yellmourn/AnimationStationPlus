#pragma once

#include "Model.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;

// Where the pictures of a head from several sides come from.
class TurnDialog : public QDialog
{
    Q_OBJECT
public:
    TurnDialog(const Asp::Scene& s, int part, const QString& folder, QWidget* parent = nullptr);
    QString part() const;
    QStringList files() const { return {m_file[0], m_file[1]}; } // three-quarter, side
    bool toTheLeft() const;
    bool bothSides() const;
    void setFile(int view, const QString& file);

private:
    QString m_folder, m_file[2];
    QComboBox *m_part, *m_way;
    QCheckBox* m_both;
    QLabel *m_picture[2], *m_name[2];
    QPushButton* m_ok;
};

#include "LessonsDialog.h"

#include "Render.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QUrl>

LessonsDialog::LessonsDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle("Lessons");
    resize(800, 540);
    auto* h = new QHBoxLayout(this);
    h->setSpacing(18);
    auto* left = new QVBoxLayout;
    m_search = new QLineEdit;
    m_search->setPlaceholderText("Search");
    m_search->setAccessibleName("Search lessons");
    m_search->setClearButtonEnabled(true);
    m_search->setFixedWidth(310);
    m_list = new QListWidget;
    m_list->setFixedWidth(310);
    m_list->setAccessibleName("Lessons");
    left->addWidget(m_search);
    left->addWidget(m_list, 1);
    h->addLayout(left);
    QString group;
    for (const Lesson& l : Lessons::all()) {
        if (l.group != group) {
            auto* head = new QListWidgetItem(group = l.group, m_list);
            head->setFlags(Qt::NoItemFlags);
            QFont f = font();
            f.setBold(true);
            head->setFont(f);
        }
        auto* i = new QListWidgetItem("    " + l.title + (Lessons::isDone(l.id) ? "   ✓" : ""), m_list);
        i->setData(Qt::UserRole, l.id);
    }
    auto* right = new QVBoxLayout;
    m_picture = new QLabel;
    m_picture->setFixedSize(420, 270);
    m_picture->setAlignment(Qt::AlignCenter);
    m_title = new QLabel;
    m_title->setStyleSheet("font-size: 18px; font-weight: 600;");
    m_title->setWordWrap(true);
    m_about = new QLabel;
    m_about->setWordWrap(true);
    m_info = new QLabel;
    m_info->setProperty("muted", true);
    m_info->setWordWrap(true);
    for (QLabel* l : {m_picture, m_title, m_about, m_info})
        right->addWidget(l);
    right->addStretch(1);
    auto* row = new QHBoxLayout;
    auto* files = new QPushButton("Practice Files");
    files->setToolTip("Opens the folder with our pictures and sounds, so you can try things out without files of your own");
    auto* close = new QPushButton("Close");
    m_start = new QPushButton("Start");
    m_start->setProperty("primary", true);
    m_start->setDefault(true);
    for (QPushButton* b : {files, close})
        b->setAutoDefault(false);
    row->addWidget(files);
    row->addStretch(1);
    row->addWidget(close);
    row->addWidget(m_start);
    right->addLayout(row);
    h->addLayout(right, 1);
    connect(files, &QPushButton::clicked, this, [this] {
        const QString at = Lessons::folder();
        if (at.isEmpty())
            QMessageBox::warning(this, "Practice Files", "The practice files could not be written. Is the disk full?");
        else
            QDesktopServices::openUrl(QUrl::fromLocalFile(at));
    });
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_start, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_list, &QListWidget::itemDoubleClicked, m_start, &QPushButton::click);
    connect(m_list, &QListWidget::currentItemChanged, this, &LessonsDialog::showCurrent);
    connect(m_search, &QLineEdit::textChanged, this, &LessonsDialog::filter);
    QString first = Lessons::all().isEmpty() ? QString() : Lessons::all()[0].id;
    for (const Lesson& l : Lessons::all())
        if (!Lessons::isDone(l.id)) {
            first = l.id;
            break;
        }
    choose(first);
}

void LessonsDialog::choose(const QString& id)
{
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->data(Qt::UserRole).toString() == id && !id.isEmpty())
            m_list->setCurrentRow(i);
    m_list->scrollToItem(m_list->currentItem());
    showCurrent();
}

const Lesson* LessonsDialog::chosen() const
{
    const QListWidgetItem* i = m_list->currentItem();
    return i && !i->isHidden() ? Lessons::find(i->data(Qt::UserRole).toString()) : nullptr;
}

void LessonsDialog::filter(const QString& words)
{
    const QStringList want = words.simplified().split(' ', Qt::SkipEmptyParts);
    QListWidgetItem *head = nullptr, *first = nullptr;
    for (int i = 0; i < m_list->count(); ++i) {
        QListWidgetItem* it = m_list->item(i);
        const Lesson* l = Lessons::find(it->data(Qt::UserRole).toString());
        it->setHidden(l ? std::any_of(want.begin(), want.end(), [&](const QString& w) { return !(l->group + " " + l->title + " " + l->about).contains(w, Qt::CaseInsensitive); }) : true);
        if (!l) {
            head = it;
        } else if (!it->isHidden()) {
            head->setHidden(false);
            first = first ? first : it;
        }
    }
    if (first && !chosen())
        m_list->setCurrentItem(first);
    showCurrent();
}

void LessonsDialog::showCurrent()
{
    const Lesson* l = chosen();
    m_start->setEnabled(l);
    m_title->setText(l ? l->title : QString("Nothing found"));
    m_about->setText(l ? l->about : QString());
    m_info->setText(l ? QString("%1 steps, about %2 minutes.%3").arg(l->steps.size()).arg(l->minutes).arg(Lessons::isDone(l->id) ? " Done before." : "") : QString());
    if (!l)
        return m_picture->setPixmap({});
    static QHash<QString, QPixmap> seen;
    if (!seen.contains(l->scene)) {
        const Asp::Project p = Lessons::practice(l->scene);
        const qreal r = devicePixelRatioF();
        QPixmap pix = QPixmap::fromImage(Asp::renderFrame(p.scenes[0], 1, p.size, p.size.scaled(m_picture->size() * r, Qt::KeepAspectRatio), true));
        pix.setDevicePixelRatio(r);
        seen.insert(l->scene, pix);
    }
    m_picture->setPixmap(seen.value(l->scene));
}

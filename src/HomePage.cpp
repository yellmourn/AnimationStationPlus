#include "HomePage.h"

#include "ProjectFile.h"
#include "Render.h"
#include "Theme.h"

#include <QComboBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QThread>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

using namespace Asp;

namespace {
constexpr int kWide = 208, kTall = 117; // a picture in the grid
enum { File = Qt::UserRole, Picture, When };

QString ago(const QDateTime& t)
{
    const qint64 s = t.secsTo(QDateTime::currentDateTime()), days = s / 86400;
    auto some = [](qint64 n, const char* what) { return n == 1 ? QString("1 %1 ago").arg(what) : QString("%1 %2s ago").arg(n).arg(what); };
    if (s < 60)
        return "just now";
    if (s < 3600)
        return some(s / 60, "minute");
    if (s < 86400)
        return some(s / 3600, "hour");
    return days < 30 ? some(days, "day") : QLocale().toString(t.date(), QLocale::ShortFormat);
}

// One project: its picture with name and time under it, or all in one row.
class Tile : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    bool grid = true;

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return grid ? QSize(kWide + 20, kTall + 64) : QSize(300, 56); }

    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override
    {
        const Theme::Colors& c = Theme::c();
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QRectF all = QRectF(o.rect).adjusted(2, 2, -2, -2);
        QPainterPath round;
        round.addRoundedRect(all, 6, 6);
        if (o.state & QStyle::State_MouseOver)
            p->fillPath(round, c.grid);
        if ((o.state & QStyle::State_Selected) && (o.state & QStyle::State_HasFocus)) {
            p->setPen(QPen(c.accent, 1.5));
            p->drawPath(round);
        }
        const QRectF box = grid ? QRectF(all.left() + 8, all.top() + 8, kWide, kTall) : QRectF(all.left() + 8, all.top() + 5, 68, 42);
        p->fillRect(box, c.desk);
        const QImage img = i.data(Picture).value<QImage>();
        if (img.isNull()) {
            const int s = grid ? 32 : 20;
            p->drawPixmap(box.center() - QPointF(s / 2.0, s / 2.0), Theme::pixmap("play", s, c.muted, o.widget->devicePixelRatioF()));
        } else {
            const QSizeF s = QSizeF(img.size()).scaled(box.size(), Qt::KeepAspectRatio);
            p->drawImage(QRectF(box.center() - QPointF(s.width() / 2, s.height() / 2), s), img);
        }
        QFont bold = o.font;
        bold.setWeight(QFont::DemiBold);
        auto text = [&](const QRectF& r, const QString& t, const QFont& f, const QColor& col, Qt::TextElideMode cut = Qt::ElideRight) {
            p->setFont(f);
            p->setPen(col);
            p->drawText(r, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, QFontMetricsF(f).elidedText(t, cut, r.width()));
        };
        const QString name = i.data(Qt::DisplayRole).toString(), when = i.data(When).toString();
        if (grid) {
            text({box.left(), box.bottom() + 5, box.width(), 20}, name, bold, c.text);
            text({box.left(), box.bottom() + 24, box.width(), 20}, when, o.font, c.muted);
        } else {
            const double x = box.right() + 14, w = all.right() - x - 46, each = w / 3;
            text({x, all.top(), each - 12, all.height()}, name, bold, c.text);
            text({x + each, all.top(), each * 1.35 - 12, all.height()}, QDir::toNativeSeparators(QFileInfo(i.data(File).toString()).absolutePath()), o.font, c.muted, Qt::ElideMiddle);
            text({x + each * 2.35, all.top(), each * 0.65, all.height()}, when, o.font, c.muted);
        }
        p->restore();
    }
};
} // namespace

HomePage::HomePage(QWidget* parent) : QWidget(parent)
{
    setObjectName("home");
    setAttribute(Qt::WA_StyledBackground);
    setAcceptDrops(true);

    auto* side = new QWidget;
    side->setObjectName("homeSide");
    side->setAttribute(Qt::WA_StyledBackground);
    side->setFixedWidth(216);
    auto* v = new QVBoxLayout(side);
    v->setContentsMargins(20, 26, 20, 20);
    v->setSpacing(6);
    auto* logo = new QLabel;
    QPixmap icon = QIcon(":/app.png").pixmap(QSize(96, 96), devicePixelRatioF());
    logo->setPixmap(icon);
    logo->setAlignment(Qt::AlignCenter);
    v->addWidget(logo);
    v->addSpacing(18);
    auto button = [&](const QString& text, const QString& tip, void (HomePage::*wanted)()) {
        auto* b = new QPushButton(text);
        b->setToolTip(tip);
        b->setCursor(Qt::PointingHandCursor);
        b->setIconSize({18, 18});
        connect(b, &QPushButton::clicked, this, wanted);
        v->addWidget(b);
        return b;
    };
    m_new = button("New Animation", "Choose a size and a speed and start", &HomePage::newWanted);
    m_new->setProperty("primary", true);
    m_open = button("Open", "Open a project from your PC", &HomePage::openWanted);
    m_lessons = button("Lessons", "Learn the program step by step, with practice files", &HomePage::lessonsWanted);
    m_lessons->hide();
    v->addSpacing(14);
    m_back = button({}, "Go on with the project that is open", &HomePage::backWanted);
    m_back->hide();
    v->addStretch();

    auto* main = new QWidget;
    auto* m = new QVBoxLayout(main);
    m->setContentsMargins(36, 26, 28, 12);
    m->setSpacing(10);
    auto* title = new QLabel("Welcome to AnimationStationPlus");
    title->setObjectName("homeTitle");
    m->addWidget(title);
    m->addSpacing(12);
    auto* head = new QHBoxLayout;
    head->setSpacing(6);
    auto* recent = new QLabel("Recent Projects");
    recent->setObjectName("homeRecent");
    head->addWidget(recent);
    head->addStretch();
    m_forgetAll = new QPushButton("Clear List");
    m_forgetAll->setObjectName("homeQuiet");
    m_forgetAll->setToolTip("Empties this list. The projects themselves stay where they are.");
    connect(m_forgetAll, &QPushButton::clicked, this, &HomePage::forgetAllWanted);
    head->addWidget(m_forgetAll);
    m_filter = new QLineEdit;
    m_filter->setPlaceholderText("Find a project");
    m_filter->setClearButtonEnabled(true);
    m_filter->setFixedWidth(170);
    head->addWidget(m_filter);
    m_sort = new QComboBox;
    m_sort->addItems({"By time", "By name"});
    m_sort->setAccessibleName("Order");
    head->addWidget(m_sort);
    auto tool = [&](const QString& tip, bool check) {
        auto* b = new QToolButton;
        b->setToolTip(tip);
        b->setCheckable(check);
        b->setAutoExclusive(check);
        head->addWidget(b);
        return b;
    };
    m_order = tool("Turn the order around", false);
    m_grid = tool("Show pictures", true);
    m_rows = tool("Show a list", true);
    m->addLayout(head);

    m_list = new QListWidget;
    m_list->setObjectName("homeList");
    m_list->setAccessibleName("Recent Projects");
    m_list->setItemDelegate(new Tile(m_list));
    m_list->setMovement(QListView::Static);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_list->setMouseTracking(true);
    m->addWidget(m_list, 1);
    m_empty = new QLabel;
    m_empty->setProperty("muted", true);
    m_empty->setAlignment(Qt::AlignCenter);
    m->addWidget(m_empty, 1);

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    row->addWidget(side);
    row->addWidget(main, 1);

    // A small cross on the project under the pointer; the Delete key does the same for the chosen one
    m_cross = new QToolButton(m_list->viewport());
    m_cross->setObjectName("homeCross");
    m_cross->setToolTip("Take off this list. The project itself stays.");
    m_cross->setFixedSize(24, 24);
    m_cross->setIconSize({12, 12});
    m_cross->setFocusPolicy(Qt::NoFocus);
    m_cross->hide();
    connect(m_cross, &QToolButton::clicked, this, [this] {
        if (m_crossed)
            emit forgetWanted(m_crossed->data(File).toString());
    });
    connect(m_list, &QListWidget::itemEntered, this, &HomePage::showCross);
    connect(m_list, &QListWidget::viewportEntered, this, [this] { showCross(nullptr); });
    connect(m_list->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { showCross(nullptr); });
    m_list->viewport()->installEventFilter(this);
    m_list->installEventFilter(this);

    auto want = [this](QListWidgetItem* i) {
        if (isVisible()) // (a double click is a click before: then the project is open already)
            emit projectWanted(i->data(File).toString());
    };
    connect(m_list, &QListWidget::itemClicked, this, want);
    connect(m_list, &QListWidget::itemActivated, this, want);
    connect(m_list, &QListWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        const QListWidgetItem* i = m_list->itemAt(at);
        if (!i)
            return;
        const QString file = i->data(File).toString();
        QMenu menu(this);
        QAction* open = menu.addAction("Open");
        QAction* forget = menu.addAction("Take Off This List");
        const QAction* chosen = menu.exec(m_list->viewport()->mapToGlobal(at));
        if (chosen == open)
            emit projectWanted(file);
        else if (chosen == forget)
            emit forgetWanted(file);
    });

    QSettings s;
    (s.value("home/rows").toBool() ? m_rows : m_grid)->setChecked(true);
    connect(m_rows, &QToolButton::toggled, this, [this](bool on) {
        QSettings().setValue("home/rows", on);
        fill();
    });
    connect(m_sort, &QComboBox::currentIndexChanged, this, &HomePage::fill);
    connect(m_filter, &QLineEdit::textChanged, this, &HomePage::fill);
    connect(m_order, &QToolButton::clicked, this, [this] {
        m_up = !m_up;
        fill();
    });
    connect(Theme::notifier(), &Theme::Notifier::changed, this, &HomePage::look);
    look();
    fill();
}

HomePage::~HomePage()
{
    if (m_work) {
        m_work->wait();
        delete m_work;
    }
}

void HomePage::look()
{
    const Theme::Colors& c = Theme::c();
    QString s = R"(
#home { background: @panel; }
#homeSide { background: @header; border-right: 1px solid @line; }
#homeSide QPushButton { text-align: left; padding: 8px 12px; border: 1px solid transparent; background: transparent; }
#homeSide QPushButton:hover { background: @grid; }
#homeSide QPushButton:focus { border-color: @accent; }
#homeSide QPushButton[primary="true"] { background: @accent; }
#homeSide QPushButton[primary="true"]:hover, #homeSide QPushButton[primary="true"]:focus { background: @accent; border-color: @text; }
#homeTitle { font-size: 25px; font-weight: 300; }
#homeRecent { font-size: 16px; font-weight: 600; }
#homeQuiet { background: transparent; border: 1px solid transparent; color: @muted; }
#homeQuiet:hover { color: @text; }
#homeQuiet:focus { border-color: @accent; }
#homeList { background: transparent; border: none; outline: 0; }
#homeCross { background: @panel; border: 1px solid @grid; border-radius: 12px; padding: 0; }
#homeCross:hover { background: @accentSoft; }
)";
    const std::pair<const char*, QColor> map[] = {{"@panel", c.panel}, {"@header", c.header}, {"@line", c.line}, {"@grid", c.grid}, {"@accentSoft", c.accentSoft},
                                                  {"@accent", c.accent}, {"@text", c.text}, {"@muted", c.muted}};
    for (const auto& [name, color] : map)
        s.replace(name, color.name());
    setStyleSheet(s);
    m_new->setIcon(Theme::icon("plus", c.onAccent));
    m_open->setIcon(Theme::icon("open"));
    m_lessons->setIcon(Theme::icon("lessons"));
    m_back->setIcon(Theme::icon("back"));
    m_grid->setIcon(Theme::icon("tiles"));
    m_rows->setIcon(Theme::icon("rows"));
    m_order->setIcon(Theme::icon("order"));
    m_cross->setIcon(Theme::icon("close"));
}

void HomePage::setLessons(bool there) { m_lessons->setVisible(there); }

void HomePage::setBack(const QString& project)
{
    m_back->setVisible(!project.isEmpty());
    ensurePolished();
    m_back->setText(m_back->fontMetrics().elidedText("Back to " + QString(project).replace("&", "&&"), Qt::ElideRight, 122));
}

void HomePage::setRecent(const QStringList& files, const QHash<QString, QDateTime>& times)
{
    m_entries.clear();
    for (const QString& f : files) {
        const QFileInfo i(f);
        if (i.exists())
            m_entries.append({f, i.completeBaseName(), f + '|' + QString::number(i.lastModified().toMSecsSinceEpoch()), times.value(f, i.lastModified())});
    }
    fill();
    nextPicture();
}

void HomePage::fill()
{
    showCross(nullptr);
    QList<Entry> all;
    const QString find = m_filter->text().trimmed();
    for (const Entry& e : m_entries)
        if (find.isEmpty() || e.name.contains(find, Qt::CaseInsensitive))
            all.append(e);
    // The newest first, or from A to Z; or the other way around
    std::stable_sort(all.begin(), all.end(), [this](const Entry& a, const Entry& b) {
        return m_sort->currentIndex() == 1 ? a.name.compare(b.name, Qt::CaseInsensitive) < 0 : a.opened > b.opened;
    });
    if (m_up)
        std::reverse(all.begin(), all.end());
    m_list->clear();
    const bool grid = !m_rows->isChecked();
    static_cast<Tile*>(m_list->itemDelegate())->grid = grid;
    m_list->setViewMode(grid ? QListView::IconMode : QListView::ListMode);
    m_list->setMovement(QListView::Static); // (the mode changes it)
    m_list->setResizeMode(QListView::Adjust);
    m_list->setSpacing(grid ? 4 : 0);
    for (const Entry& e : all) {
        auto* i = new QListWidgetItem(e.name, m_list);
        i->setData(File, e.file);
        i->setData(Picture, m_pictures.value(e.key));
        i->setData(When, ago(e.opened));
        i->setToolTip(QDir::toNativeSeparators(e.file));
    }
    m_list->setVisible(!all.isEmpty());
    m_empty->setVisible(all.isEmpty());
    m_empty->setText(m_entries.isEmpty() ? "Projects you save or open show up here." : "No project with this name.");
    for (QWidget* w : std::initializer_list<QWidget*>{m_forgetAll, m_filter, m_sort, m_order, m_grid, m_rows})
        w->setVisible(!m_entries.isEmpty());
}

void HomePage::showCross(QListWidgetItem* i)
{
    m_crossed = i;
    m_cross->setVisible(i);
    if (!i)
        return;
    const QRect r = m_list->visualItemRect(i);
    m_cross->move(r.right() - 36, m_rows->isChecked() ? r.center().y() - 11 : r.top() + 14);
    m_cross->raise();
}

QImage HomePage::preview(const QString& file, int width)
{
    const QDir dir = QFileInfo(file).absoluteDir();
    QImageReader r(dir.filePath(ProjectFile::kPreview));
    if (const QSize s = r.size(); s.isValid()) {
        if (s.width() > width)
            r.setScaledSize(s.scaled(width, width, Qt::KeepAspectRatio));
        if (const QImage img = r.read(); !img.isNull())
            return img;
    }
    // From before there were such pictures. Very large projects wait for their next save.
    qint64 bytes = 0;
    for (const QFileInfo& i : QDir(dir.filePath("scenes")).entryInfoList(QDir::Files))
        bytes += i.size();
    Project p;
    QString why;
    if (bytes > 150 * 1000 * 1000 || !ProjectFile::load(file, &p, &why))
        return {};
    return renderFrame(p.scenes[0], 1, p.size, p.size.scaled(width, width, Qt::KeepAspectRatio).expandedTo({1, 1}), true);
}

// One after the other in another thread, and none while the page isn't there.
void HomePage::nextPicture()
{
    if (m_work || !isVisible())
        return;
    const auto e = std::find_if(m_entries.begin(), m_entries.end(), [this](const Entry& e) { return !m_pictures.contains(e.key); });
    if (e == m_entries.end())
        return;
    auto img = std::make_shared<QImage>();
    const int width = int(kWide * devicePixelRatioF());
    m_work = QThread::create([img, file = e->file, width] { *img = preview(file, width); });
    connect(m_work, &QThread::finished, this, [this, img, key = e->key, file = e->file] {
        m_work->wait();
        m_work->deleteLater();
        m_work = nullptr;
        m_pictures.insert(key, *img);
        for (int i = 0; i < m_list->count(); ++i)
            if (m_list->item(i)->data(File).toString() == file)
                m_list->item(i)->setData(Picture, *img);
        nextPicture();
    });
    m_work->start(QThread::LowPriority);
}

void HomePage::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    m_list->count() ? m_list->setFocus() : m_new->setFocus();
    nextPicture();
}

bool HomePage::eventFilter(QObject* o, QEvent* e)
{
    if (o == m_list->viewport() && e->type() == QEvent::Leave)
        showCross(nullptr);
    if (o == m_list && e->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Delete) {
        if (const QListWidgetItem* i = m_list->currentItem())
            emit forgetWanted(i->data(File).toString());
        return true;
    }
    return QWidget::eventFilter(o, e);
}

void HomePage::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape && !m_back->isHidden())
        emit backWanted();
    else
        QWidget::keyPressEvent(e);
}

void HomePage::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void HomePage::dropEvent(QDropEvent* e)
{
    QStringList files;
    for (const QUrl& u : e->mimeData()->urls())
        if (u.isLocalFile())
            files << u.toLocalFile();
    if (files.isEmpty())
        return;
    e->acceptProposedAction();
    emit filesDropped(files);
}

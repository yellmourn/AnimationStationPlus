// The window with sounds and characters, driven by a pretend mouse: a character walks in, turns, smiles and says a sentence with
// music behind it.

#include "Check.h"

#include "Character.h"
#include "CharacterPanel.h"
#include "Dialogs.h"
#include "Lips.h"
#include "MainWindow.h"
#include "Render.h"
#include "SoundPanel.h"
#include "Theme.h"
#include "Timeline.h"
#include "Video.h"

#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QLayout>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QToolButton>

#include <cmath>

using namespace Asp;

template <class T> static T* named(QWidget* in, const QString& name)
{
    for (T* w : in->findChildren<T*>())
        if (w->accessibleName() == name)
            return w;
    return nullptr;
}
static QPushButton* button(QWidget* in, const QString& text)
{
    for (QPushButton* b : in->findChildren<QPushButton*>())
        if (b->text() == text)
            return b;
    return nullptr;
}
// A spot of a board, -1 to 1 each way
static QPointF spot(QWidget* pad, double x, double y) { return {pad->width() / 2.0 + x * (pad->width() / 2.0 - 20), pad->height() / 2.0 + y * (pad->height() / 2.0 - 20)}; }

static QList<qint16> tune(double seconds)
{
    QList<qint16> s;
    const double notes[] = {262, 330, 392, 330, 349, 440, 392, 330};
    for (int i = 0; i < int(seconds * kSoundRate); ++i) {
        const double t = double(i) / kSoundRate, in = std::fmod(t, 0.4);
        const qint16 v = qint16(7000 * std::exp(-in * 5) * (std::sin(2 * M_PI * notes[int(t / 0.4) % 8] * t) + 0.3 * std::sin(4 * M_PI * notes[int(t / 0.4) % 8] * t)));
        s << v << v;
    }
    return s;
}

void cartoon(const QString& dir, const QString& shots)
{
    Theme::set(true);
    auto shot = [&](QWidget* w, const QString& name) {
        wait(90);
        if (auto* board = named<QWidget>(w, "Turn board"); board && board->isVisible()) { // nothing is squeezed
            for (int k = 0; k < 20 && board->parentWidget()->height() < board->parentWidget()->layout()->minimumSize().height(); ++k)
                wait(50); // (on a busy machine the panel grows a moment later)
            CHECK(board->height() >= board->minimumHeight() && board->parentWidget()->height() >= board->parentWidget()->layout()->minimumSize().height());
            QWidget* all = w->findChild<CharacterPanel*>();
            if (board->parentWidget()->height() < board->parentWidget()->layout()->minimumSize().height())
                std::printf("  %s: panel %d, needs %d, %d\n", qPrintable(name), all->height(), all->minimumSizeHint().height(), all->layout()->minimumSize().height());
        }
        if (!shots.isEmpty())
            w->grab().save(shots + "/6-" + name + ".png");
    };
    MainWindow w(dir + "/recovery-cartoon");
    w.setWindowState(Qt::WindowNoState);
    w.resize(1600, 980);
    w.show();
    wait(200);
    Document* d = w.document();
    d->reset(Project::blank({1280, 720}, {24, 1}, 120), {}, true);
    wait(20);

    // A character, without drawing anything
    w.command("character-new")->trigger();
    const int root = d->selected();
    CHECK(root >= 0 && d->part()->role == "body" && d->scene().controls.size() == 2 && d->scene().helpers.size() == 4);
    auto* panel = w.findChild<CharacterPanel*>();
    auto* turn = named<QWidget>(panel, "Turn board");
    auto* face = named<QWidget>(panel, "Expression board");
    CHECK(panel && turn && face && turn->isVisible());
    shot(&w, "character");

    // Walks in until frame 60
    d->setFrame(60);
    w.command("walk")->trigger();
    CHECK(d->scene().helpers.size() == 5 && d->scene().helpers.last().kind == Helper::Walk && d->scene().helpers.last().last == 60);
    CHECK(d->scene().transform(root, 1).map(d->part()->pivot).x() < 0 || d->scene().transform(root, 1).map(d->part()->pivot).x() < 400);
    auto* way = named<QComboBox>(panel, "Way of walking");
    CHECK(way && way->count() == 5);
    if (way) {
        way->setCurrentIndex(2);
        emit way->activated(2);
        CHECK(d->scene().helpers.last().style == Helper::March);
        d->undo();
    }
    // Looks where it goes, then turns to us
    const int t = d->scene().findControl(d->scene().parts[Character::find(d->scene(), root, "head")].id, Control::Turn);
    const int f = d->scene().findControl(d->scene().parts[Character::find(d->scene(), root, "head")].id, Control::Face);
    CHECK(t >= 0 && f >= 0);
    d->setFrame(1);
    mouse(turn, QEvent::MouseButtonPress, spot(turn, 0, 0));
    mouse(turn, QEvent::MouseMove, spot(turn, 0.5, 0));
    mouse(turn, QEvent::MouseMove, spot(turn, 1, 0));
    mouse(turn, QEvent::MouseButtonRelease, spot(turn, 1, 0));
    CHECK(d->scene().controls[t].keys.size() == 1 && near(d->scene().controls[t].at(1), {1, 0}));
    const QString undo = d->undoName();
    CHECK(undo == "Turn");
    d->setFrame(70);
    drag(turn, spot(turn, 1, 0), spot(turn, 0, 0));
    CHECK(near(d->scene().controls[t].at(63), {1, 0}) && near(d->scene().controls[t].at(70), {0, 0}) && d->scene().controls[t].at(67).x() > 0.1);
    d->setFrame(80);
    mouse(face, QEvent::MouseButtonPress, spot(face, 0, -1));
    mouse(face, QEvent::MouseButtonRelease, spot(face, 0, -1));
    CHECK(near(d->scene().controls[f].at(80), {0, -1}) && near(d->scene().controls[f].at(60), {0, 0}));
    shot(&w, "smile");

    // The marks in the timeline can be moved
    Timeline* time = w.timeline();
    time->setFrameWidth(8);
    d->setFrame(40);
    wait(20);
    drag(time, time->boardPoint(f, 80), time->boardPoint(f, 84));
    CHECK(near(d->scene().controls[f].at(84), {0, -1}) && !near(d->scene().controls[f].at(80), {0, -1}));
    d->undo();
    // Posed by hand while it walks: what the walk adds stays out of the pose
    const int arm = Character::find(d->scene(), root, "forearm-r"), body = Character::find(d->scene(), root, "body");
    d->setFrame(30);
    d->select(d->scene().parts[body].id);
    w.canvas()->setTool(Canvas::Pose);
    wait(20);
    const double was = d->part()->pose(30).pos.x();
    const QPointF mid = (d->scene().transform(body, 30) * w.canvas()->view()).map(QRectF(d->part()->drawing(30)->rect()).center());
    drag(w.canvas(), mid, mid + QPointF(40, 0));
    CHECK(d->part()->id == d->scene().parts[body].id && std::abs(d->part()->pose(30).pos.x() - was - 40 / w.canvas()->zoom()) < 2);
    d->undo();
    d->select(d->scene().parts[arm].id);
    const double swing = d->scene().stand(30).pose[arm].angle - d->part()->pose(30).angle;
    w.canvas()->setTool(Canvas::Reach);
    const QPointF hand = (d->scene().transform(arm, 30) * w.canvas()->view()).map(Character::farEnd(*d->part()));
    drag(w.canvas(), hand - QPointF(0, 6), hand - QPointF(0, 6.5)); // hardly moved: hardly changed
    CHECK(std::abs(d->part()->pose(30).angle) < std::max(6.0, std::abs(swing) * 0.5));
    while (d->undoName() == "Pull")
        d->undo();
    w.canvas()->setTool(Canvas::Pose);

    // A view of your own: pose, keep
    d->select(d->scene().parts[root].id);
    d->setFrame(100);
    const auto looks = d->scene().controls[f].looks.size();
    panel->startLook(Control::Face);
    CHECK(panel->making());
    shot(&w, "new-expression");
    panel->keepLook();
    CHECK(panel->making()); // nothing was posed yet
    {
        Project next = d->project();
        next.scenes[0].parts[Character::find(next.scenes[0], root, "brow-l")].poseForEdit(100).pos.ry() -= 30;
        d->apply(next, "Pose");
    }
    panel->keepLook();
    CHECK(!panel->making() && d->scene().controls[f].looks.size() == looks + 1 && d->scene().controls[f].on);
    panel->startLook(Control::Turn);
    panel->cancelLook();
    CHECK(!panel->making() && d->scene().controls[t].on);

    // A ready movement
    d->setFrame(90);
    {
        MovementDialog m(*d, dir + "/moves-window");
        CHECK(m.choose("Nod"));
        m.show();
        shot(&m, "movements");
        const Movement nod = m.movement();
        Project next = d->project();
        CHECK(Movements::use(&next.scenes[0], nod, d->selected(), 90, next.rate, m.strength(), m.length(), m.times()) > 0);
        d->apply(next, "Nod");
        RolesDialog r(d->scene(), root);
        r.show();
        shot(&r, "who-is-who");
        CHECK(r.roles().value(d->scene().parts[root].id) == "body");
    }

    // Sounds: a voice that was "recorded", and music from a file
    d->setFrame(85);
    RecordDialog rec(d->project().rate);
    rec.show();
    QList<qint16> voice;
    if (const QString spoken = qEnvironmentVariable("ASP_VOICE"); !spoken.isEmpty()) { // (a real sentence, for a look at the result)
        QString why;
        if (const SoundPtr s = Sound::fromFile(spoken, &why))
            for (qint64 i = 0; i < s->samples * 2; ++i)
                voice.append(s->data[i]);
    } else {
        for (int i = 0; i < int(1.5 * kSoundRate); ++i) {
            const double s = double(i) / kSoundRate;
            const qint16 v = qint16(12000 * std::max(0.0, std::sin(2 * M_PI * s * 2)) * std::sin(2 * M_PI * 220 * s));
            voice << v << v;
        }
    }
    rec.take(voice);
    CHECK(rec.sound() && button(&rec, "Use It")->isEnabled());
    shot(&rec, "record");
    w.addSound(rec.sound(), SoundTrack::Voice, 85);
    CHECK(d->scene().sounds.size() == 1 && d->sound());
    QString why;
    const SoundPtr music = Sound::fromSamples("Little tune", tune(5), &why);
    QFile file(dir + "/tune.flac");
    CHECK(music && file.open(QIODevice::WriteOnly) && file.write(music->file) > 0);
    file.close();
    d->setFrame(1);
    CHECK(w.importPictures({file.fileName()}) == 1 && d->scene().sounds.size() == 2); // (dropped on the window together with pictures)
    auto* sounds = w.findChild<SoundPanel*>();
    auto* kind = named<QComboBox>(sounds, "Kind of sound");
    kind->setCurrentIndex(0);
    emit kind->activated(0);
    CHECK(d->scene().sounds[1].kind == SoundTrack::Music);
    named<QSlider>(sounds, "Volume")->setValue(45);
    CHECK(d->sound()->volume == 0.45);
    shot(&w, "sound");
    const QString voiceId = d->scene().sounds[0].clips[0].id;
    d->selectClip(voiceId);
    {
        LipsDialog lips(*d);
        CHECK(lips.clip() == voiceId && lips.shapes().size() == Lips::kShapes && lips.mouth() == d->scene().parts[Character::find(d->scene(), root, "mouth")].id);
        lips.show();
        shot(&lips, "lips");
        QTimer::singleShot(0, &w, [] {}); // (the listening window runs a loop of its own)
        CHECK(w.speak(lips.clip(), lips.mouth(), lips.shapes(), false, {}));
    }
    const int mouth = Character::find(d->scene(), root, "mouth");
    QSet<int> seen;
    for (int q = 85; q < 120; ++q)
        seen.insert(d->scene().parts[mouth].drawingIndex(q));
    CHECK(seen.size() >= 3);
    d->setFrame(95);
    shot(&w, "speaking");
    // By hand, with the pictures of the panel
    for (QToolButton* b : sounds->findChildren<QToolButton*>())
        if (b->text() == Lips::kind(Lips::Pucker).name)
            b->click();
    CHECK(d->scene().parts[mouth].drawingIndex(95) == d->scene().parts[mouth].mouth[Lips::Pucker]);

    // In the timeline: move, shorten, split, mute, delete
    time->setFrameWidth(8);
    d->setFrame(60);
    wait(20);
    const int start = d->scene().sounds[0].clips[0].start;
    const int shape = d->scene().parts[mouth].drawingIndex(start + 4);
    drag(time, time->soundPoint(0, start + 10), time->soundPoint(0, start + 5));
    CHECK(d->scene().sounds[0].clips[0].start == start - 5 && d->scene().parts[mouth].drawingIndex(start - 1) == shape);
    d->undo();
    const QPoint edge = time->soundPoint(0, start) - QPoint(4, 0);
    drag(time, edge, edge + QPoint(3 * 8, 0));
    CHECK(d->scene().sounds[0].clips[0].start == start + 3 && std::abs(d->scene().sounds[0].clips[0].skip - 3 / 24.0) < 1e-6);
    d->undo();
    d->selectClip(voiceId);
    d->setFrame(start + 12);
    w.command("sound-split")->trigger();
    CHECK(d->scene().sounds[0].clips.size() == 2 && std::abs(d->scene().sounds[0].clips[0].lasts() - 0.5) < 1e-6 && d->scene().sounds[0].clips[1].start == start + 12);
    w.command("delete")->trigger(); // the sound, not the part
    CHECK(d->scene().sounds[0].clips.size() == 1 && d->scene().parts.size() > 10 && !d->sound());
    d->undo();
    d->undo();
    CHECK(d->scene().sounds[0].clips.size() == 1);

    // Playing: with or without a speaker the time runs right
    w.command("play")->setChecked(true);
    const int from = d->frame();
    wait(500);
    const int to = d->frame();
    w.command("play")->setChecked(false);
    CHECK(to - from >= 8 && to - from <= 14);

    // The video has the sound
    ExportDialog out(d->project());
    out.show();
    shot(&out, "export");
    auto choice = out.choice();
    CHECK(choice.video); // (12 frames a second would suggest a GIF, a sound a video)
    choice.size = Video::fitted({640, 360}, {});
    choice.quality = 0;
    const QString mp4 = (shots.isEmpty() ? dir : shots) + "/cartoon.mp4";
    CHECK(runExport(d->project(), choice, mp4, &w));
    const SoundPtr back = Sound::fromFile(mp4, &why);
    CHECK(back && std::abs(back->seconds() - 5) < 0.1);

    // Everything survives saving and opening; what was made stays undoable to the start
    QDir().mkpath(dir + "/cartoon");
    CHECK(w.saveTo(dir + "/cartoon/cartoon.asplus"));
    const QImage before = renderFrame(d->scene(), 95, d->project().size, {640, 360}, true);
    w.openFile(dir + "/cartoon/cartoon.asplus");
    CHECK(d->scene().sounds.size() == 2 && renderFrame(d->scene(), 95, d->project().size, {640, 360}, true) == before);

    // On a small screen the panels scroll
    w.resize(1300, 690);
    wait(40);
    CHECK(w.width() <= 1366 && w.height() <= 720);
    d->select(d->scene().parts[0].id);
    for (const char* id : {"character", "sound"}) {
        auto* dock = w.findChild<QDockWidget*>(id);
        dock->raise();
        wait(20);
        auto* area = dynamic_cast<QScrollArea*>(dock->widget());
        CHECK(area && area->widget()->width() <= area->viewport()->width()); // nothing is cut off at the side
        if (area && area->widget()->width() > area->viewport()->width())
        {
            std::printf("  %s: %d of %d\n", id, area->viewport()->width(), area->widget()->width());
            for (QWidget* q : area->widget()->findChildren<QWidget*>())
                if (q->isVisible() && q->minimumSizeHint().width() > 130)
                    std::printf("    %s %s %d\n", q->metaObject()->className(), qPrintable(q->accessibleName()), q->minimumSizeHint().width());
        }
        shot(&w, QString("small-") + id);
    }
    Theme::set(false);
    w.resize(1600, 980);
    w.findChild<QDockWidget*>("character")->raise();
    shot(&w, "light");
    Theme::set(true);
    d->reset(d->project(), {}, true);
    w.close();
}

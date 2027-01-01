#pragma once

#include "Canvas.h"
#include "Document.h"
#include "LessonCoach.h"
#include "Recovery.h"

#include <QElapsedTimer>
#include <QMainWindow>
#include <QPointer>
#include <QTimer>

#include <functional>
#include <memory>

class CharacterCreator;
class QActionGroup;
class QComboBox;
class QDockWidget;
class QDoubleSpinBox;
class QLabel;
class QCheckBox;
class ColorPanel;
class DrawingsPanel;
class HomePage;
class CharacterPanel;
class ScenePanel;
class CameraPanel;
class SoundPanel;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QThread;
class QToolButton;
class Timeline;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(const QString& recoveryRoot);
    ~MainWindow() override;

    Document* document() const { return m_doc; }
    Canvas* canvas() const { return m_canvas; }
    Timeline* timeline() const { return m_timeline; }
    ScenePanel* scenePanel() const { return m_scene; }
    CameraPanel* cameraPanel() const { return m_camera; }
    QAction* command(const QString& id) const { return m_actions.value(id); }
    QStringList commands() const { return m_actions.keys(); }

    // The start screen. It covers tools and panels, and goes away by itself as soon as something happens to the document.
    void showHome(bool on);
    bool atHome() const;
    HomePage* home() const { return m_home; }

    void openFile(const QString& file);         // a project or pictures
    int importPictures(const QStringList& files); // how many came in
    int importLayers(const QString& file, bool ask = true); // a .psd file
    void importDrawings(const QStringList& files); // more drawings for the selected part
    int importSounds(const QStringList& files);    // music, voices, effects: how many came in
    void addSound(const Asp::SoundPtr& s, Asp::SoundTrack::Kind kind, int frame);
    // Listens to a clip and moves the mouth. mouth "" = a new one of ours.
    bool speak(const QString& clip, const QString& mouth, const QList<int>& shapes, bool english, const QString& words);
    void arrange(bool drawing) { layout(drawing); } // the panels as they were at first
    // The character that is selected, or a new one: puts its base in `work` when there is none yet. Returns the id of the base, "" = no.
    QString startCharacter(Asp::Project* work, const QString& name, const QStringList& pictures) const;
    QString selectedCharacter() const; // the topmost part of it, "" = the selection belongs to none
    void finishCharacter(Asp::Project work, const Asp::Scene& before, const Asp::Scene& after, const QString& base);
    bool saveCharacter(const QString& file);
    bool addCharacter(const QString& file);
    void offerRecovery();
    bool saveTo(const QString& file);
    void autosaveNow();
    void waitForAutosave();

    void showLessons();                   // MainWindowLessons.cpp
    bool startLesson(const QString& id);  // false = the person wants to keep what is open
    LessonCoach* coach() const { return m_coach; }
    CharacterCreator* creator() const { return m_creator; } // while it is open
    QRect spotRect(const QString& spot) const; // where a step of a lesson points at, on the screen; empty = not there now
    void happened(const QString& what);   // something a lesson can wait for that leaves no undo step: "event:saved"

protected:
    void closeEvent(QCloseEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;

private:
    QAction* add(const QString& id, const QString& text, const QString& icon, const QList<QKeySequence>& keys, const std::function<void()>& run);
    void makeActions();
    void makeMenus();
    void makeToolBar();
    void makePanels();
    QWidget* makeTools();
    QWidget* makeToolOptions();
    QWidget* makePose();
    QWidget* makeTimeline();
    QDockWidget* dock(const QString& id, const QString& title, QWidget* inside);
    void defaultLayout() { layout(false); }
    void layout(bool drawing);
    QWidget* drawPage(int brush);
    void setColor(const QColor& c);
    void say(const QString& text);
    QList<int> chosen() const; // the selected part, and with "family" on everything attached to it
    void newDrawing(bool copy);
    void between(int percent);
    void setBend(Asp::Bend::Kind kind);
    void refreshRig();
    void makeCharacterActions();
    void openCreator();
    void makeSoundActions();
    void makeSceneActions(); // MainWindowScene.cpp
    void connectScene();
    int newMouth(Asp::Scene* s) const; // where it is now in the list
    void raise(const char* dock);
    void fillLayouts();
    void refreshIcons();
    void refreshState();  // titles, what can be used
    void refreshFrame();
    void refreshPose();
    void editPose(const QString& name, const QString& key, const std::function<void(Asp::Pose&)>& change);
    void editScene(const QString& name, const std::function<bool(Asp::Project&)>& change, const QString& key = {});
    void setPlaying(bool on);
    void playTick();
    void startSound();   // from the frame that shows
    void hearFrame();
    void jumpPose(int direction);
    bool maybeSave();
    bool save();
    bool saveAs();
    void open(const QString& project);
    void remember(const QString& file);
    void forget(const QString& file); // "" = all of them
    void fillHome();
    void fitBar();
    void lockForHome();
    void exportFile();
    QDockWidget* panel(const QString& id) const;
    LessonCoach::Host lessonHost();
    void lessonFiles(const QString& set); // file windows open in the practice files until the lesson ends

    Document* m_doc;
    Canvas* m_canvas = nullptr;
    Timeline* m_timeline = nullptr;
    QHash<QString, QAction*> m_actions;
    QList<QPair<QAction*, QString>> m_icons;
    QActionGroup* m_tools = nullptr;
    QMenu *m_recent = nullptr, *m_layouts = nullptr, *m_poseMenu = nullptr;
    QList<QDockWidget*> m_docks;
    QStackedWidget* m_middle = nullptr; // the editor or the home screen
    HomePage* m_home = nullptr;
    QByteArray m_homeLayout;            // how the panels stood before
    QList<QAction*> m_homeLocked;       // can't be used there
    bool m_goBack = false;              // there is something to go back to
    QStackedWidget* m_options = nullptr;
    QSpinBox *m_frame = nullptr, *m_start = nullptr, *m_stop = nullptr;
    QToolButton *m_speed = nullptr, *m_import = nullptr;
    QList<QAction*> m_barOrder; // the whole bar
    QList<int> m_barSaved;      // how much room each step of making it shorter gave
    QLabel *m_zoomText = nullptr, *m_where = nullptr, *m_hint = nullptr, *m_lengthText = nullptr, *m_poseTitle = nullptr;
    QDoubleSpinBox *m_x = nullptr, *m_y = nullptr, *m_w = nullptr, *m_hgt = nullptr, *m_angle = nullptr, *m_px = nullptr, *m_py = nullptr;
    QSlider* m_width = nullptr;
    QDoubleSpinBox *m_slant = nullptr, *m_opacity = nullptr, *m_order = nullptr;
    QComboBox *m_parent = nullptr, *m_way = nullptr;
    QSlider* m_between = nullptr;
    QCheckBox* m_pinned = nullptr;
    QLabel* m_rangeText = nullptr;
    ColorPanel* m_color = nullptr;
    DrawingsPanel* m_drawings = nullptr;
    CharacterPanel* m_character = nullptr;
    SoundPanel* m_sound = nullptr;
    ScenePanel* m_scene = nullptr;
    CameraPanel* m_camera = nullptr;
    QMenu *m_attach = nullptr;
    QWidget *m_bendNone = nullptr, *m_bendSome = nullptr;
    QLabel* m_bendText = nullptr;
    QCheckBox* m_setUp = nullptr;
    QSlider* m_stiff = nullptr;
    QTimer m_sayTimer;
    QString m_said;
    struct Copied {
        QString id;
        QList<Asp::Pose> poses;
    };
    QList<Copied> m_copied;
    int m_copiedLength = 0;
    bool m_filling = false, m_onion = true, m_shown = false;

    QTimer m_play;
    QElapsedTimer m_clock;
    int m_playFrom = 1;
    Asp::SoundOut m_out;
    bool m_sounding = false; // the picture follows the speaker, not the clock
    QTimer m_again;          // a sound was changed while playing
    QList<Asp::SoundTrack> m_playing;

    QString m_recoveryRoot;
    std::unique_ptr<Asp::Recovery> m_recovery;
    QTimer m_autosave;
    QThread* m_saver = nullptr;
    int m_storedState = -1;

    LessonCoach* m_coach = nullptr;
    CharacterCreator* m_creator = nullptr;
    QWidget* m_toolColumn = nullptr;
    QHash<QString, int> m_happened;
    QHash<QString, QVariant> m_lessonDirs;
    QString m_lessonFolder, m_beforeLesson;
};

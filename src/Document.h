#pragma once

#include "Model.h"

#include <QObject>
#include <QSet>

// The open project with its undo steps, and what is being looked at (frame, selected part).
// Every change goes through apply(): take a copy of project(), change it, hand it in with a name for the Edit menu.
class Document : public QObject
{
    Q_OBJECT
public:
    explicit Document(QObject* parent = nullptr);

    const Asp::Project& project() const { return m_now; }
    const Asp::Scene& scene() const { return m_now.scenes[0]; } // (one scene until stage 7)
    void reset(const Asp::Project& p, const QString& file, bool saved);

    // While dragging: shows the change without an undo step. apply() or cancelPreview() ends it.
    void preview(const Asp::Project& p);
    void cancelPreview();
    // Steps with the same mergeKey right after each other become one (typing in a number field).
    void apply(const Asp::Project& p, const QString& name, const QString& mergeKey = {});
    bool previewing() const { return m_previewing; }
    void undo();
    void redo();
    QString undoName() const { return m_at > 0 ? m_steps[m_at].name : QString(); }
    QString redoName() const { return m_at + 1 < m_steps.size() ? m_steps[m_at + 1].name : QString(); }

    QString file() const { return m_file; }
    bool dirty() const { return m_steps[m_at].id != m_savedId; }
    int stateId() const { return m_steps[m_at].id; } // another number after every change
    void saved(const QString& file, const QString& name);

    int frame() const { return m_frame; }
    void setFrame(int f);
    int selected() const { return scene().indexOf(m_selected); } // -1 = nothing
    void select(const QString& partId);     // or kCamera
    static constexpr const char* kCamera = "camera";
    bool cameraSelected() const { return m_selected == QLatin1String(kCamera); }
    QString selectedId() const { return m_selected; }
    // A piece of sound clicked in the timeline ("" = none). The part stays selected.
    QString clip() const { return m_clip; }
    const Asp::Clip* sound() const;
    void selectClip(const QString& id);
    const Asp::Part* part() const { return selected() < 0 ? nullptr : &scene().parts[selected()]; }

    // Several frames chosen in the timeline (0 = none). What is done to the part then happens in all of them.
    int rangeFrom() const { return m_from; }
    int rangeTo() const { return m_to; }
    bool inRange(int f) const { return m_from > 0 && f >= m_from && f <= m_to; }
    void setRange(int from, int to);

    QSet<QString> solo; // only looked at, not saved
    void soloChanged() { emit changed(); }

signals:
    void changed();          // something to draw is different
    void frameChanged();
    void selectionChanged();
    void rangeChanged();
    void stateChanged();     // name, saved or not, undo steps

private:
    struct Step {
        Asp::Project project;
        QString name, mergeKey;
        int id = 0;
        qint64 when = 0;
    };
    void show(const Asp::Project& p);
    Asp::Project m_now;
    QList<Step> m_steps;
    int m_at = 0, m_savedId = 0, m_nextId = 1, m_frame = 1, m_from = 0, m_to = 0;
    bool m_previewing = false;
    QString m_file, m_selected, m_clip;
};

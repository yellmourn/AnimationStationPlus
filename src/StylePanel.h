#pragma once

#include "Document.h"

#include <QTimer>
#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QSlider;
class LightDial;

// The art style of the scene: small pictures of this very scene in every style, the time of day and the light, and below it what the
// selected part does (the same style, another one, or none).
class StylePanel : public QWidget
{
    Q_OBJECT
public:
    explicit StylePanel(Document* doc, QWidget* parent = nullptr);
    void setPaused(bool on); // while playing
    void choose(const QString& id);                       // "" = as drawn
    void choosePart(const QString& partId, const QString& style); // "" = like the scene, "none", or a style
    QListWidget* list() const { return m_list; }
    bool painting() const { return m_work.isActive(); }   // small pictures are still being made
    QSize minimumSizeHint() const override;

protected:
    bool event(QEvent* e) override;
    void showEvent(QShowEvent* e) override;

private:
    friend class LightDial;
    void refresh();
    void fitList();
    void paintNext();
    void edit(const QString& name, const QString& key, const std::function<void(Asp::SceneStyle&)>& change);
    void editPart(const QString& name, const QString& key, const std::function<void(Asp::Part&)>& change);

    Document* m_doc;
    QListWidget* m_list;
    QLabel *m_note, *m_partTitle, *m_partNote;
    QWidget *m_settings, *m_part;
    QComboBox *m_time, *m_own, *m_shape;
    LightDial* m_dial;
    QSlider *m_shadow, *m_line, *m_color, *m_glow, *m_texture, *m_shade;
    QCheckBox* m_ground;
    QTimer m_wait, m_work;
    int m_next = 0;
    bool m_filling = false, m_paused = false, m_old = true; // old: the small pictures show an earlier scene
};

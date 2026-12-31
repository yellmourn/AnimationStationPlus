#include "Document.h"

#include <QDateTime>

#include <algorithm>

using namespace Asp;

Document::Document(QObject* parent) : QObject(parent) { reset(Project::blank({800, 600}, {12, 1}, 24), {}, true); }

void Document::reset(const Project& p, const QString& file, bool isSaved)
{
    m_steps = {Step{p, {}, {}, m_nextId++, 0}};
    m_at = 0;
    m_savedId = isSaved ? m_steps[0].id : -1;
    m_file = file;
    m_previewing = false;
    m_frame = 1;
    solo.clear();
    m_now = p;
    m_selected = p.scenes[0].parts.isEmpty() ? QString() : p.scenes[0].parts[0].id;
    emit changed();
    emit frameChanged();
    emit selectionChanged();
    emit stateChanged();
}

void Document::show(const Project& p)
{
    m_now = p;
    const int f = std::clamp(m_frame, 1, scene().length);
    const bool lost = !m_selected.isEmpty() && selected() < 0;
    if (lost)
        m_selected.clear();
    emit changed();
    if (f != m_frame) {
        m_frame = f;
        emit frameChanged();
    }
    if (lost)
        emit selectionChanged();
}

void Document::preview(const Project& p)
{
    m_previewing = true;
    show(p);
}

void Document::cancelPreview()
{
    if (!m_previewing)
        return;
    m_previewing = false;
    show(m_steps[m_at].project);
}

void Document::apply(const Project& p, const QString& name, const QString& mergeKey)
{
    m_previewing = false;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_steps.resize(m_at + 1);
    if (m_at > 0 && !mergeKey.isEmpty() && m_steps[m_at].mergeKey == mergeKey && now - m_steps[m_at].when < 1500 && m_steps[m_at].id != m_savedId) {
        m_steps[m_at] = Step{p, name, mergeKey, m_nextId++, now};
    } else {
        m_steps.append(Step{p, name, mergeKey, m_nextId++, now});
        if (m_steps.size() > 200)
            m_steps.removeFirst();
        m_at = int(m_steps.size()) - 1;
    }
    show(p);
    emit stateChanged();
}

void Document::undo()
{
    if (m_previewing || m_at == 0)
        return;
    show(m_steps[--m_at].project);
    emit stateChanged();
}

void Document::redo()
{
    if (m_previewing || m_at + 1 >= m_steps.size())
        return;
    show(m_steps[++m_at].project);
    emit stateChanged();
}

void Document::saved(const QString& file, const QString& name)
{
    m_file = file;
    m_now.name = name;
    for (Step& s : m_steps)
        s.project.name = name;
    m_savedId = m_steps[m_at].id;
    emit stateChanged();
}

void Document::setFrame(int f)
{
    f = std::clamp(f, 1, scene().length);
    if (f == m_frame)
        return;
    m_frame = f;
    emit frameChanged();
}

void Document::select(const QString& id)
{
    if (id == m_selected)
        return;
    m_selected = id;
    emit selectionChanged();
}

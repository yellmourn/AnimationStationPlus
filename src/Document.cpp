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
    m_from = m_to = 0;
    solo.clear();
    m_clip.clear();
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
    if (m_to > scene().length)
        m_from = m_to = 0;
    const bool lost = !m_selected.isEmpty() && !cameraSelected() && selected() < 0;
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
        // Every stroke makes a new picture. When they take too much memory, the oldest steps go.
        QSet<const Drawing*> counted;
        qint64 bytes = 0;
        for (int i = int(m_steps.size()) - 1; i >= 0; --i) {
            for (const Scene& s : std::as_const(m_steps[i].project.scenes))
                for (const Part& part : s.parts)
                    for (const DrawingPtr& d : part.drawings)
                        if (!counted.contains(d.get())) {
                            counted.insert(d.get());
                            bytes += d->image.sizeInBytes();
                        }
            if (bytes > qint64(1200) * 1000 * 1000 && m_steps.size() - i > 10) {
                m_steps.remove(0, i);
                break;
            }
        }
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

void Document::setRange(int from, int to)
{
    if (from > to)
        std::swap(from, to);
    from = std::max(0, from);
    to = std::min(to, scene().length);
    if (from == m_from && to == m_to)
        return;
    m_from = from;
    m_to = to;
    emit rangeChanged();
}

const Clip* Document::sound() const
{
    int t = 0, c = 0;
    return !m_clip.isEmpty() && scene().findClip(m_clip, &t, &c) ? &scene().sounds[t].clips[c] : nullptr;
}

void Document::selectClip(const QString& id)
{
    if (id == m_clip)
        return;
    m_clip = id;
    emit selectionChanged();
}

void Document::select(const QString& id)
{
    if (id == m_selected && m_clip.isEmpty())
        return;
    m_clip.clear();
    m_selected = id;
    emit selectionChanged();
}

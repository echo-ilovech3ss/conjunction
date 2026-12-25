#include "pane_area.h"

#include <QApplication>
#include <QPainter>
#include <QSplitter>
#include <QVBoxLayout>

#include <limits>
#include <numeric>

namespace Conjunction {

namespace {

constexpr int kFrameWidth = 2;
constexpr int kHandleWidth = 5;

QSplitter *splitterAround(const QWidget *widget)
{
    return qobject_cast<QSplitter *>(widget->parentWidget());
}

void collectPanes(QWidget *node, QList<Pane *> &found)
{
    if (auto *pane = qobject_cast<Pane *>(node)) {
        found.append(pane);
    } else if (auto *splitter = qobject_cast<QSplitter *>(node)) {
        for (int i = 0; i < splitter->count(); ++i) {
            collectPanes(splitter->widget(i), found);
        }
    }
}

QSplitter *createSplitter(Qt::Orientation orientation)
{
    auto *splitter = new QSplitter(orientation);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(kHandleWidth);
    return splitter;
}

void applySizes(QSplitter *splitter, QList<int> sizes)
{
    // Before the first layout every size is 0, which QSplitter would take literally.
    if (std::accumulate(sizes.cbegin(), sizes.cend(), 0) <= 0) {
        sizes.fill(1000);
    }
    splitter->setSizes(sizes);
}

} // namespace

Pane::Pane(QWidget *content, QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    if (content) {
        layout->addWidget(content);
    }
}

void Pane::setFrame(bool framed, bool highlighted, const QColor &accent)
{
    // Every pane of a split tab reserves the frame, so moving the focus never resizes a terminal.
    const int margin = framed ? kFrameWidth : 0;
    layout()->setContentsMargins(margin, margin, margin, margin);
    m_highlighted = framed && highlighted;
    m_accent = accent;
    update();
}

void Pane::paintEvent(QPaintEvent *)
{
    if (!m_highlighted) {
        return;
    }
    QColor color = m_accent;
    if (!isActiveWindow()) {
        color.setAlphaF(color.alphaF() * 0.4);
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, kFrameWidth));
    const qreal inset = kFrameWidth / 2.0;
    painter.drawRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset));
}

PaneArea::PaneArea(Pane *first, QWidget *parent)
    : QWidget(parent)
    , m_layout(new QVBoxLayout(this))
    , m_active(first)
{
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    m_layout->addWidget(first);
    updateFrames();
    connect(qApp, &QApplication::focusChanged, this, &PaneArea::onFocusChanged);
}

PaneArea::~PaneArea()
{
    disconnect(qApp, nullptr, this, nullptr); // the panes lose their focus in ~QWidget
}

QList<Pane *> PaneArea::panes() const
{
    QList<Pane *> found;
    if (const QLayoutItem *root = m_layout->itemAt(0)) {
        collectPanes(root->widget(), found);
    }
    return found;
}

void PaneArea::setActivePane(Pane *pane)
{
    if (pane == m_active || !panes().contains(pane)) {
        return;
    }
    m_active = pane;
    updateFrames();
    emit activePaneChanged();
}

bool PaneArea::splitPane(Pane *pane, Pane *added, Qt::Orientation orientation)
{
    if (!added || !panes().contains(pane)) {
        return false;
    }

    QSplitter *outer = splitterAround(pane);
    if (outer && outer->orientation() == orientation) {
        const int index = outer->indexOf(pane);
        QList<int> sizes = outer->sizes();
        const int half = sizes.at(index) / 2;
        sizes[index] -= half;
        sizes.insert(index + 1, half);
        outer->insertWidget(index + 1, added);
        applySizes(outer, sizes);
    } else {
        QSplitter *inner = createSplitter(orientation);
        if (outer) {
            const QList<int> sizes = outer->sizes();
            outer->replaceWidget(outer->indexOf(pane), inner);
            applySizes(outer, sizes);
        } else {
            m_layout->removeWidget(pane);
            m_layout->addWidget(inner);
        }
        inner->addWidget(pane);
        inner->addWidget(added);
        pane->show(); // replaceWidget() and reparenting hide it
        applySizes(inner, {0, 0});
    }
    added->show();

    m_active = added;
    updateFrames();
    emit activePaneChanged();
    return true;
}

bool PaneArea::takePane(Pane *pane)
{
    if (!panes().contains(pane)) {
        return false;
    }

    const bool wasActive = m_active == pane; // hiding it below moves the focus elsewhere
    Pane *heir = nullptr;
    if (QSplitter *splitter = splitterAround(pane)) {
        const int index = splitter->indexOf(pane);
        const bool hasPrevious = index > 0;
        QList<Pane *> neighbours;
        collectPanes(splitter->widget(hasPrevious ? index - 1 : 1), neighbours);
        heir = hasPrevious ? neighbours.last() : neighbours.first();

        QList<int> sizes = splitter->sizes();
        const int freed = sizes.takeAt(index);
        sizes[hasPrevious ? index - 1 : 0] += freed;

        pane->hide();
        pane->setParent(nullptr);
        applySizes(splitter, sizes);
        if (splitter->count() == 1) {
            dissolve(splitter);
        }
    } else {
        m_layout->removeWidget(pane);
        pane->hide();
        pane->setParent(nullptr);
    }

    if (wasActive) {
        m_active = heir;
    }
    pane->setFrame(false, false, m_accent);
    updateFrames();
    if (wasActive && heir) {
        emit activePaneChanged();
    }
    return true;
}

// Replaces a splitter that has one child left by that child.
void PaneArea::dissolve(QSplitter *splitter)
{
    QWidget *child = splitter->widget(0);
    QSplitter *outer = splitterAround(splitter);

    if (!outer) {
        m_layout->removeWidget(splitter);
        m_layout->addWidget(child);
        child->show();
    } else {
        const int index = outer->indexOf(splitter);
        QList<int> sizes = outer->sizes();
        if (auto *inner = qobject_cast<QSplitter *>(child)) {
            // Orientations alternate, so `inner` runs the same way as `outer`: merge them.
            const QList<int> innerSizes = inner->sizes();
            splitter->hide();
            splitter->setParent(nullptr);
            sizes.removeAt(index);
            for (int i = 0; inner->count() > 0; ++i) {
                QWidget *grandchild = inner->widget(0);
                outer->insertWidget(index + i, grandchild);
                grandchild->show();
                sizes.insert(index + i, innerSizes.at(i));
            }
        } else {
            outer->replaceWidget(index, child);
            child->show();
        }
        applySizes(outer, sizes);
    }
    delete splitter;
}

Pane *PaneArea::paneTowards(Pane *from, PaneDirection direction) const
{
    const QList<Pane *> all = panes();
    const int index = all.indexOf(from);
    if (index < 0 || all.size() < 2) {
        return nullptr;
    }

    const auto areaRect = [this](const Pane *pane) {
        return QRect(pane->mapTo(this, QPoint(0, 0)), pane->size());
    };
    const QRect origin = areaRect(from);
    const bool sideways = direction == PaneDirection::Left || direction == PaneDirection::Right;

    Pane *best = nullptr;
    int bestDistance = std::numeric_limits<int>::max();
    int bestOverlap = 0;
    for (Pane *pane : all) {
        const QRect rect = areaRect(pane);
        int distance = 0;
        switch (direction) {
        case PaneDirection::Left:
            distance = origin.left() - rect.right();
            break;
        case PaneDirection::Right:
            distance = rect.left() - origin.right();
            break;
        case PaneDirection::Up:
            distance = origin.top() - rect.bottom();
            break;
        case PaneDirection::Down:
            distance = rect.top() - origin.bottom();
            break;
        }
        const int overlap = sideways ? qMin(origin.bottom(), rect.bottom()) - qMax(origin.top(), rect.top())
                                     : qMin(origin.right(), rect.right()) - qMax(origin.left(), rect.left());
        if (pane == from || distance <= 0 || overlap <= 0) {
            continue;
        }
        if (distance < bestDistance || (distance == bestDistance && overlap > bestOverlap)) {
            best = pane;
            bestDistance = distance;
            bestOverlap = overlap;
        }
    }
    if (best) {
        return best;
    }

    const bool forward = direction == PaneDirection::Right || direction == PaneDirection::Down;
    return all.at((index + (forward ? 1 : all.size() - 1)) % all.size());
}

void PaneArea::setAccentColor(const QColor &accent)
{
    m_accent = accent;
    updateFrames();
}

void PaneArea::onFocusChanged(QWidget *, QWidget *now)
{
    if (m_active) {
        m_active->update(); // the frame fades while the window is inactive
    }
    for (QWidget *widget = now; widget && widget != this; widget = widget->parentWidget()) {
        if (auto *pane = qobject_cast<Pane *>(widget)) {
            setActivePane(pane); // ignores panes of other tabs
            return;
        }
    }
}

void PaneArea::updateFrames()
{
    const QList<Pane *> all = panes();
    for (Pane *pane : all) {
        pane->setFrame(all.size() > 1, pane == m_active, m_accent);
    }
}

} // namespace Conjunction

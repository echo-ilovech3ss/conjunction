#pragma once

#include <QColor>
#include <QList>
#include <QPointer>
#include <QWidget>

class QSplitter;
class QVBoxLayout;

namespace Conjunction {

// One leaf of the split tree: a frame around its content that shows whether it is the active pane.
class Pane : public QWidget {
    Q_OBJECT
public:
    explicit Pane(QWidget *content, QWidget *parent = nullptr);

    bool isHighlighted() const { return m_highlighted; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    friend class PaneArea;
    void setFrame(bool framed, bool highlighted, const QColor &accent);

    QColor m_accent;
    bool m_highlighted = false;
};

enum class PaneDirection { Left, Right, Up, Down };

// The panes of one tab, arranged by nested QSplitters whose orientation alternates per level.
// It knows nothing about terminals, so the split/close logic can be tested with plain widgets.
class PaneArea : public QWidget {
    Q_OBJECT
public:
    explicit PaneArea(Pane *first, QWidget *parent = nullptr);
    ~PaneArea() override;

    QList<Pane *> panes() const; // in reading order
    int count() const { return panes().size(); }

    Pane *activePane() const { return m_active; }
    void setActivePane(Pane *pane);

    // Halves `pane` and puts `added` to the right of it (Qt::Horizontal) or below it (Qt::Vertical).
    // The new pane becomes active.
    bool splitPane(Pane *pane, Pane *added, Qt::Orientation orientation);

    // Takes `pane` out of the area; the caller owns it from then on. Its space, and the active
    // state if it had it, go to the neighbour. Returns false if the pane is not in this area.
    bool takePane(Pane *pane);

    // The closest pane in that direction. At the edge it moves on to the next or previous pane,
    // so repeating one direction visits every pane.
    Pane *paneTowards(Pane *from, PaneDirection direction) const;

    void setAccentColor(const QColor &accent);

signals:
    void activePaneChanged();

private:
    void onFocusChanged(QWidget *old, QWidget *now);
    void dissolve(QSplitter *splitter);
    void updateFrames();

    QVBoxLayout *m_layout = nullptr;
    QPointer<Pane> m_active;
    QColor m_accent;
};

} // namespace Conjunction

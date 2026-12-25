#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

class ShellState;

// Everything Quick Search shows beyond ShellState's own app, setting and file lookup:
// instant answers, system actions, ranking, and the details for the preview pane.
class SpotlightEngine : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    // Id of the irreversible action waiting for a second Enter, or empty.
    Q_PROPERTY(QString armedId READ armedId NOTIFY armedIdChanged)

public:
    using Launcher = std::function<void(const QString &program, const QStringList &arguments)>;

    struct Context {
        bool isDark = false;
        bool liteMode = false;
        bool trashFull = false;
        bool windowsAvailable = false;
    };

    explicit SpotlightEngine(ShellState *shell, QObject *parent = nullptr);

    QVariantList results() const { return m_results; }
    QString armedId() const { return m_armedId; }
    void setLauncher(Launcher launcher) { m_launch = std::move(launcher); }

    // 0 = exact title ... 5 = keyword only, -1 = no match.
    static int matchRank(const QString &title, const QString &keywords, const QString &query);
    static QVariantList systemActions(const QString &query, const Context &context);

    // Runs a result. Returns "copied" (the panel stays up to say so), "confirm" (press
    // again to go ahead), "done" (the panel has been closed) or "" (nothing to do).
    Q_INVOKABLE QString activate(int row);
    Q_INVOKABLE void disarm();
    // What the preview pane shows. Read on demand: only the selected file is ever opened.
    Q_INVOKABLE QVariantMap details(const QVariantMap &item) const;

Q_SIGNALS:
    void resultsChanged();
    void armedIdChanged();

private:
    void rebuild();
    void rebuildIfVisible();
    void setArmed(const QString &id);
    bool runAction(const QString &action);

    ShellState *m_shell;
    Launcher m_launch;
    QVariantList m_results;
    QString m_armedId;
    bool m_showsClock = false;
};

#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>

// The list of suggested apps, plus the on-disk queue the background installer works through.
class AppCatalog : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList apps READ apps NOTIFY changed)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY changed)

public:
    explicit AppCatalog(QObject *parent = nullptr);

    void probeInstalled();
    QVariantList apps() const;
    int selectedCount() const { return m_selected.size(); }
    Q_INVOKABLE void toggle(const QString &id);
    Q_INVOKABLE void clearSelection();

    // Queues the ticked apps; with startNow the background installer starts right away,
    // otherwise conjunction-session-init starts it at the next login.
    Q_INVOKABLE void commit(bool startNow);
    bool queueSelected();
    static void startWorker();

    static QString nameOf(const QString &id);
    static bool isKnown(const QString &id);
    static QStringList readQueue();
    static bool writeQueue(const QStringList &ids);

Q_SIGNALS:
    void changed();

private:
    QStringList m_selected;
    QStringList m_installed;
};

// `conjunction-setup --install-apps`: no window, survives the wizard, waits for the internet.
class AppInstallWorker : public QObject {
    Q_OBJECT
public:
    explicit AppInstallWorker(QObject *parent = nullptr);
    void start();

Q_SIGNALS:
    void done();

private Q_SLOTS:
    void next();

private:
    void checkOnline();
    void installCurrent();
    void currentFinished(bool ok, const QString &errorText);
    void finishAll();
    void notify(const QString &title, const QString &body);

    QString m_current;
    int m_attempts = 0;
    bool m_announced = false;
    bool m_saidWaiting = false;
    bool m_diskFull = false;
    QStringList m_ok;
    QStringList m_failed;
};

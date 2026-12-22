#pragma once

#include <QObject>
#include <QProcess>

// Front end for `conj-hardware`. Everything here is optional: if the tool is missing or
// answers nonsense, `recommended` stays false and the wizard never shows the step.
class DriverInstaller : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool recommended READ recommended NOTIFY changed)
    Q_PROPERTY(QString cardName READ cardName NOTIFY changed)
    Q_PROPERTY(bool secureBoot READ secureBoot NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed) // idle, installing, done, failed
    Q_PROPERTY(int progress READ progress NOTIFY changed) // -1 = unknown
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool rebootRequired READ rebootRequired NOTIFY changed)

public:
    explicit DriverInstaller(QObject *parent = nullptr);

    void probe();
    bool recommended() const { return m_recommended; }
    QString cardName() const { return m_cardName; }
    bool secureBoot() const { return m_secureBoot; }
    QString state() const { return m_state; }
    int progress() const { return m_progress; }
    QString error() const { return m_error; }
    bool rebootRequired() const { return m_rebootRequired; }

    Q_INVOKABLE void install();

Q_SIGNALS:
    void changed();
    void finished(bool ok);

private:
    void readLines();
    void finish(bool ok, const QString &error);

    QProcess *m_process = nullptr;
    QByteArray m_buffer;
    bool m_recommended = false;
    bool m_secureBoot = false;
    bool m_rebootRequired = false;
    int m_progress = -1;
    QString m_cardName;
    QString m_state = QStringLiteral("idle");
    QString m_error;
};

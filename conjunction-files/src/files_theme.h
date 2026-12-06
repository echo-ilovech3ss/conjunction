#pragma once

#include <QObject>
#include <QString>
#include <QSettings>
#include <QStandardPaths>
#include <QFile>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusVariant>

class FilesThemeBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool isDark READ isDark NOTIFY themeChanged)
    Q_PROPERTY(QString accent READ accent NOTIFY themeChanged)

public:
    explicit FilesThemeBridge(QObject *parent = nullptr) : QObject(parent) {
        const QString ini = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                            + QStringLiteral("/conjunction/settings.ini");
        if (QFile::exists(ini)) {
            QSettings s(ini, QSettings::IniFormat);
            m_isDark = s.value(QStringLiteral("Appearance/mode"), QStringLiteral("dark")).toString() == QLatin1String("dark");
            m_accent = s.value(QStringLiteral("Appearance/accent"), QStringLiteral("blue")).toString();
        }
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.isConnected()) {
            bus.connect(QStringLiteral("org.conjunction.Settings"),
                        QStringLiteral("/org/conjunction/Settings"),
                        QStringLiteral("org.conjunction.Settings"),
                        QStringLiteral("SettingChanged"),
                        this,
                        SLOT(onSettingChanged(QString, QDBusVariant)));
            QDBusInterface iface(QStringLiteral("org.conjunction.Settings"),
                                 QStringLiteral("/org/conjunction/Settings"),
                                 QStringLiteral("org.conjunction.Settings"),
                                 bus);
            if (iface.isValid()) {
                QDBusReply<QDBusVariant> r = iface.call(QStringLiteral("GetSetting"), QStringLiteral("appearance.mode"));
                if (r.isValid()) {
                    const QString mode = r.value().variant().toString();
                    if (!mode.isEmpty()) m_isDark = (mode == QLatin1String("dark"));
                }
                QDBusReply<QDBusVariant> a = iface.call(QStringLiteral("GetSetting"), QStringLiteral("appearance.accent"));
                if (a.isValid() && !a.value().variant().toString().isEmpty()) {
                    m_accent = a.value().variant().toString();
                }
            }
        }
    }

    bool isDark() const { return m_isDark; }
    QString accent() const { return m_accent; }

    void setForcedDark(bool dark) {
        m_forced = true;
        if (m_isDark != dark) {
            m_isDark = dark;
            Q_EMIT themeChanged();
        }
    }

Q_SIGNALS:
    void themeChanged();

private Q_SLOTS:
    void onSettingChanged(const QString &key, const QDBusVariant &dbusVal) {
        if (m_forced) return;
        const QVariant val = dbusVal.variant();
        if (key == QLatin1String("appearance.mode")) {
            const bool next = (val.toString() == QLatin1String("dark"));
            if (m_isDark != next) {
                m_isDark = next;
                Q_EMIT themeChanged();
            }
        } else if (key == QLatin1String("appearance.accent")) {
            const QString next = val.toString();
            if (!next.isEmpty() && m_accent != next) {
                m_accent = next;
                Q_EMIT themeChanged();
            }
        }
    }

private:
    bool m_isDark = true;
    bool m_forced = false;
    QString m_accent = QStringLiteral("blue");
};

#include "theme_bridge.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusVariant>
#include <QSettings>
#include <QDir>
#include <QFile>
#include <QDebug>

namespace Conjunction {

ThemeBridge &ThemeBridge::instance()
{
    static ThemeBridge s_instance;
    return s_instance;
}

ThemeBridge::ThemeBridge(QObject *parent)
    : QObject(parent)
{
    loadFromConfigFile();
    initDBus();
}

void ThemeBridge::initDBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }

    // Connect to org.conjunction.Settings SettingChanged signal (QDBusVariant for Qt6 (sv)!)
    bus.connect(QStringLiteral("org.conjunction.Settings"),
                QStringLiteral("/org/conjunction/Settings"),
                QStringLiteral("org.conjunction.Settings"),
                QStringLiteral("SettingChanged"),
                this,
                SLOT(onSettingChanged(QString, QDBusVariant)));

    // Fetch initial appearance setting from D-Bus if service is active
    QDBusInterface iface(QStringLiteral("org.conjunction.Settings"),
                         QStringLiteral("/org/conjunction/Settings"),
                         QStringLiteral("org.conjunction.Settings"),
                         bus);
    if (iface.isValid()) {
        QDBusReply<QDBusVariant> reply = iface.call(QStringLiteral("GetSetting"), QStringLiteral("appearance.mode"));
        if (reply.isValid()) {
            QString mode = reply.value().variant().toString();
            if (!m_forced && !mode.isEmpty()) {
                m_isDark = (mode == QStringLiteral("dark"));
            }
        }
        QDBusReply<QDBusVariant> accentReply = iface.call(QStringLiteral("GetSetting"), QStringLiteral("appearance.accent"));
        if (accentReply.isValid() && !accentReply.value().variant().toString().isEmpty()) {
            m_accent = accentReply.value().variant().toString();
        }
    }
}

void ThemeBridge::loadFromConfigFile()
{
    QString configPath = QDir::homePath() + QStringLiteral("/.config/conjunction/settings.ini");
    if (QFile::exists(configPath)) {
        QSettings settings(configPath, QSettings::IniFormat);
        QString mode = settings.value(QStringLiteral("Appearance/mode"), QStringLiteral("dark")).toString();
        if (!m_forced) {
            m_isDark = (mode == QStringLiteral("dark"));
        }
        m_accent = settings.value(QStringLiteral("Appearance/accent"), QStringLiteral("blue")).toString();
    }
}

void ThemeBridge::setForcedDark(bool dark)
{
    m_forced = true;
    m_isDark = dark;
    emit themeChanged();
}

void ThemeBridge::setForcedLight(bool light)
{
    m_forced = true;
    m_isDark = !light;
    emit themeChanged();
}

void ThemeBridge::onSettingChanged(const QString &key, const QDBusVariant &dbusValue)
{
    if (m_forced) return;
    const QVariant value = dbusValue.variant();

    if (key == QStringLiteral("appearance.mode")) {
        QString mode = value.toString();
        bool newDark = (mode == QStringLiteral("dark"));
        if (newDark != m_isDark) {
            m_isDark = newDark;
            emit themeChanged();
        }
    } else if (key == QStringLiteral("appearance.accent")) {
        QString accent = value.toString();
        if (!accent.isEmpty() && accent != m_accent) {
            m_accent = accent;
            emit themeChanged();
        }
    }
}

QColor ThemeBridge::backgroundColor() const
{
    return m_isDark ? QColor(0x1E, 0x1E, 0x1E) : QColor(0xEC, 0xEC, 0xEC);
}

QColor ThemeBridge::surfaceColor() const
{
    return m_isDark ? QColor(0x32, 0x32, 0x32) : QColor(0xFF, 0xFF, 0xFF);
}

QColor ThemeBridge::surfaceElevatedColor() const
{
    return m_isDark ? QColor(0x2C, 0x2C, 0x2E) : QColor(0xF4, 0xF4, 0xF4);
}

QColor ThemeBridge::textPrimaryColor() const
{
    return m_isDark ? QColor(0xFF, 0xFF, 0xFF, 216) : QColor(0x00, 0x00, 0x00, 216);
}

QColor ThemeBridge::textSecondaryColor() const
{
    return m_isDark ? QColor(0xFF, 0xFF, 0xFF, 140) : QColor(0x00, 0x00, 0x00, 127);
}

QColor ThemeBridge::separatorColor() const
{
    return m_isDark ? QColor(0xFF, 0xFF, 0xFF, 25) : QColor(0x00, 0x00, 0x00, 25);
}

QColor ThemeBridge::accentColor() const
{
    if (m_accent == QStringLiteral("teal")) return m_isDark ? QColor(0x00, 0xD2, 0xE0) : QColor(0x00, 0xC3, 0xD0);
    if (m_accent == QStringLiteral("amber")) return m_isDark ? QColor(0xFF, 0x92, 0x30) : QColor(0xFF, 0x8D, 0x28);
    if (m_accent == QStringLiteral("violet")) return m_isDark ? QColor(0x6D, 0x7C, 0xFF) : QColor(0x61, 0x55, 0xF5);
    if (m_accent == QStringLiteral("graphite")) return m_isDark ? QColor(0x98, 0x98, 0x9D) : QColor(0x8E, 0x8E, 0x93);
    return m_isDark ? QColor(0x00, 0x91, 0xFF) : QColor(0x00, 0x88, 0xFF);
}

static QString cssRgba(const QColor &c)
{
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(c.red())
        .arg(c.green())
        .arg(c.blue())
        .arg(QString::number(c.alphaF(), 'f', 3));
}

QString ThemeBridge::windowStyleSheet() const
{
    // Use rgba() for translucent tokens — QColor::name() strips alpha and turns borders harsh #ffffff!
    const QString bg = cssRgba(backgroundColor());
    const QString surface = cssRgba(surfaceColor());
    const QString elevated = cssRgba(surfaceElevatedColor());
    const QString text = cssRgba(textPrimaryColor());
    const QString textSec = cssRgba(textSecondaryColor());
    const QString sep = cssRgba(separatorColor());
    const QString accent = cssRgba(accentColor());
    const QString hoverPill = m_isDark ? QStringLiteral("rgba(255, 255, 255, 0.08)")
                                       : QStringLiteral("rgba(0, 0, 0, 0.06)");
    const QString scrollHandle = m_isDark ? QStringLiteral("rgba(255, 255, 255, 0.24)")
                                          : QStringLiteral("rgba(0, 0, 0, 0.24)");
    const QString scrollHandleHover = m_isDark ? QStringLiteral("rgba(255, 255, 255, 0.42)")
                                               : QStringLiteral("rgba(0, 0, 0, 0.40)");

    return QString(
        "QMainWindow { background-color: %1; color: %4; }\n"
        "QMenuBar { background-color: %2; color: %4; border-bottom: 1px solid %6; padding: 2px 8px; }\n"
        "QMenuBar::item { background: transparent; padding: 4px 8px; border-radius: 6px; }\n"
        "QMenuBar::item:selected { background-color: %7; color: #FFFFFF; }\n"
        "QMenu { background-color: %3; color: %4; border: 1px solid %6; border-radius: 10px; padding: 4px; }\n"
        "QMenu::item { padding: 5px 20px 5px 12px; border-radius: 6px; }\n"
        "QMenu::item:selected { background-color: %7; color: #FFFFFF; }\n"
        "QMenu::separator { height: 1px; background-color: %6; margin: 4px 8px; }\n"
        "QTabWidget::pane { border: none; background-color: %1; }\n"
        "QTabBar { background-color: %2; border-bottom: 1px solid %6; qproperty-drawBase: 0; }\n"
        "QTabBar::tab { background-color: transparent; color: %5; padding: 6px 14px; margin: 4px 2px; border: none; border-radius: 8px; min-width: 112px; font-weight: 500; }\n"
        "QTabBar::tab:selected { background-color: %1; color: %4; border: 1px solid %6; font-weight: 600; }\n"
        "QTabBar::tab:hover:!selected { background-color: %8; color: %4; }\n"
        "QTabBar::close-button { subcontrol-position: right; margin: 2px; padding: 2px; border-radius: 4px; }\n"
        "QTabBar::close-button:hover { background-color: %8; }\n"
        "QLineEdit { background-color: %3; color: %4; border: 1px solid %6; border-radius: 8px; padding: 4px 8px; }\n"
        "QLineEdit:focus { border: 1px solid %7; }\n"
        "QPushButton { background-color: %2; color: %4; border: 1px solid %6; border-radius: 8px; padding: 4px 12px; font-weight: 500; }\n"
        "QPushButton:hover { background-color: %3; }\n"
        "QPushButton:pressed { background-color: %8; }\n"
        "QToolButton { background-color: transparent; color: %4; border: none; border-radius: 6px; padding: 3px 6px; }\n"
        "QToolButton:hover { background-color: %8; }\n"
        "QLabel, QCheckBox { color: %4; }\n"
        "QSplitter::handle { background-color: %1; }\n"
        "QSplitter::handle:hover { background-color: %7; }\n"
        "#TerminalTabs { background-color: %2; }\n"
        "#TerminalTabs > QStackedWidget { background-color: %1; }\n"
        "Konsole--TerminalDisplay QLabel { color: palette(window-text); }\n" // has a background of its own
        "QDialog { background-color: %3; }\n"
        "#PasteGuardBar { background-color: %3; border-top: 1px solid %7; }\n"
        "#PasteGuardTitle { font-weight: 600; }\n"
        "#PasteGuardPreview { color: %5; }\n"
        "QPushButton:focus { border: 1px solid %7; }\n"
        "QScrollBar:vertical { background: transparent; width: 8px; margin: 2px; }\n"
        "QScrollBar::handle:vertical { background: %9; border-radius: 4px; min-height: 24px; }\n"
        "QScrollBar::handle:vertical:hover { background: %10; }\n"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }\n"
    ).arg(bg, surface, elevated, text, textSec, sep, accent, hoverPill, scrollHandle, scrollHandleHover);
}

} // namespace Conjunction

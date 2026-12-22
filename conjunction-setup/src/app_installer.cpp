#include "app_installer.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>

namespace {

struct App {
    const char *id;
    const char *name;
    const char *description;
    const char *color;
    bool arm;       // Flathub also has an ARM build
    bool suggested; // ticked by default
};

// Every ID was checked against flathub.org on 2026-12-22.
const App kApps[] = {
    {"org.libreoffice.LibreOffice", "LibreOffice", QT_TRANSLATE_NOOP("AppCatalog", "Write letters and make spreadsheets. Opens Word and Excel files."), "#1C8F4A", true, true},
    {"org.videolan.VLC", "VLC", QT_TRANSLATE_NOOP("AppCatalog", "Plays almost any video, music file or DVD."), "#E8770E", true, true},
    {"com.google.Chrome", "Google Chrome", QT_TRANSLATE_NOOP("AppCatalog", "Browse the web. You already have Firefox, so this is optional."), "#2F6FDE", true, false},
    {"com.rtosta.zapzap", "ZapZap for WhatsApp", QT_TRANSLATE_NOOP("AppCatalog", "Read and send your WhatsApp messages. Not made by WhatsApp."), "#1FA855", true, false},
    {"us.zoom.Zoom", "Zoom", QT_TRANSLATE_NOOP("AppCatalog", "Video calls with family, friends or work."), "#2D6BEE", false, false},
    {"com.spotify.Client", "Spotify", QT_TRANSLATE_NOOP("AppCatalog", "Listen to music and podcasts."), "#148A3D", false, false},
    {"org.mozilla.Thunderbird", "Thunderbird", QT_TRANSLATE_NOOP("AppCatalog", "Read and send email in one place."), "#1D63B8", false, false},
    {"org.kde.kpat", "KPatience", QT_TRANSLATE_NOOP("AppCatalog", "Solitaire and other card games."), "#8A3FB5", true, false},
    {"com.valvesoftware.Steam", "Steam", QT_TRANSLATE_NOOP("AppCatalog", "Buy and play computer games."), "#25405E", false, false},
    {"com.discordapp.Discord", "Discord", QT_TRANSLATE_NOOP("AppCatalog", "Chat and talk with friends and groups."), "#5562EA", false, false},
};

bool availableHere(const App &a)
{
    return a.arm || QSysInfo::currentCpuArchitecture() == QLatin1String("x86_64");
}

QString queuePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
           + QStringLiteral("/conjunction/pending-apps.json");
}

} // namespace

AppCatalog::AppCatalog(QObject *parent)
    : QObject(parent)
{
    for (const auto &a : kApps) {
        if (a.suggested && availableHere(a)) m_selected << QLatin1String(a.id);
    }
}

void AppCatalog::probeInstalled()
{
    auto *p = new QProcess(this);
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) p->deleteLater();
    });
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        const auto lines = QString::fromUtf8(p->readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &l : lines) {
            m_installed << l.trimmed();
            m_selected.removeAll(l.trimmed());
        }
        Q_EMIT changed();
    });
    p->start(QStringLiteral("flatpak"), {QStringLiteral("list"), QStringLiteral("--app"),
                                         QStringLiteral("--columns=application")});
}

QVariantList AppCatalog::apps() const
{
    QVariantList out;
    for (const auto &a : kApps) {
        if (!availableHere(a)) continue;
        const QString id = QLatin1String(a.id);
        out << QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), QString::fromLatin1(a.name)},
            {QStringLiteral("description"), tr(a.description)},
            {QStringLiteral("color"), QString::fromLatin1(a.color)},
            {QStringLiteral("installed"), m_installed.contains(id)},
            {QStringLiteral("selected"), m_selected.contains(id)},
        };
    }
    return out;
}

void AppCatalog::toggle(const QString &id)
{
    if (!isKnown(id) || m_installed.contains(id)) return;
    if (!m_selected.removeOne(id)) m_selected << id;
    Q_EMIT changed();
}

void AppCatalog::clearSelection()
{
    m_selected.clear();
    Q_EMIT changed();
}

void AppCatalog::commit(bool startNow)
{
    if (queueSelected() && startNow && !readQueue().isEmpty()) startWorker();
}

bool AppCatalog::queueSelected()
{
    QStringList queue = readQueue();
    for (const QString &id : std::as_const(m_selected)) {
        if (!queue.contains(id)) queue << id;
    }
    return queue.isEmpty() || writeQueue(queue);
}

void AppCatalog::startWorker()
{
    QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--install-apps")});
}

QString AppCatalog::nameOf(const QString &id)
{
    for (const auto &a : kApps) {
        if (id == QLatin1String(a.id)) return QString::fromLatin1(a.name);
    }
    return id;
}

bool AppCatalog::isKnown(const QString &id)
{
    for (const auto &a : kApps) {
        if (id == QLatin1String(a.id)) return availableHere(a);
    }
    return false;
}

QStringList AppCatalog::readQueue()
{
    QStringList out;
    QFile f(queuePath());
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).array();
    for (const auto &v : arr) {
        // Only ever install apps from our own list, whatever the file says.
        if (isKnown(v.toString()) && !out.contains(v.toString())) out << v.toString();
    }
    return out;
}

bool AppCatalog::writeQueue(const QStringList &ids)
{
    if (ids.isEmpty()) return !QFile::exists(queuePath()) || QFile::remove(queuePath());
    QDir().mkpath(QFileInfo(queuePath()).absolutePath());
    QSaveFile f(queuePath());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(QJsonArray::fromStringList(ids)).toJson());
    return f.commit();
}

AppInstallWorker::AppInstallWorker(QObject *parent)
    : QObject(parent)
{
}

void AppInstallWorker::start()
{
    next();
}

void AppInstallWorker::next()
{
    // Re-read every time: the wizard may add more while we run.
    const QStringList queue = AppCatalog::readQueue();
    if (queue.isEmpty()) {
        finishAll();
        return;
    }
    if (m_current != queue.first()) {
        m_current = queue.first();
        m_attempts = 0;
    }
    checkOnline();
}

void AppInstallWorker::checkOnline()
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.NetworkManager"), QStringLiteral("/org/freedesktop/NetworkManager"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    msg << QStringLiteral("org.freedesktop.NetworkManager") << QStringLiteral("State");
    msg.setAutoStartService(false);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        // If nobody can tell us, just try.
        const uint state = r.type() == QDBusMessage::ReplyMessage
            ? r.arguments().value(0).value<QDBusVariant>().variant().toUInt() : 70;
        if (state >= 70) {
            installCurrent();
            return;
        }
        if (!m_saidWaiting) {
            m_saidWaiting = true;
            notify(tr("Your apps are waiting"), tr("We'll install them as soon as this computer is connected to the internet."));
        }
        QTimer::singleShot(20000, this, &AppInstallWorker::next);
    });
}

void AppInstallWorker::installCurrent()
{
    if (!m_announced) {
        m_announced = true;
        notify(tr("Getting your apps"), tr("They're installing in the background. You can keep using your computer."));
    }
    ++m_attempts;

    auto *check = new QProcess(this);
    check->setStandardErrorFile(QProcess::nullDevice());
    check->setStandardOutputFile(QProcess::nullDevice());
    connect(check, &QProcess::errorOccurred, this, [this, check](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        check->deleteLater();
        m_attempts = 99; // flatpak itself is missing, retrying is pointless
        currentFinished(false, QString());
    });
    connect(check, &QProcess::finished, this, [this, check](int code, QProcess::ExitStatus) {
        check->deleteLater();
        if (code == 0) {
            currentFinished(true, QString());
            return;
        }
        auto *p = new QProcess(this);
        p->setStandardOutputFile(QProcess::nullDevice());
        connect(p, &QProcess::finished, this, [this, p](int rc, QProcess::ExitStatus st) {
            p->deleteLater();
            currentFinished(rc == 0 && st == QProcess::NormalExit, QString::fromUtf8(p->readAllStandardError()));
        });
        // Same place as the Software app (this user's own apps), so shared parts download once
        // and no administrator password is needed. $0 is the app source and $1 the app.
        p->start(QStringLiteral("/bin/sh"),
                 {QStringLiteral("-c"),
                  QStringLiteral("flatpak remote-add --user --if-not-exists flathub \"$0\" && "
                                 "exec flatpak install --user -y --noninteractive flathub \"$1\""),
                  QStringLiteral("/etc/flatpak/remotes.d/flathub.flatpakrepo"), m_current});
    });
    check->start(QStringLiteral("flatpak"), {QStringLiteral("info"), m_current});
}

void AppInstallWorker::currentFinished(bool ok, const QString &errorText)
{
    if (!ok) {
        if (errorText.contains(QLatin1String("space"), Qt::CaseInsensitive)) m_diskFull = true;
        else if (m_attempts < 3) {
            // Often a dropped connection; next() waits until we're back online.
            QTimer::singleShot(15000 * m_attempts, this, &AppInstallWorker::next);
            return;
        }
    }
    (ok ? m_ok : m_failed) << AppCatalog::nameOf(m_current);
    QStringList queue = AppCatalog::readQueue();
    queue.removeAll(m_current);
    if (!AppCatalog::writeQueue(queue)) {
        // Can't record progress (disk full?): stop rather than loop on the same app.
        finishAll();
        return;
    }
    m_current.clear();
    next();
}

void AppInstallWorker::finishAll()
{
    if (!m_ok.isEmpty()) {
        notify(tr("Your apps are ready"), tr("%1. You'll find them in your list of apps.").arg(m_ok.join(QStringLiteral(", "))));
    }
    if (!m_failed.isEmpty()) {
        const QString names = m_failed.join(QStringLiteral(", "));
        notify(tr("Some apps couldn't be installed"),
               m_diskFull ? tr("There isn't enough free space for: %1.").arg(names)
                          : tr("%1. Open Software to try again.").arg(names));
    }
    // Give the notification time to leave before the process ends.
    QTimer::singleShot(500, this, &AppInstallWorker::done);
}

void AppInstallWorker::notify(const QString &title, const QString &body)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    msg << tr("Software") << uint(0) << QStringLiteral("system-software-install") << title << body
        << QStringList() << QVariantMap() << -1;
    QDBusConnection::sessionBus().asyncCall(msg);
}

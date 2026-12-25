#include "file_operations.h"
#include "batch_rename.h"
#include "windows_drives.h"
#include <QLocale>
#include <QStorageInfo>
#include "file_item.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QDesktopServices>
#include <QUrl>
#include <QDebug>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QMimeDatabase>
#include <QSettings>
#include <QSet>

#ifdef HAVE_KF6_KIO
#include <KIO/CopyJob>
#include <KIO/DeleteJob>
#include <KIO/Job>
#endif

FileOperations::FileOperations(QObject *parent)
    : QObject(parent)
{
}

bool FileOperations::refuseWindowsDrives(const QStringList &paths)
{
    const QByteArray table = WindowsDrives::readMountTable();
    for (const QString &path : paths) {
        if (!WindowsDrives::protects(path, table)) continue;
        emit operationFinished(false, QStringLiteral("“%1” is on a Windows drive. Files never changes Windows drives.")
                                          .arg(QFileInfo(path).fileName()));
        return true;
    }
    return false;
}

bool FileOperations::isOnWindowsDrive(const QString &folder) const
{
    return !folder.isEmpty() && WindowsDrives::protects(QDir(folder).filePath(QStringLiteral("new item")));
}

bool FileOperations::openItem(const QString &filePath)
{
    QFileInfo info(filePath);
    if (!info.exists()) return false;

    // First try opening via conj-open which respects Conjunction app bundle and FreeDesktop mime mappings
    QString conjOpen = QStandardPaths::findExecutable("conj-open");
    if (!conjOpen.isEmpty()) {
        if (QProcess::startDetached(conjOpen, QStringList() << filePath)) {
            return true;
        }
    }

    FileItem item = FileItem::fromPath(filePath);
    if (item.isAppBundle && !item.bundleExecutable.isEmpty()) {
        return QProcess::startDetached(item.bundleExecutable, QStringList());
    }

    // Default desktop service opening
    return QDesktopServices::openUrl(QUrl::fromLocalFile(filePath));
}

QVariantList FileOperations::getOpenWithHandlers(const QString &filePath)
{
    QVariantList list;
    QFileInfo info(filePath);
    if (!info.exists()) return list;

    QMimeDatabase db;
    QMimeType mime = db.mimeTypeForFile(filePath);
    QString mimeName = mime.name();

    QSet<QString> seen;
    QStringList searchDirs = {
        QDir::homePath() + "/.local/share/applications",
        "/usr/share/applications"
    };

    for (const QString &dirPath : searchDirs) {
        QDir dir(dirPath);
        const QStringList entries = dir.entryList(QStringList() << "*.desktop", QDir::Files);
        for (const QString &entry : entries) {
            if (seen.contains(entry)) continue;
            QString fullPath = dir.filePath(entry);
            QSettings s(fullPath, QSettings::IniFormat);
            s.beginGroup("Desktop Entry");
            if (s.value("NoDisplay", false).toBool()) continue;

            QString mimes = s.value("MimeType").toString();
            if (mimes.contains(mimeName) || (mimeName.startsWith("text/") && mimes.contains("text/plain"))) {
                seen.insert(entry);
                QVariantMap item;
                item["desktopId"] = entry;
                item["name"] = s.value("Name").toString();
                item["icon"] = s.value("Icon").toString();
                list.append(item);
            }
        }
    }
    return list;
}

bool FileOperations::openWith(const QString &filePath, const QString &desktopId, bool setAsDefault)
{
    QFileInfo info(filePath);
    if (!info.exists()) return false;

    if (setAsDefault) {
        QMimeDatabase db;
        QMimeType mime = db.mimeTypeForFile(filePath);
        QString conjOpen = QStandardPaths::findExecutable("conj-open");
        if (!conjOpen.isEmpty()) {
            QProcess::startDetached(conjOpen, QStringList() << "--set-default" << mime.name() << desktopId);
        }
    }

    QString conjAppctl = QStandardPaths::findExecutable("conj-appctl");
    if (!conjAppctl.isEmpty()) {
        return QProcess::startDetached(conjAppctl, QStringList() << "launch" << desktopId << filePath);
    }

    return QProcess::startDetached("gtk-launch", QStringList() << desktopId << filePath);
}

bool FileOperations::openInTerminal(const QString &targetPath)
{
    QFileInfo info(targetPath);
    if (!info.exists()) {
        qWarning() << "[FileOperations] Target path does not exist for terminal:" << targetPath;
        return false;
    }

    QString dirPath = info.isDir() ? info.absoluteFilePath() : info.absolutePath();

    QString conjTerm = QStandardPaths::findExecutable("conjunction-terminal");
    if (conjTerm.isEmpty()) {
        conjTerm = QStringLiteral("/usr/bin/conjunction-terminal");
    }

    QStringList args;
    args << QStringLiteral("--working-directory") << dirPath;

    qInfo() << "[FileOperations] Launching terminal in directory:" << dirPath;
    return QProcess::startDetached(conjTerm, args);
}

QString FileOperations::openPackageContents(const QString &bundlePath)
{
    QFileInfo info(bundlePath);
    if (info.exists() && info.isDir()) {
        return info.absoluteFilePath();
    }
    return QString();
}

bool FileOperations::createFolder(const QString &parentPath, const QString &folderName)
{
    QDir dir(parentPath);
    if (!dir.exists() || refuseWindowsDrives({dir.filePath(QStringLiteral("untitled folder"))})) return false;

    QString name = folderName.trimmed();
    if (name.isEmpty()) name = QStringLiteral("untitled folder");

    QString finalName = name;
    int counter = 2;
    while (dir.exists(finalName)) {
        finalName = QStringLiteral("%1 %2").arg(name).arg(counter++);
    }

    bool ok = dir.mkdir(finalName);
    if (ok) {
        emit directoryChanged(parentPath);
        emit operationFinished(true, QStringLiteral("Created '%1'").arg(finalName));
    }
    return ok;
}

bool FileOperations::renameItem(const QString &oldPath, const QString &newName)
{
    QFileInfo info(oldPath);
    if (!info.exists() || refuseWindowsDrives({oldPath})) return false;

    QString trimmed = newName.trimmed();
    if (trimmed.isEmpty() || trimmed == info.fileName()) return true;

    QString newPath = info.dir().absoluteFilePath(trimmed);
    if (QFile::exists(newPath)) return false;

    bool ok = QFile::rename(oldPath, newPath);
    if (ok) {
        emit directoryChanged(info.dir().absolutePath());
        emit operationFinished(true, QStringLiteral("Renamed to '%1'").arg(trimmed));
    }
    return ok;
}

QVariantMap FileOperations::previewBatchRename(const QStringList &paths, const QVariantMap &options) const
{
    return BatchRename::plan(paths, BatchRename::Options::fromMap(options)).toMap();
}

QVariantMap FileOperations::batchRename(const QStringList &paths, const QVariantMap &options)
{
    if (refuseWindowsDrives(paths)) {
        return {{QStringLiteral("ok"), false},
                {QStringLiteral("message"), QStringLiteral("Files never changes Windows drives.")},
                {QStringLiteral("paths"), paths}};
    }
    const BatchRename::Result result = BatchRename::execute(paths, BatchRename::Options::fromMap(options));
    QSet<QString> folders;
    for (const QString &path : paths) folders.insert(QFileInfo(path).absolutePath());
    for (const QString &folder : std::as_const(folders)) emit directoryChanged(folder);
    emit operationFinished(result.ok, result.message);
    return {{QStringLiteral("ok"), result.ok},
            {QStringLiteral("message"), result.message},
            {QStringLiteral("paths"), result.paths}};
}

bool FileOperations::duplicateItem(const QString &path)
{
    QFileInfo info(path);
    if (!info.exists() || refuseWindowsDrives({info.dir().filePath(QStringLiteral("copy"))})) return false;

    QString dirPath = info.dir().absolutePath();
    QString base = info.completeBaseName();
    QString ext = info.suffix();
    if (!ext.isEmpty()) ext = "." + ext;

    QString destName = QStringLiteral("%1 copy%2").arg(base, ext);
    int counter = 2;
    while (QFile::exists(dirPath + "/" + destName)) {
        destName = QStringLiteral("%1 copy %2%3").arg(base).arg(counter++).arg(ext);
    }
    QString destPath = dirPath + "/" + destName;

    bool ok = false;
    if (info.isDir()) {
        // Recursive copy directory
        QProcess proc;
        proc.start("cp", QStringList() << "-r" << path << destPath);
        proc.waitForFinished();
        ok = (proc.exitCode() == 0);
    } else {
        ok = QFile::copy(path, destPath);
    }

    if (ok) {
        emit directoryChanged(dirPath);
        emit operationFinished(true, QStringLiteral("Duplicated '%1'").arg(info.fileName()));
    }
    return ok;
}

bool FileOperations::moveToTrash(const QStringList &paths)
{
    if (paths.isEmpty() || refuseWindowsDrives(paths)) return false;

    QString home = QDir::homePath();
    QString trashDir = home + "/.local/share/Trash";
    QString filesDir = trashDir + "/files";
    QString infoDir = trashDir + "/info";

    QDir().mkpath(filesDir);
    QDir().mkpath(infoDir);

    bool allOk = true;
    QString parentDir;

    for (const QString &path : paths) {
        QFileInfo fi(path);
        if (!fi.exists()) continue;
        if (parentDir.isEmpty()) parentDir = fi.dir().absolutePath();

        QString baseName = fi.fileName();
        QString destName = baseName;
        int counter = 1;
        while (QFile::exists(filesDir + "/" + destName)) {
            destName = QStringLiteral("%1.%2").arg(baseName).arg(counter++);
        }

        QString destFile = filesDir + "/" + destName;
        QString destInfo = infoDir + "/" + destName + ".trashinfo";

        // Write .trashinfo metadata
        QFile infoFile(destInfo);
        if (infoFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QString dateStr = QDateTime::currentDateTime().toString(Qt::ISODate);
            QString content = QStringLiteral("[Trash Info]\nPath=%1\nDeletionDate=%2\n")
                                  .arg(fi.canonicalFilePath(), dateStr);
            infoFile.write(content.toUtf8());
            infoFile.close();
        }

        bool moved = QFile::rename(path, destFile);
        if (!moved) {
            // Fallback: copy and remove
            if (fi.isDir()) {
                QProcess p;
                p.start("cp", QStringList() << "-r" << path << destFile);
                p.waitForFinished();
                if (p.exitCode() == 0) {
                    QDir(path).removeRecursively();
                    moved = true;
                }
            } else {
                if (QFile::copy(path, destFile)) {
                    QFile::remove(path);
                    moved = true;
                }
            }
        }
        if (!moved) allOk = false;
    }

    if (!parentDir.isEmpty()) {
        emit directoryChanged(parentDir);
    }
    emit operationFinished(allOk, allOk ? QStringLiteral("Moved to Trash") : QStringLiteral("Failed to trash some items"));
    return allOk;
}

bool FileOperations::emptyTrash()
{
    QString home = QDir::homePath();
    QString trashDir = home + "/.local/share/Trash";
    QString filesDir = trashDir + "/files";
    QString infoDir = trashDir + "/info";

    QDir fDir(filesDir);
    if (fDir.exists()) {
        fDir.removeRecursively();
        QDir().mkpath(filesDir);
    }

    QDir iDir(infoDir);
    if (iDir.exists()) {
        iDir.removeRecursively();
        QDir().mkpath(infoDir);
    }

    emit operationFinished(true, QStringLiteral("Trash emptied"));
    return true;
}

bool FileOperations::copyItems(const QStringList &sources, const QString &destDir)
{
    if (sources.isEmpty() || !QDir(destDir).exists()) return false;
    if (refuseWindowsDrives({QDir(destDir).filePath(QStringLiteral("copy"))})) return false;

    bool allOk = true;
    for (const QString &src : sources) {
        QFileInfo fi(src);
        if (!fi.exists()) continue;

        QString target = destDir + "/" + fi.fileName();
        if (QFile::exists(target)) {
            // Duplicate name
            QString base = fi.completeBaseName();
            QString ext = fi.suffix();
            if (!ext.isEmpty()) ext = "." + ext;
            int counter = 2;
            while (QFile::exists(destDir + "/" + QStringLiteral("%1 %2%3").arg(base).arg(counter).arg(ext))) {
                counter++;
            }
            target = destDir + "/" + QStringLiteral("%1 %2%3").arg(base).arg(counter).arg(ext);
        }

        if (fi.isDir()) {
            QProcess p;
            p.start("cp", QStringList() << "-r" << src << target);
            p.waitForFinished();
            if (p.exitCode() != 0) allOk = false;
        } else {
            if (!QFile::copy(src, target)) allOk = false;
        }
    }

    emit directoryChanged(destDir);
    emit operationFinished(allOk, allOk ? QStringLiteral("Copied items") : QStringLiteral("Failed to copy some items"));
    return allOk;
}

bool FileOperations::moveItems(const QStringList &sources, const QString &destDir)
{
    if (sources.isEmpty() || !QDir(destDir).exists()) return false;
    // Moving something away removes it from where it was, so both ends count.
    if (refuseWindowsDrives(sources + QStringList{QDir(destDir).filePath(QStringLiteral("item"))})) return false;

    bool allOk = true;
    QString sourceDir;
    for (const QString &src : sources) {
        QFileInfo fi(src);
        if (!fi.exists()) continue;
        if (sourceDir.isEmpty()) sourceDir = fi.dir().absolutePath();

        QString target = destDir + "/" + fi.fileName();
        if (!QFile::rename(src, target)) {
            allOk = false;
        }
    }

    if (!sourceDir.isEmpty()) emit directoryChanged(sourceDir);
    emit directoryChanged(destDir);
    emit operationFinished(allOk, allOk ? QStringLiteral("Moved items") : QStringLiteral("Failed to move some items"));
    return allOk;
}

void FileOperations::cleanApplicationData(const QString &appId)
{
    QString trimmed = appId.trimmed();
    if (trimmed.isEmpty() || trimmed != appId) return;
    if (appId.contains('/') || appId.contains('\\') || appId.contains("..")) return;

    static QRegularExpression safeIdRegex("^[a-zA-Z0-9_-]+(\\.[a-zA-Z0-9_-]+)+$");
    if (!safeIdRegex.match(appId).hasMatch()) return;

    QString home = QDir::homePath();
    QStringList targets = {
        home + "/.config/" + appId,
        home + "/.local/share/" + appId,
        home + "/.cache/" + appId,
        home + "/.conjunction/apps/" + appId + ".json",
        home + "/.var/app/" + appId
    };

    for (const QString &tgt : targets) {
        QFileInfo fi(tgt);
        if (fi.exists() || fi.isSymLink()) {
            if (fi.isSymLink()) {
                // If it is a symlink, delete only the link, never traverse
                QFile::remove(tgt);
            } else if (fi.isDir()) {
                QDir(tgt).removeRecursively();
            } else {
                QFile::remove(tgt);
            }
        }
    }
}

bool FileOperations::removeApplication(const QString &appPathOrId, bool removeData)
{
    QString idToUninstall = appPathOrId;
    QFileInfo info(appPathOrId);
    if (info.exists() && refuseWindowsDrives({appPathOrId})) return false;

    // If a path was passed, check if it's a .app bundle
    if (info.exists() && info.isDir()) {
        FileItem item = FileItem::fromPath(appPathOrId);
        if (item.isAppBundle && !item.bundleId.isEmpty()) {
            idToUninstall = item.bundleId;
        }
    }

    // Try conj-appctl uninstall
    QString conjAppctl = QStandardPaths::findExecutable("conj-appctl");
    bool success = false;

    if (!conjAppctl.isEmpty()) {
        QStringList args = { "uninstall", "--yes" };
        if (removeData) {
            args.append("--with-data");
        }
        args.append(idToUninstall);

        QProcess proc;
        proc.start(conjAppctl, args);
        proc.waitForFinished();
        success = (proc.exitCode() == 0);
    }

    // Fallback: if native bundle folder still exists, delete directly
    if (info.exists() && info.isDir()) {
        QDir(appPathOrId).removeRecursively();
        success = true;
    }

    if (removeData) {
        cleanApplicationData(idToUninstall);
    }

    emit operationFinished(success, success ? QStringLiteral("Application removed") : QStringLiteral("Failed to remove application"));
    return success;
}

QString FileOperations::freeSpace(const QString &path) const
{
    const QStorageInfo disk(path);
    if (!disk.isValid() || disk.bytesAvailable() < 0) return QString();
    return tr("%1 available").arg(QLocale().formattedDataSize(disk.bytesAvailable(), 0, QLocale::DataSizeSIFormat));
}

QVariantMap FileOperations::getFileInfo(const QString &filePath)
{
    QVariantMap map;
    QFileInfo info(filePath);
    if (!info.exists()) return map;

    FileItem item = FileItem::fromPath(filePath);

    map["name"] = info.fileName();
    map["path"] = info.absoluteFilePath();
    map["dir"] = info.dir().absolutePath();
    map["isDir"] = item.isDir;
    map["isAppBundle"] = item.isAppBundle;
    map["sizeFormatted"] = item.sizeFormatted;
    map["sizeBytes"] = item.sizeBytes;
    map["created"] = info.birthTime().isValid() ? info.birthTime().toString("yyyy-MM-dd HH:mm") : info.lastModified().toString("yyyy-MM-dd HH:mm");
    map["modified"] = item.modifiedFormatted;
    map["mimeType"] = item.mimeType;
    map["owner"] = info.owner();
    map["group"] = info.group();
    map["isReadable"] = info.isReadable();
    map["isWritable"] = info.isWritable();
    map["isExecutable"] = info.isExecutable();

    if (item.isAppBundle) {
        map["bundleId"] = item.bundleId;
        map["bundleName"] = item.bundleName;
        map["bundleIcon"] = item.bundleIcon;
        map["bundleExecutable"] = item.bundleExecutable;
    }

    return map;
}

bool FileOperations::ejectVolume(const QString &mountPoint)
{
    if (mountPoint.isEmpty() || mountPoint == QStringLiteral("/")) return false;
    QString conjOpen = QStandardPaths::findExecutable(QStringLiteral("conj-open"));
    int rc = 1;
    if (!conjOpen.isEmpty()) {
        rc = QProcess::execute(conjOpen, QStringList() << QStringLiteral("--eject") << mountPoint);
    } else {
        rc = QProcess::execute(QStringLiteral("umount"), QStringList() << mountPoint);
    }
    const bool ok = (rc == 0);
    emit operationFinished(ok, ok ? QStringLiteral("Volume ejected") : QStringLiteral("Failed to eject volume"));
    return ok;
}

bool FileOperations::installAppBundle(const QString &bundlePath, const QString &destApplicationsDir)
{
    QFileInfo src(bundlePath);
    if (!src.exists() || !src.isDir() || !src.fileName().endsWith(QStringLiteral(".app"))) {
        return false;
    }
    if (refuseWindowsDrives({QDir(destApplicationsDir).filePath(src.fileName())})) return false;
    QDir().mkpath(destApplicationsDir);
    const QString target = QDir(destApplicationsDir).filePath(src.fileName());
    QProcess cp;
    cp.start(QStringLiteral("cp"), QStringList() << QStringLiteral("-a") << src.absoluteFilePath() << target);
    cp.waitForFinished();
    const bool ok = (cp.exitCode() == 0);
    if (ok) {
        QString conjAppctl = QStandardPaths::findExecutable(QStringLiteral("conj-appctl"));
        if (!conjAppctl.isEmpty()) {
            QProcess::startDetached(conjAppctl, QStringList() << QStringLiteral("rescan"));
        }
        emit directoryChanged(destApplicationsDir);
    }
    emit operationFinished(ok, ok ? QStringLiteral("Application installed") : QStringLiteral("Application copy failed"));
    return ok;
}

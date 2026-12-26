#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantMap>

class FileOperations : public QObject {
    Q_OBJECT

public:
    explicit FileOperations(QObject *parent = nullptr);

    Q_INVOKABLE bool openItem(const QString &filePath);
    Q_INVOKABLE bool openWith(const QString &filePath, const QString &desktopId, bool setAsDefault = false);
    Q_INVOKABLE QVariantList getOpenWithHandlers(const QString &filePath);
    Q_INVOKABLE bool openInTerminal(const QString &targetPath);
    Q_INVOKABLE QString openPackageContents(const QString &bundlePath);
    Q_INVOKABLE bool createFolder(const QString &parentPath, const QString &folderName);
    Q_INVOKABLE bool renameItem(const QString &oldPath, const QString &newName);
    // Options are those of BatchRename::Options, by name. The preview changes nothing.
    Q_INVOKABLE QVariantMap previewBatchRename(const QStringList &paths, const QVariantMap &options) const;
    // Renames all of them or none. Returns ok, message and paths (the new ones).
    Q_INVOKABLE QVariantMap batchRename(const QStringList &paths, const QVariantMap &options);
    // Whether something can be added to this folder, as far as Windows drives go.
    Q_INVOKABLE bool isOnWindowsDrive(const QString &folder) const;
    Q_INVOKABLE bool duplicateItem(const QString &path);
    Q_INVOKABLE bool moveToTrash(const QStringList &paths);
    Q_INVOKABLE bool emptyTrash();
    Q_INVOKABLE bool copyItems(const QStringList &sources, const QString &destDir);
    Q_INVOKABLE bool moveItems(const QStringList &sources, const QString &destDir);
    Q_INVOKABLE bool removeApplication(const QString &appPathOrId, bool removeData);
    Q_INVOKABLE QVariantMap getFileInfo(const QString &filePath);
    // "412 GB available" for the disk holding path.
    Q_INVOKABLE QString freeSpace(const QString &path) const;
    Q_INVOKABLE bool ejectVolume(const QString &mountPoint);
    Q_INVOKABLE bool installAppBundle(const QString &bundlePath, const QString &destApplicationsDir);

signals:
    void operationFinished(bool success, const QString &message);
    void directoryChanged(const QString &path);

private:
    // Windows drives are never changed, however they are mounted. Call before every change.
    bool refuseWindowsDrives(const QStringList &paths);
    void cleanApplicationData(const QString &appId);
};

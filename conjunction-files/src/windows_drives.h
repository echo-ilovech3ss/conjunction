#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

// Which mounted drives belong to Windows. Only the kernel's mount table is read, never a drive.
namespace WindowsDrives {

struct Mount {
    QString device;
    QString mountPoint;
    QString fsType;
    bool readOnly = false;
};

struct Drive {
    QString name;
    QString mountPoint;
    QString device;
    bool readOnly = false;
};

// Parses /proc/mounts text. Later lines cover earlier ones at the same place.
QList<Mount> parseMounts(const QByteArray &table);
bool isWindowsMount(const Mount &mount);
QList<Drive> drives(const QByteArray &table);

// True when changing `path` (absolute, links resolved) would change a Windows drive: it is on
// one, or one is mounted somewhere inside it.
bool wouldTouch(const QByteArray &table, const QString &path);

QByteArray readMountTable();
// wouldTouch() for a path as the person sees it, which may not exist yet or lead through links.
// To ask about putting something into a folder, pass the new item's path, not the folder's.
bool protects(const QString &path, const QByteArray &table = readMountTable());

} // namespace WindowsDrives

#include "windows_drives.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>

namespace {

// DEFAULT_ROOT of scripts/dual-boot/conj_ldm_mount.py.
const QString kLdmRoot = QStringLiteral("/run/media/conjunction-ldm/");

bool isOctal(char c) { return c >= '0' && c <= '7'; }

// The kernel writes spaces, tabs, newlines and backslashes in names as \040 and so on.
QString unescape(const QByteArray &field)
{
    QByteArray out;
    out.reserve(field.size());
    for (qsizetype i = 0; i < field.size(); ++i) {
        if (field[i] == '\\' && i + 3 < field.size()
            && isOctal(field[i + 1]) && isOctal(field[i + 2]) && isOctal(field[i + 3])) {
            out.append(static_cast<char>((field[i + 1] - '0') * 64 + (field[i + 2] - '0') * 8 + (field[i + 3] - '0')));
            i += 3;
        } else {
            out.append(field[i]);
        }
    }
    return QFile::decodeName(out);
}

bool isInside(const QString &path, const QString &folder)
{
    return path == folder || folder == QLatin1String("/") || path.startsWith(folder + QLatin1Char('/'));
}

QString driveName(const WindowsDrives::Mount &mount)
{
    static const QRegularExpression serial(QStringLiteral("^[0-9A-Fa-f]{16}$"));
    const QString folder = mount.mountPoint.section(QLatin1Char('/'), -1);
    if (folder.size() == 1 && folder.at(0).isLetter()) return folder.toUpper() + QLatin1Char(':');
    // A drive without a label is mounted under its serial number, which tells nobody anything.
    if (folder.isEmpty() || serial.match(folder).hasMatch())
        return QStringLiteral("Windows (%1)").arg(mount.device.section(QLatin1Char('/'), -1));
    return folder;
}

} // namespace

namespace WindowsDrives {

QList<Mount> parseMounts(const QByteArray &table)
{
    QList<Mount> mounts;
    const QList<QByteArray> lines = table.split('\n');
    for (const QByteArray &line : lines) {
        const QList<QByteArray> fields = line.simplified().split(' ');
        if (fields.size() < 4 || !fields[1].startsWith('/')) continue;
        Mount mount;
        mount.device = unescape(fields[0]);
        mount.mountPoint = unescape(fields[1]);
        mount.fsType = QString::fromLatin1(fields[2]);
        mount.readOnly = fields[3].split(',').contains("ro");
        mounts.removeIf([&](const Mount &older) { return older.mountPoint == mount.mountPoint; });
        mounts.append(mount);
    }
    return mounts;
}

bool isWindowsMount(const Mount &mount)
{
    // ntfs-3g shows up as "fuseblk" on a real disk and "fuse.ntfs-3g" or "fuse.ntfs" elsewhere.
    return mount.fsType == QLatin1String("ntfs3") || mount.fsType == QLatin1String("ntfs")
        || mount.fsType == QLatin1String("fuseblk") || mount.fsType.startsWith(QLatin1String("fuse.ntfs"))
        || mount.mountPoint.startsWith(kLdmRoot);
}

QList<Drive> drives(const QByteArray &table)
{
    QList<Drive> found;
    for (const Mount &mount : parseMounts(table)) {
        if (isWindowsMount(mount))
            found.append({driveName(mount), mount.mountPoint, mount.device, mount.readOnly});
    }
    std::sort(found.begin(), found.end(), [](const Drive &a, const Drive &b) {
        const int order = a.name.compare(b.name, Qt::CaseInsensitive);
        return order != 0 ? order < 0 : a.mountPoint < b.mountPoint;
    });
    return found;
}

bool wouldTouch(const QByteArray &table, const QString &path)
{
    const Mount *home = nullptr;
    const QList<Mount> mounts = parseMounts(table);
    for (const Mount &mount : mounts) {
        // Moving or deleting a folder reaches everything mounted below it.
        if (isWindowsMount(mount) && isInside(mount.mountPoint, path)) return true;
        if (isInside(path, mount.mountPoint)
            && (!home || mount.mountPoint.size() > home->mountPoint.size())) home = &mount;
    }
    return home && isWindowsMount(*home);
}

QByteArray readMountTable()
{
    QFile file(QStringLiteral("/proc/self/mounts"));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool protects(const QString &path, const QByteArray &table)
{
    if (path.isEmpty()) return false;
    // An item is changed through its folder. A link is only itself, not what it points to.
    const QFileInfo item(path);
    QFileInfo folder(item.absolutePath());
    while (!folder.exists() && !folder.isRoot()) folder = QFileInfo(folder.absolutePath());
    if (wouldTouch(table, QDir(folder.canonicalFilePath()).filePath(item.fileName()))) return true;
    return !item.isSymLink() && item.exists() && wouldTouch(table, item.canonicalFilePath());
}

} // namespace WindowsDrives

#pragma once

#include <QFile>
#include <QSettings>

// Lite mode drops the see-through glass on PCs with little memory. It is automatic until the
// person chooses for themselves in Settings.
namespace LiteMode {

inline bool isLowMemoryPc()
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    // First line: "MemTotal:  3986512 kB". A 4 GB PC shows a little under 4 GiB.
    const QList<QByteArray> parts = f.readLine().simplified().split(' ');
    return parts.size() > 1 && parts.at(1).toLongLong() > 0 && parts.at(1).toLongLong() < 4300LL * 1024;
}

inline bool load(const QSettings &s)
{
    const QVariant chosen = s.value(QStringLiteral("Performance/liteMode"));
    return chosen.isValid() ? chosen.toBool() : isLowMemoryPc();
}

} // namespace LiteMode

#pragma once

#include <QList>
#include <QString>
#include <QVariantMap>
#include <functional>

// Lists what is inside an archive for Quick Look. Reads headers only: nothing is ever extracted
// or written, and every loop has a limit, because the file may be huge, broken or hostile.
namespace ArchiveInspector {

struct Limits {
    int listed = 200;                         // entries returned by name
    int scanned = 50000;                      // entries counted
    qint64 unpacked = 512LL * 1024 * 1024;    // bytes decompressed on the way through a .tar.gz
    int milliseconds = 2500;
    std::function<bool()> cancelled;          // asked regularly; true stops early
};

struct Entry {
    QString name;
    bool isDir = false;
    qint64 size = 0;
};

struct Listing {
    QString format;
    QList<Entry> entries;
    qint64 totalEntries = 0;
    qint64 totalSize = 0;    // unpacked, -1 when unknown
    bool complete = true;    // false when a limit was hit, so the totals are "at least"
    bool encrypted = false;
    QString error;

    QVariantMap toMap() const;
};

bool isArchive(const QString &fileName, const QString &mimeType);
Listing list(const QString &path, const Limits &limits = Limits());

} // namespace ArchiveInspector

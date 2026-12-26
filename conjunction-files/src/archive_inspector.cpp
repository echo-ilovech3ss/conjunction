#include "archive_inspector.h"
#include "file_item.h"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QtEndian>

#include <limits>
#include <memory>
#include <zlib.h>

namespace {

using ArchiveInspector::Entry;
using ArchiveInspector::Limits;
using ArchiveInspector::Listing;

constexpr qint64 kUnknown = -1;
constexpr qint64 kMaxSize = std::numeric_limits<qint64>::max() / 4;

template <typename T>
T le(const QByteArray &data, qsizetype offset)
{
    return offset >= 0 && offset + qsizetype(sizeof(T)) <= data.size()
        ? qFromLittleEndian<T>(data.constData() + offset) : T(0);
}

// Names come from the archive, so they may hold anything. Keep them on one readable line.
QString displayName(const QByteArray &raw)
{
    QString name = QString::fromUtf8(raw);
    if (name.contains(QChar::ReplacementCharacter)) name = QString::fromLatin1(raw);
    for (QChar &c : name) {
        const QChar::Category category = c.category();
        if (category == QChar::Other_Control || category == QChar::Other_Format
            || category == QChar::Separator_Line || category == QChar::Separator_Paragraph)
            c = QChar::ReplacementCharacter;
    }
    return name.left(1024);
}

class Budget {
public:
    explicit Budget(const Limits &limits) : m_limits(limits) { m_clock.start(); }
    bool spent() const
    {
        return m_clock.elapsed() > m_limits.milliseconds || (m_limits.cancelled && m_limits.cancelled());
    }
    int left() const { return qMax(0, m_limits.milliseconds - static_cast<int>(m_clock.elapsed())); }

private:
    const Limits &m_limits;
    QElapsedTimer m_clock;
};

void add(Listing &listing, const Limits &limits, const Entry &entry)
{
    ++listing.totalEntries;
    if (!entry.isDir && entry.size > 0) listing.totalSize = qMin(kMaxSize, listing.totalSize + qMin(kMaxSize, entry.size));
    if (listing.entries.size() < limits.listed) listing.entries.append(entry);
}

// ---------------------------------------------------------------------------------------- ZIP

// Everything needed is in the table at the end of the file; the packed data is never read.
void listZip(QFile &file, const Limits &limits, const Budget &budget, Listing &out)
{
    out.format = QStringLiteral("ZIP Archive");
    const qint64 fileSize = file.size();
    const qint64 tailStart = qMax<qint64>(0, fileSize - (22 + 0xFFFF));
    file.seek(tailStart);
    const QByteArray tail = file.read(fileSize - tailStart);

    qsizetype end = -1;
    for (qsizetype i = tail.size() - 22; i >= 0; --i) {
        if (le<quint32>(tail, i) == 0x06054b50 && i + 22 + le<quint16>(tail, i + 20) <= tail.size()) {
            end = i;
            break;
        }
    }
    if (end < 0) {
        out.error = QStringLiteral("This ZIP archive is damaged or incomplete.");
        return;
    }

    quint64 claimed = le<quint16>(tail, end + 10);
    quint64 tableSize = le<quint32>(tail, end + 12);
    quint64 tableStart = le<quint32>(tail, end + 16);
    quint64 tableEnd = quint64(tailStart + end);
    if (claimed == 0xFFFF || tableSize == 0xFFFFFFFF || tableStart == 0xFFFFFFFF) {
        // ZIP64 keeps the real numbers in a second record, found through a locator just before this one.
        file.seek(qMax<qint64>(0, tailStart + end - 20));
        const QByteArray locator = file.read(20);
        const quint64 recordStart = le<quint64>(locator, 8);
        if (le<quint32>(locator, 0) == 0x07064b50 && recordStart < quint64(fileSize) && file.seek(qint64(recordStart))) {
            const QByteArray record = file.read(56);
            if (le<quint32>(record, 0) == 0x06064b50) {
                claimed = le<quint64>(record, 32);
                tableSize = le<quint64>(record, 40);
                tableStart = le<quint64>(record, 48);
                tableEnd = recordStart;
            }
        }
    }
    if (tableSize > quint64(fileSize) || tableSize > tableEnd) {
        out.error = QStringLiteral("This ZIP archive is damaged or incomplete.");
        return;
    }
    // Self-extracting archives have a program in front, which shifts every stored position.
    if (tableStart + tableSize != tableEnd) tableStart = tableEnd - tableSize;

    file.seek(qint64(tableStart));
    quint64 consumed = 0;
    while (consumed + 46 <= tableSize) {
        if (out.totalEntries >= limits.scanned || (out.totalEntries % 256 == 0 && budget.spent())) {
            out.complete = false;
            break;
        }
        const QByteArray header = file.read(46);
        if (header.size() < 46 || le<quint32>(header, 0) != 0x02014b50) break;
        const int nameLength = le<quint16>(header, 28);
        const int extraLength = le<quint16>(header, 30);
        const int commentLength = le<quint16>(header, 32);
        const QByteArray name = file.read(nameLength);
        const QByteArray extra = file.read(extraLength);
        if (name.size() < nameLength || extra.size() < extraLength || !file.seek(file.pos() + commentLength)) break;
        consumed += quint64(46 + nameLength + extraLength + commentLength);

        quint64 size = le<quint32>(header, 24);
        if (size == 0xFFFFFFFF) {
            for (qsizetype i = 0; i + 4 <= extra.size(); i += 4 + le<quint16>(extra, i + 2)) {
                if (le<quint16>(extra, i) != 0x0001) continue;
                if (le<quint16>(extra, i + 2) >= 8) size = le<quint64>(extra, i + 4);
                break;
            }
        }
        Entry entry;
        entry.name = displayName(name);
        entry.isDir = name.endsWith('/') || name.endsWith('\\');
        entry.size = qint64(qMin<quint64>(size, quint64(kMaxSize)));
        out.encrypted = out.encrypted || (le<quint16>(header, 8) & 1);
        add(out, limits, entry);
    }
    // The end record knows the real count even when not every entry was read.
    if (!out.complete && claimed > quint64(out.totalEntries) && claimed <= tableSize / 46) {
        out.totalEntries = qint64(claimed);
    } else if (out.complete && quint64(out.totalEntries) < claimed) {
        out.complete = false;
        if (out.entries.isEmpty()) out.error = QStringLiteral("This ZIP archive is damaged or incomplete.");
    }
}

// ---------------------------------------------------------------------------------------- TAR

class Source {
public:
    virtual ~Source() = default;
    virtual qint64 read(char *data, qint64 size) = 0;
    virtual bool skip(qint64 size) = 0;
    virtual bool overLimit() const { return false; }
};

class PlainSource : public Source {
public:
    explicit PlainSource(QFile &file) : m_file(file) { m_file.seek(0); }
    qint64 read(char *data, qint64 size) override { return m_file.read(data, size); }
    bool skip(qint64 size) override
    {
        return size <= m_file.size() - m_file.pos() && m_file.seek(m_file.pos() + size);
    }

private:
    QFile &m_file;
};

class GzipSource : public Source {
public:
    GzipSource(const QString &path, const Limits &limits, const Budget &budget)
        : m_file(gzopen(QFile::encodeName(path).constData(), "rbe")), m_limits(limits), m_budget(budget)
    {
        if (m_file) gzbuffer(m_file, 128 * 1024);
    }
    ~GzipSource() override { if (m_file) gzclose(m_file); }
    Q_DISABLE_COPY(GzipSource)

    qint64 read(char *data, qint64 size) override
    {
        if (!m_file || m_over) return -1;
        const int got = gzread(m_file, data, unsigned(size));
        if (got > 0) m_unpacked += got;
        return got;
    }
    // Packed data has no shortcuts: what is skipped still has to be unpacked, so it counts.
    bool skip(qint64 size) override
    {
        char buffer[64 * 1024];
        while (size > 0) {
            if (m_unpacked > m_limits.unpacked || m_budget.spent()) {
                m_over = true;
                return false;
            }
            const qint64 got = read(buffer, qMin<qint64>(size, sizeof buffer));
            if (got <= 0) return false;
            size -= got;
        }
        return true;
    }
    bool overLimit() const override { return m_over; }

private:
    gzFile m_file;
    const Limits &m_limits;
    const Budget &m_budget;
    qint64 m_unpacked = 0;
    bool m_over = false;
};

QByteArray field(const QByteArray &block, qsizetype offset, qsizetype length)
{
    const QByteArray raw = block.mid(offset, length);
    const qsizetype end = raw.indexOf('\0');
    return end < 0 ? raw : raw.left(end);
}

// Octal text, or a big-endian number when the first byte has its top bit set. -1 if neither.
qint64 tarNumber(const QByteArray &block, qsizetype offset, qsizetype length)
{
    const quint8 first = quint8(block[offset]);
    if (first & 0x80) {
        if (first != 0x80) return kUnknown; // negative, or far beyond any real size
        quint64 value = 0;
        for (qsizetype i = 1; i < length; ++i) {
            if (value >> 54) return kUnknown;
            value = (value << 8) | quint8(block[offset + i]);
        }
        return qint64(value) <= kMaxSize ? qint64(value) : kUnknown;
    }
    const QByteArray text = field(block, offset, length).trimmed();
    if (text.isEmpty()) return 0;
    bool ok = false;
    const qint64 value = text.toLongLong(&ok, 8);
    return ok && value >= 0 && value <= kMaxSize ? value : kUnknown;
}

bool tarChecksumMatches(const QByteArray &block)
{
    qint64 sum = 0;
    for (qsizetype i = 0; i < 512; ++i) sum += (i >= 148 && i < 156) ? ' ' : quint8(block[i]);
    return tarNumber(block, 148, 8) == sum;
}

// "25 path=some/long/name\n" records; only the two that matter here are kept.
void readPax(const QByteArray &data, QByteArray &path, qint64 &size)
{
    for (qsizetype at = 0; at < data.size();) {
        const qsizetype space = data.indexOf(' ', at);
        if (space < 0) return;
        bool ok = false;
        const qsizetype length = data.mid(at, space - at).toInt(&ok);
        if (!ok || length <= space - at + 1 || length > data.size() - at) return;
        const QByteArray record = data.mid(space + 1, length - (space - at) - 2);
        const qsizetype equals = record.indexOf('=');
        if (record.left(equals) == "path") path = record.mid(equals + 1);
        if (record.left(equals) == "size") {
            const qint64 value = record.mid(equals + 1).toLongLong(&ok);
            if (ok && value >= 0 && value <= kMaxSize) size = value;
        }
        at += length;
    }
}

void listTar(Source &source, const Limits &limits, const Budget &budget, Listing &out)
{
    QByteArray longName;
    qint64 paxSize = kUnknown;
    int headers = 0;
    const auto damaged = [&] {
        out.complete = false;
        if (out.totalEntries == 0 && !source.overLimit())
            out.error = QStringLiteral("This archive is damaged, or isn’t a TAR archive.");
    };

    while (true) {
        // Counts every header, so a chain of extension headers can't go on forever either.
        if (headers++ >= limits.scanned || budget.spent()) {
            out.complete = false;
            return;
        }
        QByteArray block(512, '\0');
        const qint64 got = source.read(block.data(), 512);
        if (got == 0 && out.totalEntries > 0) return; // some writers leave out the closing blocks
        if (got != 512) return damaged();
        if (block.count('\0') == 512) return;
        if (!tarChecksumMatches(block)) return damaged();

        qint64 size = tarNumber(block, 124, 12);
        const char type = block[156];
        if (type == 'L' || type == 'K' || type == 'x' || type == 'g') {
            if (size < 0 || size > 1024 * 1024) return damaged();
            QByteArray data(size, '\0');
            if (source.read(data.data(), size) != size || !source.skip((512 - size % 512) % 512)) return damaged();
            if (type == 'L') longName = field(data, 0, size);
            if (type == 'x') readPax(data, longName, paxSize);
            continue;
        }

        QByteArray name = longName;
        if (name.isEmpty()) {
            name = field(block, 0, 100);
            const QByteArray prefix = field(block, 345, 155);
            if (block.mid(257, 6) == QByteArray("ustar\0", 6) && !prefix.isEmpty()) name = prefix + '/' + name;
        }
        if (paxSize >= 0) size = paxSize;
        longName.clear();
        paxSize = kUnknown;
        if (size < 0) return damaged();
        if (type >= '1' && type <= '6') size = 0; // links, devices and folders have no data

        Entry entry;
        entry.name = displayName(name);
        entry.isDir = type == '5' || name.endsWith('/');
        entry.size = size;
        add(out, limits, entry);
        if (!source.skip(size + (512 - size % 512) % 512)) return damaged();
    }
}

// --------------------------------------------------------------------------------------- .cdmg

// Runs a listing tool and hands over its output line by line until a limit is reached.
bool readLines(const QString &program, const QStringList &arguments, const Budget &budget,
               const std::function<bool(const QByteArray &)> &onLine)
{
    QProcess process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    process.setProcessEnvironment(environment);
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(program, arguments, QIODevice::ReadOnly);
    process.setReadChannel(QProcess::StandardOutput);

    bool finished = process.waitForStarted(qMax(1, budget.left()));
    while (finished) {
        while (finished && process.canReadLine()) finished = onLine(process.readLine().chopped(1));
        if (!finished || process.state() == QProcess::NotRunning) break;
        if (budget.spent() || process.bytesAvailable() > 1024 * 1024) finished = false;
        else process.waitForReadyRead(qBound(1, budget.left(), 100));
    }
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(500);
        return false;
    }
    return finished && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

void listDiskImage(QFile &file, const QString &path, const Limits &limits, const Budget &budget, Listing &out)
{
    out.format = QStringLiteral("Conjunction Disk Image");
    file.seek(0);
    const QByteArray head = file.read(1024 + 128);
    const bool squashfs = head.startsWith("hsqs");
    const bool erofs = le<quint32>(head, 1024) == 0xE0F5E1E2;
    if (!squashfs && !erofs) {
        out.error = QStringLiteral("This isn’t a disk image Conjunction can read.");
        return;
    }
    // Both headers count everything inside, including the top folder itself.
    const quint64 counted = squashfs ? le<quint32>(head, 4) : le<quint64>(head, 1024 + 16);
    const qint64 inside = qint64(qMin<quint64>(counted, quint64(kMaxSize)));

    const QString tool = QStandardPaths::findExecutable(squashfs ? QStringLiteral("unsquashfs") : QStringLiteral("dump.erofs"));
    if (!tool.isEmpty() && squashfs) {
        // drwxr-xr-x 0/0                66 2026-12-21 13:29 squashfs-root/Some App.app
        out.complete = readLines(tool, {QStringLiteral("-lln"), path}, budget, [&](const QByteArray &line) {
            const qsizetype root = line.indexOf(" squashfs-root/");
            if (root < 0) return true;
            const QList<QByteArray> columns = line.left(root).simplified().split(' ');
            if (columns.size() < 5) return true;
            QByteArray name = line.mid(root + 15);
            Entry entry;
            entry.isDir = line.startsWith('d');
            if (line.startsWith('l')) name = name.left(qMax<qsizetype>(0, name.indexOf(" -> ")));
            entry.name = displayName(name);
            if (line.startsWith('-')) entry.size = qBound<qint64>(0, columns.at(2).toLongLong(), kMaxSize);
            add(out, limits, entry);
            return out.totalEntries < limits.scanned;
        });
        if (!out.complete) out.totalEntries = qMax(out.totalEntries, inside - 1);
    } else if (!tool.isEmpty()) {
        // "       NID TYPE  FILENAME", then one line for each item in the top folder. Type 2 is a folder.
        bool names = false;
        readLines(tool, {QStringLiteral("--ls"), QStringLiteral("--path=/"), path}, budget, [&](const QByteArray &line) {
            const QList<QByteArray> columns = line.simplified().split(' ');
            if (!names) {
                names = columns.size() == 3 && columns.at(0) == "NID";
                return true;
            }
            if (columns.size() < 3) return true;
            const qsizetype start = line.indexOf(columns.at(1), line.indexOf(columns.at(0)) + columns.at(0).size())
                + columns.at(1).size();
            const QByteArray name = line.mid(start).trimmed();
            if (name == "." || name == "..") return true;
            Entry entry;
            entry.name = displayName(name);
            entry.isDir = columns.at(1) == "2";
            entry.size = kUnknown;
            out.entries.append(entry);
            return out.entries.size() < limits.listed;
        });
        out.totalEntries = qMax<qint64>(out.entries.size(), inside - 1);
        out.totalSize = kUnknown;
    } else {
        out.totalEntries = qMax<qint64>(0, inside - 1);
        out.totalSize = kUnknown;
    }
    if (out.entries.isEmpty()) {
        out.totalSize = kUnknown;
        out.error = QStringLiteral("The contents can’t be listed. Open the disk image to see them.");
    }
}

} // namespace

namespace ArchiveInspector {

QVariantMap Listing::toMap() const
{
    QVariantList list;
    list.reserve(entries.size());
    for (const Entry &entry : entries) {
        const bool sized = !entry.isDir && entry.size >= 0;
        list.append(QVariantMap{{QStringLiteral("name"), entry.name},
                                {QStringLiteral("isDir"), entry.isDir},
                                {QStringLiteral("size"), sized ? FileItem::formatSize(entry.size, false) : QString()}});
    }
    QString summary;
    if (totalEntries > 0 || error.isEmpty()) {
        const QString more = complete ? QString() : QStringLiteral("+");
        summary = totalEntries == 1 && complete ? QStringLiteral("1 item")
                                                : QStringLiteral("%L1%2 items").arg(totalEntries).arg(more);
        if (totalSize >= 0) summary += QStringLiteral(" · %1%2 unpacked").arg(FileItem::formatSize(totalSize, false), more);
        if (encrypted) summary += QStringLiteral(" · Password protected");
    }
    return {{QStringLiteral("format"), format},
            {QStringLiteral("entries"), list},
            {QStringLiteral("totalEntries"), totalEntries},
            {QStringLiteral("totalSize"), totalSize},
            {QStringLiteral("complete"), complete},
            {QStringLiteral("encrypted"), encrypted},
            {QStringLiteral("summary"), summary},
            {QStringLiteral("error"), error}};
}

bool isArchive(const QString &fileName, const QString &mimeType)
{
    for (const char *extension : {".zip", ".tar", ".tar.gz", ".tgz", ".cdmg"}) {
        if (fileName.endsWith(QLatin1String(extension), Qt::CaseInsensitive)) return true;
    }
    return mimeType == QLatin1String("application/zip") || mimeType == QLatin1String("application/x-tar")
        || mimeType == QLatin1String("application/x-compressed-tar")
        || mimeType == QLatin1String("application/x-conjunction-disk-image");
}

Listing list(const QString &path, const Limits &limits)
{
    Listing out;
    out.format = QStringLiteral("Archive");
    const QFileInfo info(path);
    QFile file(info.absoluteFilePath());
    if (!info.isFile() || !file.open(QIODevice::ReadOnly)) {
        out.error = QStringLiteral("This file can’t be opened.");
        return out;
    }
    const Budget budget(limits);
    const QByteArray magic = file.peek(4);
    if (path.endsWith(QLatin1String(".cdmg"), Qt::CaseInsensitive) || magic == "hsqs") {
        listDiskImage(file, info.absoluteFilePath(), limits, budget, out);
    } else if (magic.startsWith("PK") || path.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive)) {
        listZip(file, limits, budget, out);
    } else if (magic.startsWith("\x1f\x8b")) {
        out.format = QStringLiteral("Compressed TAR Archive");
        GzipSource source(info.absoluteFilePath(), limits, budget);
        listTar(source, limits, budget, out);
    } else {
        out.format = QStringLiteral("TAR Archive");
        PlainSource source(file);
        listTar(source, limits, budget, out);
    }
    return out;
}

} // namespace ArchiveInspector

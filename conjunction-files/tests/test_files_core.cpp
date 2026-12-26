// Everything behind the window: tabs, selection, Windows drives, batch rename and the readers
// Quick Look uses. Runs in a private home folder.
#include <QBuffer>
#include <QGuiApplication>
#include <QImage>
#include <QImageWriter>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include <unistd.h>
#include <zlib.h>

#include "archive_inspector.h"
#include "batch_rename.h"
#include "column_model.h"
#include "file_operations.h"
#include "files_model.h"
#include "image_metadata.h"
#include "quicklook_service.h"
#include "sidebar_model.h"
#include "tabs_model.h"
#include "windows_drives.h"

using namespace BatchRename;

namespace {

void put(const QString &path, const QByteArray &data = "x")
{
    QFile f(path);
    QVERIFY2(f.open(QIODevice::WriteOnly), qPrintable(path));
    f.write(data);
}

QByteArray get(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
}

QStringList names(const QString &folder)
{
    return QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
}

template <typename T>
QByteArray num(T value)
{
    QByteArray out(sizeof(T), '\0');
    qToLittleEndian(value, out.data());
    return out;
}

struct ZipItem { QByteArray name; quint32 size; quint16 flags = 0; QByteArray extra = {}; };

// Only what a reader of the table of contents looks at.
QByteArray zip(const QList<ZipItem> &items, const QByteArray &before = "PK\3\4 packed data", const QByteArray &comment = {})
{
    QByteArray table;
    for (const ZipItem &i : items) {
        table += num<quint32>(0x02014b50) + num<quint16>(20) + num<quint16>(20) + num<quint16>(i.flags) + num<quint16>(8)
            + num<quint32>(0) + num<quint32>(0) + num<quint32>(5) + num<quint32>(i.size)
            + num<quint16>(i.name.size()) + num<quint16>(i.extra.size()) + num<quint16>(0) + QByteArray(12, '\0')
            + i.name + i.extra;
    }
    return before + table + num<quint32>(0x06054b50) + QByteArray(4, '\0') + num<quint16>(items.size())
        + num<quint16>(items.size()) + num<quint32>(table.size()) + num<quint32>(before.size())
        + num<quint16>(comment.size()) + comment;
}

QByteArray tarHeader(const QByteArray &name, qint64 size, char type = '0', const QByteArray &prefix = {})
{
    QByteArray h(512, '\0');
    h.replace(0, name.size(), name);
    h.replace(100, 7, "0000644");
    h.replace(124, 11, QByteArray::number(size, 8).rightJustified(11, '0'));
    h[156] = type;
    h.replace(257, 8, QByteArray("ustar\00000", 8));
    h.replace(345, prefix.size(), prefix);
    h.replace(148, 8, QByteArray(8, ' '));
    qint64 sum = 0;
    for (char c : std::as_const(h)) sum += quint8(c);
    h.replace(148, 8, QByteArray::number(sum, 8).rightJustified(6, '0') + QByteArray("\0 ", 2));
    return h;
}

QByteArray tarItem(const QByteArray &name, const QByteArray &data, char type = '0', const QByteArray &prefix = {})
{
    return tarHeader(name, data.size(), type, prefix) + data + QByteArray((512 - data.size() % 512) % 512, '\0');
}

QByteArray gzip(const QByteArray &data)
{
    z_stream s{};
    deflateInit2(&s, 9, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    QByteArray out(deflateBound(&s, data.size()), '\0');
    s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.data()));
    s.avail_in = data.size();
    s.next_out = reinterpret_cast<Bytef *>(out.data());
    s.avail_out = out.size();
    deflate(&s, Z_FINISH);
    out.truncate(s.total_out);
    deflateEnd(&s);
    return out;
}

QStringList entryNames(const ArchiveInspector::Listing &listing)
{
    QStringList out;
    for (const auto &e : listing.entries) out << e.name + (e.isDir ? "|dir" : "|" + QString::number(e.size));
    return out;
}

const QByteArray kMounts =
    "sysfs /sys sysfs rw,nosuid 0 0\n"
    "/dev/nvme0n1p5 / btrfs rw,relatime 0 0\n"
    "/dev/nvme0n1p3 /run/media/way/Windows\\040System fuseblk ro,nosuid,nodev,relatime,user_id=0 0 0\n"
    "/dev/sdb1 /mnt/c ntfs3 ro,uid=1000 0 0\n"
    "/dev/mapper/ldm_vol_PC-Dg0_Volume1 /run/media/conjunction-ldm/Drive\\040B fuseblk ro,relatime 0 0\n"
    "/dev/mapper/ldm_vol_PC-Dg0_Volume2 /run/media/conjunction-ldm/G\\303\\266mes ntfs3 rw,relatime 0 0\n"
    "/dev/sdc2 /run/media/way/01D9ABCDEF123456 fuseblk ro 0 0\n"
    "/dev/sdd1 /run/media/way/STICK vfat rw,errors=remount-ro 0 0\n"
    "/dev/sde1 /srv/ntfs3 ext4 ro 0 0\n"
    "overlay /run/media/way/Windows\\040System/inner tmpfs rw 0 0\n"
    "broken line\n";

} // namespace

class FilesCoreTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_next = 0;

    QString folder(const QStringList &files = {})
    {
        const QString path = m_dir.filePath(QString::number(m_next++));
        QDir().mkpath(path);
        for (const QString &f : files) put(path + "/" + f, f.toUtf8());
        return path;
    }
    static QStringList full(const QString &dir, const QStringList &files)
    {
        QStringList out;
        for (const QString &f : files) out << dir + "/" + f;
        return out;
    }

private slots:
    // ------------------------------------------------------------------ history and tabs

    void historyWorksLikeABrowser()
    {
        NavigationHistory h;
        QVERIFY(!h.canGoBack() && !h.canGoForward() && !h.back() && !h.forward());
        QVERIFY(h.visit("/a"));
        QVERIFY(!h.visit("/a"));
        QVERIFY(h.visit("/b") && h.visit("/c"));
        QVERIFY(h.back() && h.back() && !h.back());
        QCOMPARE(h.current(), QString("/a"));
        QVERIFY(h.forward());
        QVERIFY(h.visit("/d")); // drops /c
        QVERIFY(!h.canGoForward());
        QCOMPARE(h.entries, (QStringList{"/a", "/b", "/d"}));
        for (int i = 0; i < 500; ++i) h.visit(QString::number(i));
        QCOMPARE(h.entries.size(), NavigationHistory::kMaxEntries);
        QCOMPARE(h.current(), QString("499"));
    }

    void everyTabKeepsItsOwnFolderHistoryAndSearch()
    {
        const QString root = folder({"one.txt", "two.txt"});
        QDir(root).mkpath("A/B");
        FilesModel files;
        ColumnBrowserModel columns;
        files.setPath(root);
        TabsModel tabs(&files, &columns);
        QSignalSpy counted(&tabs, &TabsModel::countChanged);
        QCOMPARE(tabs.count(), 1);

        files.setPath(root + "/A");
        files.setPath(root + "/A/B");
        QCOMPARE(tabs.openTab(root), 1);
        QCOMPARE(counted.size(), 1);
        QCOMPARE(tabs.currentIndex(), 1);
        QCOMPARE(files.currentPath(), root);
        QVERIFY(!files.canGoBack() && !files.canGoForward()); // nothing leaks in from the first tab
        files.setSearchFilter("two");
        QCOMPARE(files.count(), 1);

        tabs.activatePrevious();
        QCOMPARE(files.currentPath(), root + "/A/B");
        QCOMPARE(files.searchFilter(), QString());
        files.goBack();
        QCOMPARE(files.currentPath(), root + "/A");
        QVERIFY(files.canGoBack() && files.canGoForward());

        tabs.activateNext();
        QCOMPARE(files.currentPath(), root);
        QCOMPARE(files.searchFilter(), QString("two"));
        QCOMPARE(files.count(), 1);
        QVERIFY(!files.canGoBack());

        tabs.activateNext(); // wraps around
        QCOMPARE(tabs.currentIndex(), 0);
        QCOMPARE(files.currentPath(), root + "/A");
        QVERIFY(files.canGoForward());
        QCOMPARE(tabs.data(tabs.index(0), TabsModel::TitleRole).toString(), QString("A"));
        QCOMPARE(tabs.data(tabs.index(1), TabsModel::PathRole).toString(), root);
        QCOMPARE(columns.columnPaths(), QStringList{root + "/A"});
    }

    void columnsComeBackWithTheirTab()
    {
        const QString root = folder();
        QDir(root).mkpath("A/B");
        FilesModel files;
        ColumnBrowserModel columns;
        files.setPath(root);
        TabsModel tabs(&files, &columns);
        columns.resetToPath(root);
        columns.selectItem(0, root + "/A", true, false);
        columns.selectItem(1, root + "/A/B", true, false);
        tabs.openTab();
        QCOMPARE(columns.columnPaths(), QStringList{QDir::homePath()});
        QDir(root + "/A").rmdir("B");
        tabs.activatePrevious();
        QCOMPARE(columns.columnPaths(), (QStringList{root, root + "/A"}));
    }

    void closingTabsShowsTheNeighbour()
    {
        const QString root = folder();
        for (const char *n : {"0", "1", "2", "3"}) QDir(root).mkdir(n);
        FilesModel files;
        ColumnBrowserModel columns;
        files.setPath(root + "/0");
        TabsModel tabs(&files, &columns);
        for (const char *n : {"/1", "/2", "/3"}) QVERIFY(tabs.openTab(root + n, false) > 0);
        QCOMPARE(tabs.currentIndex(), 0); // opened in the background
        QCOMPARE(files.currentPath(), root + "/0");

        tabs.activate(2);
        QVERIFY(tabs.closeTab(0)); // before the current one: nothing visible changes
        QCOMPARE(tabs.currentIndex(), 1);
        QCOMPARE(files.currentPath(), root + "/2");
        QVERIFY(tabs.closeTab(1)); // the current one: its right neighbour
        QCOMPARE(files.currentPath(), root + "/3");
        QVERIFY(tabs.closeTab(1)); // the last one: its left neighbour
        QCOMPARE(tabs.currentIndex(), 0);
        QCOMPARE(files.currentPath(), root + "/1");
        QVERIFY(!tabs.closeTab(0) && !tabs.closeTab(-1) && !tabs.closeTab(7));
        QCOMPARE(tabs.count(), 1);
        QCOMPARE(tabs.openTab(root + "/missing"), -1);
        QCOMPARE(tabs.count(), 1);
    }

    void aTabWhoseFolderWentAwayShowsTheNearestParent()
    {
        const QString root = folder();
        QDir(root).mkpath("drive/deep");
        FilesModel files;
        ColumnBrowserModel columns;
        files.setPath(root + "/drive/deep");
        TabsModel tabs(&files, &columns);
        tabs.openTab(root);
        QVERIFY(QDir(root + "/drive").removeRecursively());
        tabs.activate(0);
        QCOMPARE(files.currentPath(), root);
        QCOMPARE(columns.columnPaths(), QStringList{root});
    }

    // ------------------------------------------------------------------ selection

    void selectionFollowsClicksAndNeverPointsAtTheWrongFile()
    {
        const QString root = folder({"a", "b", "c", "d", "e"});
        FilesModel files;
        files.setPath(root);
        files.click(1);
        QCOMPARE(files.selectedPaths(), full(root, {"b"}));
        files.click(3, Qt::ShiftModifier);
        QCOMPARE(files.selectedPaths(), full(root, {"b", "c", "d"}));
        files.click(0, Qt::ShiftModifier); // still from b
        QCOMPARE(files.selectedPaths(), full(root, {"a", "b"}));
        files.click(4, Qt::ControlModifier);
        files.click(0, Qt::ControlModifier);
        QCOMPARE(files.selectedPaths(), full(root, {"b", "e"}));
        QCOMPARE(files.selectedCount(), 2);
        QVERIFY(files.data(files.index(4), FilesModel::SelectedRole).toBool());

        QFile::remove(root + "/b"); // rows shift; the selection must not
        files.refresh();
        QCOMPARE(files.selectedPaths(), full(root, {"e"}));
        QCOMPARE(files.currentItem().value("name").toString(), QString("e"));

        files.selectAll();
        QCOMPARE(files.selectedCount(), 4);
        files.setSearchFilter("c"); // hidden files are no longer selected
        QCOMPARE(files.selectedPaths(), full(root, {"c"}));
        files.setSearchFilter("");
        QCOMPARE(files.selectedPaths(), full(root, {"c"}));
        files.clearSelection();
        QVERIFY(files.selectedPaths().isEmpty() && files.currentItem().isEmpty());
        files.click(99);
        QCOMPARE(files.selectedCount(), 0);
        files.click(0);
        files.setPath(QDir::homePath());
        QCOMPARE(files.selectedCount(), 0);
    }

    // ------------------------------------------------------------------ Windows drives

    void findsWindowsDrivesInTheMountTable()
    {
        QStringList seen;
        for (const auto &d : WindowsDrives::drives(kMounts))
            seen << d.name + "|" + d.mountPoint + (d.readOnly ? "|ro" : "|rw");
        QCOMPARE(seen, (QStringList{
            "C:|/mnt/c|ro",
            "Drive B|/run/media/conjunction-ldm/Drive B|ro",
            QStringLiteral("Gömes|/run/media/conjunction-ldm/Gömes|rw"),
            "Windows (sdc2)|/run/media/way/01D9ABCDEF123456|ro",
            "Windows System|/run/media/way/Windows System|ro"}));
        QVERIFY(WindowsDrives::drives("").isEmpty());
        QVERIFY(WindowsDrives::drives("garbage\n\\\\\\ \\0 \\04\n").isEmpty());
    }

    void readOnlyMeansTheOptionAndTheNewestMountWins()
    {
        // "errors=remount-ro" and "norecover" contain "ro" but don't mean it.
        const QByteArray table = "/dev/a /d ntfs3 ro 0 0\n/dev/a /d ntfs3 rw,errors=remount-ro,norecover 0 0\n";
        const auto drives = WindowsDrives::drives(table);
        QCOMPARE(drives.size(), 1);
        QVERIFY(!drives.first().readOnly);
        // Something else mounted on top hides the Windows drive.
        QVERIFY(WindowsDrives::drives(table + "tmpfs /d tmpfs rw 0 0\n").isEmpty());
    }

    void knowsWhatWouldTouchAWindowsDrive_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<bool>("touches");
        QTest::newRow("file on it") << "/mnt/c/Users/me/a.txt" << true;
        QTest::newRow("the drive itself") << "/mnt/c" << true;
        QTest::newRow("writable is protected too") << QStringLiteral("/run/media/conjunction-ldm/Gömes/x") << true;
        QTest::newRow("a folder it is mounted in") << "/run/media/conjunction-ldm" << true;
        QTest::newRow("similar name") << "/mnt/cd/file" << false;
        QTest::newRow("another disk mounted inside it") << "/run/media/way/Windows System/inner/file" << false;
        QTest::newRow("home") << "/home/way/file" << false;
        QTest::newRow("usb stick") << "/run/media/way/STICK/file" << false;
        QTest::newRow("read-only Linux disk") << "/srv/ntfs3/file" << false;
    }
    void knowsWhatWouldTouchAWindowsDrive()
    {
        QFETCH(QString, path);
        QTEST(WindowsDrives::wouldTouch(kMounts, path), "touches");
    }

    void followsLinksToWindowsDrives()
    {
        const QString root = folder({"plain"});
        QDir(root).mkpath("win/Users");
        put(root + "/win/Users/a");
        const QString real = QFileInfo(root).canonicalFilePath();
        const QByteArray table = "/dev/x / ext4 rw 0 0\n/dev/y " + QFile::encodeName(real) + "/win ntfs3 rw 0 0\n";
        QVERIFY(QFile::link(real + "/win/Users", root + "/link"));
        QVERIFY(WindowsDrives::protects(root + "/link/a", table));
        QVERIFY(WindowsDrives::protects(root + "/link/not yet/there", table));
        QVERIFY(WindowsDrives::protects(root + "/win", table));
        QVERIFY(WindowsDrives::protects(root, table));              // moving it would move the drive
        QVERIFY(!WindowsDrives::protects(root + "/new", table));    // adding next to it is fine
        QVERIFY(!WindowsDrives::protects(root + "/link", table));   // the link itself is ours
        QVERIFY(!WindowsDrives::protects(root + "/plain", table));
        QVERIFY(!WindowsDrives::protects("", table));
    }

    void sidebarListsThemUnderTheirOwnHeading()
    {
        const QString table = m_dir.filePath("mounts");
        put(table, kMounts);
        SidebarModel sidebar(nullptr, table);
        QStringList drives;
        bool started = false;
        for (int i = 0; i < sidebar.count(); ++i) {
            const QVariantMap item = sidebar.get(i);
            const bool windows = item.value("section") == "Windows Drives";
            QVERIFY(windows || !started); // one block, at the end
            started = started || windows;
            if (!windows) {
                QVERIFY(!item.value("isReadOnly").toBool());
                continue;
            }
            QVERIFY(!item.value("isMount").toBool()); // no Eject button on them
            drives << item.value("name").toString() + (item.value("isReadOnly").toBool() ? " ro" : " rw");
        }
        QCOMPARE(drives.size(), 5);
        QCOMPARE(drives.mid(0, 3), (QStringList{"C: ro", "Drive B ro", QStringLiteral("Gömes rw")}));

        put(table, "/dev/sdb1 /mnt/c ntfs3 rw 0 0\n"); // remounted: the badge must go
        sidebar.refresh();
        const QVariantMap last = sidebar.get(sidebar.count() - 1);
        QCOMPARE(last.value("name").toString(), QString("C:"));
        QVERIFY(!last.value("isReadOnly").toBool());
    }

    // ------------------------------------------------------------------ batch rename

    void newNames_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("isDir");
        QTest::addColumn<QVariantMap>("options");
        QTest::addColumn<QString>("expected");
        const auto replace = [](QString f, QString r, bool ext = false) {
            return QVariantMap{{"mode", "replace"}, {"find", f}, {"replaceWith", r}, {"includeExtension", ext}};
        };
        const auto around = [](QString p, QString s) { return QVariantMap{{"mode", "add"}, {"prefix", p}, {"suffix", s}}; };
        const auto format = [](QString b, int start, int digits) {
            return QVariantMap{{"mode", "format"}, {"baseName", b}, {"start", start}, {"digits", digits}};
        };
        QTest::newRow("replace every match") << "a-b-c.txt" << false << replace("-", "_") << "a_b_c.txt";
        QTest::newRow("remove text") << "IMG_1.jpg" << false << replace("IMG_", "") << "1.jpg";
        QTest::newRow("extension left alone") << "jpg.jpg" << false << replace("jpg", "png") << "png.jpg";
        QTest::newRow("extension on request") << "a.jpeg" << false << replace("jpeg", "jpg", true) << "a.jpg";
        QTest::newRow("find is plain text") << "a.b.txt" << false << replace(".", "$1\\1") << "a$1\\1b.txt";
        QTest::newRow("case matters") << "IMG.jpg" << false << replace("img", "x") << "IMG.jpg";
        QTest::newRow("empty find") << "a.txt" << false << replace("", "x") << "a.txt";
        QTest::newRow("never only an extension") << "IMG.jpg" << false << replace("IMG", "") << "";
        QTest::newRow("prefix and suffix") << "photo.jpg" << false << around("old ", " (1)") << "old photo (1).jpg";
        QTest::newRow("double extension") << "backup.tar.gz" << false << around("", "-2") << "backup-2.tar.gz";
        QTest::newRow("dot file") << ".bashrc" << false << around("", "-old") << ".bashrc-old";
        QTest::newRow("folder with a dot") << "v1.2" << true << around("", " new") << "v1.2 new";
        QTest::newRow("app") << "Calc.app" << true << around("", " 2") << "Calc 2.app";
        QTest::newRow("trailing dot") << "note." << false << around("", "x") << "note.x";
        QTest::newRow("number") << "x.png" << false << format("Trip ", 7, 1) << "Trip 7.png";
        QTest::newRow("padded number") << "x.png" << false << format("Trip-", 7, 3) << "Trip-007.png";
        QTest::newRow("single name") << "x.png" << false << QVariantMap{{"mode", "name"}, {"name", "y.jpg"}} << "y.jpg";
    }
    void newNames()
    {
        QFETCH(QString, name);
        QFETCH(bool, isDir);
        QFETCH(QVariantMap, options);
        QTEST(transform(name, isDir, Options::fromMap(options), 0, 1), "expected");
    }

    void numbersGetAsManyDigitsAsTheListNeeds()
    {
        Options o = Options::fromMap({{"mode", "format"}, {"baseName", "n"}, {"start", 8}, {"digits", 1}});
        QCOMPARE(transform("a.x", false, o, 0, 3), QString("n08.x"));
        QCOMPARE(transform("a.x", false, o, 2, 3), QString("n10.x"));
        o = Options::fromMap({{"mode", "format"}, {"start", -5}, {"digits", 400}});
        QCOMPARE(o.start, 0);
        QCOMPARE(o.digits, 9);
    }

    void refusesBadNames_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("fine");
        QTest::newRow("normal") << "a b.txt" << true;
        QTest::newRow("unicode") << QStringLiteral("Übung – 日本.txt") << true;
        QTest::newRow("empty") << "" << false;
        QTest::newRow("spaces") << "   " << false;
        QTest::newRow("slash") << "a/b" << false;
        QTest::newRow("absolute") << "/etc/passwd" << false;
        QTest::newRow("dot") << "." << false;
        QTest::newRow("parent") << ".." << false;
        QTest::newRow("parent inside") << "x..y" << false;
        QTest::newRow("newline") << "a\nb" << false;
        QTest::newRow("nul") << QString("a%1b").arg(QChar(0)) << false;
        QTest::newRow("255 bytes") << QString(255, 'a') << true;
        QTest::newRow("256 bytes") << QString(256, 'a') << false;
        QTest::newRow("too many bytes") << QString(128, QChar(0xfc)) << false;
    }
    void refusesBadNames()
    {
        QFETCH(QString, name);
        QTEST(nameProblem(name).isEmpty(), "fine");
    }

    void planFindsEveryCollision()
    {
        const QString d = folder({"a1.txt", "a2.txt", "b1.txt", "keep.txt"});
        // a1 and b1 would both become "1.txt".
        Options o = Options::fromMap({{"mode", "replace"}, {"find", "a"}, {"replaceWith", "b"}});
        Plan p = plan(full(d, {"a1.txt", "a2.txt"}), o);
        QVERIFY(!p.ok());
        QCOMPARE(p.changed, 2);
        QCOMPARE(p.problems, 1); // b1.txt is on disk, b2.txt is free
        QVERIFY(!p.rows[0].problem.isEmpty() && p.rows[1].problem.isEmpty());

        o = Options::fromMap({{"mode", "name"}, {"name", "same.txt"}});
        p = plan(full(d, {"a1.txt", "a2.txt"}), o);
        QCOMPARE(p.problems, 2); // both sides of a duplicate are marked

        // An item that keeps its name still blocks it for the others.
        QFile::remove(d + "/b1.txt");
        put(d + "/b2.txt");
        p = plan(full(d, {"a2.txt", "b2.txt"}), Options::fromMap({{"mode", "replace"}, {"find", "a"}, {"replaceWith", "b"}}));
        QCOMPARE(p.changed, 1);
        QCOMPARE(p.problems, 1);

        // A link that points nowhere is still something that would be overwritten.
        QVERIFY(QFile::link("/nowhere/at/all", d + "/free.txt"));
        p = plan(full(d, {"keep.txt"}), Options::fromMap({{"mode", "name"}, {"name", "free.txt"}}));
        QCOMPARE(p.problems, 1);
        p = plan(full(d, {"gone.txt"}), Options::fromMap({{"mode", "add"}, {"prefix", "x"}}));
        QCOMPARE(p.problems, 1);
        p = plan(full(d, {"keep.txt"}), Options::fromMap({{"mode", "replace"}, {"find", "zzz"}, {"replaceWith", "y"}}));
        QVERIFY(!p.ok() && p.problems == 0); // nothing to do is not an error, but not a rename either
        for (const char *evil : {"../", "/tmp/", "x/"}) {
            p = plan(full(d, {"keep.txt"}), Options::fromMap({{"mode", "add"}, {"prefix", evil}}));
            QCOMPARE(p.problems, 1);
        }
    }

    void renamesFilesFoldersAndLinksWithTheirContents()
    {
        const QString d = folder({"b.txt", "a.txt"});
        QDir(d).mkpath("c.d/inside");
        QVERIFY(QFile::link("a.txt", d + "/link"));
        const Result r = execute(full(d, {"b.txt", "a.txt", "c.d", "link"}),
                                 Options::fromMap({{"mode", "format"}, {"baseName", "n"}, {"start", 1}, {"digits", 2}}));
        QVERIFY2(r.ok, qPrintable(r.message));
        QCOMPARE(r.renamed, 4);
        QCOMPARE(names(d), (QStringList{"n01.txt", "n02.txt", "n03", "n04"}));
        QCOMPARE(get(d + "/n01.txt"), QByteArray("b.txt")); // in the order given, not by name
        QVERIFY(QFileInfo(d + "/n03/inside").isDir());
        QCOMPARE(QFile::symLinkTarget(d + "/n04"), d + "/a.txt"); // the link moved, not its target
        QCOMPARE(r.paths, full(d, {"n01.txt", "n02.txt", "n03", "n04"}));
    }

    void refusedPlansChangeNothing()
    {
        const QString d = folder({"a.txt", "b.txt", "xb.txt"});
        const Result r = execute(full(d, {"a.txt", "b.txt"}), Options::fromMap({{"mode", "add"}, {"prefix", "x"}}));
        QVERIFY(!r.ok && r.renamed == 0 && !r.message.isEmpty());
        QCOMPARE(names(d), (QStringList{"a.txt", "b.txt", "xb.txt"}));
        QCOMPARE(get(d + "/xb.txt"), QByteArray("xb.txt"));
        QVERIFY(!execute({}, Options()).ok);
    }

    void aFailureHalfwayIsUndone()
    {
        const QString d = folder({"a.txt"});
        const QString locked = folder({"b.txt"});
        // The second folder can't be written to, so the second rename fails after the first worked.
        QVERIFY(QFile::setPermissions(m_dir.path(), QFile::Permissions(0x7755)));
        const Options o = Options::fromMap({{"mode", "add"}, {"prefix", "x"}});
        const auto run = [&] { return execute({d + "/a.txt", locked + "/b.txt"}, o); };
        QFile::setPermissions(locked, QFile::ReadOwner | QFile::ExeOwner);
        Result r;
        if (::geteuid() == 0) {
            QVERIFY(::chown(QFile::encodeName(d).constData(), 65534, 65534) == 0);
            QVERIFY(::chown(QFile::encodeName(locked).constData(), 65534, 65534) == 0);
            QVERIFY(::seteuid(65534) == 0);
            r = run();
            QVERIFY(::seteuid(0) == 0);
        } else {
            r = run();
        }
        QFile::setPermissions(locked, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QVERIFY(!r.ok);
        QVERIFY2(r.message.contains("Nothing was changed"), qPrintable(r.message));
        QCOMPARE(names(d), QStringList{"a.txt"});
        QCOMPARE(names(locked), QStringList{"b.txt"});
        QCOMPARE(r.paths, (QStringList{d + "/a.txt", locked + "/b.txt"}));
    }

    void fileOperationsPreviewWithoutTouchingAnything()
    {
        const QString d = folder({"a.txt", "b.txt"});
        FileOperations ops;
        QSignalSpy finished(&ops, &FileOperations::operationFinished);
        QSignalSpy changed(&ops, &FileOperations::directoryChanged);
        const QVariantMap options{{"mode", "add"}, {"suffix", "!"}};
        const QVariantMap preview = ops.previewBatchRename(full(d, {"a.txt", "b.txt"}), options);
        QVERIFY(preview.value("ok").toBool());
        QCOMPARE(preview.value("rows").toList().at(1).toMap().value("newName").toString(), QString("b!.txt"));
        QCOMPARE(names(d), (QStringList{"a.txt", "b.txt"}));
        QVERIFY(finished.isEmpty() && changed.isEmpty());

        QVERIFY(ops.batchRename(full(d, {"a.txt", "b.txt"}), options).value("ok").toBool());
        QCOMPARE(names(d), (QStringList{"a!.txt", "b!.txt"}));
        QCOMPARE(changed.size(), 1);
    }

    // ------------------------------------------------------------------ archives

    void listsZipFiles()
    {
        const QString d = folder();
        const QByteArray big = num<quint16>(9) + num<quint16>(2) + "xx" // some other extra field first
            + num<quint16>(1) + num<quint16>(8) + num<quint64>(5000000000ULL);
        put(d + "/a.zip", zip({{"docs/", 0}, {"docs/\xc3\xbc.txt", 10, 0x800}, {"caf\xe9", 5}, {"huge", 0xFFFFFFFF, 1, big}}, "PK\3\4data", "a comment"));
        const auto l = ArchiveInspector::list(d + "/a.zip");
        QCOMPARE(l.error, QString());
        QCOMPARE(entryNames(l), (QStringList{"docs/|dir", QStringLiteral("docs/ü.txt|10"), QStringLiteral("café|5"), "huge|5000000000"}));
        QCOMPARE(l.totalEntries, 4);
        QCOMPARE(l.totalSize, 5000000015LL);
        QVERIFY(l.complete && l.encrypted);
        QVERIFY(l.toMap().value("summary").toString().contains("Password protected"));

        put(d + "/sfx.zip", "MZ a program " + zip({{"in.txt", 3}})); // stored positions are off
        QCOMPARE(entryNames(ArchiveInspector::list(d + "/sfx.zip")), QStringList{"in.txt|3"});
        put(d + "/empty.zip", zip({}, ""));
        QCOMPARE(ArchiveInspector::list(d + "/empty.zip").error, QString());
    }

    void listsZip64()
    {
        const QString d = folder();
        QByteArray file = zip({{"a", 1}, {"b", 2}}, "");
        const qsizetype end = file.size() - 22;
        const quint64 tableSize = end;
        file.truncate(end);
        file += num<quint32>(0x06064b50) + num<quint64>(44) + QByteArray(12, '\0') + num<quint64>(2) + num<quint64>(2)
            + num<quint64>(tableSize) + num<quint64>(0);
        file += num<quint32>(0x07064b50) + num<quint32>(0) + num<quint64>(end) + num<quint32>(1);
        file += num<quint32>(0x06054b50) + QByteArray(4, '\0') + QByteArray(12, '\xff') + num<quint16>(0);
        put(d + "/64.zip", file);
        const auto l = ArchiveInspector::list(d + "/64.zip");
        QCOMPARE(entryNames(l), (QStringList{"a|1", "b|2"}));
        QVERIFY(l.complete);
    }

    void listsTarFiles()
    {
        const QString d = folder();
        const QByteArray longName = QByteArray(150, 'n') + ".txt";
        const QByteArray record = " path=pax/\xc3\xa9.txt\n";
        const QByteArray tar = tarItem("dir/", "", '5') + tarItem("dir/a.txt", QByteArray(700, 'a'))
            + tarItem("link", "", '2') + tarItem("b", "1", '0', "some/prefix")
            + tarItem("././@LongLink", longName + '\0', 'L') + tarItem("short", "22")
            + tarItem("PaxHeader", QByteArray::number(record.size() + 2) + record, 'x') + tarItem("ascii", "333");
        const QStringList expected{"dir/|dir", "dir/a.txt|700", "link|0", "some/prefix/b|1", QString::fromLatin1(longName) + "|2",
                                   QStringLiteral("pax/é.txt|3")};
        put(d + "/a.tar", tar + QByteArray(1024, '\0'));
        put(d + "/a.tar.gz", gzip(tar + QByteArray(1024, '\0')));
        put(d + "/open.tar", tar); // no closing blocks
        for (const char *name : {"/a.tar", "/a.tar.gz", "/open.tar"}) {
            const auto l = ArchiveInspector::list(d + name);
            QCOMPARE(l.error, QString());
            QCOMPARE(entryNames(l), expected);
            QCOMPARE(l.totalSize, 706);
            QVERIFY(l.complete);
        }
    }

    void archiveLimitsHold()
    {
        const QString d = folder();
        QList<ZipItem> many;
        QByteArray tar;
        for (int i = 0; i < 300; ++i) {
            many.append({"f" + QByteArray::number(i), 1});
            tar += tarItem("f" + QByteArray::number(i), "1");
        }
        put(d + "/many.zip", zip(many));
        put(d + "/many.tar", tar);
        ArchiveInspector::Limits few;
        few.listed = 10;
        for (const char *name : {"/many.zip", "/many.tar"}) {
            auto l = ArchiveInspector::list(d + name, few);
            QCOMPARE(l.entries.size(), 10);
            QCOMPARE(l.totalEntries, 300);
            QVERIFY(l.complete);
            ArchiveInspector::Limits tiny = few;
            tiny.scanned = 50;
            l = ArchiveInspector::list(d + name, tiny);
            QVERIFY(!l.complete && l.error.isEmpty());
            QCOMPARE(l.entries.size(), 10);
            ArchiveInspector::Limits stop;
            stop.cancelled = [] { return true; };
            QVERIFY(!ArchiveInspector::list(d + name, stop).complete);
        }

        // 200 MB of zeros packs into about 200 kB. The reader must give up, not unpack all of it.
        const QByteArray bomb = tarHeader("zeros", 200LL << 20) + QByteArray(200 << 20, '\0') + tarItem("after", "1");
        put(d + "/bomb.tgz", gzip(bomb));
        ArchiveInspector::Limits small;
        small.unpacked = 4 << 20;
        const auto l = ArchiveInspector::list(d + "/bomb.tgz", small);
        QVERIFY(!l.complete);
        QCOMPARE(entryNames(l), QStringList{QStringLiteral("zeros|%1").arg(200 << 20)});
        QVERIFY(l.toMap().value("summary").toString().contains("+"));
    }

    void damagedArchivesGetAMessageAndNeverCrash()
    {
        const QString d = folder();
        QVERIFY(!ArchiveInspector::list(d + "/missing.zip").error.isEmpty());
        QVERIFY(!ArchiveInspector::list(d).error.isEmpty()); // a folder
        const QList<QPair<QString, QByteArray>> files = {
            {"good.zip", zip({{"one.txt", 5}, {"two.txt", 6, 0, QByteArray(30, 'e')}})},
            {"good.tar", tarItem("one", QByteArray(600, 'x')) + tarItem("two", "y") + QByteArray(1024, '\0')},
            {"good.tar.gz", gzip(tarItem("one", QByteArray(600, 'x')) + tarItem("two", "y") + QByteArray(1024, '\0'))},
            {"good.cdmg", "hsqs" + QByteArray(1500, '\1')},
        };
        for (const auto &file : files) {
            put(d + "/text-" + file.first, "this is just text");
            put(d + "/none-" + file.first, "");
            QVERIFY(!ArchiveInspector::list(d + "/text-" + file.first).error.isEmpty());
            QVERIFY(!ArchiveInspector::list(d + "/none-" + file.first).error.isEmpty());
        }
        QRandomGenerator random(42);
        for (int i = 0; i < 3; ++i) {
            for (int round = 0; round < 400; ++round) {
                QByteArray broken = files[i].second;
                if (round % 4 == 0) broken.truncate(random.bounded(broken.size()));
                for (int n = random.bounded(1, 12); n > 0 && !broken.isEmpty(); --n)
                    broken[random.bounded(broken.size())] = char(random.bounded(256));
                const QString path = d + "/fuzz-" + files[i].first;
                put(path, broken);
                const auto l = ArchiveInspector::list(path);
                QVERIFY(l.totalEntries >= 0 && l.totalSize >= 0 && l.entries.size() <= 200);
            }
        }
    }

    void entryNamesAreMadeHarmless()
    {
        const QString d = folder();
        put(d + "/a.zip", zip({{"a\nb\x1b[31m\t", 1}, {"\xe2\x80\xaegpj.exe", 1}}));
        for (const auto &e : ArchiveInspector::list(d + "/a.zip").entries) {
            for (const QChar c : e.name) QVERIFY(c.isPrint());
        }
    }

    void listsDiskImagesWithoutMountingThem()
    {
        const QString d = folder();
        QDir(d).mkpath("src/My App.app/Contents");
        put(d + "/src/My App.app/Contents/Info.toml", QByteArray(100, 'i'));
        QVERIFY(QFile::link("/Applications", d + "/src/Applications"));
        int tried = 0;
        if (!QStandardPaths::findExecutable("mksquashfs").isEmpty() && !QStandardPaths::findExecutable("unsquashfs").isEmpty()) {
            ++tried;
            QCOMPARE(QProcess::execute("mksquashfs", {d + "/src", d + "/s.cdmg", "-quiet", "-no-progress", "-comp", "zstd"}), 0);
            const auto l = ArchiveInspector::list(d + "/s.cdmg");
            QCOMPARE(l.error, QString());
            QCOMPARE(entryNames(l), (QStringList{"Applications|0", "My App.app|dir", "My App.app/Contents|dir", "My App.app/Contents/Info.toml|100"}));
            QCOMPARE(l.totalSize, 100);
            QVERIFY(l.complete);
        }
        if (!QStandardPaths::findExecutable("mkfs.erofs").isEmpty() && !QStandardPaths::findExecutable("dump.erofs").isEmpty()) {
            ++tried;
            QCOMPARE(QProcess::execute("mkfs.erofs", {"--quiet", d + "/e.cdmg", d + "/src"}), 0);
            const auto l = ArchiveInspector::list(d + "/e.cdmg");
            QCOMPARE(l.error, QString());
            QStringList top = entryNames(l);
            top.sort();
            QCOMPARE(top, (QStringList{"Applications|-1", "My App.app|dir"}));
            QCOMPARE(l.totalEntries, 4);
        }
        QCOMPARE(names(d + "/src"), (QStringList{"Applications", "My App.app"}));
        QVERIFY(!QFileInfo::exists("squashfs-root"));
        if (!tried) QSKIP("squashfs-tools and erofs-utils are not installed");
    }

    // ------------------------------------------------------------------ pictures

    static QByteArray jpeg(int width, int height, const QByteArray &exif)
    {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        QImage image(width, height, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QImageWriter(&buffer, "jpeg").write(image);
        if (exif.isEmpty()) return data;
        const QByteArray body = QByteArray("Exif\0\0", 6) + exif;
        QByteArray length(2, '\0');
        qToBigEndian<quint16>(body.size() + 2, length.data());
        return data.left(2) + "\xff\xe1" + length + body + data.mid(2);
    }

    static QByteArray exifData()
    {
        const auto tag = [](quint16 id, quint16 type, quint32 count, quint32 value) {
            return num(id) + num(type) + num(count) + num(value);
        };
        // Offsets: main folder at 8 (5 tags), photo folder at 74 (4 tags), values from 128.
        const QByteArray main = num<quint16>(5) + tag(0x010f, 2, 6, 128) + tag(0x0110, 2, 13, 134)
            + tag(0x0112, 3, 1, 6) + tag(0x8769, 4, 1, 74) + tag(0x8825, 4, 1, 4000) + num<quint32>(0);
        const QByteArray photo = num<quint16>(4) + tag(0x829a, 5, 1, 168) + tag(0x829d, 5, 1, 176)
            + tag(0x8827, 3, 1, 400) + tag(0x9003, 2, 20, 148) + num<quint32>(0);
        return "II" + num<quint16>(42) + num<quint32>(8) + main + photo
            + QByteArray("Canon\0", 6) + QByteArray("Canon EOS R5\0\0", 14) + QByteArray("2025:05:12 09:30:00\0", 20)
            + num<quint32>(1) + num<quint32>(250) + num<quint32>(28) + num<quint32>(10);
    }

    void readsPictureFacts()
    {
        const QString d = folder();
        QCOMPARE(exifData().size(), 184);
        put(d + "/photo.jpg", jpeg(1600, 900, exifData()));
        const QVariantMap m = ImageMetadata::read(d + "/photo.jpg");
        QCOMPARE(m.value("dimensions").toString(), QStringLiteral("900 × 1600")); // as shown, turned upright
        QCOMPARE(m.value("format").toString(), QString("JPEG"));
        QVERIFY(m.value("details").toString().contains("MP"));
        QCOMPARE(m.value("camera").toString(), QString("Canon EOS R5"));
        QVERIFY2(m.value("taken").toString().contains("2025"), qPrintable(m.value("taken").toString()));
        QCOMPARE(m.value("exposure").toString(), QStringLiteral("ƒ/2.8 · 1/250 s · ISO 400"));
        QCOMPARE(m.value("hasLocation").toBool(), true); // that there is one, never where

        put(d + "/plain.jpg", jpeg(20, 10, {}));
        QCOMPARE(ImageMetadata::read(d + "/plain.jpg").keys(), (QStringList{"details", "dimensions", "format"}));
        QImage(5, 6, QImage::Format_ARGB32).save(d + "/wrong-name.jpg", "png");
        QCOMPARE(ImageMetadata::read(d + "/wrong-name.jpg").value("details").toString(), QStringLiteral("5 × 6 · PNG"));
        put(d + "/broken.png", "not a picture");
        QVERIFY(ImageMetadata::read(d + "/broken.png").isEmpty());
        QVERIFY(ImageMetadata::read(d + "/missing.png").isEmpty());
    }

    void brokenExifNeverCrashes()
    {
        const QByteArray good = jpeg(8, 8, exifData()).left(400);
        QVERIFY(!ImageMetadata::readExif(good).isEmpty());
        QRandomGenerator random(7);
        for (int round = 0; round < 20000; ++round) {
            QByteArray broken = good;
            for (int n = random.bounded(1, 8); n > 0; --n) broken[random.bounded(12, 210)] = char(random.bounded(256));
            if (round % 5 == 0) broken.truncate(random.bounded(broken.size()));
            ImageMetadata::readExif(broken);
        }
    }

    // ------------------------------------------------------------------ the service

    void quickLookReadsInTheBackground()
    {
        const QString d = folder();
        put(d + "/a # 100%.zip", zip({{"in.txt", 3}}));
        put(d + "/p.jpg", jpeg(30, 20, {}));
        QuickLookService service;
        QSignalSpy ready(&service, &QuickLookService::detailsReady);

        const QVariantMap facts = service.inspect(d + "/a # 100%.zip");
        QCOMPARE(facts.value("previewType").toString(), QString("archive"));
        QVERIFY(facts.value("loading").toBool());
        QVERIFY(facts.value("fileUrl").toString().endsWith("/a%20%23%20100%25.zip"));

        service.requestDetails(d + "/a # 100%.zip");
        QVERIFY(ready.isEmpty()); // nothing was read before this returned
        service.requestDetails(d + "/p.jpg");
        QVERIFY(ready.wait(5000));
        QTest::qWait(50);
        QCOMPARE(ready.size(), 1); // the first answer was no longer wanted
        QCOMPARE(ready.first().at(0).toString(), d + "/p.jpg");
        QCOMPARE(ready.first().at(1).toMap().value("image").toMap().value("dimensions").toString(), QStringLiteral("30 × 20"));

        ready.clear();
        service.requestDetails(d + "/a # 100%.zip");
        QVERIFY(ready.wait(5000));
        QCOMPARE(ready.first().at(1).toMap().value("archive").toMap().value("totalEntries").toInt(), 1);
        ready.clear();
        service.requestDetails(d + "/p.jpg");
        service.cancelDetails();
        QTest::qWait(200);
        QVERIFY(ready.isEmpty());
        QVERIFY(!service.inspect(d).contains("loading"));
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("HOME", home.path().toUtf8());
    qunsetenv("XDG_CONFIG_HOME");
    qunsetenv("XDG_DATA_HOME");
    QGuiApplication app(argc, argv);
    FilesCoreTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_files_core.moc"

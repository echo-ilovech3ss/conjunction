// The real FilesWindow.qml with the real models, driven by keys and clicks.
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "column_model.h"
#include "file_operations.h"
#include "files_model.h"
#include "files_theme.h"
#include "quicklook_service.h"
#include "sidebar_model.h"
#include "tabs_model.h"

class NoIcons : public QQuickImageProvider {
public:
    NoIcons() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &, QSize *, const QSize &) override
    {
        QImage image(16, 16, QImage::Format_ARGB32);
        image.fill(Qt::gray);
        return image;
    }
};

class FilesWindowTest : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<QObject> m_owner;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    FilesModel *m_files = nullptr;
    TabsModel *m_tabs = nullptr;
    QQuickWindow *m_window = nullptr;

    QString path(const QString &name) const { return m_dir->filePath(name); }
    QStringList names() const { return QDir(m_dir->path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase); }

    template <typename Match>
    static QQuickItem *findItem(QQuickItem *root, const Match &match)
    {
        if (!root || !root->isVisible()) return nullptr;
        if (match(root)) return root;
        for (QQuickItem *child : root->childItems()) {
            if (QQuickItem *hit = findItem(child, match)) return hit;
        }
        return nullptr;
    }
    QQuickItem *text(const QString &wanted, QQuickItem *in = nullptr) const
    {
        return findItem(in ? in : m_window->contentItem(), [&](QQuickItem *i) {
            return QByteArray(i->metaObject()->className()).startsWith("QQuickText") && i->property("text").toString() == wanted;
        });
    }
    QQuickItem *ofType(const QByteArray &type) const
    {
        return findItem(m_window->contentItem(), [&](QQuickItem *i) { return QByteArray(i->metaObject()->className()).startsWith(type); });
    }
    QPoint middle(QQuickItem *item) const { return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint(); }
    void click(const QString &label, Qt::KeyboardModifiers modifiers = {}, Qt::MouseButton button = Qt::LeftButton)
    {
        QQuickItem *item = text(label);
        QVERIFY2(item, qPrintable("no visible text: " + label));
        QTest::mouseClick(m_window, button, modifiers, middle(item));
    }
    void type(const QString &string)
    {
        for (const QChar c : string) QTest::keyClick(m_window, c.toLatin1());
    }
    QObject *byId(const char *id) const { return qmlContext(m_window)->objectForName(QString::fromLatin1(id)); }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        for (const char *name : {"a.txt", "b.txt", "c.txt"}) {
            QFile f(path(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(name);
        }
        QDir(m_dir->path()).mkdir("Folder");

        m_owner = std::make_unique<QObject>();
        QObject *o = m_owner.get();
        m_files = new FilesModel(o);
        m_files->setPath(m_dir->path());
        auto *columns = new ColumnBrowserModel(o);
        columns->resetToPath(m_dir->path());
        m_tabs = new TabsModel(m_files, columns, o);
        auto *ops = new FileOperations(o);
        connect(ops, &FileOperations::directoryChanged, m_files, &FilesModel::refresh);

        m_engine = std::make_unique<QQmlApplicationEngine>();
        qmlRegisterType<FilesModel>("Conjunction.Files", 1, 0, "FilesModel");
        m_engine->addImageProvider(QStringLiteral("icon"), new NoIcons);
        m_engine->addImportPath(QStringLiteral(DESIGN_DIR));
        const QVariantMap context{
            {"FilesTheme", QVariant::fromValue<QObject *>(new FilesThemeBridge(o))},
            {"FilesModel", QVariant::fromValue<QObject *>(m_files)},
            {"SidebarModel", QVariant::fromValue<QObject *>(new SidebarModel(o))},
            {"ColumnModel", QVariant::fromValue<QObject *>(columns)},
            {"TabsModel", QVariant::fromValue<QObject *>(m_tabs)},
            {"FileOps", QVariant::fromValue<QObject *>(ops)},
            {"QuickLook", QVariant::fromValue<QObject *>(new QuickLookService(o))},
            {"initialViewMode", "list"}, {"isDarkTheme", true}, {"cliQuickLookTarget", ""}, {"cliGetInfoTarget", ""}};
        for (auto it = context.begin(); it != context.end(); ++it) m_engine->rootContext()->setContextProperty(it.key(), it.value());
        m_engine->load(QUrl::fromLocalFile(QStringLiteral(QML_DIR "/FilesWindow.qml")));
        QVERIFY(!m_engine->rootObjects().isEmpty());
        m_window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().first());
        m_window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_window));
        QTRY_VERIFY(text("a.txt"));
    }

    void cleanup()
    {
        m_engine.reset();
        m_owner.reset();
    }

    void tabBarIsOnlyThereWithTwoTabs()
    {
        QQuickItem *bar = qobject_cast<QQuickItem *>(byId("tabBar"));
        QQuickItem *content = qobject_cast<QQuickItem *>(byId("content"));
        QVERIFY(bar && content);
        const qreal top = content->y();
        QVERIFY(!bar->isVisible());
        QCOMPARE(bar->height(), 0);
        QTest::keyClick(m_window, Qt::Key_T, Qt::ControlModifier);
        QCOMPARE(m_tabs->count(), 2);
        QVERIFY(bar->isVisible());
        QTRY_VERIFY(content->y() >= top + 30);
        QCOMPARE(m_files->currentPath(), QDir::homePath());
        QTest::keyClick(m_window, Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(m_tabs->count(), 1);
        QVERIFY(!bar->isVisible() && m_window->isVisible());
        QTRY_COMPARE(content->y(), top);
        QCOMPARE(m_files->currentPath(), m_dir->path());
        QTest::keyClick(m_window, Qt::Key_W, Qt::ControlModifier); // the last tab takes the window with it
        QTRY_VERIFY(!m_window->isVisible());
    }

    void keysAndClicksSwitchAndCloseTabs()
    {
        m_tabs->openTab(path("Folder"), false);
        m_tabs->openTab(QStringLiteral("/"), false);
        QCOMPARE(m_tabs->currentIndex(), 0);
        QTest::keyClick(m_window, Qt::Key_Tab, Qt::ControlModifier);
        QCOMPARE(m_files->currentPath(), path("Folder"));
        QTest::keyClick(m_window, Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier); // what Shift+Tab sends
        QCOMPARE(m_tabs->currentIndex(), 0);
        QTest::keyClick(m_window, Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(m_files->currentPath(), QStringLiteral("/"));

        QQuickItem *bar = qobject_cast<QQuickItem *>(byId("tabBar"));
        QQuickItem *folderTab = nullptr;
        QTRY_VERIFY((folderTab = text("Folder", bar)));
        QTest::mouseClick(m_window, Qt::LeftButton, {}, middle(folderTab));
        QCOMPARE(m_tabs->currentIndex(), 1);
        QTest::mouseClick(m_window, Qt::MiddleButton, {}, middle(folderTab));
        QCOMPARE(m_tabs->count(), 2);
        QCOMPARE(m_files->currentPath(), QStringLiteral("/"));

        QQuickItem *plus = findItem(bar, [](QQuickItem *i) { return i->property("tooltipText").toString() == "New Tab"; });
        QVERIFY(plus);
        QTest::qWait(50);
        QTest::mouseClick(m_window, Qt::LeftButton, {}, middle(plus));
        QCOMPARE(m_tabs->count(), 3);
    }

    void middleClickOpensAFolderInTheBackground()
    {
        click("Folder", {}, Qt::MiddleButton);
        QCOMPARE(m_tabs->count(), 2);
        QCOMPARE(m_tabs->currentIndex(), 0);
        QTest::qWait(50);
        click("a.txt", {}, Qt::MiddleButton);
        QCOMPARE(m_tabs->count(), 2);
    }

    void spaceShowsAndHidesQuickLookAfterAClick()
    {
        QQuickItem *overlay = qobject_cast<QQuickItem *>(byId("quickLookOverlay"));
        QVERIFY(overlay);
        click("a.txt");
        QTest::keyClick(m_window, Qt::Key_Space);
        QVERIFY(overlay->isVisible());
        QCOMPARE(overlay->property("targetPath").toString(), path("a.txt"));
        QTest::keyClick(m_window, Qt::Key_T, Qt::ControlModifier); // covered: the window stays as it is
        QCOMPARE(m_tabs->count(), 1);
        QTest::keyClick(m_window, Qt::Key_Space);
        QVERIFY(!overlay->isVisible());
        QTest::keyClick(m_window, Qt::Key_Space); // focus came back
        QVERIFY(overlay->isVisible());
    }

    void renamesTheSelectionFromTheKeyboard()
    {
        QObject *dialog = byId("renameDialog");
        QVERIFY(dialog);
        QTest::keyClick(m_window, Qt::Key_F2); // nothing selected
        QVERIFY(!dialog->property("visible").toBool());

        click("a.txt");
        click("c.txt", Qt::ControlModifier);
        QCOMPARE(m_files->selectedCount(), 2);
        QTest::keyClick(m_window, Qt::Key_F2);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(text("Rename 2 Items"));

        // ".txt" is an extension, so only the name in front of it is searched.
        type("a");
        QTest::keyClick(m_window, Qt::Key_Tab);
        type("b");
        QTRY_VERIFY(text("This name is already taken")); // b.txt exists: live, before anything happens
        QTest::keyClick(m_window, Qt::Key_Return);
        QVERIFY(dialog->property("visible").toBool());
        QCOMPARE(names(), (QStringList{"a.txt", "b.txt", "c.txt", "Folder"}));

        type("ee");
        QTRY_VERIFY(text("bee.txt"));
        QVERIFY(!text("This name is already taken"));
        QCOMPARE(names(), (QStringList{"a.txt", "b.txt", "c.txt", "Folder"})); // still only a preview
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(names(), (QStringList{"b.txt", "bee.txt", "c.txt", "Folder"}));
        QCOMPARE(m_files->selectedPaths(), (QStringList{path("bee.txt"), path("c.txt")})); // under the new name
    }

    void addAndFormatModesWork()
    {
        QObject *dialog = byId("renameDialog");
        click("b.txt");
        click("c.txt", Qt::ShiftModifier);
        QTest::keyClick(m_window, Qt::Key_F2);
        QTRY_VERIFY(dialog->property("opened").toBool());
        click("Add Text");
        type("x-");
        QTRY_VERIFY(text("x-b.txt"));
        click("Format");
        type("Trip ");
        QTest::keyClick(m_window, Qt::Key_Tab);
        QTest::keySequence(m_window, QKeySequence::SelectAll);
        type("007");
        QTRY_VERIFY(text("Trip 008.txt"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_COMPARE(names(), (QStringList{"a.txt", "Folder", "Trip 007.txt", "Trip 008.txt"}));
    }

    void keysInsideTheDialogNeverReachTheFiles()
    {
        QObject *dialog = byId("renameDialog");
        click("a.txt");
        QTest::keyClick(m_window, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(m_files->selectedCount(), 4);
        QTest::keyClick(m_window, Qt::Key_F2);
        QTRY_VERIFY(dialog->property("opened").toBool());
        type("one two");
        QTest::keyClick(m_window, Qt::Key_Backspace, Qt::ControlModifier); // outside, this is Move to Trash
        QTest::keyClick(m_window, Qt::Key_Delete, Qt::ControlModifier);
        QTest::keyClick(m_window, Qt::Key_W, Qt::ControlModifier);
        QTest::keyClick(m_window, Qt::Key_N, Qt::ControlModifier);
        QCOMPARE(names(), (QStringList{"a.txt", "b.txt", "c.txt", "Folder"}));
        QVERIFY(m_window->isVisible());
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(names(), (QStringList{"a.txt", "b.txt", "c.txt", "Folder"}));
        QCOMPARE(m_files->selectedCount(), 4);
    }

    void trashTakesTheWholeSelectionButNotWhileSearching()
    {
        click("a.txt");
        click("b.txt", Qt::ControlModifier);
        QQuickItem *search = findItem(m_window->contentItem(), [](QQuickItem *i) { return i->property("placeholderText").toString() == "Search"; });
        QVERIFY(search);
        search->forceActiveFocus();
        QTest::keyClick(m_window, Qt::Key_Backspace, Qt::ControlModifier);
        QCOMPARE(names().size(), 4);
        click("c.txt");
        click("a.txt", Qt::ControlModifier);
        QTest::keyClick(m_window, Qt::Key_Backspace, Qt::ControlModifier);
        QTRY_COMPARE(names(), (QStringList{"b.txt", "Folder"}));
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("HOME", home.path().toUtf8());
    qunsetenv("XDG_CONFIG_HOME");
    qunsetenv("XDG_DATA_HOME");
    QGuiApplication app(argc, argv);
    FilesWindowTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_files_window.moc"

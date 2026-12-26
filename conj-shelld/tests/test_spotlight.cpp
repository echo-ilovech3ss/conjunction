#include "shell_state.h"
#include "spotlight_engine.h"
#include "spotlight_instant.h"

#include <QClipboard>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

using Spotlight::convertUnits;
using Spotlight::worldTime;

// Runs against the real ShellState with its own home and PATH (see main) and no D-Bus
// (see CMakeLists.txt). Nothing here locks, suspends, restarts or logs out.
class SpotlightTest : public QObject {
    Q_OBJECT

    const QDateTime winter{QDate(2026, 12, 25), QTime(21, 41), QTimeZone("Asia/Kolkata")};
    const QDateTime summer{QDate(2026, 7, 10), QTime(21, 41), QTimeZone("Asia/Kolkata")};

    WindowManager windows;
    MenuRegistrar menus;
    std::unique_ptr<ShellState> shell;
    std::unique_ptr<SpotlightEngine> engine;
    QList<QStringList> launched;

    static void write(const QString &path, const QByteArray &content) {
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(content), content.size());
    }

    QVariantMap item(const QString &id) const {
        for (const QVariant &row : engine->results()) {
            if (row.toMap().value("id").toString() == id) return row.toMap();
        }
        return {};
    }
    QVariantMap search(const QString &query, const QString &id) {
        shell->setSearchQuery(query);
        return item(id);
    }
    static QString factOf(const QVariantMap &details, const QString &label) {
        for (const QVariant &f : details.value("facts").toList()) {
            if (f.toMap().value("label").toString() == label) return f.toMap().value("value").toString();
        }
        return {};
    }
    static QString factOf(const Spotlight::Answer &answer, const QString &label) {
        for (const auto &[name, value] : answer.facts) {
            if (name == label) return value;
        }
        return {};
    }
    static QStringList ids(const QVariantList &rows) {
        QStringList out;
        for (const QVariant &row : rows) out << row.toMap().value("id").toString();
        return out;
    }

private Q_SLOTS:
    void initTestCase() {
        QVERIFY(QDir::homePath() != QString::fromLocal8Bit(qgetenv("REAL_HOME")));
        const QString home = QDir::homePath();
        write(home + "/Documents/quarterly-notes.txt", "<img src=\"http://example.invalid/x.png\">\nsecond line\n");
        write(home + "/Documents/quarterly-photo.png", QByteArray("\x89PNG\r\n\x1a\n\0\0\0\0", 12));
        write(home + "/Applications/Sketchpad.app/Contents/Info.toml",
              "id = \"org.example.Sketchpad\"\nname = \"Sketchpad\"\nversion = \"3.2.1\"\n"
              "category = \"Graphics;Drawing\"\ndescription = \"Draw things\"\n");
        write(home + "/.local/share/Trash/files/old.txt", "x");
        shell = std::make_unique<ShellState>(&windows, &menus);
        engine = std::make_unique<SpotlightEngine>(shell.get());
        engine->setLauncher([this](const QString &program, const QStringList &args) { launched << (QStringList(program) + args); });
        QVERIFY(shell->trashFull());
    }

    void init() {
        launched.clear();
        shell->setSearchQuery(QString());
        shell->setSpotlightVisible(true);
    }

    void convertsUnits_data() {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QString>("title");
        const std::pair<const char *, const char *> cases[] = {
            {"10 km to mi", "6.21371 mi"},      {"10km in miles", "6.21371 mi"},   {"1 mi to km", "1.60934 km"},
            {"6 ft in m", "1.8288 m"},          {"10 in to cm", "25.4 cm"},        {"10 in in cm", "25.4 cm"},
            {"10 cm in in", "3.93701 in"},      {"1 ft to in", "12 in"},           {"5'11\" to cm", "180.34 cm"},
            {"5 ft 11 in in cm", "180.34 cm"},  {"5 ft 11 in", "180.34 cm"},       {"100 m", "328.084 ft"},
            {"70 kg to lb", "154.324 lb"},      {"150 lbs in kg", "68.0389 kg"},   {"16 oz to lb", "1 lb"},
            {"500 g to oz", "17.637 oz"},       {"2,5 kg in g", "2,500 g"},        {"1,500 g to kg", "1.5 kg"},
            {"1,00,000 g to kg", "100 kg"},
            {"100 c to f", "212 °F"},           {"32 f to c", "0 °C"},             {"-40 °F to °C", "-40 °C"},
            {"20 degrees celsius in k", "293.15 K"}, {"0 k to c", "-273.15 °C"},   {"98.6f", "37 °C"},
            {"72 f to c", "22.22 °C"},
            {"1 tb to gib", "931.323 GiB"},     {"1 GiB to MB", "1,073.74 MB"},    {"1 gib in b", "1,073,741,824 B"},
            {"512 MiB to KiB", "524,288 KiB"},  {"1500 mb", "1,430.51 MiB"},       {"2 TiB to TB", "2.19902 TB"},
            {"100 km/h to mph", "62.1371 mph"}, {"60 mph in kmh", "96.5606 km/h"}, {"10 m/s to km/h", "36 km/h"},
            // Still being typed, or typed as a question
            {"10 km to", "6.21371 mi"},         {"10 km = mi ?", "6.21371 mi"},    {"0 km to mi", "0 mi"},
        };
        for (const auto &[query, title] : cases) QTest::newRow(query) << QString::fromUtf8(query) << QString::fromUtf8(title);
    }
    void convertsUnits() {
        QFETCH(QString, query);
        QFETCH(QString, title);
        const auto answer = convertUnits(query);
        QVERIFY(answer);
        QCOMPARE(answer->title, title);
        QCOMPARE(answer->copyText, QString(title).remove(','));
        QVERIFY(!answer->formula.isEmpty());
        QVERIFY(!answer->facts.isEmpty());
    }

    void explainsConversions() {
        QCOMPARE(convertUnits("10 km to mi")->formula, "1 km = 0.621371 mi");
        QCOMPARE(convertUnits("5 b to tb")->formula, "1 TB = 1,000,000,000,000 B");
        QCOMPARE(convertUnits("100 c to f")->formula, "°C × 9/5 + 32");
        QCOMPARE(factOf(*convertUnits("180 cm to ft"), "Feet and inches"), "5′ 10.9″");
        QCOMPARE(factOf(*convertUnits("10 km to mi"), "Meters"), "10,000 m");
    }

    void leavesOtherTextAlone_data() {
        QTest::addColumn<QString>("query");
        for (const char *q : {"", "1", "10", "km", "km to mi", "10 km to kg", "10 km to tokyo", "5 gb to mph", "-1 k", "-500 c",
                              "7 zip", "3d printer", "2 fast", "10 degrees", "1.2.3 km", "1,2,3 km", "files", "time", "time machine",
                              "screen time", "now playing", "25:00 utc", "13pm est", "0am utc", "3:75 pm utc", "3pm", "3pm in",
                              "3pm mars in ist", "time in nowhere", "utc+25 time"})
            QTest::newRow(q) << QString::fromUtf8(q);
    }
    void leavesOtherTextAlone() {
        QFETCH(QString, query);
        QVERIFY(!convertUnits(query));
        QVERIFY(!worldTime(query, winter));
    }

    void tellsWorldTime_data() {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QDateTime>("now");
        QTest::addColumn<QString>("copied");
        const auto row = [](const char *query, const QDateTime &now, const char *copied) {
            QTest::addRow("%s, month %d", query, now.date().month()) << QString::fromUtf8(query) << now << QString::fromUtf8(copied);
        };
        // 9:41 PM IST is 16:11 UTC.
        row("time in tokyo", winter, "1:11 AM JST");
        row("time in sf", winter, "8:11 AM PST");
        row("time in sf", summer, "9:11 AM PDT");
        row("time in london", winter, "4:11 PM GMT");
        row("time in london", summer, "5:11 PM BST");
        row("time in utc", winter, "4:11 PM UTC");
        row("What time is it in New York?", winter, "11:11 AM EST");
        row("tokyo time", winter, "1:11 AM JST");
        row("time in sao paulo", winter, "1:11 PM UTC−3");
        row("time in tok", winter, "1:11 AM JST"); // still being typed
        row("time in utc+5:30", winter, "9:41 PM UTC+5:30");
        row("3pm est in ist", winter, "1:30 AM IST");
        row("3pm est in ist", summer, "1:30 AM IST"); // EST is UTC-5 all year ...
        row("3pm new york in ist", summer, "12:30 AM IST"); // ... New York is not
        row("3 p.m. pst to tokyo", winter, "8:00 AM JST");
        row("15:30 utc to sgt", winter, "11:30 PM SGT");
        row("9:30am cet in bst", winter, "9:30 AM BST");
        row("noon in utc", winter, "6:30 AM UTC"); // from local time
        row("midnight utc", winter, "5:30 AM IST"); // to local time
        row("12am gmt to jst", winter, "9:00 AM JST");
        row("9am pdt in edt", summer, "12:00 PM EDT");
    }
    void tellsWorldTime() {
        QFETCH(QString, query);
        QFETCH(QDateTime, now);
        QFETCH(QString, copied);
        const auto answer = worldTime(query, now);
        QVERIFY(answer);
        QCOMPARE(answer->copyText, copied);
        QVERIFY(copied.startsWith(answer->title));
    }

    void explainsTimes() {
        const auto tokyo = worldTime("time in tokyo", winter);
        QCOMPARE(tokyo->subtitle, "Tokyo • Sat, Dec 26 • 3h 30m ahead");
        QCOMPARE(factOf(*tokyo, "Time zone"), "JST (UTC+9)");
        const auto call = worldTime("3pm est in ist", winter);
        QCOMPARE(call->subtitle, "3:00 PM EST in IST • next day");
        QCOMPARE(factOf(*call, "Difference"), "IST is 10h 30m ahead");
        QVERIFY(factOf(*call, "Note").isEmpty());
        QCOMPARE(factOf(*worldTime("3pm est in ist", summer), "Note"), "New York uses EDT on this date");
    }

    void answersInUnderAMillisecond() {
        const QStringList queries = {"10 km to mi", "100 c to f", "1 tb to gib", "time in tokyo", "3pm est in ist",
                                     "time in reykjavik", "time in nowhere", "a plain search"};
        QElapsedTimer timer;
        timer.start();
        for (const QString &q : queries) { convertUnits(q); worldTime(q, winter); }
        qInfo("first round: %.3f ms per query", timer.nsecsElapsed() / 1e6 / queries.size());
        constexpr int rounds = 200;
        timer.start();
        for (int i = 0; i < rounds; ++i) {
            for (const QString &q : queries) { convertUnits(q); worldTime(q, winter); }
        }
        const double each = timer.nsecsElapsed() / 1e6 / (rounds * queries.size());
        qInfo("then: %.4f ms per query", each);
        QVERIFY2(each < 1.0, qPrintable(QString::number(each)));
    }

    void ranksTitles() {
        const auto rank = &SpotlightEngine::matchRank;
        QCOMPARE(rank("Sleep", "suspend", "sleep"), 0);
        QCOMPARE(rank("Sleep", "suspend", "sl"), 1);
        QCOMPARE(rank("Restart into Windows", "", "win"), 2);
        QCOMPARE(rank("Restart into Windows", "", "indow"), 3);
        QCOMPARE(rank("Restart into Windows", "", "windows restart"), 4);
        QCOMPARE(rank("Sleep", "suspend standby", "suspend"), 5);
        QCOMPARE(rank("Sleep", "suspend", "wake"), -1);
        QCOMPARE(rank("Sleep", "suspend", " "), -1);
    }

    void offersActionsThatApply() {
        SpotlightEngine::Context pc;
        const auto found = [&](const QString &q) { return ids(SpotlightEngine::systemActions(q, pc)); };
        QVERIFY(!found("restart into windows").contains("action.restart-windows"));
        pc.windowsAvailable = true;
        QVERIFY(found("restart into windows").contains("action.restart-windows"));
        QVERIFY(found("startup disk").contains("action.startup-disk"));
        QVERIFY(found("bluetooth keys").contains("action.bluetooth-keys"));
        QVERIFY(found("dark").contains("action.theme"));
        QVERIFY(found("lite").contains("action.lite-mode"));
        QVERIFY(found("lock").contains("action.lock"));
        QVERIFY(found("suspend").contains("action.sleep"));
        QVERIFY(found("updates").contains("action.updates"));
        QVERIFY(found("force quit").contains("action.forcequit"));
        QCOMPARE(SpotlightEngine::systemActions("empty trash", pc).first().toMap().value("disabled").toBool(), true);
        pc.trashFull = true;
        const QVariantMap trash = SpotlightEngine::systemActions("empty trash", pc).first().toMap();
        QCOMPARE(trash.value("disabled").toBool(), false);
        QVERIFY(!trash.value("confirm").toString().isEmpty());
    }

    void actionsHaveCompleteDescriptions() {
        const SpotlightEngine::Context pc{false, false, true, true};
        QSet<QString> seen;
        for (const char *q : {"restart into windows", "startup", "bluetooth", "dark", "lite", "lock", "sleep", "trash", "updates", "force"}) {
            for (const QVariant &row : SpotlightEngine::systemActions(q, pc)) {
                const QVariantMap action = row.toMap();
                seen << action.value("id").toString();
                for (const char *key : {"title", "subtitle", "glyph", "tint", "detail", "actionData"})
                    QVERIFY2(!action.value(key).toString().isEmpty(), qPrintable(action.value("id").toString() + ' ' + key));
            }
        }
        QCOMPARE(seen.size(), 10);
    }

    void opensSettingsPages() {
        const std::pair<const char *, const char *> pages[] = {{"action.startup-disk", "startup-disk"},
                                                               {"action.bluetooth-keys", "bluetooth"}, {"action.updates", "updates"}};
        const QStringList queries = {"startup disk", "sync bluetooth", "system updates"};
        for (int i = 0; i < 3; ++i) {
            shell->setSpotlightVisible(true);
            const QVariantMap action = search(queries.at(i), pages[i].first);
            QVERIFY(!action.isEmpty());
            QCOMPARE(engine->activate(action.value("row").toInt()), "done");
            QVERIFY(!shell->spotlightVisible());
            QCOMPARE(launched.takeLast(), QStringList({"conjunction-settings", "--page", pages[i].second}));
        }
    }

    void togglesLiteMode() {
        const bool before = shell->liteMode();
        QCOMPARE(engine->activate(search("lite mode", "action.lite-mode").value("row").toInt()), "done");
        QCOMPARE(shell->liteMode(), !before);
        shell->setLiteMode(before);
    }

    void opensForceQuit() {
        const QVariantMap action = search("force quit", "action.forcequit");
        QCOMPARE(ids(engine->results()).count("action.forcequit"), 1); // ShellState lists one too
        QCOMPARE(engine->activate(action.value("row").toInt()), "done");
        QVERIFY(shell->forceQuitVisible() && !shell->spotlightVisible());
        shell->setForceQuitVisible(false);
    }

    void copiesAnswers() {
        const QVariantMap sum = search("1200*3", "calc.result");
        QCOMPARE(sum.value("title").toString(), "3,600");
        QCOMPARE(sum.value("formula").toString(), "1200×3");
        QCOMPARE(sum.value("row").toInt(), 0);
        QCOMPARE(engine->activate(0), "copied");
        QVERIFY(shell->spotlightVisible()); // stays up to say so
        QCOMPARE(QGuiApplication::clipboard()->text(), "3600");

        QCOMPARE(search("10 km to mi", "convert.result").value("row").toInt(), 0);
        QCOMPARE(engine->activate(0), "copied");
        QCOMPARE(QGuiApplication::clipboard()->text(), "6.21371 mi");
        QCOMPARE(engine->details(item("convert.result")).value("verb").toString(), "Copy");
        QVERIFY(!search("time in tokyo", "time.result").isEmpty());
    }

    void asksBeforeWhatCannotBeUndone() {
        for (const auto &[query, id] : {std::pair("restart computer", "action.restart"), std::pair("shut down", "action.shutdown"),
                                        std::pair("log out", "action.logout")})
            QVERIFY2(!search(query, id).value("confirm").toString().isEmpty() && !item(id).value("glyph").toString().isEmpty(), id);

        const QString trashed = QDir::homePath() + "/.local/share/Trash/files/old.txt";
        const int row = search("empty trash", "action.empty-trash").value("row").toInt();
        QCOMPARE(engine->activate(row), "confirm");
        QCOMPARE(engine->armedId(), "action.empty-trash");
        QVERIFY(QFile::exists(trashed) && shell->spotlightVisible());
        shell->setSearchQuery("empty tras"); // typing on takes it back
        QVERIFY(engine->armedId().isEmpty());
        QCOMPARE(engine->activate(item("action.empty-trash").value("row").toInt()), "confirm");
        engine->disarm();
        QCOMPARE(engine->activate(item("action.empty-trash").value("row").toInt()), "confirm");
        QVERIFY(QFile::exists(trashed));
        QCOMPARE(engine->activate(item("action.empty-trash").value("row").toInt()), "done");
        QVERIFY(!QFile::exists(trashed));

        shell->setSpotlightVisible(true);
        const QVariantMap empty = search("empty trash", "action.empty-trash");
        QVERIFY(empty.value("disabled").toBool());
        QCOMPARE(engine->activate(empty.value("row").toInt()), QString());
        QVERIFY(shell->spotlightVisible());
    }

    void putsTheBestMatchFirst() {
        shell->setSearchQuery("sketch");
        const QVariantMap first = engine->results().first().toMap();
        QCOMPARE(first.value("id").toString(), "org.example.Sketchpad");
        QCOMPARE(first.value("section").toString(), "Top Hit");
        QCOMPARE(engine->results().last().toMap().value("category").toString(), "Software");
        for (int i = 0; i < engine->results().size(); ++i) QCOMPARE(engine->results().at(i).toMap().value("row").toInt(), i);

        // Each category appears once, as one block.
        shell->setSearchQuery("s");
        QStringList sections;
        for (const QVariant &row : engine->results()) {
            const QString section = row.toMap().value("section").toString();
            if (sections.isEmpty() || sections.last() != section) sections << section;
        }
        QCOMPARE(QSet<QString>(sections.begin(), sections.end()).size(), sections.size());

        shell->setSearchQuery("");
        for (const QVariant &row : engine->results()) QCOMPARE(row.toMap().value("section").toString(), "Suggestions");
        QVERIFY(!engine->results().isEmpty());
    }

    void describesAppsAndFiles() {
        const QVariantMap app = engine->details(search("sketchpad", "org.example.Sketchpad"));
        QCOMPARE(factOf(app, "Kind"), "App bundle");
        QCOMPARE(factOf(app, "Version"), "3.2.1");
        QCOMPARE(factOf(app, "Category"), "Graphics");
        QCOMPARE(factOf(app, "Where"), "~/Applications/Sketchpad.app");
        QCOMPARE(app.value("text").toString(), "Draw things");

        const QString notes = QDir::homePath() + "/Documents/quarterly-notes.txt";
        const QVariantMap text = engine->details(search("quarterly", notes));
        QCOMPARE(factOf(text, "Size"), "53 bytes");
        QCOMPARE(factOf(text, "Where"), "~/Documents");
        QVERIFY(!factOf(text, "Kind").isEmpty() && !factOf(text, "Modified").isEmpty());
        QVERIFY(text.value("snippet").toString().startsWith("<img src="));
        const QVariantMap photo = engine->details(item(QDir::homePath() + "/Documents/quarterly-photo.png"));
        QVERIFY(!photo.isEmpty() && !photo.contains("snippet"));

        const QVariantMap stale = item(notes);
        QVERIFY(QFile::remove(notes));
        QCOMPARE(engine->details(stale).value("text").toString(), "This file is no longer here.");
    }

    void ignoresRowsThatDoNotExist() {
        QCOMPARE(engine->activate(-1), QString());
        QCOMPARE(engine->activate(9999), QString());
        QVERIFY(shell->spotlightVisible());
        QVERIFY(launched.isEmpty());
    }

    void cleanupTestCase() {
        engine.reset();
        shell.reset();
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir home;
    qputenv("REAL_HOME", qgetenv("HOME"));
    // With no PATH, helpers such as gsettings or conj-open cannot run by accident.
    for (const char *name : {"HOME", "PATH"}) qputenv(name, home.path().toLocal8Bit());
    for (const char *name : {"XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME"}) qunsetenv(name);
    QGuiApplication app(argc, argv);
    SpotlightTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_spotlight.moc"

#include "spotlight_engine.h"
#include "shell_state.h"
#include "spotlight_instant.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QIcon>
#include <QLocale>
#include <QMimeDatabase>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <algorithm>

namespace {

QVariantMap fact(const QString &label, const QString &value)
{
    return {{QStringLiteral("label"), label}, {QStringLiteral("value"), value}};
}

QVariantMap answerItem(const QString &id, const QString &category, const QString &glyph, const QString &tint,
                       const Spotlight::Answer &answer)
{
    QVariantList facts;
    for (const auto &[label, value] : answer.facts) facts.append(fact(label, value));
    return {{QStringLiteral("id"), id},
            {QStringLiteral("kind"), QStringLiteral("answer")},
            {QStringLiteral("title"), answer.title},
            {QStringLiteral("subtitle"), answer.subtitle},
            {QStringLiteral("category"), category},
            {QStringLiteral("glyph"), glyph},
            {QStringLiteral("tint"), tint},
            {QStringLiteral("formula"), answer.formula},
            {QStringLiteral("facts"), facts},
            {QStringLiteral("actionData"), QStringLiteral("copy:") + answer.copyText}};
}

// ShellState already evaluated the sum. Present it the way a calculator would.
QVariantMap calculatorItem(const QString &query, const QString &result)
{
    QString sum = query;
    if (sum.startsWith(QLatin1Char('='))) sum = sum.mid(1).trimmed();
    sum.replace(QLatin1Char('*'), QChar(0x00D7)).replace(QLatin1Char('/'), QChar(0x00F7));
    static const QRegularExpression plain(QStringLiteral(R"(^-?\d+(\.\d+)?$)"));
    Spotlight::Answer answer;
    answer.title = plain.match(result).hasMatch() ? Spotlight::groupDigits(result) : result;
    answer.subtitle = sum + QStringLiteral(" = ") + answer.title;
    answer.formula = sum;
    answer.copyText = result;
    return answerItem(QStringLiteral("calc.result"), QStringLiteral("Calculator"), QStringLiteral("calculate"),
                      QStringLiteral("Orange"), answer);
}

// Rebooting, logging out and emptying the Trash cannot be taken back, and a half-typed
// word is enough to put them under the Enter key.
QString confirmText(const QString &id)
{
    if (id == QLatin1String("action.restart")) return QStringLiteral("Press Enter again to restart. Unsaved work will be lost.");
    if (id == QLatin1String("action.shutdown")) return QStringLiteral("Press Enter again to shut down. Unsaved work will be lost.");
    if (id == QLatin1String("action.logout")) return QStringLiteral("Press Enter again to log out. Unsaved work will be lost.");
    if (id == QLatin1String("action.empty-trash")) return QStringLiteral("Press Enter again to delete everything in the Trash for good.");
    return QString();
}

// ShellState names a theme icon for its own actions, and most icon themes lack them.
void giveActionTile(QVariantMap &item)
{
    static const QHash<QString, QPair<QString, QString>> tiles = {
        {QStringLiteral("action.screenshot"), {QStringLiteral("screenshot_monitor"), QStringLiteral("Blue")}},
        {QStringLiteral("action.overview"), {QStringLiteral("grid_view"), QStringLiteral("Indigo")}},
        {QStringLiteral("action.logout"), {QStringLiteral("logout"), QStringLiteral("Gray")}},
        {QStringLiteral("action.restart"), {QStringLiteral("restart_alt"), QStringLiteral("Orange")}},
        {QStringLiteral("action.shutdown"), {QStringLiteral("power_settings_new"), QStringLiteral("Red")}},
    };
    const auto tile = tiles.constFind(item.value(QStringLiteral("id")).toString());
    if (tile == tiles.constEnd()) return;
    item[QStringLiteral("glyph")] = tile->first;
    item[QStringLiteral("tint")] = tile->second;
}

int categoryOrder(const QString &category)
{
    static const QStringList order = {QStringLiteral("Apps"), QStringLiteral("Actions"), QStringLiteral("Settings"),
                                      QStringLiteral("Files"), QStringLiteral("Software")};
    const int i = order.indexOf(category);
    return i < 0 ? order.size() : i;
}

QString shortPath(const QString &path)
{
    const QString home = QDir::homePath();
    return path == home || path.startsWith(home + QLatin1Char('/')) ? QLatin1Char('~') + path.mid(home.size()) : path;
}

QString manifestValue(const QString &text, const QString &key)
{
    const QRegularExpression rx(QStringLiteral("^\\s*%1\\s*=\\s*\"?([^\"\\n]*)").arg(QRegularExpression::escape(key)),
                                QRegularExpression::MultilineOption);
    return rx.match(text).captured(1).trimmed();
}

QString readStart(const QString &path, qint64 bytes)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(bytes)) : QString();
}

void addAppDetails(QVariantMap &out, QVariantList &facts, const QVariantMap &app)
{
    const QString id = app.value(QStringLiteral("id")).toString();
    const QString bundle = app.value(QStringLiteral("bundlePath")).toString();
    const QString program = app.value(QStringLiteral("executable")).toString();
    const bool flatpak = QFileInfo(program).fileName() == QLatin1String("flatpak");

    facts.append(fact(QStringLiteral("Kind"), app.value(QStringLiteral("isWindows")).toBool() ? QStringLiteral("Windows app")
                          : app.value(QStringLiteral("isBundle")).toBool() ? QStringLiteral("App bundle")
                          : flatpak ? QStringLiteral("Flatpak app") : QStringLiteral("App")));
    QString about;
    if (!bundle.isEmpty()) {
        const QString manifest = readStart(bundle + QStringLiteral("/Contents/Info.toml"), 16384);
        const QString version = manifestValue(manifest, QStringLiteral("version"));
        if (!version.isEmpty()) facts.append(fact(QStringLiteral("Version"), version));
        about = manifestValue(manifest, QStringLiteral("description"));
    } else {
        // "Version" in a .desktop file is the version of the file format, not of the app.
        const QString entry = QStandardPaths::locate(QStandardPaths::ApplicationsLocation, id + QStringLiteral(".desktop"));
        if (!entry.isEmpty()) about = manifestValue(readStart(entry, 65536), QStringLiteral("Comment"));
    }
    const QString category = app.value(QStringLiteral("category")).toString().section(QLatin1Char(';'), 0, 0);
    if (!category.isEmpty()) facts.append(fact(QStringLiteral("Category"), category));
    const QString where = !bundle.isEmpty() ? bundle : flatpak ? QString() : program;
    if (where.startsWith(QLatin1Char('/'))) facts.append(fact(QStringLiteral("Where"), shortPath(where)));
    out[QStringLiteral("text")] = about;
}

void addFileDetails(QVariantMap &out, QVariantList &facts, const QString &path)
{
    const QFileInfo file(path);
    if (!file.exists()) {
        out[QStringLiteral("text")] = QStringLiteral("This file is no longer here.");
        return;
    }
    const QMimeType type = QMimeDatabase().mimeTypeForFile(file);
    facts.append(fact(QStringLiteral("Kind"), type.comment()));
    facts.append(fact(QStringLiteral("Size"), QLocale::c().formattedDataSize(file.size(), 1, QLocale::DataSizeSIFormat)));
    facts.append(fact(QStringLiteral("Modified"), QLocale::c().toString(file.lastModified(), QStringLiteral("ddd, MMM d yyyy, h:mm AP"))));
    facts.append(fact(QStringLiteral("Where"), shortPath(file.absolutePath())));
    if (file.size() > 0 && type.inherits(QStringLiteral("text/plain"))) {
        QString snippet = readStart(path, 2048);
        // The cut can fall inside a multi-byte character.
        while (snippet.endsWith(QChar::ReplacementCharacter)) snippet.chop(1);
        out[QStringLiteral("snippet")] = snippet.remove(QLatin1Char('\r')).replace(QLatin1Char('\t'), QLatin1String("    ")).trimmed();
    }
}

} // namespace

SpotlightEngine::SpotlightEngine(ShellState *shell, QObject *parent)
    : QObject(parent)
    , m_shell(shell)
    , m_launch([](const QString &program, const QStringList &arguments) { QProcess::startDetached(program, arguments); })
{
    connect(shell, &ShellState::searchResultsChanged, this, &SpotlightEngine::rebuild);
    // These change what an action says or whether it is offered.
    connect(shell, &ShellState::themeChanged, this, &SpotlightEngine::rebuildIfVisible);
    connect(shell, &ShellState::liteModeChanged, this, &SpotlightEngine::rebuildIfVisible);
    connect(shell, &ShellState::trashFullChanged, this, &SpotlightEngine::rebuildIfVisible);
    connect(shell, &ShellState::windowsDualBootChanged, this, &SpotlightEngine::rebuildIfVisible);
    connect(shell, &ShellState::systemTimeChanged, this, [this] { if (m_showsClock) rebuildIfVisible(); });
    connect(shell, &ShellState::spotlightVisibleChanged, this, &SpotlightEngine::disarm);
    rebuild();
}

int SpotlightEngine::matchRank(const QString &title, const QString &keywords, const QString &query)
{
    const QString q = query.simplified().toLower();
    const QString t = title.toLower();
    if (q.isEmpty()) return -1;
    if (t == q) return 0;
    if (t.startsWith(q)) return 1;
    static const QRegularExpression gap(QStringLiteral("[^\\p{L}\\p{N}]+"));
    const QStringList titleWords = t.split(gap, Qt::SkipEmptyParts);
    const auto startsAWord = [](const QStringList &words, const QString &part) {
        return std::any_of(words.begin(), words.end(), [&](const QString &w) { return w.startsWith(part); });
    };
    if (startsAWord(titleWords, q)) return 2;
    if (t.contains(q)) return 3;
    const QStringList asked = q.split(gap, Qt::SkipEmptyParts);
    if (asked.isEmpty()) return -1;
    if (std::all_of(asked.begin(), asked.end(), [&](const QString &w) { return startsAWord(titleWords, w); })) return 4;
    const QStringList allWords = titleWords + keywords.toLower().split(gap, Qt::SkipEmptyParts);
    return std::all_of(asked.begin(), asked.end(), [&](const QString &w) { return startsAWord(allWords, w); }) ? 5 : -1;
}

QVariantList SpotlightEngine::systemActions(const QString &query, const Context &context)
{
    struct Action {
        const char *id;
        QString title;
        QString subtitle;
        const char *glyph; // Material Symbols name
        const char *tint;
        const char *keywords;
        const char *run;
        QString detail;
        bool enabled = true;
    };
    QList<Action> actions;
    if (context.windowsAvailable) {
        actions.append({"action.restart-windows", QStringLiteral("Restart into Windows"),
                        QStringLiteral("Start Windows once, this time only"), "restart_alt", "Teal",
                        "reboot boot dual switch bootnext", "windows", // ShellState asks conj-reboot-windows --confirm
                        QStringLiteral("Asks first, then restarts this PC into Windows. The next restart after that follows "
                                       "your usual startup disk.")});
    }
    actions.append({"action.startup-disk", QStringLiteral("Startup Disk Settings"),
                    QStringLiteral("Choose which system starts first"), "hard_drive", "Gray",
                    "boot order dual windows default os efi", "page:startup-disk",
                    QStringLiteral("Opens Startup Disk in System Settings, where you pick the system this PC starts by default.")});
    actions.append({"action.bluetooth-keys", QStringLiteral("Sync Bluetooth Keys from Windows"),
                    QStringLiteral("Use one pairing in both systems"), "bluetooth", "Blue",
                    "pair pairing keyboard mouse headphones dual boot link key", "page:bluetooth",
                    QStringLiteral("Opens Bluetooth in System Settings, where you can copy pairings from your Windows drive. "
                                   "Pair the device in Conjunction first, then in Windows.")});
    actions.append({"action.theme", QStringLiteral("Toggle Dark / Light Mode"),
                    context.isDark ? QStringLiteral("Switch to Light") : QStringLiteral("Switch to Dark"),
                    context.isDark ? "light_mode" : "dark_mode", "Indigo", "appearance theme night color switch", "theme",
                    QStringLiteral("Changes the desktop and apps that follow the system appearance.")});
    actions.append({"action.lite-mode", QStringLiteral("Toggle Lite Mode"),
                    context.liteMode ? QStringLiteral("On now. Turn it off") : QStringLiteral("Off now. Turn it on"),
                    "speed", "Green", "performance fast transparency glass blur memory battery", "lite",
                    QStringLiteral("Lite Mode draws solid panels instead of see-through glass, which is easier on older PCs.")});
    actions.append({"action.lock", QStringLiteral("Lock Screen"), QStringLiteral("Ask for your password to continue"),
                    "lock", "Gray", "session password secure away", "lock",
                    QStringLiteral("Locks this PC. Your apps keep running.")});
    actions.append({"action.sleep", QStringLiteral("Sleep"), QStringLiteral("Save power and keep apps open"),
                    "bedtime", "Purple", "suspend standby", "sleep",
                    QStringLiteral("Puts this PC to sleep. Everything is as you left it when it wakes.")});
    actions.append({"action.empty-trash", QStringLiteral("Empty Trash"),
                    context.trashFull ? QStringLiteral("Delete everything in the Trash for good")
                                      : QStringLiteral("The Trash is already empty"),
                    "delete", "Red", "bin delete clean free space", "trash",
                    context.trashFull ? QStringLiteral("Everything in the Trash is deleted for good. You can't undo this.")
                                      : QStringLiteral("There is nothing to delete."),
                    context.trashFull});
    actions.append({"action.updates", QStringLiteral("System Updates"),
                    QStringLiteral("Check for updates or go back a version"), "update", "Mint",
                    "upgrade software version rollback patch", "page:updates",
                    QStringLiteral("Opens Updates in System Settings.")});
    actions.append({"action.forcequit", QStringLiteral("Force Quit"), QStringLiteral("Close an app that stopped responding"),
                    "cancel", "Red", "kill end task process frozen hang", "forcequit",
                    QStringLiteral("Shows the running apps so you can close one that stopped responding.")});

    QVariantList out;
    for (const Action &a : std::as_const(actions)) {
        const int rank = matchRank(a.title, QString::fromLatin1(a.keywords), query);
        if (rank < 0) continue;
        out.append(QVariantMap{{QStringLiteral("id"), QString::fromLatin1(a.id)},
                               {QStringLiteral("kind"), QStringLiteral("action")},
                               {QStringLiteral("title"), a.title},
                               {QStringLiteral("subtitle"), a.subtitle},
                               {QStringLiteral("category"), QStringLiteral("Actions")},
                               {QStringLiteral("glyph"), QString::fromLatin1(a.glyph)},
                               {QStringLiteral("tint"), QString::fromLatin1(a.tint)},
                               {QStringLiteral("detail"), a.detail},
                               {QStringLiteral("disabled"), !a.enabled},
                               {QStringLiteral("confirm"), a.enabled ? confirmText(QString::fromLatin1(a.id)) : QString()},
                               {QStringLiteral("rank"), rank},
                               {QStringLiteral("actionData"), QStringLiteral("spotlight:") + QString::fromLatin1(a.run)}});
    }
    return out;
}

void SpotlightEngine::rebuildIfVisible()
{
    if (m_shell->spotlightVisible()) rebuild();
}

void SpotlightEngine::rebuild()
{
    const QString query = m_shell->searchQuery().simplified();
    const QVariantList found = m_shell->searchResults();
    QVariantList answers;
    QVariantList rest;
    QStringList actionIds;
    m_showsClock = false;

    if (!query.isEmpty()) {
        if (const auto units = Spotlight::convertUnits(query)) {
            answers.append(answerItem(QStringLiteral("convert.result"), QStringLiteral("Conversion"),
                                      QStringLiteral("swap_horiz"), QStringLiteral("Teal"), *units));
        }
        if (const auto time = Spotlight::worldTime(query)) {
            answers.append(answerItem(QStringLiteral("time.result"), QStringLiteral("World Clock"),
                                      QStringLiteral("schedule"), QStringLiteral("Indigo"), *time));
            m_showsClock = true;
        }
        rest = systemActions(query, {m_shell->isDark(), m_shell->liteMode(), m_shell->trashFull(),
                                     m_shell->windowsDualBootAvailable()});
        for (const QVariant &action : std::as_const(rest)) actionIds << action.toMap().value(QStringLiteral("id")).toString();
    }

    for (int i = 0; i < found.size(); ++i) {
        QVariantMap item = found.at(i).toMap();
        const QString id = item.value(QStringLiteral("id")).toString();
        const QString data = item.value(QStringLiteral("actionData")).toString();
        if (id == QLatin1String("calc.result")) {
            answers.prepend(calculatorItem(query, item.value(QStringLiteral("title")).toString()));
            continue;
        }
        if (actionIds.contains(id)) continue; // ours says more
        const bool software = data.startsWith(QLatin1String("software:"));
        const bool file = data.startsWith(QLatin1String("file:"));
        const bool action = data.startsWith(QLatin1String("action:"));
        const bool setting = data.startsWith(QLatin1String("settings:"));
        item[QStringLiteral("kind")] = software ? QStringLiteral("software") : file ? QStringLiteral("file")
            : action ? QStringLiteral("action") : setting ? QStringLiteral("setting") : QStringLiteral("app");
        item[QStringLiteral("category")] = software ? QStringLiteral("Software") : file ? QStringLiteral("Files")
            : action ? QStringLiteral("Actions") : setting ? QStringLiteral("Settings") : QStringLiteral("Apps");
        if (file) {
            const QMimeType type = QMimeDatabase().mimeTypeForFile(data.mid(5), QMimeDatabase::MatchExtension);
            for (const QString &icon : {type.iconName(), type.genericIconName()}) {
                if (!QIcon::hasThemeIcon(icon)) continue;
                item[QStringLiteral("icon")] = icon;
                break;
            }
            item[QStringLiteral("subtitle")] = shortPath(item.value(QStringLiteral("subtitle")).toString());
        }
        if (action) giveActionTile(item);
        // The suggestions carry raw app ids, which mean nothing to most people.
        if (query.isEmpty()) item[QStringLiteral("subtitle")] = QStringLiteral("App");
        item[QStringLiteral("confirm")] = confirmText(id);
        // ShellState matched it, on a keyword or a path if not on the title.
        const int rank = matchRank(item.value(QStringLiteral("title")).toString(), QString(), query);
        item[QStringLiteral("rank")] = software ? 9 : rank < 0 ? 5 : rank;
        item[QStringLiteral("shellRow")] = i;
        rest.append(item);
    }

    const auto rankOf = [](const QVariant &v) { return v.toMap().value(QStringLiteral("rank")).toInt(); };
    const auto orderOf = [](const QVariant &v) { return categoryOrder(v.toMap().value(QStringLiteral("category")).toString()); };
    if (!query.isEmpty()) {
        std::stable_sort(rest.begin(), rest.end(), [&](const QVariant &a, const QVariant &b) {
            const int first = rankOf(a), second = rankOf(b);
            return first != second ? first < second : orderOf(a) < orderOf(b);
        });
        // The best title match leads; the rest is grouped by category, best first in each.
        const bool topHit = answers.isEmpty() && !rest.isEmpty() && rankOf(rest.first()) <= 4;
        std::stable_sort(rest.begin() + (topHit ? 1 : 0), rest.end(),
                         [&](const QVariant &a, const QVariant &b) { return orderOf(a) < orderOf(b); });
        if (topHit) {
            QVariantMap first = rest.first().toMap();
            first[QStringLiteral("section")] = QStringLiteral("Top Hit");
            rest[0] = first;
        }
    }

    QVariantList results;
    for (const QVariant &row : answers + rest) {
        QVariantMap item = row.toMap();
        if (!item.contains(QStringLiteral("section"))) {
            item[QStringLiteral("section")] = query.isEmpty() ? QVariant(QStringLiteral("Suggestions"))
                                                              : item.value(QStringLiteral("category"));
        }
        item[QStringLiteral("row")] = results.size();
        results.append(item);
    }
    setArmed(QString());
    if (results == m_results) return;
    m_results = results;
    Q_EMIT resultsChanged();
}

void SpotlightEngine::setArmed(const QString &id)
{
    if (m_armedId == id) return;
    m_armedId = id;
    Q_EMIT armedIdChanged();
}

void SpotlightEngine::disarm() { setArmed(QString()); }

QString SpotlightEngine::activate(int row)
{
    if (row < 0 || row >= m_results.size()) return QString();
    const QVariantMap item = m_results.at(row).toMap();
    const QString id = item.value(QStringLiteral("id")).toString();
    const QString data = item.value(QStringLiteral("actionData")).toString();
    if (item.value(QStringLiteral("disabled")).toBool()) return QString();

    if (data.startsWith(QLatin1String("copy:"))) {
        // While the panel still has the keyboard: Wayland only lets the focused client
        // set the clipboard.
        QGuiApplication::clipboard()->setText(data.mid(5));
        return QStringLiteral("copied");
    }
    if (!item.value(QStringLiteral("confirm")).toString().isEmpty() && m_armedId != id) {
        setArmed(id);
        return QStringLiteral("confirm");
    }

    if (item.contains(QStringLiteral("shellRow"))) {
        const int shellRow = item.value(QStringLiteral("shellRow")).toInt();
        // Never run whatever happens to have moved into that slot.
        if (m_shell->searchResults().value(shellRow).toMap().value(QStringLiteral("id")).toString() != id) return QString();
        m_shell->activateSearchResult(shellRow);
        return QStringLiteral("done");
    }
    m_shell->setSpotlightVisible(false);
    return runAction(data.section(QLatin1Char(':'), 1)) ? QStringLiteral("done") : QString();
}

bool SpotlightEngine::runAction(const QString &action)
{
    if (action.startsWith(QLatin1String("page:"))) {
        m_launch(QStringLiteral("conjunction-settings"), {QStringLiteral("--page"), action.mid(5)});
    } else if (action == QLatin1String("windows")) {
        m_shell->restartIntoWindows();
    } else if (action == QLatin1String("theme")) {
        m_shell->toggleTheme();
    } else if (action == QLatin1String("lite")) {
        m_shell->setLiteMode(!m_shell->liteMode());
    } else if (action == QLatin1String("lock")) {
        m_shell->lockScreen();
    } else if (action == QLatin1String("sleep")) {
        m_shell->suspendSession();
    } else if (action == QLatin1String("trash")) {
        m_shell->emptyTrash();
    } else if (action == QLatin1String("forcequit")) {
        m_shell->setForceQuitVisible(true);
    } else {
        return false;
    }
    return true;
}

QVariantMap SpotlightEngine::details(const QVariantMap &item) const
{
    const QString kind = item.value(QStringLiteral("kind")).toString();
    QVariantMap out;
    QVariantList facts = item.value(QStringLiteral("facts")).toList();
    QString verb = QStringLiteral("Open");
    if (kind == QLatin1String("answer")) {
        verb = QStringLiteral("Copy");
    } else if (kind == QLatin1String("app")) {
        const QString id = item.value(QStringLiteral("id")).toString();
        const QVariantList catalog = m_shell->appCatalog();
        for (const QVariant &entry : catalog) {
            const QVariantMap app = entry.toMap();
            if (app.value(QStringLiteral("id")).toString() != id) continue;
            addAppDetails(out, facts, app);
            break;
        }
    } else if (kind == QLatin1String("file")) {
        addFileDetails(out, facts, item.value(QStringLiteral("actionData")).toString().mid(5));
    } else if (kind == QLatin1String("action")) {
        const bool opens = item.value(QStringLiteral("actionData")).toString().startsWith(QLatin1String("spotlight:page:"));
        verb = opens ? QStringLiteral("Open") : QStringLiteral("Run");
        out[QStringLiteral("text")] = item.value(QStringLiteral("detail")).toString();
    } else if (kind == QLatin1String("software")) {
        verb = QStringLiteral("Search");
    }
    out[QStringLiteral("facts")] = facts;
    out[QStringLiteral("verb")] = verb;
    return out;
}

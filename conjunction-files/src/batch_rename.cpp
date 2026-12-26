#include "batch_rename.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>

namespace {

// True for anything that has this name, including a link that points nowhere.
bool taken(const QString &path)
{
    struct stat info;
    return ::lstat(QFile::encodeName(path).constData(), &info) == 0 || errno != ENOENT;
}

// Renames without ever replacing something, and without QFile's copy-and-delete fallback.
int renameExclusive(const QString &from, const QString &to)
{
    const QByteArray source = QFile::encodeName(from);
    const QByteArray target = QFile::encodeName(to);
    if (::renameat2(AT_FDCWD, source.constData(), AT_FDCWD, target.constData(), RENAME_NOREPLACE) == 0) return 0;
    if (errno != EINVAL && errno != ENOSYS) return errno;
    // Some filesystems (many FUSE ones) don't know the flag.
    if (taken(to)) return EEXIST;
    return ::rename(source.constData(), target.constData()) == 0 ? 0 : errno;
}

} // namespace

namespace BatchRename {

Options Options::fromMap(const QVariantMap &map)
{
    Options o;
    const QString mode = map.value(QStringLiteral("mode")).toString();
    if (mode == QLatin1String("add")) o.mode = Mode::AddText;
    else if (mode == QLatin1String("format")) o.mode = Mode::Format;
    else if (mode == QLatin1String("name")) o.mode = Mode::Name;
    o.find = map.value(QStringLiteral("find")).toString();
    o.replaceWith = map.value(QStringLiteral("replaceWith")).toString();
    o.includeExtension = map.value(QStringLiteral("includeExtension")).toBool();
    o.prefix = map.value(QStringLiteral("prefix")).toString();
    o.suffix = map.value(QStringLiteral("suffix")).toString();
    o.baseName = map.value(QStringLiteral("baseName")).toString();
    o.start = qBound(0, map.value(QStringLiteral("start"), 1).toInt(), 999999999);
    o.digits = qBound(1, map.value(QStringLiteral("digits"), 1).toInt(), 9);
    o.name = map.value(QStringLiteral("name")).toString();
    return o;
}

QVariantMap Plan::toMap() const
{
    QVariantList list;
    list.reserve(rows.size());
    for (const Row &row : rows) {
        list.append(QVariantMap{{QStringLiteral("oldName"), row.oldName},
                                {QStringLiteral("newName"), row.newName},
                                {QStringLiteral("problem"), row.problem},
                                {QStringLiteral("changed"), row.changed}});
    }
    return {{QStringLiteral("rows"), list},
            {QStringLiteral("changed"), changed},
            {QStringLiteral("problems"), problems},
            {QStringLiteral("ok"), ok()}};
}

QString extensionOf(const QString &name, bool isDir)
{
    if (isDir) return name.endsWith(QLatin1String(".app")) && name.size() > 4 ? name.right(4) : QString();
    static const QRegularExpression tar(QStringLiteral("(?<=.)\\.tar\\.[A-Za-z0-9]{1,4}$"));
    const QRegularExpressionMatch match = tar.match(name);
    if (match.hasMatch()) return match.captured();
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    return dot > 0 && dot + 1 < name.size() ? name.mid(dot) : QString();
}

QString transform(const QString &name, bool isDir, const Options &options, int position, int total)
{
    const QString extension = extensionOf(name, isDir);
    const QString stem = name.chopped(extension.size());
    switch (options.mode) {
    case Mode::Replace: {
        if (options.find.isEmpty()) return name;
        QString text = options.includeExtension ? name : stem;
        text.replace(options.find, options.replaceWith);
        if (options.includeExtension) return text;
        return text.isEmpty() ? QString() : text + extension; // never leave just ".jpg"
    }
    case Mode::AddText:
        return options.prefix + stem + options.suffix + extension;
    case Mode::Format: {
        const int last = options.start + qMax(1, total) - 1;
        const int width = qMax(options.digits, static_cast<int>(QString::number(last).size()));
        return options.baseName + QStringLiteral("%1").arg(options.start + position, width, 10, QLatin1Char('0')) + extension;
    }
    case Mode::Name:
        return options.name;
    }
    return name;
}

QString nameProblem(const QString &name)
{
    if (name.trimmed().isEmpty()) return QStringLiteral("The name would be empty");
    if (name.contains(QLatin1Char('/'))) return QStringLiteral("A name can’t contain “/”");
    if (name == QLatin1String(".") || name.contains(QLatin1String(".."))) return QStringLiteral("A name can’t contain “..”");
    for (const QChar c : name) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f) return QStringLiteral("A name can’t contain control characters");
    }
    if (QFile::encodeName(name).size() > 255) return QStringLiteral("The name is too long");
    return QString();
}

Plan plan(const QStringList &paths, const Options &options)
{
    Plan result;
    QHash<QString, int> wanted; // full new path -> how many items want it
    QStringList targets;
    result.rows.reserve(paths.size());
    targets.reserve(paths.size());

    for (int i = 0; i < paths.size(); ++i) {
        const QFileInfo info(paths.at(i));
        const bool isFolder = info.isDir() && !info.isSymLink();
        Row row;
        row.path = info.absoluteFilePath();
        row.oldName = info.fileName();
        row.newName = transform(row.oldName, isFolder, options, i, paths.size());
        row.changed = row.newName != row.oldName;
        if (!taken(row.path)) row.problem = QStringLiteral("This item is no longer here");
        else if (row.changed) row.problem = nameProblem(row.newName);
        targets.append(info.absolutePath() + QLatin1Char('/') + row.newName);
        ++wanted[targets.last()];
        result.rows.append(row);
    }

    for (int i = 0; i < result.rows.size(); ++i) {
        Row &row = result.rows[i];
        if (row.changed && row.problem.isEmpty()) {
            if (wanted.value(targets.at(i)) > 1) row.problem = QStringLiteral("Two items would get this name");
            else if (taken(targets.at(i))) row.problem = QStringLiteral("This name is already taken");
        }
        result.changed += row.changed;
        result.problems += !row.problem.isEmpty();
    }
    return result;
}

Result execute(const QStringList &paths, const Options &options)
{
    Result result;
    result.paths = paths;
    const Plan checked = plan(paths, options);
    if (!checked.ok()) {
        result.message = QStringLiteral("Nothing to rename");
        for (const Row &row : checked.rows) {
            if (row.problem.isEmpty()) continue;
            result.message = QStringLiteral("“%1”: %2. Nothing was renamed.").arg(row.oldName, row.problem);
            break;
        }
        return result;
    }

    QList<QPair<QString, QString>> done; // from, to
    for (int i = 0; i < checked.rows.size(); ++i) {
        const Row &row = checked.rows.at(i);
        if (!row.changed) continue;
        const QString target = QFileInfo(row.path).absolutePath() + QLatin1Char('/') + row.newName;
        const int error = renameExclusive(row.path, target);
        if (error == 0) {
            done.append(qMakePair(row.path, target));
            result.paths[i] = target;
            continue;
        }
        // All or nothing: put back what was already renamed.
        int stuck = 0;
        while (!done.isEmpty()) {
            const auto step = done.takeLast();
            if (renameExclusive(step.second, step.first) != 0) ++stuck;
        }
        result.paths = paths;
        result.message = QStringLiteral("“%1” couldn’t be renamed: %2. ").arg(row.oldName, QString::fromLocal8Bit(std::strerror(error)))
            + (stuck == 0 ? QStringLiteral("Nothing was changed.")
                          : QStringLiteral("%1 items kept their new name.").arg(stuck));
        return result;
    }

    result.ok = true;
    result.renamed = done.size();
    result.message = done.size() == 1 ? QStringLiteral("Renamed 1 item") : QStringLiteral("Renamed %1 items").arg(done.size());
    return result;
}

} // namespace BatchRename

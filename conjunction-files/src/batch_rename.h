#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// Renaming many items at once. plan() works out every new name and what is wrong with it;
// execute() plans again and renames nothing unless the whole plan is fine.
namespace BatchRename {

enum class Mode { Replace, AddText, Format, Name };

struct Options {
    Mode mode = Mode::Replace;
    // Replace
    QString find;
    QString replaceWith;
    bool includeExtension = false;
    // AddText
    QString prefix;
    QString suffix; // goes before the extension
    // Format: base name + number. "digits" is a minimum; longer lists get as many as they need.
    QString baseName;
    int start = 1;
    int digits = 1;
    // Name: the whole new name, for one item
    QString name;

    static Options fromMap(const QVariantMap &map);
};

struct Row {
    QString path;
    QString oldName;
    QString newName;
    QString problem;
    bool changed = false;
};

struct Plan {
    QList<Row> rows;
    int changed = 0;
    int problems = 0;
    bool ok() const { return changed > 0 && problems == 0; }
    QVariantMap toMap() const;
};

struct Result {
    bool ok = false;
    int renamed = 0;
    QString message;
    QStringList paths; // every item, under its new name when it worked
};

// "photo.jpg" -> ".jpg", "backup.tar.gz" -> ".tar.gz", ".bashrc" and plain folders -> "".
QString extensionOf(const QString &name, bool isDir);
QString transform(const QString &name, bool isDir, const Options &options, int position, int total);
// Empty when `name` is fine, otherwise what to tell the person.
QString nameProblem(const QString &name);
Plan plan(const QStringList &paths, const Options &options);
Result execute(const QStringList &paths, const Options &options);

} // namespace BatchRename

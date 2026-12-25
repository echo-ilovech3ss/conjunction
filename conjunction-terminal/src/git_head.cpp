#include "git_head.h"
#include "display_text.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace Conjunction {

namespace {

constexpr int kMaxBadgeLength = 28;

// First line of a small regular file. isFile() keeps a FIFO or device named HEAD from blocking us.
QByteArray firstLine(const QString &path)
{
    if (!QFileInfo(path).isFile()) {
        return QByteArray();
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QByteArray();
    }
    return file.readLine(4096).trimmed();
}

// The git directory `.git` stands for, or an empty string if there is none.
QString gitDirectory(const QString &workTree)
{
    const QString dotGit = QDir(workTree).filePath(QStringLiteral(".git"));
    const QFileInfo info(dotGit);
    if (info.isDir()) {
        return dotGit;
    }

    static const QByteArray prefix = QByteArrayLiteral("gitdir:");
    const QByteArray pointer = firstLine(dotGit);
    if (!pointer.startsWith(prefix)) {
        return QString();
    }
    const QString target = QFile::decodeName(pointer.mid(prefix.size()).trimmed());
    return target.isEmpty() ? QString() : QDir(workTree).absoluteFilePath(target);
}

bool isCommitId(const QByteArray &text)
{
    if (text.size() != 40 && text.size() != 64) { // SHA-1 or SHA-256
        return false;
    }
    for (const char c : text) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

GitHead parseHead(const QByteArray &line)
{
    GitHead head;
    if (isCommitId(line)) {
        head.name = QString::fromLatin1(line.left(7));
        head.detached = true;
        return head;
    }
    if (!line.startsWith("ref:")) {
        return head;
    }
    QString ref = QString::fromUtf8(line.mid(4).trimmed());
    if (ref == QStringLiteral("refs/heads/.invalid")) {
        return head; // reftable repositories keep the real HEAD in a binary table
    }
    for (const QString &prefix : {QStringLiteral("refs/heads/"), QStringLiteral("refs/")}) {
        if (ref.startsWith(prefix)) {
            ref.remove(0, prefix.size());
            break;
        }
    }
    head.name = ref;
    return head;
}

} // namespace

GitHead readGitHead(const QString &directory)
{
    if (directory.isEmpty()) {
        return GitHead();
    }

    QString path = QDir::cleanPath(QFileInfo(directory).absoluteFilePath());
    while (true) {
        const QString gitDir = gitDirectory(path);
        if (!gitDir.isEmpty()) {
            const QByteArray line = firstLine(QDir(gitDir).filePath(QStringLiteral("HEAD")));
            if (!line.isEmpty()) {
                return parseHead(line);
            }
        }

        // Like git, keep looking further up when ".git" is not a repository.
        const QString parent = QFileInfo(path).path();
        if (parent == path) {
            return GitHead();
        }
        path = parent;
    }
}

QString gitBadge(const GitHead &head)
{
    if (!head.isValid()) {
        return QString();
    }
    return QLatin1Char('(') + elideMiddle(displayText(head.name), kMaxBadgeLength) + QLatin1Char(')');
}

} // namespace Conjunction

#pragma once

#include <QString>

namespace Conjunction {

struct GitHead {
    QString name;          // "feat/daily-driver-polish", or a short commit id when detached
    bool detached = false;

    bool isValid() const { return !name.isEmpty(); }
    bool operator==(const GitHead &other) const { return name == other.name && detached == other.detached; }
    bool operator!=(const GitHead &other) const { return !(*this == other); }
};

// Reads what is checked out in the repository containing `directory`, from the files git itself
// writes. Never starts a process. Understands normal repositories and the ".git" pointer files of
// worktrees and submodules. Returns an invalid GitHead outside a repository.
GitHead readGitHead(const QString &directory);

// "(feat/daily-driver-polish)" for a tab title; empty outside a repository.
QString gitBadge(const GitHead &head);

} // namespace Conjunction

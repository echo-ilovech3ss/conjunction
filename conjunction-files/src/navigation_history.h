#pragma once

#include <QStringList>

// Where one tab has been. Visiting a folder drops whatever was ahead, like a browser.
struct NavigationHistory {
    static constexpr int kMaxEntries = 200;

    QStringList entries;
    int index = -1;

    QString current() const { return entries.value(index); }
    bool canGoBack() const { return index > 0; }
    bool canGoForward() const { return index >= 0 && index + 1 < entries.size(); }

    bool visit(const QString &path)
    {
        if (path.isEmpty() || (index >= 0 && current() == path)) return false;
        entries = entries.mid(0, index + 1);
        entries.append(path);
        if (entries.size() > kMaxEntries) entries.removeFirst();
        index = entries.size() - 1;
        return true;
    }

    bool back()
    {
        if (!canGoBack()) return false;
        --index;
        return true;
    }

    bool forward()
    {
        if (!canGoForward()) return false;
        ++index;
        return true;
    }
};

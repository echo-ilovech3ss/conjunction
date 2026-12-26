#pragma once

#include <QString>

namespace Conjunction {

// What pasting a piece of text into a shell would do.
struct PasteCheck {
    int commandLines = 0;   // non-blank lines
    bool runsImmediately = false; // has a line break, so the shell runs something without Enter
    bool usesSudo = false;  // one of the lines starts with sudo
    QString firstLine;      // first non-blank line, safe to display

    bool needsConfirmation() const { return runsImmediately; }
};

PasteCheck checkPaste(const QString &text);

} // namespace Conjunction

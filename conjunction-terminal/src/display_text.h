#pragma once

#include <QString>

namespace Conjunction {

// Makes text from outside (clipboard, directory and branch names) safe to show on one line:
// control and invisible formatting characters, including bidi overrides, become U+FFFD.
QString displayText(const QString &text);

// Shortens long text from the middle: "feat/daily…-polish".
QString elideMiddle(const QString &text, int maxLength);

} // namespace Conjunction

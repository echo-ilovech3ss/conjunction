#include "paste_safety.h"
#include "display_text.h"

#include <QStringList>

namespace Conjunction {

namespace {

constexpr int kMaxPreviewLength = 200;

bool startsWithSudo(const QString &line)
{
    static const QString sudo = QStringLiteral("sudo");
    return line.startsWith(sudo) && (line.size() == sudo.size() || line.at(sudo.size()).isSpace());
}

} // namespace

PasteCheck checkPaste(const QString &text)
{
    PasteCheck check;

    // A terminal sends both \n and \r as Enter.
    QString normalized = text;
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    check.runsImmediately = normalized.contains(QLatin1Char('\n'));

    const QStringList lines = normalized.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QString command = line.trimmed();
        if (command.isEmpty()) {
            continue;
        }
        if (check.commandLines == 0) {
            check.firstLine = displayText(command.left(kMaxPreviewLength));
        }
        check.usesSudo = check.usesSudo || startsWithSudo(command);
        ++check.commandLines;
    }
    return check;
}

} // namespace Conjunction

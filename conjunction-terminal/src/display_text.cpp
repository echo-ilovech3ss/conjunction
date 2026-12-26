#include "display_text.h"

namespace Conjunction {

QString displayText(const QString &text)
{
    QString shown = text;
    for (QChar &ch : shown) {
        if (ch == QLatin1Char('\t')) {
            ch = QLatin1Char(' ');
            continue;
        }
        switch (ch.category()) {
        case QChar::Other_Control:
        case QChar::Other_Format:
        case QChar::Separator_Line:
        case QChar::Separator_Paragraph:
            ch = QChar(QChar::ReplacementCharacter);
            break;
        default:
            break;
        }
    }
    return shown;
}

QString elideMiddle(const QString &text, int maxLength)
{
    if (text.size() <= maxLength || maxLength < 3) {
        return text;
    }
    const int tail = (maxLength - 1) / 2;
    const int head = maxLength - 1 - tail;
    return text.left(head) + QChar(0x2026) + text.right(tail);
}

} // namespace Conjunction

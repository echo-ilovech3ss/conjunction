#pragma once

#include <QDateTime>
#include <QList>
#include <QPair>
#include <QString>
#include <optional>

// Quick Search answers that need no lookup: unit conversion and world time.
// Pure functions of the typed text, so nothing here touches the disk or the network
// (time zones come from the system's own tz database).
namespace Spotlight {

struct Answer {
    QString title;    // the result itself, shown large
    QString subtitle; // what was asked, in words
    QString formula;
    QString copyText;
    QList<QPair<QString, QString>> facts;
};

QString groupDigits(const QString &number);
QString formatNumber(double value);

std::optional<Answer> convertUnits(const QString &query);
std::optional<Answer> worldTime(const QString &query, const QDateTime &now = QDateTime::currentDateTime());

} // namespace Spotlight

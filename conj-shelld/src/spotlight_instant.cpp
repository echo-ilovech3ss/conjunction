#include "spotlight_instant.h"

#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>
#include <algorithm>
#include <cmath>

namespace Spotlight {

// ---------------------------------------------------------------- Numbers

QString groupDigits(const QString &number)
{
    QString out = number;
    const int first = (out.startsWith(QLatin1Char('-')) || out.startsWith(QLatin1Char('+'))) ? 1 : 0;
    int end = first;
    while (end < out.size() && out.at(end).isDigit()) ++end;
    for (int i = end - 3; i > first; i -= 3) out.insert(i, QLatin1Char(','));
    return out;
}

QString formatNumber(double value)
{
    if (!std::isfinite(value)) return QString();
    const double size = std::abs(value);
    if (size == 0.0) return QStringLiteral("0");
    if (size >= 1e15 || size < 1e-6) return QString::number(value, 'g', 6);
    // Six significant digits, but never fewer than two decimals.
    const int decimals = qBound(2, 5 - int(std::floor(std::log10(size))), 12);
    QString text = QString::number(value, 'f', decimals);
    while (text.endsWith(QLatin1Char('0'))) text.chop(1);
    if (text.endsWith(QLatin1Char('.'))) text.chop(1);
    return groupDigits(text);
}

namespace {

// "2.5", "2,5", "1,234.5" and "1,00,000" all mean what they look like.
bool parseNumber(QString text, double &out)
{
    static const QRegularExpression grouped(QStringLiteral(R"(^[+-]?\d{1,3}(?:,\d{2,3})*,\d{3}(?:\.\d+)?$)"));
    if (text.contains(QLatin1Char(','))) {
        if (grouped.match(text).hasMatch()) text.remove(QLatin1Char(','));
        else if (text.count(QLatin1Char(',')) == 1 && !text.contains(QLatin1Char('.')))
            text.replace(QLatin1Char(','), QLatin1Char('.'));
        else return false;
    }
    bool ok = false;
    out = text.toDouble(&ok);
    return ok && std::isfinite(out);
}

QString clean(const QString &query)
{
    QString text = query.simplified().toLower();
    while (text.endsWith(QLatin1Char('?'))) text.chop(1);
    return text.trimmed();
}

// "10 km to" is still being typed; answer it as "10 km".
QString withoutTrailingConnector(const QString &text)
{
    static const QRegularExpression trailing(QStringLiteral(R"(\s*(?:\s(?:to|in|into|as)|->|→|=)$)"));
    QString out = text;
    return out.remove(trailing).trimmed();
}

// ---------------------------------------------------------------- Units

enum class Kind { Length, Weight, Temperature, Data, Speed };

struct Unit {
    Kind kind;
    const char *symbol;
    const char *plural;
    double factor; // base value = (value + offset) * factor
    double offset;
    const char *names;  // everything people type for it, "|"-separated
    const char *target; // what a bare "10 km" converts to
};

const Unit kUnits[] = {
    {Kind::Length, "mm", "Millimeters", 0.001, 0, "mm|millimeter|millimeters|millimetre|millimetres", "in"},
    {Kind::Length, "cm", "Centimeters", 0.01, 0, "cm|cms|centimeter|centimeters|centimetre|centimetres", "in"},
    {Kind::Length, "m", "Meters", 1, 0, "m|meter|meters|metre|metres", "ft"},
    {Kind::Length, "km", "Kilometers", 1000, 0, "km|kms|kilometer|kilometers|kilometre|kilometres", "mi"},
    {Kind::Length, "in", "Inches", 0.0254, 0, "in|inch|inches|\"|″", "cm"},
    {Kind::Length, "ft", "Feet", 0.3048, 0, "ft|foot|feet|'|′", "m"},
    {Kind::Length, "yd", "Yards", 0.9144, 0, "yd|yds|yard|yards", "m"},
    {Kind::Length, "mi", "Miles", 1609.344, 0, "mi|mile|miles", "km"},

    {Kind::Weight, "g", "Grams", 1, 0, "g|gm|gms|gram|grams|gramme|grammes", "oz"},
    {Kind::Weight, "kg", "Kilograms", 1000, 0, "kg|kgs|kilo|kilos|kilogram|kilograms", "lb"},
    {Kind::Weight, "oz", "Ounces", 28.349523125, 0, "oz|ounce|ounces", "g"},
    {Kind::Weight, "lb", "Pounds", 453.59237, 0, "lb|lbs|pound|pounds", "kg"},

    {Kind::Temperature, "°C", "Celsius", 1, 273.15, "c|celsius|centigrade", "°F"},
    {Kind::Temperature, "°F", "Fahrenheit", 5.0 / 9.0, 459.67, "f|fahrenheit", "°C"},
    {Kind::Temperature, "K", "Kelvin", 1, 0, "k|kelvin|kelvins", "°C"},

    {Kind::Data, "B", "Bytes", 1, 0, "b|byte|bytes", "KB"},
    {Kind::Data, "KB", "Kilobytes", 1e3, 0, "kb|kilobyte|kilobytes", "KiB"},
    {Kind::Data, "MB", "Megabytes", 1e6, 0, "mb|megabyte|megabytes", "MiB"},
    {Kind::Data, "GB", "Gigabytes", 1e9, 0, "gb|gigabyte|gigabytes", "GiB"},
    {Kind::Data, "TB", "Terabytes", 1e12, 0, "tb|terabyte|terabytes", "GiB"},
    {Kind::Data, "KiB", "Kibibytes", 1024.0, 0, "kib|kibibyte|kibibytes", "KB"},
    {Kind::Data, "MiB", "Mebibytes", 1048576.0, 0, "mib|mebibyte|mebibytes", "MB"},
    {Kind::Data, "GiB", "Gibibytes", 1073741824.0, 0, "gib|gibibyte|gibibytes", "GB"},
    {Kind::Data, "TiB", "Tebibytes", 1099511627776.0, 0, "tib|tebibyte|tebibytes", "TB"},

    {Kind::Speed, "km/h", "Kilometers per hour", 1.0 / 3.6, 0,
     "km/h|kmh|kph|kmph|kmhr|km/hr|kilometers per hour|kilometres per hour", "mph"},
    {Kind::Speed, "mph", "Miles per hour", 0.44704, 0, "mph|mi/h|miles per hour", "km/h"},
    {Kind::Speed, "m/s", "Meters per second", 1, 0, "m/s|mps|meters per second|metres per second", "km/h"},
};

const Unit *unitBySymbol(const char *symbol)
{
    for (const Unit &unit : kUnits) {
        if (qstrcmp(unit.symbol, symbol) == 0) return &unit;
    }
    return nullptr;
}

const Unit *findUnit(const QString &typed)
{
    static const QHash<QString, const Unit *> byName = [] {
        QHash<QString, const Unit *> map;
        for (const Unit &unit : kUnits) {
            const QStringList names = QString::fromUtf8(unit.names).split(QLatin1Char('|'));
            for (const QString &name : names) map.insert(name, &unit);
        }
        return map;
    }();
    static const QRegularExpression degrees(QStringLiteral(R"(^(?:°|deg(?:ree)?s?\b\.?)\s*)"));
    QString name = typed.trimmed();
    const QString bare = QString(name).remove(degrees);
    const Unit *unit = byName.value(bare);
    // "20 degrees" alone, or "20 degrees m", is not a temperature.
    if (unit && bare != name && unit->kind != Kind::Temperature) return nullptr;
    return unit;
}

double toBase(const Unit &unit, double value) { return (value + unit.offset) * unit.factor; }

double convert(double value, const Unit &from, const Unit &to)
{
    const double result = toBase(from, value) / to.factor - to.offset;
    // The offsets leave noise like 5.7e-14 where the answer is exactly 0.
    return from.kind == Kind::Temperature ? std::round(result * 1e9) / 1e9 : result;
}

QString withUnit(double value, const Unit &unit)
{
    // Nobody reads a thermometer past hundredths.
    if (unit.kind == Kind::Temperature) value = std::round(value * 100) / 100;
    return formatNumber(value) + QLatin1Char(' ') + QString::fromUtf8(unit.symbol);
}

QString formulaFor(const Unit &from, const Unit &to)
{
    if (from.kind != Kind::Temperature) {
        const double rate = from.factor / to.factor;
        // "1 TB = 1,000,000,000,000 B" reads better than "1 B = 1e-12 TB".
        return rate < 1e-4 ? QStringLiteral("1 %1 = %2").arg(QString::fromUtf8(to.symbol), withUnit(1 / rate, from))
                           : QStringLiteral("1 %1 = %2").arg(QString::fromUtf8(from.symbol), withUnit(rate, to));
    }
    const QByteArray pair = QByteArray(from.symbol) + '>' + to.symbol;
    if (pair == "°C>°F") return QStringLiteral("°C × 9/5 + 32");
    if (pair == "°F>°C") return QStringLiteral("(°F − 32) × 5/9");
    if (pair == "°C>K") return QStringLiteral("°C + 273.15");
    if (pair == "K>°C") return QStringLiteral("K − 273.15");
    if (pair == "°F>K") return QStringLiteral("(°F − 32) × 5/9 + 273.15");
    if (pair == "K>°F") return QStringLiteral("(K − 273.15) × 9/5 + 32");
    return QString();
}

std::optional<Answer> answerFor(double value, const Unit &from, const Unit &to, const QString &asked)
{
    if (from.kind != to.kind) return std::nullopt;
    if (from.kind == Kind::Temperature && toBase(from, value) < -1e-9) return std::nullopt; // below absolute zero

    const double result = convert(value, from, to);
    Answer answer;
    answer.title = withUnit(result, to);
    answer.subtitle = asked + QStringLiteral(" = ") + answer.title;
    answer.formula = formulaFor(from, to);
    // Pasting into a spreadsheet or a form: no thousands separators.
    answer.copyText = QString(answer.title).remove(QLatin1Char(','));

    if (qstrcmp(to.symbol, "ft") == 0 && result >= 1) {
        double feet = std::floor(result);
        double inches = std::round((result - feet) * 12 * 10) / 10;
        if (inches >= 12) { ++feet; inches = 0; }
        answer.facts.append({QStringLiteral("Feet and inches"),
                             QStringLiteral("%1′ %2″").arg(formatNumber(feet), formatNumber(inches))});
    }
    // The same amount in the other units, the easiest to read first (10 km is better
    // told in meters than in millimeters).
    QList<QPair<double, const Unit *>> others;
    for (const Unit &other : kUnits) {
        if (other.kind != from.kind || &other == &from || &other == &to) continue;
        const double size = std::abs(convert(value, from, other));
        others.append({size > 0 ? std::abs(std::log10(size)) : 0.0, &other});
    }
    std::stable_sort(others.begin(), others.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &[distance, other] : others) {
        if (answer.facts.size() >= 4 || distance > 9) break;
        answer.facts.append({QString::fromUtf8(other->plural), withUnit(convert(value, from, *other), *other)});
    }
    return answer;
}

} // namespace

std::optional<Answer> convertUnits(const QString &query)
{
    const QString text = clean(query);
    if (text.size() < 2 || text.size() > 80) return std::nullopt;
    const QChar start = text.at(0);
    if (!start.isDigit() && start != QLatin1Char('-') && start != QLatin1Char('+') && start != QLatin1Char('.'))
        return std::nullopt;

    // 5'11", 5 ft 11 in to cm
    static const QRegularExpression feetInches(QStringLiteral(
        R"re(^(\d+)\s*(?:ft|feet|foot|'|′)\s*(\d+(?:\.\d+)?)\s*(?:inches|inch|in|"|″|'')?(?:\s*(?:\b(?:to|in|into|as)\s|->|→|=)\s*(.+))?$)re"));
    if (const auto m = feetInches.match(withoutTrailingConnector(text)); m.hasMatch()) {
        const double feet = m.captured(1).toDouble();
        const double inches = m.captured(2).toDouble();
        const Unit *to = m.captured(3).isEmpty() ? unitBySymbol("cm") : findUnit(m.captured(3));
        if (!to || inches >= 12) return std::nullopt;
        return answerFor(feet * 12 + inches, *unitBySymbol("in"), *to,
                         QStringLiteral("%1′ %2″").arg(formatNumber(feet), formatNumber(inches)));
    }

    static const QRegularExpression amount(QStringLiteral(R"(^([+-]?[\d.,]+(?:e[+-]?\d+)?)\s*(.+)$)"));
    const auto m = amount.match(text);
    double value = 0;
    if (!m.hasMatch() || !parseNumber(m.captured(1), value)) return std::nullopt;

    const QString rest = m.captured(2);
    const Unit *from = nullptr;
    const Unit *to = nullptr;
    static const QRegularExpression connector(QStringLiteral(R"(^(.+?)\s*(?:\s(?:to|in|into|as)\s|->|→|=)\s*(.+)$)"));
    if (const auto parts = connector.match(rest); parts.hasMatch()) {
        from = findUnit(parts.captured(1));
        to = findUnit(parts.captured(2));
        if (!from || !to) return std::nullopt;
    } else {
        from = findUnit(rest);
        if (!from) from = findUnit(withoutTrailingConnector(rest));
        if (!from) return std::nullopt;
        to = unitBySymbol(from->target);
    }
    return answerFor(value, *from, *to, withUnit(value, *from));
}

// ---------------------------------------------------------------- World time

namespace {

struct Zone {
    QString name;     // "Tokyo", "EST"
    QString code;     // fixed abbreviation, empty when the zone decides
    QTimeZone tz;
    QString seasonal; // place whose clocks may currently differ from a fixed abbreviation
};

// An abbreviation names one fixed offset: "EST" is UTC-5 in July too.
struct Abbreviation { const char *code; int minutes; const char *place; const char *iana; };
const Abbreviation kAbbreviations[] = {
    {"utc", 0, "", ""},
    {"gmt", 0, "London", "Europe/London"},       {"bst", 60, "London", "Europe/London"},
    {"ist", 330, "", ""},
    {"est", -300, "New York", "America/New_York"}, {"edt", -240, "New York", "America/New_York"},
    {"cst", -360, "Chicago", "America/Chicago"},   {"cdt", -300, "Chicago", "America/Chicago"},
    {"mst", -420, "Denver", "America/Denver"},     {"mdt", -360, "Denver", "America/Denver"},
    {"pst", -480, "Los Angeles", "America/Los_Angeles"}, {"pdt", -420, "Los Angeles", "America/Los_Angeles"},
    {"cet", 60, "Berlin", "Europe/Berlin"},      {"cest", 120, "Berlin", "Europe/Berlin"},
    {"eet", 120, "Athens", "Europe/Athens"},     {"eest", 180, "Athens", "Europe/Athens"},
    {"msk", 180, "", ""},  {"gst", 240, "", ""}, {"pkt", 300, "", ""},
    {"sgt", 480, "", ""},  {"hkt", 480, "", ""}, {"jst", 540, "", ""}, {"kst", 540, "", ""},
    {"aest", 600, "Sydney", "Australia/Sydney"}, {"aedt", 660, "Sydney", "Australia/Sydney"},
};

// Names people type that are not the city in an IANA id. Everything else ("tokyo",
// "new york", "sao paulo") is found through the tz database itself.
struct Place { const char *typed; const char *shown; const char *iana; };
const Place kPlaces[] = {
    {"sf", "San Francisco", "America/Los_Angeles"}, {"san francisco", "San Francisco", "America/Los_Angeles"},
    {"la", "Los Angeles", "America/Los_Angeles"},   {"seattle", "Seattle", "America/Los_Angeles"},
    {"san diego", "San Diego", "America/Los_Angeles"}, {"san jose", "San Jose", "America/Los_Angeles"},
    {"las vegas", "Las Vegas", "America/Los_Angeles"}, {"california", "California", "America/Los_Angeles"},
    {"pt", "Pacific Time", "America/Los_Angeles"},  {"pacific", "Pacific Time", "America/Los_Angeles"},
    {"mt", "Mountain Time", "America/Denver"},      {"mountain", "Mountain Time", "America/Denver"},
    {"ct", "Central Time", "America/Chicago"},      {"central", "Central Time", "America/Chicago"},
    {"austin", "Austin", "America/Chicago"},        {"dallas", "Dallas", "America/Chicago"},
    {"houston", "Houston", "America/Chicago"},      {"texas", "Texas", "America/Chicago"},
    {"et", "Eastern Time", "America/New_York"},     {"eastern", "Eastern Time", "America/New_York"},
    {"nyc", "New York", "America/New_York"},        {"ny", "New York", "America/New_York"},
    {"boston", "Boston", "America/New_York"},       {"washington", "Washington, DC", "America/New_York"},
    {"washington dc", "Washington, DC", "America/New_York"}, {"dc", "Washington, DC", "America/New_York"},
    {"miami", "Miami", "America/New_York"},         {"atlanta", "Atlanta", "America/New_York"},
    {"philadelphia", "Philadelphia", "America/New_York"}, {"montreal", "Montreal", "America/Toronto"},
    {"rio", "Rio de Janeiro", "America/Sao_Paulo"}, {"rio de janeiro", "Rio de Janeiro", "America/Sao_Paulo"},
    {"uk", "United Kingdom", "Europe/London"},      {"england", "England", "Europe/London"},
    {"manchester", "Manchester", "Europe/London"},  {"edinburgh", "Edinburgh", "Europe/London"},
    {"ireland", "Ireland", "Europe/Dublin"},        {"france", "France", "Europe/Paris"},
    {"germany", "Germany", "Europe/Berlin"},        {"munich", "Munich", "Europe/Berlin"},
    {"frankfurt", "Frankfurt", "Europe/Berlin"},    {"hamburg", "Hamburg", "Europe/Berlin"},
    {"spain", "Spain", "Europe/Madrid"},            {"barcelona", "Barcelona", "Europe/Madrid"},
    {"italy", "Italy", "Europe/Rome"},              {"milan", "Milan", "Europe/Rome"},
    {"geneva", "Geneva", "Europe/Zurich"},          {"netherlands", "Netherlands", "Europe/Amsterdam"},
    {"kyiv", "Kyiv", "Europe/Kiev"},                {"uae", "United Arab Emirates", "Asia/Dubai"},
    {"abu dhabi", "Abu Dhabi", "Asia/Dubai"},       {"israel", "Israel", "Asia/Jerusalem"},
    {"tel aviv", "Tel Aviv", "Asia/Jerusalem"},     {"pakistan", "Pakistan", "Asia/Karachi"},
    {"lahore", "Lahore", "Asia/Karachi"},           {"nepal", "Nepal", "Asia/Kathmandu"},
    {"bangladesh", "Bangladesh", "Asia/Dhaka"},     {"india", "India", "Asia/Kolkata"},
    {"delhi", "Delhi", "Asia/Kolkata"},             {"new delhi", "New Delhi", "Asia/Kolkata"},
    {"mumbai", "Mumbai", "Asia/Kolkata"},           {"bangalore", "Bengaluru", "Asia/Kolkata"},
    {"bengaluru", "Bengaluru", "Asia/Kolkata"},     {"chennai", "Chennai", "Asia/Kolkata"},
    {"hyderabad", "Hyderabad", "Asia/Kolkata"},     {"pune", "Pune", "Asia/Kolkata"},
    {"kolkata", "Kolkata", "Asia/Kolkata"},         {"china", "China", "Asia/Shanghai"},
    {"beijing", "Beijing", "Asia/Shanghai"},        {"shenzhen", "Shenzhen", "Asia/Shanghai"},
    {"japan", "Japan", "Asia/Tokyo"},               {"osaka", "Osaka", "Asia/Tokyo"},
    {"kyoto", "Kyoto", "Asia/Tokyo"},               {"korea", "South Korea", "Asia/Seoul"},
    {"south korea", "South Korea", "Asia/Seoul"},   {"hanoi", "Hanoi", "Asia/Bangkok"},
    {"canberra", "Canberra", "Australia/Sydney"},   {"new zealand", "New Zealand", "Pacific/Auckland"},
    {"wellington", "Wellington", "Pacific/Auckland"}, {"hawaii", "Hawaii", "Pacific/Honolulu"},
    // Repeated from the tz database so that a half-typed name finds the likely city first.
    {"tokyo", "Tokyo", "Asia/Tokyo"},               {"london", "London", "Europe/London"},
    {"paris", "Paris", "Europe/Paris"},             {"berlin", "Berlin", "Europe/Berlin"},
    {"new york", "New York", "America/New_York"},   {"los angeles", "Los Angeles", "America/Los_Angeles"},
    {"chicago", "Chicago", "America/Chicago"},      {"toronto", "Toronto", "America/Toronto"},
    {"dubai", "Dubai", "Asia/Dubai"},               {"singapore", "Singapore", "Asia/Singapore"},
    {"sydney", "Sydney", "Australia/Sydney"},       {"hong kong", "Hong Kong", "Asia/Hong_Kong"},
};

Zone zoneAt(const char *shown, const char *iana)
{
    return {QString::fromUtf8(shown), QString(), QTimeZone(QByteArray(iana)), QString()};
}

std::optional<Zone> findZone(const QString &typed, bool acceptPrefix)
{
    QString name = typed;
    name.remove(QLatin1Char('.')).remove(QLatin1Char(','));
    name = name.simplified();
    if (name.isEmpty() || name.size() > 40) return std::nullopt;

    static const QRegularExpression offset(QStringLiteral(R"(^(?:utc|gmt)\s*([+-])\s*(\d{1,2})(?::?(\d{2}))?$)"));
    if (const auto m = offset.match(QString(name).replace(QChar(0x2212), QLatin1Char('-'))); m.hasMatch()) {
        const int minutes = m.captured(2).toInt() * 60 + m.captured(3).toInt();
        if (minutes > 14 * 60 || m.captured(3).toInt() > 59) return std::nullopt;
        const QString code = QStringLiteral("UTC%1%2").arg(m.captured(1), m.captured(2))
                             + (m.captured(3).isEmpty() ? QString() : QLatin1Char(':') + m.captured(3));
        return Zone{code, code, QTimeZone((m.captured(1) == QLatin1String("-") ? -minutes : minutes) * 60), QString()};
    }
    for (const Abbreviation &a : kAbbreviations) {
        if (name == QLatin1String(a.code)) {
            const QString code = name.toUpper();
            return Zone{code, code, a.minutes == 0 ? QTimeZone::utc() : QTimeZone(a.minutes * 60),
                        *a.place ? QString::fromLatin1(a.place) + QLatin1Char('|') + QLatin1String(a.iana) : QString()};
        }
    }
    for (const Place &p : kPlaces) {
        if (name == QLatin1String(p.typed)) return zoneAt(p.shown, p.iana);
    }

    static const QHash<QString, QByteArray> tzCities = [] {
        QHash<QString, QByteArray> map;
        const QList<QByteArray> ids = QTimeZone::availableTimeZoneIds();
        for (const QByteArray &id : ids) {
            // Only "Area/City" ids; "Etc/GMT+5" has the opposite sign to what it says.
            if (!id.contains('/') || id.startsWith("Etc/") || id.startsWith("SystemV/")) continue;
            const QString city = QString::fromLatin1(id.mid(id.lastIndexOf('/') + 1)).replace(QLatin1Char('_'), QLatin1Char(' '));
            map.insert(city.toLower(), id);
        }
        return map;
    }();
    if (const auto it = tzCities.constFind(name); it != tzCities.constEnd()) {
        const QByteArray &id = it.value();
        const QByteArray city = QByteArray(id.mid(id.lastIndexOf('/') + 1)).replace('_', ' ');
        return zoneAt(city.constData(), id.constData());
    }
    if (acceptPrefix && name.size() >= 3) {
        for (const Place &p : kPlaces) {
            if (QLatin1String(p.typed).startsWith(name)) return zoneAt(p.shown, p.iana);
        }
    }
    return std::nullopt;
}

QString clockText(const QDateTime &t) { return QLocale::c().toString(t.time(), QStringLiteral("h:mm AP")); }
QString dayText(const QDateTime &t) { return QLocale::c().toString(t.date(), QStringLiteral("ddd, MMM d")); }

QString offsetText(int seconds)
{
    if (seconds == 0) return QStringLiteral("UTC");
    const int minutes = std::abs(seconds) / 60;
    QString text = (seconds < 0 ? QStringLiteral("UTC−%1") : QStringLiteral("UTC+%1")).arg(minutes / 60);
    if (minutes % 60) text += QStringLiteral(":%1").arg(minutes % 60, 2, 10, QLatin1Char('0'));
    return text;
}

// "JST"; zones without a letter abbreviation (tzdata says "+04") get "UTC+4".
QString codeText(const Zone &zone, const QDateTime &t)
{
    if (!zone.code.isEmpty()) return zone.code;
    const QString code = zone.tz.abbreviation(t);
    return !code.isEmpty() && code.at(0).isLetter() ? code : offsetText(t.offsetFromUtc());
}

QString codeAndOffset(const Zone &zone, const QDateTime &t)
{
    const QString code = codeText(zone, t);
    const QString offset = offsetText(t.offsetFromUtc());
    return code.startsWith(QLatin1String("UTC")) ? offset : QStringLiteral("%1 (%2)").arg(code, offset);
}

QString differenceText(int seconds)
{
    if (seconds == 0) return QStringLiteral("Same time");
    const int minutes = std::abs(seconds) / 60;
    QStringList parts;
    if (minutes / 60) parts << QStringLiteral("%1h").arg(minutes / 60);
    if (minutes % 60) parts << QStringLiteral("%1m").arg(minutes % 60);
    return parts.join(QLatin1Char(' ')) + (seconds > 0 ? QStringLiteral(" ahead") : QStringLiteral(" behind"));
}

// "3pm EST" in July is an hour off from what New York clocks show. Say so.
void addSeasonalNote(Answer &answer, const Zone &zone, const QDateTime &t)
{
    if (zone.seasonal.isEmpty()) return;
    const QString place = zone.seasonal.section(QLatin1Char('|'), 0, 0);
    const QTimeZone tz(zone.seasonal.section(QLatin1Char('|'), 1).toLatin1());
    if (!tz.isValid() || tz.offsetFromUtc(t) == t.offsetFromUtc()) return;
    answer.facts.append({QStringLiteral("Note"),
                         QStringLiteral("%1 uses %2 on this date").arg(place, tz.abbreviation(t))});
}

std::optional<Answer> timeNow(const Zone &zone, const QDateTime &now)
{
    if (!zone.tz.isValid()) return std::nullopt;
    const QDateTime there = now.toTimeZone(zone.tz);
    const QString difference = differenceText(there.offsetFromUtc() - now.offsetFromUtc());
    Answer answer;
    answer.title = clockText(there);
    answer.subtitle = QStringLiteral("%1 • %2 • %3").arg(zone.name, dayText(there), difference);
    answer.formula = QStringLiteral("Time in %1").arg(zone.name);
    answer.copyText = QStringLiteral("%1 %2").arg(answer.title, codeText(zone, there));
    answer.facts = {{QStringLiteral("Date"), dayText(there)},
                    {QStringLiteral("Time zone"), codeAndOffset(zone, there)},
                    {QStringLiteral("From you"), difference},
                    {QStringLiteral("Your time"), clockText(now)}};
    addSeasonalNote(answer, zone, there);
    return answer;
}

std::optional<Answer> timeBetween(QTime time, const Zone &from, const Zone &to, const QDateTime &now)
{
    if (!from.tz.isValid() || !to.tz.isValid()) return std::nullopt;
    const QDateTime source(now.toTimeZone(from.tz).date(), time, from.tz);
    if (!source.isValid()) return std::nullopt;
    const QDateTime target = source.toTimeZone(to.tz);
    const int shift = target.offsetFromUtc() - source.offsetFromUtc();
    const qint64 days = source.date().daysTo(target.date());
    const QString day = days > 0 ? QStringLiteral("next day") : days < 0 ? QStringLiteral("previous day") : QString();
    const QString asked = QStringLiteral("%1 %2").arg(clockText(source), codeText(from, source));

    Answer answer;
    answer.title = clockText(target);
    answer.subtitle = QStringLiteral("%1 in %2").arg(asked, to.name) + (day.isEmpty() ? QString() : QStringLiteral(" • ") + day);
    answer.copyText = QStringLiteral("%1 %2").arg(answer.title, codeText(to, target));
    answer.formula = asked + QStringLiteral(" → ") + answer.copyText;
    answer.facts = {{QStringLiteral("From"), QStringLiteral("%1, %2").arg(clockText(source), dayText(source))},
                    {QStringLiteral("To"), QStringLiteral("%1, %2").arg(clockText(target), dayText(target))},
                    {QStringLiteral("Time zones"), QStringLiteral("%1 → %2").arg(offsetText(source.offsetFromUtc()),
                                                                                  offsetText(target.offsetFromUtc()))},
                    {QStringLiteral("Difference"), shift == 0 ? differenceText(0)
                         : QStringLiteral("%1 is %2").arg(codeText(to, target), differenceText(shift))}};
    addSeasonalNote(answer, from, source);
    addSeasonalNote(answer, to, target);
    return answer;
}

} // namespace

std::optional<Answer> worldTime(const QString &query, const QDateTime &now)
{
    const QString text = clean(query);
    if (text.size() < 5 || text.size() > 80) return std::nullopt;

    // "time in tokyo", "what time is it in sf", "now in utc", "tokyo time"
    static const QRegularExpression asksNow(QStringLiteral(
        R"(^(?:what time is it|(?:what(?:'s|’s| is) )?(?:the )?(?:current |local )?time|now)\s+(in\s+|at\s+)?(.+)$)"));
    static const QRegularExpression timeLast(QStringLiteral(R"(^(.+)\s+time$)"));
    if (const auto m = asksNow.match(text); m.hasMatch()) {
        const auto zone = findZone(m.captured(2), !m.captured(1).isEmpty());
        return zone ? timeNow(*zone, now) : std::nullopt;
    }
    if (const auto m = timeLast.match(text); m.hasMatch()) {
        const auto zone = findZone(m.captured(1), false);
        return zone ? timeNow(*zone, now) : std::nullopt;
    }

    // "3pm est in ist", "15:30 utc to tokyo", "9am london", "noon in sf"
    static const QRegularExpression clock(QStringLiteral(
        R"(^(?:(\d{1,2})(?:[:.](\d{2}))?\s*(am|pm|a\.m\.?|p\.m\.?)|(\d{1,2}):(\d{2})|(noon|midnight))\s+(.+)$)"));
    const auto m = clock.match(text);
    if (!m.hasMatch()) return std::nullopt;
    int hour = 0;
    int minute = 0;
    if (!m.captured(3).isEmpty()) {
        hour = m.captured(1).toInt();
        minute = m.captured(2).toInt();
        if (hour < 1 || hour > 12) return std::nullopt;
        hour = hour % 12 + (m.captured(3).startsWith(QLatin1Char('p')) ? 12 : 0);
    } else if (!m.captured(4).isEmpty()) {
        hour = m.captured(4).toInt();
        minute = m.captured(5).toInt();
    } else {
        hour = m.captured(6) == QLatin1String("noon") ? 12 : 0;
    }
    const QTime time(hour, minute);
    if (!time.isValid()) return std::nullopt;

    const Zone here{QStringLiteral("your time"), QString(), now.timeZone(), QString()};
    static const QRegularExpression places(QStringLiteral(R"(^(?:(.+?)\s+)?(?:to|in|into|as)\s+(.+)$)"));
    if (const auto p = places.match(m.captured(7)); p.hasMatch()) {
        const auto from = p.captured(1).isEmpty() ? std::optional<Zone>(here) : findZone(p.captured(1), false);
        const auto to = findZone(p.captured(2), true);
        return from && to ? timeBetween(time, *from, *to, now) : std::nullopt;
    }
    const auto from = findZone(withoutTrailingConnector(m.captured(7)), false);
    return from ? timeBetween(time, *from, here, now) : std::nullopt;
}

} // namespace Spotlight

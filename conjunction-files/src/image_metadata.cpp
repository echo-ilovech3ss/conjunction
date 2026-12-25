#include "image_metadata.h"

#include <QDateTime>
#include <QFile>
#include <QImageReader>
#include <QLocale>
#include <QtEndian>

namespace {

// A TIFF block in either byte order. Reads outside it give 0 instead of failing.
class Tiff {
public:
    explicit Tiff(const QByteArray &data) : m_data(data), m_big(data.startsWith("MM")) {}

    bool valid() const { return (m_data.startsWith("II") || m_big) && u16(2) == 42; }
    quint16 u16(quint32 at) const
    {
        if (!fits(at, 2)) return 0;
        const char *p = m_data.constData() + at;
        return m_big ? qFromBigEndian<quint16>(p) : qFromLittleEndian<quint16>(p);
    }
    quint32 u32(quint32 at) const
    {
        if (!fits(at, 4)) return 0;
        const char *p = m_data.constData() + at;
        return m_big ? qFromBigEndian<quint32>(p) : qFromLittleEndian<quint32>(p);
    }

    // Position of a tag's 12-byte record in the folder at `folder`, or 0.
    quint32 find(quint32 folder, quint16 tag) const
    {
        if (folder < 8 || !fits(folder, 2)) return 0;
        const quint32 count = qMin<quint32>(u16(folder), 512);
        for (quint32 i = 0; i < count; ++i) {
            const quint32 record = folder + 2 + i * 12;
            if (!fits(record, 12)) return 0;
            if (u16(record) == tag) return record;
        }
        return 0;
    }
    QString text(quint32 record) const
    {
        if (!record || u16(record + 2) != 2) return QString();
        const quint32 length = u32(record + 4);
        const quint32 at = length <= 4 ? record + 8 : u32(record + 8);
        if (length == 0 || length > 256 || !fits(at, length)) return QString();
        QByteArray raw = m_data.mid(at, length);
        if (raw.contains('\0')) raw.truncate(raw.indexOf('\0'));
        QString out;
        for (const QChar c : QString::fromUtf8(raw)) {
            if (c.isPrint()) out.append(c);
        }
        return out.simplified().left(64);
    }
    double fraction(quint32 record) const
    {
        if (!record || u16(record + 2) != 5) return 0;
        const quint32 at = u32(record + 8);
        const quint32 below = u32(at + 4);
        return fits(at, 8) && below ? double(u32(at)) / below : 0;
    }

private:
    bool fits(quint32 at, quint32 length) const { return quint64(at) + length <= quint64(m_data.size()); }
    QByteArray m_data;
    bool m_big;
};

QByteArray exifBlock(const QByteArray &jpeg)
{
    if (!jpeg.startsWith("\xff\xd8")) return QByteArray();
    qsizetype at = 2;
    while (at + 4 <= jpeg.size() && quint8(jpeg[at]) == 0xff) {
        const quint8 marker = quint8(jpeg[at + 1]);
        if (marker == 0xda || marker == 0xd9) break; // the picture itself starts here
        const qsizetype length = qFromBigEndian<quint16>(jpeg.constData() + at + 2);
        if (length < 2) break;
        if (marker == 0xe1 && jpeg.mid(at + 4, 6) == QByteArray("Exif\0\0", 6)) return jpeg.mid(at + 10, length - 8);
        at += 2 + length;
    }
    return QByteArray();
}

QString shortNumber(double value) { return QLocale().toString(value, 'g', 3); }

} // namespace

namespace ImageMetadata {

QVariantMap readExif(const QByteArray &jpegStart)
{
    QVariantMap out;
    const Tiff tiff(exifBlock(jpegStart));
    if (!tiff.valid()) return out;
    const quint32 main = tiff.u32(4);
    const quint32 photoRecord = tiff.find(main, 0x8769);
    const quint32 photo = photoRecord ? tiff.u32(photoRecord + 8) : 0;

    const QString make = tiff.text(tiff.find(main, 0x010f));
    const QString model = tiff.text(tiff.find(main, 0x0110));
    // Many cameras repeat the maker in the model: "Canon" + "Canon EOS R5".
    const QString camera = model.startsWith(make.section(QLatin1Char(' '), 0, 0), Qt::CaseInsensitive)
        ? model : QStringLiteral("%1 %2").arg(make, model).trimmed();
    if (!camera.isEmpty()) out[QStringLiteral("camera")] = camera;

    const QString lens = tiff.text(tiff.find(photo, 0xa434));
    if (!lens.isEmpty()) out[QStringLiteral("lens")] = lens;

    const QDateTime taken = QDateTime::fromString(tiff.text(tiff.find(photo, 0x9003)), QStringLiteral("yyyy:MM:dd HH:mm:ss"));
    if (taken.isValid()) out[QStringLiteral("taken")] = QLocale().toString(taken, QStringLiteral("d MMM yyyy, HH:mm"));

    QStringList exposure;
    const double aperture = tiff.fraction(tiff.find(photo, 0x829d));
    const double seconds = tiff.fraction(tiff.find(photo, 0x829a));
    const double focal = tiff.fraction(tiff.find(photo, 0x920a));
    const quint32 iso = tiff.find(photo, 0x8827);
    if (focal > 0 && focal < 10000) exposure << QStringLiteral("%1 mm").arg(shortNumber(focal));
    if (aperture > 0 && aperture < 1000) exposure << QStringLiteral("ƒ/%1").arg(shortNumber(aperture));
    if (seconds > 0 && seconds < 1) exposure << QStringLiteral("1/%1 s").arg(qRound64(1 / seconds));
    else if (seconds >= 1 && seconds < 100000) exposure << QStringLiteral("%1 s").arg(shortNumber(seconds));
    if (iso && tiff.u16(iso + 8) > 0) exposure << QStringLiteral("ISO %1").arg(tiff.u16(iso + 8));
    if (!exposure.isEmpty()) out[QStringLiteral("exposure")] = exposure.join(QStringLiteral(" · "));

    // Worth knowing before sharing a photo. Where it was taken stays in the file.
    if (tiff.find(main, 0x8825)) out[QStringLiteral("hasLocation")] = true;
    return out;
}

QVariantMap read(const QString &path)
{
    QVariantMap out;
    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    const QString format = QString::fromLatin1(reader.format()).toUpper();
    QSize size = reader.size();
    if (reader.transformation() & QImageIOHandler::TransformationRotate90) size.transpose();

    QStringList details;
    if (size.isValid() && !size.isEmpty()) {
        const QString dimensions = QStringLiteral("%1 × %2").arg(size.width()).arg(size.height());
        out[QStringLiteral("dimensions")] = dimensions;
        details << dimensions;
        const double megapixels = double(size.width()) * size.height() / 1e6;
        if (megapixels >= 1 && !format.startsWith(QLatin1String("SVG")))
            details << QStringLiteral("%1 MP").arg(QLocale().toString(megapixels, 'f', 1));
    }
    if (!format.isEmpty()) {
        out[QStringLiteral("format")] = format;
        details << format;
    }
    if (!details.isEmpty()) out[QStringLiteral("details")] = details.join(QStringLiteral(" · "));

    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) out.insert(readExif(file.read(256 * 1024)));
    return out;
}

} // namespace ImageMetadata

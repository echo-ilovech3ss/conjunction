#pragma once

#include <QByteArray>
#include <QString>
#include <QVariantMap>

// What Quick Look says about a picture. Only headers are read; the picture is not decoded.
namespace ImageMetadata {

// Keys: dimensions, format, details (a ready-made line), and from the camera when it is there:
// camera, lens, taken, exposure, hasLocation. The location itself is never read.
QVariantMap read(const QString &path);

// The camera part, from the start of a JPEG file.
QVariantMap readExif(const QByteArray &jpegStart);

} // namespace ImageMetadata

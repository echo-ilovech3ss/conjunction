#include "quicklook_service.h"
#include "file_item.h"
#include <QDesktopServices>
#include <QUrl>
#include <QFile>
#include <QImageReader>
#include <QFileInfo>

QuickLookService::QuickLookService(QObject *parent)
    : QObject(parent)
{
}

bool QuickLookService::isImageMime(const QString &mime)
{
    return mime.startsWith("image/");
}

bool QuickLookService::isTextMime(const QString &mime, const QString &ext)
{
    if (mime.startsWith("text/") || mime.contains("json") || mime.contains("xml") ||
        mime.contains("toml") || mime.contains("yaml") || mime.contains("javascript")) {
        return true;
    }
    const QStringList codeExts = {
        "rs", "c", "h", "cpp", "hpp", "cc", "cxx", "py", "sh", "bash",
        "js", "ts", "qml", "toml", "json", "yaml", "yml", "conf", "ini", "md", "txt", "desktop"
    };
    return codeExts.contains(ext.toLower());
}

QVariantMap QuickLookService::inspect(const QString &filePath) const
{
    QVariantMap result;
    QFileInfo info(filePath);
    if (!info.exists()) {
        result["valid"] = false;
        return result;
    }

    result["valid"] = true;
    result["name"] = info.fileName();
    result["path"] = info.absoluteFilePath();
    result["fileUrl"] = QUrl::fromLocalFile(info.absoluteFilePath()).toString();

    FileItem item = FileItem::fromPath(filePath);
    result["sizeFormatted"] = item.sizeFormatted;
    result["sizeBytes"] = item.sizeBytes;
    result["modifiedFormatted"] = item.modifiedFormatted;
    result["mimeType"] = item.mimeType;
    result["isDir"] = item.isDir;
    result["isAppBundle"] = item.isAppBundle;

    QVariantMap metadata;
    metadata["Where"] = info.absolutePath();
    metadata["Size"] = item.sizeFormatted;
    metadata["Modified"] = item.modifiedFormatted;

    QString ext = info.suffix().toLower();

    if (item.isAppBundle) {
        result["previewType"] = QStringLiteral("app");
        result["bundleId"] = item.bundleId;
        result["bundleName"] = item.bundleName;
        result["bundleIcon"] = item.bundleIcon;
        result["bundleExecutable"] = item.bundleExecutable;

        metadata["Bundle Identifier"] = item.bundleId;
        metadata["Application Name"] = item.bundleName;
        if (!item.bundleExecutable.isEmpty()) {
            metadata["Executable"] = item.bundleExecutable;
        }
    } else if (item.isDir) {
        result["previewType"] = QStringLiteral("directory");
        metadata["Kind"] = QStringLiteral("Folder");
    } else if (isImageMime(item.mimeType) || ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "svg" || ext == "webp") {
        result["previewType"] = QStringLiteral("image");
        metadata["Kind"] = QStringLiteral("Image (%1)").arg(item.mimeType);

        QImageReader reader(filePath);
        QSize size = reader.size();
        if (size.isValid()) {
            metadata["Dimensions"] = QStringLiteral("%1 × %2 pixels").arg(size.width()).arg(size.height());
            result["dimensions"] = QStringLiteral("%1 × %2").arg(size.width()).arg(size.height());
        }
    } else if (item.mimeType == "application/pdf" || ext == "pdf") {
        result["previewType"] = QStringLiteral("pdf");
        metadata["Kind"] = QStringLiteral("PDF Document");
    } else if (ext == QLatin1String("exe") || ext == QLatin1String("dll") || ext == QLatin1String("scr") || ext == QLatin1String("com")
               || ext == QLatin1String("msi") || ext == QLatin1String("lnk") || ext == QLatin1String("bat") || ext == QLatin1String("cmd")) {
        result["previewType"] = QStringLiteral("windows");
        if (ext == QLatin1String("msi")) {
            metadata["Kind"] = QStringLiteral("Windows Installer Package (.msi)");
            metadata["Runtime"] = QStringLiteral("Conjunction Windows Compatibility (Wine Staging + NTSYNC)");
        } else if (ext == QLatin1String("lnk")) {
            metadata["Kind"] = QStringLiteral("Windows Shortcut (.lnk)");
            metadata["Runtime"] = QStringLiteral("Resolved automatically by conj-open");
        } else if (ext == QLatin1String("bat") || ext == QLatin1String("cmd")) {
            metadata["Kind"] = QStringLiteral("Windows Batch Script");
            metadata["Runtime"] = QStringLiteral("cmd.exe via Wine");
            QFile file(filePath);
            if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                result["previewType"] = QStringLiteral("text");
                result["textContent"] = QString::fromUtf8(file.read(32768));
            }
        } else {
            // Read-only PE32 / PE32+ header inspection (zero execution!)
            QString arch = QStringLiteral("Windows Executable");
            QString subsys = QStringLiteral("Unknown");
            QString format = QStringLiteral("DOS / PE");
            QFile pf(filePath);
            if (pf.open(QIODevice::ReadOnly)) {
                const QByteArray hdr = pf.read(4096);
                if (hdr.size() >= 64 && hdr[0] == 'M' && hdr[1] == 'Z') {
                    const quint32 peOff = static_cast<quint8>(hdr[60])
                                        | (static_cast<quint8>(hdr[61]) << 8)
                                        | (static_cast<quint8>(hdr[62]) << 16)
                                        | (static_cast<quint8>(hdr[63]) << 24);
                    if (peOff + 96 < static_cast<quint32>(hdr.size())
                        && hdr[peOff] == 'P' && hdr[peOff + 1] == 'E'
                        && hdr[peOff + 2] == 0 && hdr[peOff + 3] == 0) {
                        const quint16 machine = static_cast<quint8>(hdr[peOff + 4])
                                              | (static_cast<quint8>(hdr[peOff + 5]) << 8);
                        if (machine == 0x8664) arch = QStringLiteral("x86_64 (64-bit)");
                        else if (machine == 0x014c) arch = QStringLiteral("x86 (32-bit)");
                        else if (machine == 0xaa64) arch = QStringLiteral("ARM64");
                        else arch = QStringLiteral("0x%1").arg(machine, 4, 16, QLatin1Char('0'));

                        const quint16 optMagic = static_cast<quint8>(hdr[peOff + 24])
                                               | (static_cast<quint8>(hdr[peOff + 25]) << 8);
                        if (optMagic == 0x020b) format = QStringLiteral("PE32+ (64-bit)");
                        else if (optMagic == 0x010b) format = QStringLiteral("PE32 (32-bit)");

                        const quint16 ss = static_cast<quint8>(hdr[peOff + 92])
                                         | (static_cast<quint8>(hdr[peOff + 93]) << 8);
                        if (ss == 2) subsys = QStringLiteral("Windows GUI");
                        else if (ss == 3) subsys = QStringLiteral("Windows Console (CUI)");
                        else subsys = QStringLiteral("Subsystem %1").arg(ss);
                    }
                }
            }
            metadata["Kind"] = QStringLiteral("Windows Application (.%1)").arg(ext);
            metadata["Format"] = format;
            metadata["Architecture"] = arch;
            metadata["Subsystem"] = subsys;
            metadata["Runtime"] = QStringLiteral("Conjunction Windows Layer (Wine + DXVK/VKD3D + NTSYNC)");
        }
    } else if (isTextMime(item.mimeType, ext)) {
        result["previewType"] = QStringLiteral("text");
        metadata["Kind"] = QStringLiteral("Text Document (%1)").arg(item.mimeType);

        QFile file(filePath);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            // Read up to 64KB safely
            QByteArray chunk = file.read(65536);
            result["textContent"] = QString::fromUtf8(chunk);
            result["lineCount"] = chunk.count('\n') + 1;
        }
    } else {
        result["previewType"] = QStringLiteral("generic");
        metadata["Kind"] = QStringLiteral("Document (%1)").arg(item.mimeType);
    }

    result["metadata"] = metadata;
    return result;
}

void QuickLookService::openWithDefault(const QString &filePath) const
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(filePath));
}

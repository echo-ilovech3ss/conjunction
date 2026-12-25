#pragma once

#include <QObject>
#include <QThreadPool>
#include <QVariantMap>
#include <atomic>

class QuickLookService : public QObject {
    Q_OBJECT

public:
    explicit QuickLookService(QObject *parent = nullptr);
    ~QuickLookService() override;

    // The quick facts, straight away. "loading" is true when requestDetails() has more to say.
    Q_INVOKABLE QVariantMap inspect(const QString &filePath) const;
    // Lists an archive or reads a picture's headers in the background, then emits detailsReady().
    // A new request, or cancelDetails(), stops the one before it.
    Q_INVOKABLE void requestDetails(const QString &filePath);
    Q_INVOKABLE void cancelDetails();
    Q_INVOKABLE void openWithDefault(const QString &filePath) const;

signals:
    void detailsReady(const QString &filePath, const QVariantMap &details);

private:
    static bool isImageMime(const QString &mime);
    static bool isTextMime(const QString &mime, const QString &ext);

    std::atomic<int> m_request{0};
    QThreadPool m_pool; // last, so it finishes while the rest still exists
};

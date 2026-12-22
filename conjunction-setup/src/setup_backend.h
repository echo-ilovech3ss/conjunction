#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

class SetupBackend : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString userName READ userName CONSTANT)
    Q_PROPERTY(QString displayName READ displayName WRITE setDisplayName NOTIFY profileChanged)
    Q_PROPERTY(QString avatarSource READ avatarSource NOTIFY avatarChanged)
    Q_PROPERTY(bool hasAvatar READ hasAvatar NOTIFY avatarChanged)
    Q_PROPERTY(int avatarRevision READ avatarRevision NOTIFY avatarChanged)
    Q_PROPERTY(QString selectedPresetAvatar READ selectedPresetAvatar NOTIFY avatarChanged)

    Q_PROPERTY(QString experienceLevel READ experienceLevel WRITE setExperienceLevel NOTIFY preferencesChanged)
    Q_PROPERTY(QString windowsCompatDepth READ windowsCompatDepth WRITE setWindowsCompatDepth NOTIFY preferencesChanged)
    Q_PROPERTY(QString appearanceMode READ appearanceMode WRITE setAppearanceMode NOTIFY preferencesChanged)
    Q_PROPERTY(QString wallpaperPreset READ wallpaperPreset WRITE setWallpaperPreset NOTIFY preferencesChanged)
    Q_PROPERTY(QString customWallpaperPath READ customWallpaperPath NOTIFY preferencesChanged)
    Q_PROPERTY(QString accentColor READ accentColor WRITE setAccentColor NOTIFY preferencesChanged)

    Q_PROPERTY(int dockSize READ dockSize WRITE setDockSize NOTIFY preferencesChanged)
    Q_PROPERTY(bool dockMagnification READ dockMagnification WRITE setDockMagnification NOTIFY preferencesChanged)
    Q_PROPERTY(bool dockAutoHide READ dockAutoHide WRITE setDockAutoHide NOTIFY preferencesChanged)
    Q_PROPERTY(bool reduceTransparency READ reduceTransparency WRITE setReduceTransparency NOTIFY preferencesChanged)
    Q_PROPERTY(bool notchBar READ notchBar WRITE setNotchBar NOTIFY preferencesChanged)
    Q_PROPERTY(bool dualBootWindowsHelper READ dualBootWindowsHelper WRITE setDualBootWindowsHelper NOTIFY preferencesChanged)

    Q_PROPERTY(bool isFirstRun READ isFirstRun CONSTANT)
    Q_PROPERTY(bool windowsDualBootDetected READ windowsDualBootDetected CONSTANT)
    Q_PROPERTY(QStringList steps READ steps NOTIFY stepsChanged)
    Q_PROPERTY(QString currentStep READ currentStep NOTIFY stepIndexChanged)
    Q_PROPERTY(bool textSizeAvailable READ textSizeAvailable NOTIFY textSizeChanged)
    Q_PROPERTY(QString textSize READ textSize NOTIFY textSizeChanged)
    Q_PROPERTY(QStringList textSizes READ textSizes NOTIFY textSizeChanged)
    Q_PROPERTY(int stepIndex READ stepIndex WRITE setStepIndex NOTIFY stepIndexChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(bool applying READ applying NOTIFY applyingChanged)

public:
    explicit SetupBackend(QObject *parent = nullptr);
    ~SetupBackend() override = default;

    QString userName() const { return m_userName; }
    QString displayName() const { return m_displayName; }
    void setDisplayName(const QString &name);

    QString avatarSource() const;
    bool hasAvatar() const { return m_hasAvatar; }
    int avatarRevision() const { return m_avatarRevision; }
    QString selectedPresetAvatar() const { return m_selectedPresetAvatar; }

    QString experienceLevel() const { return m_experienceLevel; }
    void setExperienceLevel(const QString &level);

    QString windowsCompatDepth() const { return m_windowsCompatDepth; }
    void setWindowsCompatDepth(const QString &depth);

    QString appearanceMode() const { return m_appearanceMode; }
    void setAppearanceMode(const QString &mode);

    QString wallpaperPreset() const { return m_wallpaperPreset; }
    void setWallpaperPreset(const QString &preset);

    QString customWallpaperPath() const { return m_customWallpaperPath; }

    QString accentColor() const { return m_accentColor; }
    void setAccentColor(const QString &accent);

    int dockSize() const { return m_dockSize; }
    void setDockSize(int size);

    bool dockMagnification() const { return m_dockMagnification; }
    void setDockMagnification(bool enabled);

    bool dockAutoHide() const { return m_dockAutoHide; }
    void setDockAutoHide(bool enabled);

    bool reduceTransparency() const { return m_reduceTransparency; }
    void setReduceTransparency(bool enabled);

    bool notchBar() const { return m_notchBar; }
    void setNotchBar(bool enabled);

    bool dualBootWindowsHelper() const { return m_dualBootWindowsHelper; }
    void setDualBootWindowsHelper(bool enabled);

    bool isFirstRun() const { return m_isFirstRun; }
    bool windowsDualBootDetected() const { return m_windowsDualBootDetected; }

    int stepIndex() const { return m_stepIndex; }
    void setStepIndex(int idx);

    QStringList steps() const { return m_steps; }
    QString currentStep() const { return m_steps.value(m_stepIndex); }
    void goToStep(const QString &idOrIndex);
    void resumeStep();
    // The graphics step only exists on computers that need it.
    void setGraphicsStepVisible(bool visible);

    // Size of everything on screen: "normal", "larger" or "largest".
    void probeScreens();
    bool textSizeAvailable() const { return m_textSizes.size() > 1; }
    QString textSize() const { return m_textSize; }
    QStringList textSizes() const { return m_textSizes; }
    Q_INVOKABLE void setTextSize(const QString &size);

    QString statusMessage() const { return m_statusMessage; }
    bool applying() const { return m_applying; }

    Q_INVOKABLE bool pickAvatarFile();
    Q_INVOKABLE bool selectPresetAvatar(int presetIndex);
    Q_INVOKABLE void clearAvatar();
    Q_INVOKABLE bool pickCustomWallpaper();
    Q_INVOKABLE void applyAndFinish();
    // "Set up later" or a closed window: keep what was chosen and offer setup again next time.
    Q_INVOKABLE void finishLater();
    Q_INVOKABLE void restartComputer();

Q_SIGNALS:
    void profileChanged();
    void avatarChanged();
    void preferencesChanged();
    void stepIndexChanged();
    void stepsChanged();
    void textSizeChanged();
    void statusMessageChanged();
    void applyingChanged();
    void setupFinished();

private:
    void loadExistingState();
    void probeUserAndSystem();
    void syncDBusSetting(const QString &key, const QVariant &value);
    bool saveAvatarImage(const class QImage &img);
    void notifyAccountsServiceAvatar(const QString &filePath);
    bool renderPresetAvatar(int presetIndex);
    void applyRealName();
    void saveProfile(bool completed);
    void saveDraft();
    bool persistAllSettings();
    void setStatus(const QString &msg);

    QString m_userName;
    QString m_displayName;
    QString m_avatarFilePath;
    bool m_hasAvatar = false;
    int m_avatarRevision = 1;
    QString m_selectedPresetAvatar;

    QString m_experienceLevel = QStringLiteral("simple");
    QString m_windowsCompatDepth = QStringLiteral("gaming");
    QString m_appearanceMode = QStringLiteral("dark");
    QString m_wallpaperPreset = QStringLiteral("cosmic-dark");
    QString m_customWallpaperPath;
    QString m_accentColor = QStringLiteral("blue");

    int m_dockSize = 54;
    bool m_dockMagnification = true;
    bool m_dockAutoHide = false;
    bool m_reduceTransparency = false;
    bool m_notchBar = false;
    bool m_dualBootWindowsHelper = true;

    bool m_isFirstRun = true;
    bool m_windowsDualBootDetected = false;
    int m_stepIndex = 0;
    QStringList m_steps{QStringLiteral("welcome"), QStringLiteral("wifi"), QStringLiteral("you"),
                        QStringLiteral("look"), QStringLiteral("apps"), QStringLiteral("done")};
    struct Screen {
        QString name;
        qreal baseScale = 1.0;
        int width = 0;
        int height = 0;
    };
    QList<Screen> m_screens;
    QStringList m_textSizes;
    QString m_textSize = QStringLiteral("normal");
    QString m_originalName;
    QString m_statusMessage;
    bool m_applying = false;
};

#pragma once

#include <effect/effect.h>
#include <opengl/glframebuffer.h>
#include <opengl/glshader.h>
#include <opengl/gltexture.h>

#include <QCache>
#include <QColor>
#include <QDBusVariant>
#include <QHash>
#include <QList>
#include <QRectF>
#include <memory>

namespace Conjunction
{

class GlassProtocol;

struct GlassRegionSpec {
    QRectF localRect;
    qreal cornerRadius = 16.0;
    qreal opacity = 1.0;
    bool isClear = false;
    int cornerMode = 0; // 0 = all corners, 1 = top only, 2 = left only
    QColor tint = QColor(0, 0, 0, 0);
};

class LiquidGlassEffect : public KWin::Effect
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.conjunction.KWin.LiquidGlass")
public:
    explicit LiquidGlassEffect();
    ~LiquidGlassEffect() override;

    static bool supported();
    static bool enabledByDefault() { return true; }

    void reconfigure(ReconfigureFlags flags) override;
    void prePaintScreen(KWin::ScreenPrePaintData &data) override;
    void prePaintWindow(KWin::RenderView *view, KWin::EffectWindow *w, KWin::WindowPrePaintData &data) override;
    bool drawWindow(const KWin::RenderTarget &renderTarget, const KWin::RenderViewport &viewport, KWin::EffectWindow *w, int mask, const KWin::Region &deviceRegion, KWin::WindowPaintData &data) override;
    bool isActive() const override;
    bool blocksDirectScanout() const override { return false; }
    int requestedEffectChainPosition() const override { return 20; }

public Q_SLOTS:
    Q_SCRIPTABLE void SetRegions(const QString &windowTag, const QString &jsonRects);
    Q_SCRIPTABLE void ClearRegions(const QString &windowTag);

private Q_SLOTS:
    void onSettingChanged(const QString &key, const QDBusVariant &value);

private:
    bool ensureShaders();
    struct Buffers {
        // Framebuffers must be destroyed before their texture attachments.
        std::unique_ptr<KWin::GLTexture> capture, horizontal, vertical;
        std::unique_ptr<KWin::GLFramebuffer> captureFbo, horizontalFbo, verticalFbo;
    };
    Buffers *buffersFor(const QSize &texSize);
    QString matchWindowTag(KWin::EffectWindow *w) const;
    bool collectGlassRegions(KWin::EffectWindow *w, QList<GlassRegionSpec> &outRegions) const;
    void renderBackdropGlass(const KWin::RenderTarget &renderTarget,
                             const KWin::RenderViewport &viewport,
                             const KWin::Region &deviceRegion,
                             const KWin::RectF &glassRect,
                             qreal cornerRadius,
                             bool isClear,
                             int cornerMode,
                             const QColor &tint,
                             qreal opacity);

    std::unique_ptr<KWin::GLShader> m_blurShader;
    std::unique_ptr<KWin::GLShader> m_glassShader;

    QCache<QSize, Buffers> m_buffers{12 * 1024 * 1024};

    std::unique_ptr<GlassProtocol> m_glassProtocol;
    QHash<QString, QList<GlassRegionSpec>> m_registeredRegions;

    bool m_darkMode = true;
    bool m_reduceTransparency = false;
    bool m_increaseContrast = false;
};

} // namespace Conjunction

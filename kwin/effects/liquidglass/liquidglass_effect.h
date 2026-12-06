#pragma once

#include <effect/effect.h>
#include <opengl/glframebuffer.h>
#include <opengl/glshader.h>
#include <opengl/gltexture.h>

#include <QColor>
#include <QDBusVariant>
#include <QHash>
#include <QList>
#include <QRectF>
#include <memory>

namespace Conjunction
{

struct GlassRegionSpec {
    QRectF localRect;
    qreal cornerRadius = 16.0;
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
    bool ensureBuffers(const QSize &texSize);
    QString matchWindowTag(KWin::EffectWindow *w) const;
    bool collectGlassRegions(KWin::EffectWindow *w, QList<GlassRegionSpec> &outRegions) const;
    void renderBackdropGlass(const KWin::RenderTarget &renderTarget,
                             const KWin::RenderViewport &viewport,
                             const KWin::RectF &glassRect,
                             qreal cornerRadius,
                             bool isClear,
                             int cornerMode,
                             const QColor &tint,
                             qreal opacity);

    std::unique_ptr<KWin::GLShader> m_blurShader;
    std::unique_ptr<KWin::GLShader> m_glassShader;

    std::unique_ptr<KWin::GLTexture> m_capTex;
    std::unique_ptr<KWin::GLFramebuffer> m_capFbo;
    std::unique_ptr<KWin::GLTexture> m_blurHTex;
    std::unique_ptr<KWin::GLFramebuffer> m_blurHFbo;
    std::unique_ptr<KWin::GLTexture> m_blurVTex;
    std::unique_ptr<KWin::GLFramebuffer> m_blurVFbo;
    QSize m_bufSize;

    QHash<QString, QList<GlassRegionSpec>> m_registeredRegions;

    bool m_darkMode = true;
    bool m_reduceTransparency = false;
    bool m_increaseContrast = false;
};

} // namespace Conjunction

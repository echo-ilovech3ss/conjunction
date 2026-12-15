#include "liquidglass_effect.h"
#include "glass_protocol.h"
#include <wayland/display.h>

#include <core/rendertarget.h>
#include <core/renderviewport.h>
#include <effect/effecthandler.h>
#include <effect/effectwindow.h>
#include <opengl/glplatform.h>
#include <opengl/glshadermanager.h>
#include <opengl/glvertexbuffer.h>

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusVariant>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <epoxy/gl.h>

namespace Conjunction
{

namespace
{

const QByteArray kCommonVertexShader = R"(
uniform mat4 modelViewProjectionMatrix;
in vec4 vertex;
in vec2 texCoord;
out vec2 v_uv;

void main() {
    v_uv = texCoord;
    gl_Position = modelViewProjectionMatrix * vertex;
}
)";

// Separable bilinear-paired Gaussian blur shader (stepPt = 2.0 at 0.5x tex size)
const QByteArray kBlurFragmentShader = R"(
uniform sampler2D u_tex;
uniform vec2 u_dirInvTex; // direction * (1/texW, 1/texH)
uniform float u_sigmaPt;
uniform float u_stepPt;
in vec2 v_uv;
out vec4 fragColor;

void main() {
    float sigma = max(u_sigmaPt, 0.01);
    float stepPt = max(u_stepPt, 1.0);
    float inv2Sigma2 = 1.0 / (2.0 * sigma * sigma);
    vec4 accum = texture(u_tex, v_uv);
    float wSum = 1.0;

    for (int k = 1; k <= 15; ++k) {
        float nA = float(2 * k - 1);
        float nB = float(2 * k);
        float xA = nA * stepPt;
        float xB = nB * stepPt;
        float wA = exp(-(xA * xA) * inv2Sigma2);
        float wB = exp(-(xB * xB) * inv2Sigma2);
        float wPair = wA + wB;
        if (wPair > 1e-6) {
            float t = nA + wB / wPair;
            vec2 off = t * u_dirInvTex;
            accum += texture(u_tex, clamp(v_uv + off, 0.001, 0.999)) * wPair;
            accum += texture(u_tex, clamp(v_uv - off, 0.001, 0.999)) * wPair;
            wSum += 2.0 * wPair;
        }
    }
    fragColor = accum / wSum;
}
)";

// SPEC §1.6 Liquid Glass Optical Pipeline with directional corner masking & edge-safe sampling
const QByteArray kLiquidGlassFragmentShader = R"(
uniform sampler2D u_backdropBlur;
uniform vec2  u_sizePt;
uniform vec2  u_backdropSizePt;
uniform vec2  u_marginOffsetPt;
uniform float u_cornerRadius;
uniform int   u_cornerMode;         // 0 = all, 1 = top-only (titlebars), 2 = left-only (sidebars)
uniform int   u_variant;            // 0 = Regular, 1 = Clear
uniform int   u_darkMode;           // 0 = Light, 1 = Dark
uniform int   u_reduceTransparency;
uniform int   u_highContrast;
uniform vec4  u_tintColor;
uniform float u_opacity;

in vec2 v_uv;
out vec4 fragColor;

float continuousRectSDF(vec2 p, vec2 halfSize, float r, int cornerMode) {
    float effR = r;
    if (cornerMode == 1 && p.y > 0.0) {
        effR = 0.0;
    } else if (cornerMode == 2 && p.x > 0.0) {
        effR = 0.0;
    }
    float minHalf = min(halfSize.x, halfSize.y);
    if (effR <= 0.001 || minHalf <= 0.001) {
        vec2 q0 = abs(p) - halfSize;
        return -(length(max(q0, 0.0)) + min(max(q0.x, q0.y), 0.0));
    }
    float pillBlend = clamp((minHalf - effR) / max(0.35 * effR, 1.0), 0.0, 1.0);
    float extR = min(effR * mix(1.0, 1.528665, pillBlend), minHalf);
    float expN = mix(2.0, 3.2, pillBlend);
    vec2 q = abs(p) - halfSize + vec2(extR);
    vec2 k = max(q, vec2(0.0));
    float cornerDist = (k.x > 0.0 || k.y > 0.0)
        ? pow(pow(max(k.x, 1e-6), expN) + pow(max(k.y, 1e-6), expN), 1.0 / expN)
        : 0.0;
    return -(min(max(q.x, q.y), 0.0) + cornerDist - extR);
}

vec2 continuousGrad(vec2 p, vec2 halfSize, float r, int cornerMode) {
    const float eps = 0.25;
    float dx = continuousRectSDF(p + vec2(eps, 0.0), halfSize, r, cornerMode)
             - continuousRectSDF(p - vec2(eps, 0.0), halfSize, r, cornerMode);
    float dy = continuousRectSDF(p + vec2(0.0, eps), halfSize, r, cornerMode)
             - continuousRectSDF(p - vec2(0.0, eps), halfSize, r, cornerMode);
    vec2 g = vec2(dx, dy);
    float l = length(g);
    return l > 1e-5 ? g / l : vec2(0.0, 1.0);
}

void main() {
    vec2 halfSize = 0.5 * u_sizePt;
    vec2 p = (v_uv - 0.5) * u_sizePt;
    float d = continuousRectSDF(p, halfSize, u_cornerRadius, u_cornerMode);
    float aa = clamp(d + 0.5, 0.0, 1.0);
    if (aa <= 0.0) discard;

    if (u_reduceTransparency == 1) {
        vec3 opaqueBg = (u_darkMode == 1) ? vec3(0.1569) : vec3(0.9255);
        if (u_highContrast == 1 && d < 1.0) {
            opaqueBg = (u_darkMode == 1) ? vec3(0.58) : vec3(0.28);
        }
        float a = aa * u_opacity;
        fragColor = vec4(opaqueBg * a, a);
        return;
    }

    float m = min(u_sizePt.x, u_sizePt.y);

    vec2 normal = continuousGrad(p, halfSize, u_cornerRadius, u_cornerMode);
    float refrAmp = (u_variant == 0) ? 31.5 : 45.21;
    float dr = (d < 24.0) ? refrAmp * exp(-max(d, 0.0) / 6.79) : 0.0;

    vec2 samplePt = u_marginOffsetPt + v_uv * u_sizePt - normal * dr;
    vec2 uvRefr = clamp(samplePt / max(u_backdropSizePt, vec2(1.0)), 0.002, 0.998);
    // Flip Y for OpenGL FBO texture coordinates captured upright by blitFromRenderTarget
    vec3 blurRGB = texture(u_backdropBlur, vec2(uvRefr.x, 1.0 - uvRefr.y)).rgb;

    float maxLuma = 1.0;
    if (u_variant == 0) {
        maxLuma = (u_darkMode == 1)
            ? (0.60 - 0.25 * clamp((m - 64.0) / 40.0, 0.0, 1.0))
            : 0.94;
    }
    vec3 clamped = min(blurRGB, vec3(maxLuma));

    float Y = dot(clamped, vec3(0.2126, 0.7152, 0.0722));
    float sat = (u_variant == 1) ? 1.12 : ((u_darkMode == 1) ? 1.30 : 1.20);
    float blackLvl = (u_variant == 1) ? ((u_darkMode == 1) ? 0.06 : 0.22)
                                      : ((u_darkMode == 1) ? 0.08 : 0.40);
    float whiteLvl = (u_variant == 1) ? ((u_darkMode == 1) ? 0.82 : 0.95)
                                      : ((u_darkMode == 1) ? 1.125 : 0.96);
    vec3 satRGB = vec3(Y) + sat * (clamped - vec3(Y));
    vec3 face = clamp(mix(vec3(blackLvl), vec3(whiteLvl), satRGB), 0.0, 1.0);

    vec4 faceFill = (u_variant == 1)
        ? ((u_darkMode == 1) ? vec4(0.10, 0.12, 0.16, 0.14) : vec4(1.0, 1.0, 1.0, 0.14))
        : ((u_darkMode == 1) ? vec4(0.08, 0.09, 0.12, 0.18) : vec4(1.0, 1.0, 1.0, 0.24));
    face = mix(face, faceFill.rgb, faceFill.a);

    if (u_tintColor.a > 0.001) {
        if (u_variant == 0) {
            float lumaM = dot(face, vec3(0.7638, 0.2145, 0.0217)) + ((u_darkMode == 1) ? 0.10 : -0.10);
            face = mix(face, vec3(clamp(lumaM, 0.0, 1.0)), u_tintColor.a * 0.70);
        } else {
            vec3 tinted = u_tintColor.rgb * mix(1.0, Y + 0.35, 0.45);
            face = mix(face, clamp(tinted, 0.0, 1.0), u_tintColor.a);
        }
    }

    float rimMask = 1.0 - smoothstep(0.0, 1.25, max(d, 0.0));
    float specTop = smoothstep(0.0, (u_variant == 0) ? 0.86 : 0.50, abs(-normal.y));
    float sideShade = 1.0 - smoothstep(0.3, 0.9, 1.0 - abs(normal.y));
    vec3 rimColor = (u_darkMode == 1)
        ? mix(vec3(0.32), clamp(0.3125 * face + 0.9375, 0.0, 1.35) * 0.68, specTop)
        : mix(vec3(0.76), vec3(1.0), specTop);
    float rimAmt = (u_variant == 0) ? 0.52 : 0.46;
    face = mix(face, clamp(rimColor, 0.0, 1.0), rimMask * rimAmt * (0.45 + 0.55 * max(specTop, sideShade)));

    if (u_highContrast == 1 && d < 1.0) {
        face = (u_darkMode == 1) ? vec3(0.58) : vec3(0.28);
    }

    float outA = aa * u_opacity;
    fragColor = vec4(face * outA, outA);
}
)";

void drawQuad(KWin::GLVertexBuffer *vbo, float x, float y, float w, float h,
              float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1)
{
    if (auto verts = vbo->map<KWin::GLVertex2D>(6)) {
        (*verts)[0] = {{x, y}, {u0, v0}};
        (*verts)[1] = {{x + w, y}, {u1, v0}};
        (*verts)[2] = {{x + w, y + h}, {u1, v1}};
        (*verts)[3] = {{x, y}, {u0, v0}};
        (*verts)[4] = {{x + w, y + h}, {u1, v1}};
        (*verts)[5] = {{x, y + h}, {u0, v1}};
        vbo->unmap();
        vbo->setVertexCount(6);
        vbo->setAttribLayout(std::span(KWin::GLVertexBuffer::GLVertex2DLayout), sizeof(KWin::GLVertex2D));
        vbo->render(GL_TRIANGLES);
    }
}

} // namespace

LiquidGlassEffect::LiquidGlassEffect()
{
    reconfigure(ReconfigureAll);
    if (auto *display = KWin::effects->waylandDisplay()) {
        m_glassProtocol = std::make_unique<GlassProtocol>(*display);
    }
    auto bus = QDBusConnection::sessionBus();
    bus.registerObject(
        QStringLiteral("/org/conjunction/KWin/LiquidGlass"),
        this,
        QDBusConnection::ExportScriptableSlots);
    bus.connect(
        QStringLiteral("org.conjunction.Settings"),
        QStringLiteral("/org/conjunction/Settings"),
        QStringLiteral("org.conjunction.Settings"),
        QStringLiteral("SettingChanged"),
        this,
        SLOT(onSettingChanged(QString, QDBusVariant)));
}

LiquidGlassEffect::~LiquidGlassEffect()
{
    QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/org/conjunction/KWin/LiquidGlass"));
    KWin::effects->makeOpenGLContextCurrent();
}

bool LiquidGlassEffect::supported()
{
    return KWin::effects->isOpenGLCompositing();
}

void LiquidGlassEffect::SetRegions(const QString &windowTag, const QString &jsonRects)
{
    const QJsonDocument doc = QJsonDocument::fromJson(jsonRects.toUtf8());
    if (!doc.isArray()) {
        return;
    }
    QList<GlassRegionSpec> list;
    for (const QJsonValue &val : doc.array()) {
        const QJsonObject o = val.toObject();
        const qreal w = o.value(QStringLiteral("w")).toDouble();
        const qreal h = o.value(QStringLiteral("h")).toDouble();
        if (w < 2.0 || h < 2.0) {
            continue;
        }
        GlassRegionSpec spec;
        spec.localRect = QRectF(o.value(QStringLiteral("x")).toDouble(),
                                o.value(QStringLiteral("y")).toDouble(),
                                w, h);
        spec.cornerRadius = o.value(QStringLiteral("radius")).toDouble(16.0);
        spec.opacity = qBound(0.0, o.value(QStringLiteral("opacity")).toDouble(1.0), 1.0);
        spec.isClear = o.value(QStringLiteral("clear")).toBool(false);
        spec.cornerMode = o.value(QStringLiteral("cornerMode")).toInt(0);
        const QString tintStr = o.value(QStringLiteral("tint")).toString();
        if (!tintStr.isEmpty()) {
            spec.tint = QColor(tintStr);
        }
        list.append(spec);
    }
    if (list.isEmpty()) {
        m_registeredRegions.remove(windowTag);
    } else {
        m_registeredRegions.insert(windowTag, list);
    }
    KWin::effects->addRepaintFull();
}

void LiquidGlassEffect::ClearRegions(const QString &windowTag)
{
    if (m_registeredRegions.remove(windowTag) > 0) {
        KWin::effects->addRepaintFull();
    }
}

void LiquidGlassEffect::reconfigure(ReconfigureFlags flags)
{
    Q_UNUSED(flags)
    const QString iniPath = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                            + QStringLiteral("/conjunction/settings.ini");
    QSettings qs(iniPath, QSettings::IniFormat);
    m_darkMode = (qs.value(QStringLiteral("Appearance/mode"), QStringLiteral("dark")).toString() == QStringLiteral("dark"));
    m_reduceTransparency = qs.value(QStringLiteral("Accessibility/reduceTransparency"), false).toBool();
    m_increaseContrast = qs.value(QStringLiteral("Accessibility/increaseContrast"), false).toBool();

    QDBusInterface iface(QStringLiteral("org.conjunction.Settings"),
                         QStringLiteral("/org/conjunction/Settings"),
                         QStringLiteral("org.conjunction.Settings"),
                         QDBusConnection::sessionBus());
    if (iface.isValid()) {
        QDBusReply<QDBusVariant> mode = iface.call(QStringLiteral("GetSetting"), QStringLiteral("appearance.mode"));
        if (mode.isValid() && !mode.value().variant().toString().isEmpty()) {
            m_darkMode = (mode.value().variant().toString() == QStringLiteral("dark"));
        }
        QDBusReply<QDBusVariant> rt = iface.call(QStringLiteral("GetSetting"), QStringLiteral("accessibility.reduceTransparency"));
        if (rt.isValid()) m_reduceTransparency = rt.value().variant().toBool();
        QDBusReply<QDBusVariant> ic = iface.call(QStringLiteral("GetSetting"), QStringLiteral("accessibility.increaseContrast"));
        if (ic.isValid()) m_increaseContrast = ic.value().variant().toBool();
    }
}

void LiquidGlassEffect::onSettingChanged(const QString &key, const QDBusVariant &dbusValue)
{
    const QVariant value = dbusValue.variant();
    if (key == QStringLiteral("appearance.mode") || key == QStringLiteral("Appearance/mode")) {
        m_darkMode = (value.toString() == QStringLiteral("dark"));
    } else if (key == QStringLiteral("accessibility.reduceTransparency") || key == QStringLiteral("Accessibility/reduceTransparency")) {
        m_reduceTransparency = value.toBool();
    } else if (key == QStringLiteral("accessibility.increaseContrast") || key == QStringLiteral("Accessibility/increaseContrast")) {
        m_increaseContrast = value.toBool();
    } else {
        return;
    }
    KWin::effects->addRepaintFull();
}

bool LiquidGlassEffect::ensureShaders()
{
    if (!m_blurShader) {
        m_blurShader = KWin::ShaderManager::instance()->loadShaderFromCode(kCommonVertexShader, kBlurFragmentShader);
    }
    if (!m_glassShader) {
        m_glassShader = KWin::ShaderManager::instance()->loadShaderFromCode(kCommonVertexShader, kLiquidGlassFragmentShader);
    }
    return bool(m_blurShader) && bool(m_glassShader);
}

LiquidGlassEffect::Buffers *LiquidGlassEffect::buffersFor(const QSize &texSize)
{
    if (auto *cached = m_buffers.object(texSize)) {
        return cached;
    }

    auto mkPair = [&](std::unique_ptr<KWin::GLTexture> &tex, std::unique_ptr<KWin::GLFramebuffer> &fbo) -> bool {
        tex = KWin::GLTexture::allocate(GL_RGBA8, texSize);
        if (!tex) return false;
        tex->setFilter(GL_LINEAR);
        tex->setWrapMode(GL_CLAMP_TO_EDGE);
        fbo = std::make_unique<KWin::GLFramebuffer>(tex.get());
        return fbo && fbo->valid();
    };

    auto buffers = std::make_unique<Buffers>();
    if (!mkPair(buffers->capture, buffers->captureFbo)
        || !mkPair(buffers->horizontal, buffers->horizontalFbo)
        || !mkPair(buffers->vertical, buffers->verticalFbo)) {
        return nullptr;
    }

    // The Dock and menu bar alternate every frame. Cache at most six sets
    // of three RGBA8 textures. A single oversized set evicts all the others.
    const qsizetype bytes = qsizetype(texSize.width()) * texSize.height() * 3 * 4;
    const auto cost = std::clamp(bytes, m_buffers.maxCost() / 6, m_buffers.maxCost());
    auto *result = buffers.get();
    return m_buffers.insert(texSize, buffers.release(), cost) ? result : nullptr;
}

QString LiquidGlassEffect::matchWindowTag(KWin::EffectWindow *w) const
{
    if (!w) {
        return QString();
    }
    const QString cap = w->caption();
    const QString role = w->windowRole();
    const QString cls = w->windowClass().toLower();
    if (cap == QLatin1String("conjunction-topbar") || role == QLatin1String("conjunction-topbar") || cls.contains(QStringLiteral("conjunction-topbar"))) return QStringLiteral("topbar");
    if (cap == QLatin1String("conjunction-dock") || role == QLatin1String("conjunction-dock") || cls.contains(QStringLiteral("conjunction-dock"))) return QStringLiteral("dock");
    if (cap == QLatin1String("conjunction-overlay") || role == QLatin1String("conjunction-overlay") || cls.contains(QStringLiteral("conjunction-overlay"))) return QStringLiteral("overlay");
    if (cap == QLatin1String("conjunction-background") || role == QLatin1String("conjunction-background") || cls.contains(QStringLiteral("conjunction-background"))) return QStringLiteral("background");

    if (cls.contains(QStringLiteral("conj-shelld"))) {
        const KWin::RectF g = w->frameGeometry();
        if (w->isDesktop()) {
            return QStringLiteral("background");
        }
        if (w->isDock()) {
            // The menu bar stays anchored at the top even while its input
            // window expands. Use the output origin on a stacked desktop.
            const auto output = KWin::effects->clientArea(KWin::ScreenArea, w);
            return std::abs(g.y() - output.y()) <= 2.0 ? QStringLiteral("topbar") : QStringLiteral("dock");
        }
        if (cap.isEmpty()) return QStringLiteral("overlay");
    }
    if (cls.contains(QStringLiteral("conjunction-files"))) return QStringLiteral("files");
    if (cls.contains(QStringLiteral("conjunction-settings"))) return QStringLiteral("settings");
    return QString();
}

bool LiquidGlassEffect::collectGlassRegions(KWin::EffectWindow *w, QList<GlassRegionSpec> &outRegions) const
{
    outRegions.clear();
    if (!w || w->isDesktop() || w->isMinimized()) {
        return false;
    }

    const QString tag = matchWindowTag(w);
    if (tag == QLatin1String("background")) {
        return false;
    }

    const KWin::RectF frame = w->frameGeometry();

    // Wayland geometry belongs to this buffer. Older clients publish by tag
    // on D-Bus. An empty committed list must suppress any stale fallback.
    const bool shell = tag == QLatin1String("overlay") || tag == QLatin1String("dock") || tag == QLatin1String("topbar");
    const auto *regions = m_glassProtocol && shell ? m_glassProtocol->regions(w->surface()) : nullptr;
    if (!regions) {
        const auto legacy = m_registeredRegions.constFind(tag);
        if (legacy != m_registeredRegions.cend()) regions = &legacy.value();
    }
    if (regions) {
        for (const auto &r : *regions) {
            GlassRegionSpec world = r;
            world.localRect = QRectF(frame.x() + r.localRect.x(),
                                     frame.y() + r.localRect.y(),
                                     r.localRect.width(),
                                     r.localRect.height());
            outRegions.append(world);
        }
        return !outRegions.isEmpty();
    }

    // 2. Menus and popups
    if (w->isMenu() || w->isPopupMenu()) {
        GlassRegionSpec spec;
        spec.localRect = QRectF(frame.x(), frame.y(), frame.width(), frame.height());
        spec.cornerRadius = 12.0;
        spec.isClear = false;
        spec.cornerMode = 0;
        outRegions.append(spec);
        return true;
    }

    // 3. Fallback for conj-shelld topbar before regions arrive (skip full-screen overlay/background)
    if (tag == QLatin1String("topbar") && frame.height() <= 64.0) {
        GlassRegionSpec spec;
        spec.localRect = QRectF(frame.x(), frame.y(), frame.width(), frame.height());
        spec.cornerRadius = 0.0;
        spec.isClear = false;
        spec.cornerMode = 0;
        outRegions.append(spec);
        return true;
    }

    // 4. Decorated window titlebars (top corners rounded ONLY — zero bottom-corner notches)
    if (w->hasDecoration() && w->decorationHasAlpha()) {
        const KWin::RectF content = w->contentsRect();
        const qreal headerH = content.y() - frame.y();
        if (headerH >= 20.0) {
            GlassRegionSpec spec;
            spec.localRect = QRectF(frame.x(), frame.y(), frame.width(), headerH);
            spec.cornerRadius = 16.0;
            spec.isClear = false;
            spec.cornerMode = 1; // Top corners only
            outRegions.append(spec);
            return true;
        }
    }

    if (w->data(KWin::WindowForceBlurRole).toBool()) {
        GlassRegionSpec spec;
        spec.localRect = QRectF(frame.x(), frame.y(), frame.width(), frame.height());
        spec.cornerRadius = 16.0;
        spec.isClear = false;
        spec.cornerMode = 0;
        outRegions.append(spec);
        return true;
    }

    return false;
}

void LiquidGlassEffect::prePaintScreen(KWin::ScreenPrePaintData &data)
{
    KWin::effects->prePaintScreen(data);
}

void LiquidGlassEffect::prePaintWindow(KWin::RenderView *view, KWin::EffectWindow *w, KWin::WindowPrePaintData &data)
{
    QList<GlassRegionSpec> regs;
    if (collectGlassRegions(w, regs)) {
        data.setTranslucent();
    }
    KWin::effects->prePaintWindow(view, w, data);
}

void LiquidGlassEffect::renderBackdropGlass(const KWin::RenderTarget &renderTarget,
                                            const KWin::RenderViewport &viewport,
                                            const KWin::Region &deviceRegion,
                                            const KWin::RectF &glassRect,
                                            qreal cornerRadius,
                                            bool isClear,
                                            int cornerMode,
                                            const QColor &tint,
                                            qreal opacity)
{
    // A menu bar repaint can include the transparent overlay in the draw
    // chain even though its contents are outside this frame's damage.
    const auto devRect = viewport.mapToDeviceCoordinates(glassRect);
    const auto damage = deviceRegion.intersected(devRect.toAlignedRect());
    if (damage.isEmpty() || !ensureShaders()) {
        return;
    }

    constexpr qreal marginPt = 48.0;
    const KWin::RectF vpBounds = viewport.renderRect();
    const KWin::RectF desiredCap(glassRect.x() - marginPt,
                                 glassRect.y() - marginPt,
                                 glassRect.width() + 2.0 * marginPt,
                                 glassRect.height() + 2.0 * marginPt);
    // Clamp capture strictly to viewport bounds so top/bottom screen edges never sample black void
    const KWin::RectF capRect = desiredCap.intersected(vpBounds);
    if (!capRect.isValid() || capRect.width() < 2.0 || capRect.height() < 2.0) {
        return;
    }

    const int texW = std::max(8, int(std::round(capRect.width() * 0.5)));
    const int texH = std::max(8, int(std::round(capRect.height() * 0.5)));
    const auto *buffers = buffersFor(QSize(texW, texH));
    if (!buffers) {
        return;
    }

    const GLboolean wasBlend = glIsEnabled(GL_BLEND);
    const GLboolean wasScissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_SCISSOR_TEST);

    // 1. Blit in-bounds region behind glass surface from active renderTarget into buffers->captureFbo
    if (!buffers->captureFbo->blitFromRenderTarget(renderTarget, viewport, capRect.toRect(), KWin::Rect(0, 0, texW, texH))) {
        if (wasScissor) glEnable(GL_SCISSOR_TEST);
        return;
    }

    // Determine exact SPEC §1.2 blur sigma_pt
    const qreal m = std::min(glassRect.width(), glassRect.height());
    double sigmaPt = m_darkMode ? 10.5 : 14.0;
    if (isClear) {
        const double t = std::clamp((m - 48.0) / 72.0, 0.0, 1.0);
        sigmaPt = 2.0 * (5.0 + 5.0 * t); // 20.0 pt for m >= 120
    }

    QMatrix4x4 fboOrtho;
    fboOrtho.ortho(0.0f, float(texW), 0.0f, float(texH), -1.0f, 1.0f);
    KWin::GLVertexBuffer *vbo = KWin::GLVertexBuffer::streamingBuffer();

    glDisable(GL_BLEND);

    // 2. Separable Gaussian H Pass -> buffers->horizontalFbo
    {
        KWin::GLFramebuffer::pushFramebuffer(buffers->horizontalFbo.get());
        KWin::ShaderBinder binder(m_blurShader.get());
        m_blurShader->setUniform(KWin::GLShader::Mat4Uniform::ModelViewProjectionMatrix, fboOrtho);
        m_blurShader->setUniform("u_tex", 0);
        m_blurShader->setUniform("u_dirInvTex", QVector2D(1.0f / float(texW), 0.0f));
        m_blurShader->setUniform("u_sigmaPt", float(sigmaPt));
        m_blurShader->setUniform("u_stepPt", 2.0f);
        glActiveTexture(GL_TEXTURE0);
        buffers->capture->bind();
        drawQuad(vbo, 0.0f, 0.0f, float(texW), float(texH));
        buffers->capture->unbind();
        KWin::GLFramebuffer::popFramebuffer();
    }

    // 3. Separable Gaussian V Pass -> buffers->verticalFbo
    {
        KWin::GLFramebuffer::pushFramebuffer(buffers->verticalFbo.get());
        KWin::ShaderBinder binder(m_blurShader.get());
        m_blurShader->setUniform(KWin::GLShader::Mat4Uniform::ModelViewProjectionMatrix, fboOrtho);
        m_blurShader->setUniform("u_tex", 0);
        m_blurShader->setUniform("u_dirInvTex", QVector2D(0.0f, 1.0f / float(texH)));
        m_blurShader->setUniform("u_sigmaPt", float(sigmaPt));
        m_blurShader->setUniform("u_stepPt", 2.0f);
        glActiveTexture(GL_TEXTURE0);
        buffers->horizontal->bind();
        drawQuad(vbo, 0.0f, 0.0f, float(texW), float(texH));
        buffers->horizontal->unbind();
        KWin::GLFramebuffer::popFramebuffer();
    }

    // 4. Composite Liquid Glass optical lens onto renderTarget
    if (wasScissor) {
        glEnable(GL_SCISSOR_TEST);
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    const QVector2D marginOffsetPt(float(glassRect.x() - capRect.x()),
                                   float(glassRect.y() - capRect.y()));
    {
        KWin::ShaderBinder binder(m_glassShader.get());
        m_glassShader->setUniform(KWin::GLShader::Mat4Uniform::ModelViewProjectionMatrix, viewport.projectionMatrix());
        m_glassShader->setUniform("u_backdropBlur", 0);
        m_glassShader->setUniform("u_sizePt", QVector2D(float(glassRect.width()), float(glassRect.height())));
        m_glassShader->setUniform("u_backdropSizePt", QVector2D(float(capRect.width()), float(capRect.height())));
        m_glassShader->setUniform("u_marginOffsetPt", marginOffsetPt);
        m_glassShader->setUniform("u_cornerRadius", float(cornerRadius));
        m_glassShader->setUniform("u_cornerMode", cornerMode);
        m_glassShader->setUniform("u_variant", isClear ? 1 : 0);
        m_glassShader->setUniform("u_darkMode", m_darkMode ? 1 : 0);
        m_glassShader->setUniform("u_reduceTransparency", m_reduceTransparency ? 1 : 0);
        m_glassShader->setUniform("u_highContrast", m_increaseContrast ? 1 : 0);
        m_glassShader->setUniform("u_tintColor", QVector4D(tint.redF(), tint.greenF(), tint.blueF(), tint.alphaF()));
        m_glassShader->setUniform("u_opacity", float(opacity));

        glActiveTexture(GL_TEXTURE0);
        buffers->vertical->bind();
        // Keep UVs relative to the entire lens, even on partial damage.
        for (const auto &rect : damage.rects()) {
            const auto part = devRect.intersected(KWin::RectF(rect));
            if (part.isEmpty()) continue;
            drawQuad(vbo, part.x(), part.y(), part.width(), part.height(),
                     (part.left() - devRect.left()) / devRect.width(),
                     (part.top() - devRect.top()) / devRect.height(),
                     (part.right() - devRect.left()) / devRect.width(),
                     (part.bottom() - devRect.top()) / devRect.height());
        }
        buffers->vertical->unbind();
    }

    if (!wasBlend) {
        glDisable(GL_BLEND);
    }
}

bool LiquidGlassEffect::drawWindow(const KWin::RenderTarget &renderTarget,
                                   const KWin::RenderViewport &viewport,
                                   KWin::EffectWindow *w,
                                   int mask,
                                   const KWin::Region &deviceRegion,
                                   KWin::WindowPaintData &data)
{
    QList<GlassRegionSpec> regs;
    if (collectGlassRegions(w, regs) && data.opacity() > 0.01) {
        for (const auto &r : regs) {
            const KWin::RectF kr(r.localRect.x(), r.localRect.y(), r.localRect.width(), r.localRect.height());
            renderBackdropGlass(renderTarget, viewport, deviceRegion, kr, r.cornerRadius, r.isClear, r.cornerMode, r.tint,
                                data.opacity() * r.opacity);
        }
    }

    return KWin::effects->drawWindow(renderTarget, viewport, w, mask, deviceRegion, data);
}

bool LiquidGlassEffect::isActive() const
{
    return true;
}

} // namespace Conjunction

KWIN_EFFECT_FACTORY_SUPPORTED_ENABLED(Conjunction::LiquidGlassEffect,
                                      "metadata.json",
                                      return Conjunction::LiquidGlassEffect::supported();,
                                      return Conjunction::LiquidGlassEffect::enabledByDefault();)

#include "liquidglass_effect.moc"

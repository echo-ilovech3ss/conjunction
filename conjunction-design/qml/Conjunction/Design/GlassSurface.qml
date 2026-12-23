import QtQuick
import QtQuick.Effects

Item {
    id: root

    // Material variant: "regular" or "clear" (SPEC §1.2)
    property string variant: "regular"
    property real cornerRadius: Geometry.radiusWindow
    property bool darkMode: Appearance.isDark
    property bool reduceTransparency: Appearance.shouldReduceTransparency
    property bool highContrast: Appearance.shouldIncreaseContrast

    // Optional sRGB tint (alpha = 0 disables tint; Regular forces monochrome luminance)
    property color tintColor: Qt.rgba(0, 0, 0, 0)

    // Shadow preset: "none", "pill" (0.14), "popover" (0.24), "window" (0.34), "inactiveWindow" (0.18)
    property string shadowPreset: "pill"

    // Optional live backdrop Item behind this surface (must be a sibling/background layer, NOT an ancestor containing root)
    property Item backdropItem: null

    // Wayland Compositor Liquid Glass mode: when true (e.g. LayerShell panels with KWin LiquidGlassEffect),
    // QML renders only the translucent specular rim & glaze while KWin renders the live refracted backdrop.
    property bool compositorGlass: false
    property string compositorWindowTag: ""
    property string compositorRegionId: ""
    property int cornerMode: 0 // 0=all, 1=topOnly, 2=leftOnly

    // Scroll-edge pocket (SPEC §1.3): "none", "soft", "hard"
    property string scrollPocketMode: "none"
    property real pocketHeight: 54.0
    property bool pocketAtTop: false
    property real rimIntensityScale: 1.0

    // Margin around glass bounds captured for inward radial refraction (max dr = 45.21 pt -> 48 pt)
    readonly property real captureMargin: 48.0
    readonly property real minDim: Math.min(Math.max(width, 1), Math.max(height, 1))
    readonly property bool isClear: variant === "clear"

    // SPEC §1.2 Primary Blur sigma_pt formula
    readonly property real sigmaPt: {
        if (reduceTransparency) return 0.0;
        if (isClear) {
            var t = Math.max(0.0, Math.min(1.0, (minDim - 48.0) / 72.0));
            return 2.0 * (5.0 + 5.0 * t); // 10..20 pt (20.0 pt for m >= 120)
        }
        return darkMode ? 10.5 : 14.0;
    }

    function concentricInnerRadius(padding) {
        return Geometry.concentricRadius(cornerRadius, padding);
    }

    readonly property bool hasLiveBackdrop: backdropItem !== null && !reduceTransparency && width > 1 && height > 1

    // The texture and shader use local points. Only the sampled rectangle
    // changes when a parent moves or scales, so the blur targets stay allocated.
    readonly property real captureWidth: width + 2 * captureMargin
    readonly property real captureHeight: height + 2 * captureMargin
    property rect captureRect: Qt.rect(0, 0, 1, 1)
    readonly property int blurTexW: Math.max(4, Math.round(captureWidth * 0.5))
    readonly property int blurTexH: Math.max(4, Math.round(captureHeight * 0.5))

    // SPEC §2.5 Outer Drop Shadow layers
    readonly property real shadowScale: shadowPreset === "inactiveWindow" ? 0.52 : 1.0
    readonly property real shadowY: shadowPreset === "window" || shadowPreset === "inactiveWindow" ? 18 : (shadowPreset === "popover" ? 8 : 2)
    readonly property real shadowSpread: shadowPreset === "window" || shadowPreset === "inactiveWindow" ? 26 : (shadowPreset === "popover" ? 14 : 6)
    readonly property real shadowAlpha: shadowPreset === "none" ? 0.0 : ((shadowPreset === "window" || shadowPreset === "inactiveWindow" ? 0.28 : (shadowPreset === "popover" ? 0.20 : 0.12)) * shadowScale)

    // Soft ambient shadow. These used to be two hard-edged translucent rectangles
    // shifted left/down, which read as grey slabs next to every capsule (and were cut
    // into blocks wherever a parent clipped). RectangularShadow (Qt >= 6.9) is an
    // analytic blurred rounded rect: cheap and correct on any RHI backend.
    RectangularShadow {
        visible: root.shadowPreset !== "none" && root.width > 0 && root.height > 0
        z: -2
        anchors.fill: parent
        offset.y: root.shadowY
        blur: root.shadowSpread * 1.6
        spread: 0
        radius: Math.min(root.cornerRadius, Math.min(root.width, root.height) * 0.5)
        color: Qt.rgba(0, 0, 0, root.shadowAlpha)
    }

    // Tight contact shadow that grounds the surface.
    RectangularShadow {
        visible: root.shadowPreset !== "none" && root.width > 0 && root.height > 0
        z: -1
        anchors.fill: parent
        offset.y: 1
        blur: 3
        radius: Math.min(root.cornerRadius, Math.min(root.width, root.height) * 0.5)
        color: Qt.rgba(0, 0, 0, (root.shadowPreset === "window" ? 0.18 : 0.08) * root.shadowScale)
    }

    // Pass 0: Backdrop capture
    ShaderEffectSource {
        id: rawCapture
        visible: false
        live: root.hasLiveBackdrop
        sourceItem: root.hasLiveBackdrop ? root.backdropItem : null
        sourceRect: root.captureRect
        textureSize: Qt.size(root.blurTexW, root.blurTexH)
        smooth: true
    }

    // Pass 1: Horizontal Gaussian Blur -> BlurH FBO
    ShaderEffect {
        id: blurHPass
        visible: root.hasLiveBackdrop
        x: 0; y: 0
        width: root.blurTexW
        height: root.blurTexH
        readonly property variant source: rawCapture
        readonly property vector4d u_blurParams: Qt.vector4d(root.sigmaPt, 1.0 / root.blurTexW, 1.0 / root.blurTexH, 2.0)
        vertexShader: Qt.resolvedUrl("shaders/glass_blur.vert.qsb")
        fragmentShader: Qt.resolvedUrl("shaders/glass_blur_h.frag.qsb")
    }

    ShaderEffectSource {
        id: blurHSource
        visible: false
        hideSource: true
        live: root.hasLiveBackdrop
        sourceItem: root.hasLiveBackdrop ? blurHPass : null
        textureSize: Qt.size(root.blurTexW, root.blurTexH)
        smooth: true
    }

    // Pass 2: Vertical Gaussian Blur -> BlurV FBO
    ShaderEffect {
        id: blurVPass
        visible: root.hasLiveBackdrop
        x: 0; y: 0
        width: root.blurTexW
        height: root.blurTexH
        readonly property variant source: blurHSource
        readonly property vector4d u_blurParams: Qt.vector4d(root.sigmaPt, 1.0 / root.blurTexW, 1.0 / root.blurTexH, 2.0)
        vertexShader: Qt.resolvedUrl("shaders/glass_blur.vert.qsb")
        fragmentShader: Qt.resolvedUrl("shaders/glass_blur_v.frag.qsb")
    }

    ShaderEffectSource {
        id: blurVSource
        visible: false
        hideSource: true
        live: root.hasLiveBackdrop
        sourceItem: root.hasLiveBackdrop ? blurVPass : null
        textureSize: Qt.size(root.blurTexW, root.blurTexH)
        smooth: true
    }

    // Pass 3: Liquid Glass Optical Composition (SPEC §1.1 & §1.6)
    ShaderEffect {
        id: glassShader
        anchors.fill: parent
        visible: root.width > 0 && root.height > 0 && status !== ShaderEffect.Error

        readonly property variant u_backdropBlur: root.hasLiveBackdrop ? blurVSource : dummyTex
        readonly property vector4d u_tintColor: Qt.vector4d(root.tintColor.r, root.tintColor.g, root.tintColor.b, root.tintColor.a)
        readonly property vector4d u_params0: Qt.vector4d(root.isClear ? 1.0 : 0.0, root.darkMode ? 1.0 : 0.0, root.reduceTransparency ? 1.0 : 0.0, root.highContrast ? 1.0 : 0.0)
        readonly property vector4d u_geom: Qt.vector4d(root.width, root.height, root.cornerRadius, root.captureMargin)
        readonly property vector4d u_bgInfo: Qt.vector4d(root.captureWidth, root.captureHeight, root.scrollPocketMode === "hard" ? 2.0 : (root.scrollPocketMode === "soft" ? 1.0 : 0.0), root.pocketHeight)
        readonly property vector4d u_extra: Qt.vector4d(root.hasLiveBackdrop ? 1.0 : (root.compositorGlass ? 2.0 : 0.0), 0.5, root.rimIntensityScale, root.pocketAtTop ? 1.0 : 0.0)

        vertexShader: Qt.resolvedUrl("shaders/liquid_glass.vert.qsb")
        fragmentShader: Qt.resolvedUrl("shaders/liquid_glass.frag.qsb")
    }

    // mapToItem does not subscribe to ancestor transforms. Sample after Qt
    // advances animations, before the scene is synchronized. This signal does
    // not schedule frames. Keep hidden surfaces out of the frame callback.
    property QtObject compositorBridge: typeof ShellState === "undefined" ? null : ShellState
    property var registration: null
    readonly property bool reportGlass: compositorGlass && compositorWindowTag !== "" && !!compositorBridge
    readonly property bool trackingGlass: visible && !!Window.window && Window.window.visible
        && (hasLiveBackdrop || reportGlass)

    function unregisterRegion() {
        const old = registration
        if (old && old.bridge) old.bridge.unregisterGlassRegion(old.tag, old.id)
        registration = null
    }

    function syncGlass() {
        if (!trackingGlass) return
        if (hasLiveBackdrop) {
            const sample = mapToItem(backdropItem, -captureMargin, -captureMargin, captureWidth, captureHeight)
            if (sample !== captureRect) captureRect = sample
        }
        if (!reportGlass || width < 2 || height < 2) {
            if (registration) unregisterRegion()
            return
        }
        let alpha = 1
        for (let item = root; item; item = item.parent) alpha *= item.opacity
        const bounds = mapToItem(null, 0, 0, width, height)
        if (alpha <= 0 || bounds.width < 2 || bounds.height < 2) {
            if (registration) unregisterRegion()
            return
        }
        const radius = cornerRadius * Math.min(bounds.width / width, bounds.height / height)
        const tint = tintColor.a > 0.001 ? tintColor.toString() : ""
        const tag = compositorWindowTag
        const id = compositorRegionId || (tag + ":" + Math.round(x) + "," + Math.round(y))
        const old = registration
        if (old) {
            if (old.bridge !== compositorBridge || tag !== old.tag || id !== old.id) {
                unregisterRegion()
            } else if (old.bounds === bounds && old.radius === radius && old.clear === isClear
                       && old.corners === cornerMode && old.tint === tint && old.alpha === alpha) {
                return
            }
        }
        compositorBridge.registerGlassRegion(tag, id, bounds.x, bounds.y, bounds.width, bounds.height,
                                             radius, isClear, cornerMode, tint, alpha)
        registration = { bridge: compositorBridge, tag, id, bounds, radius, clear: isClear,
                         corners: cornerMode, tint, alpha }
    }

    Connections {
        target: root.trackingGlass ? root.Window.window : null
        function onAfterAnimating() { root.syncGlass() }
    }
    onTrackingGlassChanged: {
        if (trackingGlass) syncGlass()
        else if (registration) unregisterRegion()
    }
    onReportGlassChanged: if (!reportGlass && registration) unregisterRegion()
    onCompositorRegionIdChanged: if (registration) syncGlass()
    onCompositorWindowTagChanged: if (registration) syncGlass()
    onCompositorBridgeChanged: if (registration) syncGlass()
    Component.onCompleted: syncGlass()
    Component.onDestruction: if (registration) unregisterRegion()

    // Hidden 1x1 dummy item so sampler binding 1 is always bound cleanly when no backdrop exists
    Rectangle {
        id: dummyItem
        visible: false
        width: 2
        height: 2
        color: root.darkMode ? "#282828" : "#ECECEC"
    }
    ShaderEffectSource {
        id: dummyTex
        visible: false
        sourceItem: dummyItem
        live: false
    }

    // Minimal clean fallback only on shader error
    Rectangle {
        anchors.fill: parent
        visible: glassShader.status === ShaderEffect.Error
        radius: root.cornerRadius
        color: root.reduceTransparency
            ? (root.darkMode ? "#282828" : "#ECECEC")
            : (root.darkMode ? Qt.rgba(0.16, 0.16, 0.18, 0.78) : Qt.rgba(0.95, 0.96, 0.98, 0.72))
        border.color: root.highContrast ? Theme.highContrastBorderColor : (root.darkMode ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(1, 1, 1, 0.65))
        border.width: root.highContrast ? 1.0 : 0.75
    }
}

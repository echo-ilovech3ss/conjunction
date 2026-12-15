pragma Singleton
import QtQuick

QtObject {
    id: root

    // Durations in milliseconds. See docs/design/motion-measurements.md.
    readonly property int instant: 0
    readonly property int dockTrack: 16
    readonly property int hoverSwap: 25
    readonly property int menuOpen: instant
    readonly property int fast: 80
    readonly property int menuClose: 120
    readonly property int controlCenterOpen: 300
    readonly property int controlCenterScale: 175
    readonly property int popoverClose: 80
    readonly property int popoverOpen: 320
    readonly property int windowClose: 120
    readonly property int quickSearchOpen: 170
    readonly property int reducedMotionFade: 180
    readonly property int dockMagnifyExit: 183
    readonly property int normal: 200
    readonly property int unminimizeScale: 200
    readonly property int minimizeScale: 203
    readonly property int dockMagnifyEnter: 208
    readonly property int quickSearchClose: 80
    readonly property int windowOpen: 110
    readonly property int launcherOpen: 300
    readonly property int launcherFadeIn: 100
    readonly property int launcherClose: 90
    readonly property int notificationClose: 230
    readonly property int controlCenterClose: 200
    readonly property int dockRevealDelay: 280
    readonly property int dockHide: 300
    readonly property int notificationOpen: 380
    readonly property int dockShow: 300
    readonly property int genieUnminimize: genieMinimize
    readonly property int sheetClose: 140
    readonly property int sheetOpen: 200
    readonly property int alertOpen: 450
    readonly property int alertClose: instant
    readonly property int slow: 350
    readonly property int genieMinimize: 450
    readonly property int missionControlExit: 400
    readonly property int missionControlEnter: 400
    readonly property int spacesSwipe: 550
    readonly property int dockBouncePeriod: 700

    // Spring Parameters (mass = 1.0, stiffness, damping)
    readonly property real windowOpenStiffness: 380
    readonly property real windowOpenDamping: 32
    readonly property real dockShowStiffness: 340
    readonly property real dockShowDamping: 34
    readonly property real dockMagnifyStiffness: 420
    readonly property real dockMagnifyDamping: 34
    readonly property real sheetStiffness: 280
    readonly property real sheetDamping: 33
    readonly property real popoverOpenStiffness: 450
    readonly property real popoverOpenDamping: 35
    readonly property real controlCenterStiffness: 460
    readonly property real controlCenterDamping: 36
    readonly property real notificationStiffness: 300
    readonly property real notificationDamping: 33
    readonly property real quickSearchStiffness: 440
    readonly property real quickSearchDamping: 35
    readonly property real missionControlStiffness: 220
    readonly property real missionControlDamping: 29

    // Standard Easing Curves
    readonly property int easingStandard: Easing.OutCubic
    readonly property int easingDecelerate: Easing.OutQuad
    readonly property int easingAccelerate: Easing.InQuad
    readonly property int easingReduced: Easing.InOutQuad
    readonly property var curveWindowClose: [0.22, 0.61, 0.36, 1.0, 1.0, 1.0]
    readonly property var curveGenie: [0.42, 0.0, 0.58, 1.0, 1.0, 1.0]
    readonly property var curveScaleMinimize: [0.25, 0.1, 0.25, 1.0, 1.0, 1.0]
    readonly property var curveScaleUnminimize: [0.16, 1.0, 0.3, 1.0, 1.0, 1.0]
    readonly property var curvePanelClose: [0.22, 1.0, 0.36, 1.0, 1.0, 1.0]
    readonly property var curveNotificationOpen: [0.29, 0.89, 0.34, 0.99, 1, 1]
    readonly property var curveNotificationClose: [0.29, 0.16, 0.30, 0.84, 1, 1]
    readonly property var curveOverview: [0.27, 0.98, 0.26, 1, 1, 1]
    readonly property var curveLauncher: [0.14, 0.66, 0.34, 1.07, 0.52, 1.07,
                                          0.71, 1.07, 0.82, 1, 1, 1]

    function duration(baseDuration) {
        if (Appearance.reducedMotion) {
            return baseDuration <= hoverSwap ? instant : reducedMotionFade;
        }
        return baseDuration;
    }

    function spatialDuration(baseDuration) {
        return Appearance.reducedMotion ? instant : baseDuration;
    }

    // Modal AppKit alerts reach 120% at 300 ms and settle over 150 ms.
    function alertScale(progress) {
        if (Appearance.reducedMotion) return 1;
        if (progress < 2 / 3) return 1.2 * Math.pow(progress * 1.5, 3);
        return 1 + 0.2 * Math.pow(Math.max(0, (1 - progress) * 3), 1.5);
    }

    function dockBounceOffset(progress, tileSize) {
        if (Appearance.reducedMotion || progress <= 0 || progress >= 1) return 0;
        // A 105 pt slot rises 25 pt. The magnified 132 pt slot rises 31 pt.
        return -4 * progress * (1 - progress) * (25 / 105) * tileSize;
    }

    // Displace each resting edge once. Adjacent slots share an edge, including
    // partial slots at separators. At the pointer the two offsets sum to the
    // full requested growth. Outside three pitches the offset stays constant.
    function dockEdgeOffset(distPx, baseTileSize, maxTileSize, slotPitch) {
        if (Appearance.reducedMotion || slotPitch <= 0 || maxTileSize <= baseTileSize)
            return 0;
        const pitchDistance = Math.max(-3, Math.min(3, distPx / slotPitch));
        return (maxTileSize - baseTileSize) * Math.sin(pitchDistance * Math.PI / 6)
            / (2 * Math.sin(Math.PI / 12));
    }

    function dockScaleAtDistance(distPx, baseTileSize, maxTileSize, slotPitch) {
        const half = slotPitch * 0.5;
        return baseTileSize + (dockEdgeOffset(distPx + half, baseTileSize, maxTileSize, slotPitch)
            - dockEdgeOffset(distPx - half, baseTileSize, maxTileSize, slotPitch));
    }
}

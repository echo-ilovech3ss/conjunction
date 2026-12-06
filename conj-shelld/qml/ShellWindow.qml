import QtQuick
import QtQuick.Window
import Conjunction.Design

// Root Desktop Shell supporting both multi-window Wayland LayerShell panels AND
// single-window Composite Verification Mode with real Clear/Regular Glass backdrop refraction.
//
// The root must NOT be an Item: since Qt 6.7 a Window declared inside an Item becomes a
// child window of that Item's window, and this root Item is never placed in a window, so
// none of the shell windows were ever shown (a black desktop). A QtObject root keeps them
// top-level.
QtObject {
    id: rootContainer

    // Synchronize Conjunction.Design Appearance singleton dynamically from ShellState
    function syncDesignTokens() {
        Appearance.setMode(ShellState.isDark ? "dark" : "light");
        Appearance.setAccent(ShellState.accentColor);
        Appearance.setReducedMotion(ShellState.reducedMotion);
        Appearance.setReduceTransparency(ShellState.reduceTransparency);
        Appearance.setIncreaseContrast(ShellState.increaseContrast);
        if (typeof initialRtl !== "undefined" && initialRtl) Appearance.setLayoutDirection(Qt.RightToLeft);
        if (typeof initialFontScale !== "undefined" && initialFontScale > 0) Appearance.setFontScale(initialFontScale);
    }

    Component.onCompleted: syncDesignTokens()

    readonly property bool anyLayerOverlayActive: ShellState.controlCenterVisible
        || ShellState.notificationCenterVisible
        || ShellState.spotlightVisible
        || ShellState.appLauncherVisible
        || ShellState.appSwitcherVisible
        || ShellState.quickNoteVisible
        || ShellState.forceQuitVisible
        || ShellState.aboutAppVisible
        || ShellState.overviewActive
        || ShellState.activeBanners.length > 0

    readonly property bool overlayNeedsExclusiveKeys: ShellState.spotlightVisible
        || ShellState.appSwitcherVisible
        || ShellState.forceQuitVisible
        || ShellState.appLauncherVisible

    onAnyLayerOverlayActiveChanged: {
        if (!anyLayerOverlayActive && ShellState.layerShellMode) {
            ShellState.clearGlassRegions("overlay");
        }
    }
    onOverlayNeedsExclusiveKeysChanged: {
        if (ShellState.layerShellMode) {
            ShellState.setLayerKeyboardExclusive(lsOverlayWindow, overlayNeedsExclusiveKeys);
        }
    }

    property list<QtObject> shellObjects: [
    Connections {
        target: ShellState
        function onThemeChanged() { rootContainer.syncDesignTokens(); }
        function onAccentColorChanged() { rootContainer.syncDesignTokens(); }
        function onReducedMotionChanged() { rootContainer.syncDesignTokens(); }
        function onReduceTransparencyChanged() { rootContainer.syncDesignTokens(); }
        function onIncreaseContrastChanged() { rootContainer.syncDesignTokens(); }
    },

    // ---- 1. COMPOSITE WINDOW MODE (screenshot, headless/Xvfb check, or --composite) ----
    Window {
        id: compositeWindow
        visible: !ShellState.layerShellMode
        width: (typeof initialCompositeWidth !== "undefined" && initialCompositeWidth > 0) ? initialCompositeWidth : 1280
        height: (typeof initialCompositeHeight !== "undefined" && initialCompositeHeight > 0) ? initialCompositeHeight : 800
        title: "Conjunction Desktop Shell"
        color: Appearance.isDark ? "#0D1526" : "#CFE4F7"
        flags: Qt.FramelessWindowHint | Qt.Window

        Item {
            id: desktopCanvas
            width: compositeWindow.width
            height: compositeWindow.height
            LayoutMirroring.enabled: Appearance.isRTL
            LayoutMirroring.childrenInherit: true

            // Crisp procedural Light/Dark Conjunction Desktop Wallpaper (Backdrop for Liquid Glass shader)
        DesktopWallpaper {
            id: wallpaperBackdrop
            anchors.fill: parent
        }

        TopBar {
            id: topBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            backdropItem: wallpaperBackdrop
            z: 50
        }

        Dock {
            id: dockBar
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            backdropItem: wallpaperBackdrop
            z: 45
        }

        ControlCenter {
            visible: ShellState.controlCenterVisible
            anchors.top: topBar.bottom
            anchors.topMargin: 6 - outerInset
            anchors.right: parent.right
            anchors.rightMargin: 8 - outerInset
            backdropItem: wallpaperBackdrop
            z: 70
        }

        NotificationCenter {
            visible: ShellState.notificationCenterVisible
            anchors.top: topBar.bottom
            anchors.topMargin: 10
            anchors.right: parent.right
            anchors.rightMargin: 12
            backdropItem: wallpaperBackdrop
            z: 72
        }

        NotificationBanner {
            visible: ShellState.activeBanners.length > 0
                && !ShellState.notificationCenterVisible
                && !ShellState.controlCenterVisible
                && !ShellState.overviewActive
                && !ShellState.quickNoteVisible
                && !ShellState.appLauncherVisible
                && !ShellState.spotlightVisible
            anchors.top: topBar.bottom
            anchors.topMargin: 12
            anchors.right: parent.right
            anchors.rightMargin: 14
            backdropItem: wallpaperBackdrop
            z: 74
        }

        Spotlight {
            id: compSpotlight
            visible: ShellState.spotlightVisible
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.min(165, Math.max(40, Math.round((parent.height - 96 - height) * 0.45)))
            backdropItem: wallpaperBackdrop
            z: 80
        }

        AppLauncher {
            visible: ShellState.appLauncherVisible
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -24
            backdropItem: wallpaperBackdrop
            z: 82
        }

        AppSwitcherHUD {
            visible: ShellState.appSwitcherVisible
            anchors.centerIn: parent
            backdropItem: wallpaperBackdrop
            z: 85
        }

        QuickNoteOverlay {
            visible: ShellState.quickNoteVisible
            anchors.right: parent.right
            anchors.rightMargin: 24
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 112
            backdropItem: wallpaperBackdrop
            z: 76
        }

        ForceQuitOverlay {
            visible: ShellState.forceQuitVisible
            anchors.centerIn: parent
            backdropItem: wallpaperBackdrop
            z: 86
        }

        AboutAppOverlay {
            visible: ShellState.aboutAppVisible
            anchors.centerIn: parent
            backdropItem: wallpaperBackdrop
            z: 87
        }

        OverviewOverlay {
            visible: ShellState.overviewActive
            anchors.fill: parent
            backdropItem: wallpaperBackdrop
            z: 90
        }
        }
    },

    // ---- 2. WAYLAND LAYERSHELL MULTI-WINDOW MODE (Native KWin 6 Desktop Session) ----
    // Each layer window starts hidden: LayerShellQt must be attached before the first
    // show, or the window is created as an ordinary xdg-toplevel (KWin then places the
    // menu bar and dock as floating windows in the middle of the screen).
    Window {
        id: lsBackgroundWindow
        title: "conjunction-background"
        visible: false
        width: Screen.width
        height: Screen.height
        color: Appearance.isDark ? "#0D1526" : "#CFE4F7"
        flags: Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
        Component.onCompleted: {
            if (ShellState.layerShellMode) ShellState.bindLayerShell(lsBackgroundWindow, "background", -1)
            visible = Qt.binding(function() { return ShellState.layerShellMode })
        }

        DesktopWallpaper {
            width: lsBackgroundWindow.width
            height: lsBackgroundWindow.height
        }
    },

    Window {
        id: lsTopBarWindow
        title: "conjunction-topbar"
        visible: false
        width: Screen.width
        // Menus (system menu, app menu, File/Edit/View...) drop down below the bar, so the bar's
        // surface grows to full height while one is open; otherwise they are clipped to
        // the 28 pt strip and nothing appears. The exclusive zone stays at bar height.
        height: lsTopBar.openMenuIndex >= -2 ? Screen.height : (ShellState.notchBar ? 39 : 28)
        color: "transparent"
        flags: Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
        Component.onCompleted: {
            if (ShellState.layerShellMode) ShellState.bindLayerShell(lsTopBarWindow, "topbar", ShellState.notchBar ? 39 : 28)
            visible = Qt.binding(function() { return ShellState.layerShellMode && !ShellState.isFullscreen })
        }

        Item {
            width: lsTopBarWindow.width
            height: lsTopBarWindow.height
            LayoutMirroring.enabled: Appearance.isRTL
            LayoutMirroring.childrenInherit: true

            // Click anywhere outside an open menu closes it (macOS behaviour).
            MouseArea {
                anchors.fill: parent
                enabled: lsTopBar.openMenuIndex >= -2
                onClicked: lsTopBar.closeMenus()
            }

            TopBar {
                id: lsTopBar
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
            }
        }
    },

    Window {
        id: lsDockWindow
        title: "conjunction-dock"
        visible: false
        width: Math.max(480, lsDock.width)
        height: lsDock.contextMenuOpen ? Math.max(lsDock.height, 320) : lsDock.height
        color: "transparent"
        flags: Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
        Component.onCompleted: {
            if (ShellState.layerShellMode) ShellState.bindLayerShell(lsDockWindow, "dock", 0)
            visible = Qt.binding(function() { return ShellState.layerShellMode && !ShellState.isFullscreen })
        }

        Item {
            width: lsDockWindow.width
            height: lsDockWindow.height
            LayoutMirroring.enabled: Appearance.isRTL
            LayoutMirroring.childrenInherit: true

            MouseArea {
                anchors.fill: parent
                enabled: lsDock.contextMenuOpen
                onClicked: lsDock.closeContextMenu()
            }

            Dock {
                id: lsDock
                anchors.bottom: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter
            }
        }
    },

    Window {
        id: lsOverlayWindow
        title: "conjunction-overlay"
        visible: false
        width: Screen.width
        height: Screen.height
        color: "transparent"
        flags: Qt.FramelessWindowHint
        Component.onCompleted: {
            if (ShellState.layerShellMode) ShellState.bindLayerShell(lsOverlayWindow, "overlay", -1)
            visible = Qt.binding(function() { return ShellState.layerShellMode && rootContainer.anyLayerOverlayActive })
        }

        Item {
            id: overlayCanvas
            width: lsOverlayWindow.width
            height: lsOverlayWindow.height
            LayoutMirroring.enabled: Appearance.isRTL
            LayoutMirroring.childrenInherit: true

            MouseArea {
                anchors.fill: parent
                onClicked: {
                    ShellState.controlCenterVisible = false;
                    ShellState.notificationCenterVisible = false;
                    ShellState.spotlightVisible = false;
                    ShellState.appLauncherVisible = false;
                    ShellState.forceQuitVisible = false;
                    ShellState.aboutAppVisible = false;
                }
            }

            ControlCenter {
                visible: ShellState.controlCenterVisible
                anchors.top: parent.top
                anchors.topMargin: (ShellState.notchBar ? 39 : 28) + 6 - outerInset
                anchors.right: parent.right
                anchors.rightMargin: 8 - outerInset
            }

            NotificationCenter {
                visible: ShellState.notificationCenterVisible
                anchors.top: parent.top
                anchors.topMargin: (ShellState.notchBar ? 39 : 28) + 10
                anchors.right: parent.right
                anchors.rightMargin: 12
            }

            NotificationBanner {
                visible: ShellState.activeBanners.length > 0
                    && !ShellState.notificationCenterVisible
                    && !ShellState.controlCenterVisible
                    && !ShellState.overviewActive
                    && !ShellState.quickNoteVisible
                    && !ShellState.appLauncherVisible
                    && !ShellState.spotlightVisible
                    && !ShellState.forceQuitVisible
                    && !ShellState.aboutAppVisible
                anchors.top: parent.top
                anchors.topMargin: (ShellState.notchBar ? 39 : 28) + 12
                anchors.right: parent.right
                anchors.rightMargin: 14
            }

            Spotlight {
                id: lsSpotlight
                visible: ShellState.spotlightVisible
                anchors.horizontalCenter: parent.horizontalCenter
                y: Math.min(165, Math.max(40, Math.round((parent.height - 96 - height) * 0.45)))
            }

            AppLauncher {
                visible: ShellState.appLauncherVisible
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -24
            }

            AppSwitcherHUD {
                visible: ShellState.appSwitcherVisible
                anchors.centerIn: parent
            }

            QuickNoteOverlay {
                visible: ShellState.quickNoteVisible
                anchors.right: parent.right
                anchors.rightMargin: 24
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 112
            }

            ForceQuitOverlay {
                visible: ShellState.forceQuitVisible
                anchors.centerIn: parent
            }

            AboutAppOverlay {
                visible: ShellState.aboutAppVisible
                anchors.centerIn: parent
            }

            OverviewOverlay {
                visible: ShellState.overviewActive
                anchors.fill: parent
            }
        }
    }
    ]
}

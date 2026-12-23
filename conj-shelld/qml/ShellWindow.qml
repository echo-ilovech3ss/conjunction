import QtQuick
import QtQml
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
        Appearance.setReduceTransparency(ShellState.reduceTransparency || ShellState.liteMode);
        Appearance.setIncreaseContrast(ShellState.increaseContrast);
        if (typeof initialRtl !== "undefined" && initialRtl) Appearance.setLayoutDirection(Qt.RightToLeft);
        if (typeof initialFontScale !== "undefined" && initialFontScale > 0) Appearance.setFontScale(initialFontScale);
    }

    Component.onCompleted: syncDesignTokens()

    readonly property bool dismissiblePanelActive: ShellState.controlCenterVisible
        || ShellState.notificationCenterVisible
        || ShellState.spotlightVisible
        || ShellState.appLauncherVisible
        || ShellState.appSwitcherVisible
        || ShellState.forceQuitVisible
        || ShellState.aboutAppVisible
        || ShellState.overviewActive
    readonly property bool anyLayerOverlayActive: dismissiblePanelActive || ShellState.quickNoteVisible

    // The window must outlive the input grab. Do not depend on effective Item.visible
    // here, since it can itself depend on the visibility of the window.
    readonly property bool panelsPresented: {
        const canvas = ShellState.layerShellMode ? overlayCanvas : (compositeShell.object ? compositeShell.object.canvas : null);
        if (!canvas) return false;
        for (const item of canvas.children) {
            if (item && item.presented === true) return true;
        }
        return false;
    }
    readonly property bool anyLayerOverlayPresented: anyLayerOverlayActive || panelsPresented
        || lsBanner.hasBanners

    readonly property bool overlayNeedsExclusiveKeys: ShellState.spotlightVisible
        || ShellState.appSwitcherVisible
        || ShellState.forceQuitVisible
        || ShellState.appLauncherVisible

    function syncOverlayKeyboard() {
        if (lsOverlayWindow.layerBound) {
            ShellState.setLayerKeyboardExclusive(lsOverlayWindow, overlayNeedsExclusiveKeys, anyLayerOverlayActive);
        }
    }
    onOverlayNeedsExclusiveKeysChanged: syncOverlayKeyboard()
    onAnyLayerOverlayActiveChanged: syncOverlayKeyboard()
    onAnyLayerOverlayPresentedChanged: {
        if (!anyLayerOverlayPresented && ShellState.layerShellMode) ShellState.clearGlassRegions("overlay");
    }

    function dismissPanels() {
        ShellState.controlCenterVisible = false;
        ShellState.notificationCenterVisible = false;
        ShellState.spotlightVisible = false;
        ShellState.appLauncherVisible = false;
        ShellState.appSwitcherVisible = false;
        ShellState.forceQuitVisible = false;
        ShellState.aboutAppVisible = false;
    }

    // Set each mask once LayerShellQt owns the window, before mapping it.
    component LayerWindow: Window {
        property bool layerBound: false
        required property var inputRects
        function syncInput() {
            if (layerBound) ShellState.setLayerInputRects(this, inputRects)
        }
        onInputRectsChanged: syncInput()
        onLayerBoundChanged: syncInput()
        onWidthChanged: syncInput()
        onHeightChanged: syncInput()
    }

    property list<QtObject> shellObjects: [
    Connections {
        target: ShellState
        function onThemeChanged() { rootContainer.syncDesignTokens(); }
        function onAccentColorChanged() { rootContainer.syncDesignTokens(); }
        function onReducedMotionChanged() { rootContainer.syncDesignTokens(); }
        function onReduceTransparencyChanged() { rootContainer.syncDesignTokens(); }
        function onIncreaseContrastChanged() { rootContainer.syncDesignTokens(); }
        function onLiteModeChanged() { rootContainer.syncDesignTokens(); }
    },

    // ---- 1. COMPOSITE WINDOW MODE (screenshot, headless/Xvfb check, or --composite) ----
    // Not created at all in a normal session, where it would be a second, invisible desktop in memory.
    Instantiator {
        id: compositeShell
        active: !ShellState.layerShellMode
        delegate: Window {
        id: compositeWindow
        readonly property Item canvas: desktopCanvas
        visible: true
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

        MouseArea {
            anchors.fill: parent
            z: 49
            enabled: topBar.menuOpen || dockBar.contextMenuOpen || rootContainer.dismissiblePanelActive
            onClicked: {
                topBar.closeMenus();
                if (dockBar.contextMenuOpen) dockBar.closeContextMenu();
                rootContainer.dismissPanels();
            }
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
            z: dockBar.contextMenuPresented ? 51 : 45
        }

        ControlCenter {
            open: !ShellState.layerShellMode && ShellState.controlCenterVisible
            anchors.top: topBar.bottom
            anchors.topMargin: 6 - outerInset
            anchors.right: parent.right
            anchors.rightMargin: 8 - outerInset
            backdropItem: wallpaperBackdrop
            z: 70
        }

        NotificationCenter {
            open: !ShellState.layerShellMode && ShellState.notificationCenterVisible
            anchors.top: topBar.bottom
            anchors.topMargin: 10
            anchors.right: parent.right
            anchors.rightMargin: 12
            backdropItem: wallpaperBackdrop
            z: 72
        }

        NotificationBanner {
            banners: ShellState.layerShellMode ? [] : ShellState.activeBanners
            visible: hasBanners && !rootContainer.panelsPresented
            onDismissRequested: id => ShellState.dismissNotification(id)
            anchors.top: topBar.bottom
            anchors.topMargin: 12
            anchors.right: parent.right
            anchors.rightMargin: 14
            backdropItem: wallpaperBackdrop
            z: 74
        }

        Spotlight {
            id: compSpotlight
            open: !ShellState.layerShellMode && ShellState.spotlightVisible
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.min(165, Math.max(40, Math.round((parent.height - 96 - height) * 0.45)))
            backdropItem: wallpaperBackdrop
            z: 80
        }

        AppLauncher {
            open: !ShellState.layerShellMode && ShellState.appLauncherVisible
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -24
            backdropItem: wallpaperBackdrop
            z: 82
        }

        AppSwitcherHUD {
            open: !ShellState.layerShellMode && ShellState.appSwitcherVisible
            anchors.centerIn: parent
            backdropItem: wallpaperBackdrop
            z: 85
        }

        QuickNoteOverlay {
            open: !ShellState.layerShellMode && ShellState.quickNoteVisible
            anchors.right: parent.right
            anchors.rightMargin: 24
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 112
            backdropItem: wallpaperBackdrop
            z: 76
        }

        ForceQuitOverlay {
            open: !ShellState.layerShellMode && ShellState.forceQuitVisible
            anchors.centerIn: parent
            backdropItem: wallpaperBackdrop
            z: 86
        }

        AboutAppOverlay {
            open: !ShellState.layerShellMode && ShellState.aboutAppVisible
            anchors.centerIn: parent
            backdropItem: wallpaperBackdrop
            z: 87
        }

        OverviewOverlay {
            open: !ShellState.layerShellMode && ShellState.overviewActive
            anchors.fill: parent
            backdropItem: wallpaperBackdrop
            z: 90
        }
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

    LayerWindow {
        id: lsTopBarWindow
        title: "conjunction-topbar"
        visible: false
        width: Screen.width
        // Keep the full height through the fade. Only the strip takes clicks after dismissal.
        height: lsTopBar.menuPresented ? Screen.height : lsTopBar.height
        inputRects: [Qt.rect(0, 0, width, lsTopBar.menuOpen ? height : lsTopBar.height)]
        color: "transparent"
        flags: Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
        Component.onCompleted: {
            if (ShellState.layerShellMode) ShellState.bindLayerShell(lsTopBarWindow, "topbar", ShellState.notchBar ? 39 : 28)
            layerBound = ShellState.layerShellMode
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
                enabled: lsTopBar.menuOpen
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

    LayerWindow {
        id: lsDockWindow
        title: "conjunction-dock"
        inputRects: [Qt.rect(lsDock.x + lsDock.inputRect.x, lsDock.y + lsDock.inputRect.y,
                             lsDock.inputRect.width, lsDock.inputRect.height)]
        visible: false
        width: Math.max(480, lsDock.width)
        height: lsDock.contextMenuPresented ? Math.max(lsDock.height, 320, lsDock.contextMenuExtent) : lsDock.height
        color: "transparent"
        flags: Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
        Component.onCompleted: {
            if (ShellState.layerShellMode) ShellState.bindLayerShell(lsDockWindow, "dock", 0)
            layerBound = ShellState.layerShellMode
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

    LayerWindow {
        id: lsOverlayWindow
        title: "conjunction-overlay"
        inputRects: rootContainer.dismissiblePanelActive
            ? [Qt.rect(0, 0, width, height)]
            : ShellState.quickNoteVisible ? [Qt.rect(lsQuickNote.x, lsQuickNote.y, lsQuickNote.width, lsQuickNote.height)]
            : lsBanner.inputRects
        visible: false
        width: Screen.width
        height: Screen.height
        color: "transparent"
        flags: Qt.FramelessWindowHint
        Component.onCompleted: {
            if (ShellState.layerShellMode) ShellState.bindLayerShell(lsOverlayWindow, "overlay", -1)
            layerBound = ShellState.layerShellMode
            rootContainer.syncOverlayKeyboard()
            visible = Qt.binding(function() { return ShellState.layerShellMode && rootContainer.anyLayerOverlayPresented })
        }

        Item {
            id: overlayCanvas
            width: lsOverlayWindow.width
            height: lsOverlayWindow.height
            LayoutMirroring.enabled: Appearance.isRTL
            LayoutMirroring.childrenInherit: true

            MouseArea {
                anchors.fill: parent
                enabled: rootContainer.dismissiblePanelActive
                onClicked: rootContainer.dismissPanels()
            }

            ControlCenter {
                open: ShellState.layerShellMode && ShellState.controlCenterVisible
                anchors.top: parent.top
                anchors.topMargin: (ShellState.notchBar ? 39 : 28) + 6 - outerInset
                anchors.right: parent.right
                anchors.rightMargin: 8 - outerInset
            }

            NotificationCenter {
                open: ShellState.layerShellMode && ShellState.notificationCenterVisible
                anchors.top: parent.top
                anchors.topMargin: (ShellState.notchBar ? 39 : 28) + 10
                anchors.right: parent.right
                anchors.rightMargin: 12
            }

            NotificationBanner {
                id: lsBanner
                layerMode: true
                banners: ShellState.layerShellMode ? ShellState.activeBanners : []
                visible: hasBanners && !rootContainer.panelsPresented
                onDismissRequested: id => ShellState.dismissNotification(id)
                anchors.top: parent.top
                anchors.topMargin: (ShellState.notchBar ? 39 : 28) + 12
                anchors.right: parent.right
                anchors.rightMargin: 14
            }

            Spotlight {
                id: lsSpotlight
                open: ShellState.layerShellMode && ShellState.spotlightVisible
                anchors.horizontalCenter: parent.horizontalCenter
                y: Math.min(165, Math.max(40, Math.round((parent.height - 96 - height) * 0.45)))
            }

            AppLauncher {
                open: ShellState.layerShellMode && ShellState.appLauncherVisible
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -24
            }

            AppSwitcherHUD {
                open: ShellState.layerShellMode && ShellState.appSwitcherVisible
                anchors.centerIn: parent
            }

            QuickNoteOverlay {
                id: lsQuickNote
                open: ShellState.layerShellMode && ShellState.quickNoteVisible
                anchors.right: parent.right
                anchors.rightMargin: 24
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 112
            }

            ForceQuitOverlay {
                open: ShellState.layerShellMode && ShellState.forceQuitVisible
                anchors.centerIn: parent
            }

            AboutAppOverlay {
                open: ShellState.layerShellMode && ShellState.aboutAppVisible
                anchors.centerIn: parent
            }

            OverviewOverlay {
                open: ShellState.layerShellMode && ShellState.overviewActive
                anchors.fill: parent
            }
        }
    }
    ]
}

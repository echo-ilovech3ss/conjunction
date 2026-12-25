import QtQuick
import QtQuick.Layouts
import QtQuick.Effects
import Conjunction.Design

Item {
    id: root
    property Item backdropItem: null
    height: ShellState.notchBar ? 39 : 28 // SPEC §4.1: 39 pt notched / 28 pt standard

    property int openMenuIndex: -3 // -2 = App Menu, -1 = System Menu, 0..N = Global Menu
    property var activeMenuChildren: []
    property real activeMenuX: 16

    readonly property bool menuOpen: openMenuIndex >= -2 && activeMenuChildren.length > 0
    readonly property bool menuPresented: menuOpen || menuPopup.opacity > 0

    function closeMenus() {
        menuHideDelay.stop();
        openMenuIndex = -3;
    }

    onMenuPresentedChanged: if (!menuPresented) activeMenuChildren = []
    onMenuOpenChanged: if (menuOpen) menuHideDelay.stop()

    Timer {
        id: menuHideDelay
        interval: 200 // SPEC §4.1: 200 ms hide delay
        onTriggered: {
            if (!menuPopupHover.containsMouse && !barHover.containsMouse) {
                root.closeMenus();
            }
        }
    }

    MouseArea {
        id: barHover
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.NoButton
        onExited: if (root.menuOpen) menuHideDelay.restart()
    }

    // SPEC §4.1 Liquid Glass Menu Bar backdrop
    GlassSurface {
        anchors.fill: parent
        variant: "regular"
        cornerRadius: 0
        shadowPreset: "none"
        backdropItem: root.backdropItem
        compositorGlass: ShellState.layerShellMode && root.backdropItem === null
        compositorWindowTag: "topbar"
        compositorRegionId: "topbar-strip"

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Theme.separatorColor
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 2

        // 1. Conjunction System Mark Button (SPEC §4.1: 20x20 monochrome emblem)
        Item {
            id: systemBtn
            Layout.preferredWidth: 36
            Layout.preferredHeight: 22
            Layout.alignment: Qt.AlignVCenter

            Rectangle {
                anchors.fill: parent
                radius: 6
                color: root.openMenuIndex === -1
                    ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.10))
                    : (sysArea.containsMouse ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06)) : "transparent")
                Behavior on color { ColorAnimation { duration: Motion.hoverSwap } }
            }

            Image {
                id: markImg
                anchors.centerIn: parent
                width: 18
                height: 18
                sourceSize.width: 36
                sourceSize.height: 36
                source: Qt.resolvedUrl("assets/conjunction-mark.svg")
                visible: false
            }

            MultiEffect {
                anchors.fill: markImg
                source: markImg
                colorization: 1.0
                colorizationColor: Theme.labelColor
                brightness: 1.0
            }

            MouseArea {
                id: sysArea
                anchors.fill: parent
                hoverEnabled: true
                onEntered: {
                    if (root.openMenuIndex !== -3 && root.openMenuIndex !== -1) {
                        root.openSystemMenu();
                    }
                }
                onClicked: {
                    if (root.openMenuIndex === -1) root.closeMenus();
                    else root.openSystemMenu();
                }
            }
        }

        // 2. Active Application Title (Bold 13pt, opens macOS Application Menu)
        Item {
            id: appTitleBtn
            Layout.preferredWidth: Math.min(appTitleText.implicitWidth + 20, Math.max(72, Math.round(root.width * 0.22)))
            Layout.minimumWidth: 48
            Layout.maximumWidth: Math.max(72, Math.round(root.width * 0.24))
            Layout.preferredHeight: 22
            Layout.alignment: Qt.AlignVCenter

            Rectangle {
                anchors.fill: parent
                radius: 6
                color: root.openMenuIndex === -2
                    ? Theme.systemBlue
                    : (appTitleArea.containsMouse
                        ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06))
                        : "transparent")
                Behavior on color { ColorAnimation { duration: Motion.hoverSwap } }
            }

            Text {
                id: appTitleText
                width: Math.min(implicitWidth, Math.max(0, parent.width - 12))
                anchors.centerIn: parent
                text: ShellState.activeAppName
                color: root.openMenuIndex === -2 ? "#FFFFFF" : Theme.labelColor
                font: Typography.headlineBold
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
            }

            MouseArea {
                id: appTitleArea
                anchors.fill: parent
                hoverEnabled: true
                onEntered: {
                    if (root.openMenuIndex !== -3 && root.openMenuIndex !== -2) {
                        root.openAppMenu(appTitleBtn.mapToItem(root, 0, 0).x);
                    }
                }
                onClicked: {
                    if (root.openMenuIndex === -2) root.closeMenus();
                    else root.openAppMenu(appTitleBtn.mapToItem(root, 0, 0).x);
                }
            }
        }

        // 3. Global Menus ("File", "Edit", "View", "Go", "Window", "Help")
        Item {
            id: menuBarContainer
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: 24
            Layout.alignment: Qt.AlignVCenter
            clip: true

            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                Repeater {
                    // Apps that do not export a menu (most Wayland apps today) get a
                    // minimal generic bar. Only entries the shell can actually perform are
                    // enabled; app-specific ones stay visible but greyed out.
                    model: ShellState.globalMenus.length > 0 ? ShellState.globalMenus : [
                        { "id": 1, "label": "File",   "children": [{"id": 102, "label": "Close Window", "action": "closeWindow", "shortcut": "⌘W", "enabled": ShellState.activeWindowId !== ""}] },
                        { "id": 2, "label": "Edit",   "children": [{"id": 201, "label": "Copy", "shortcut": "⌘C", "enabled": false}, {"id": 202, "label": "Paste", "shortcut": "⌘V", "enabled": false}] },
                        { "id": 4, "label": "Window", "children": [{"id": 401, "label": "Minimize", "action": "minimizeWindow", "shortcut": "⌘M", "enabled": ShellState.activeWindowId !== ""}] },
                        { "id": 5, "label": "Help",   "children": [{"id": 501, "label": "Conjunction Help", "action": "settings", "shortcut": "", "enabled": true}] }
                    ]

                    delegate: Item {
                        id: menuBtn
                        readonly property int idealWidth: Math.min(110, menuLabel.implicitWidth + 16)
                        readonly property int availWidth: Math.max(0, menuBarContainer.width - x)
                        visible: availWidth >= 32
                        width: visible ? Math.min(idealWidth, availWidth) : 0
                        height: 22

                        Rectangle {
                            anchors.fill: parent
                            radius: 6
                            color: root.openMenuIndex === index
                                ? Theme.systemBlue
                                : (mHover.containsMouse ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06)) : "transparent")
                            Behavior on color { ColorAnimation { duration: Motion.hoverSwap } }
                        }

                        Text {
                            id: menuLabel
                            width: Math.min(implicitWidth, Math.max(0, parent.width - 10))
                            anchors.centerIn: parent
                            text: modelData.label || ""
                            color: root.openMenuIndex === index ? "#FFFFFF" : Theme.labelColor
                            font: Typography.body
                            elide: Text.ElideRight
                        }

                        MouseArea {
                            id: mHover
                            anchors.fill: parent
                            hoverEnabled: true
                            property bool openedOnPress: false
                            onEntered: {
                                if (root.openMenuIndex >= -2) {
                                    root.openGlobalMenu(index, menuBtn.mapToItem(root, 0, 0).x, modelData.children || []);
                                }
                            }
                            // Toggle on press, based on the state before this click: with a
                            // menu already open, hovering opens this one and the click that
                            // follows used to close it again.
                            onPressed: openedOnPress = root.openMenuIndex !== index || root.hoverOpenedRecently()
                            onClicked: {
                                if (root.openMenuIndex === index && !openedOnPress) root.closeMenus();
                                else root.openGlobalMenu(index, menuBtn.mapToItem(root, 0, 0).x, modelData.children || []);
                            }
                        }
                    }
                }
            }
        }

        // 4. Right Status Tray (Audio, Network, Conditional Battery, Search, Control Center, Clock + Badge)
        RowLayout {
            Layout.alignment: Qt.AlignVCenter
            spacing: 2

            // Audio Volume (scroll wheel adjusts ±5%, click opens Control Center, right-click toggles mute)
            Item {
                Layout.preferredWidth: 28
                Layout.preferredHeight: 22
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: volArea.containsMouse ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06)) : "transparent"
                }
                Icon {
                    anchors.centerIn: parent
                    name: (ShellState.muted || ShellState.volume === 0) ? "volume-mute" : "volume"
                    size: 15
                    color: (ShellState.muted || ShellState.volume === 0) ? Theme.secondaryLabelColor : Theme.labelColor
                }
                MouseArea {
                    id: volArea
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (m) => {
                        if (m.button === Qt.RightButton) ShellState.toggleMute();
                        else ShellState.toggleControlCenter();
                    }
                    onWheel: (w) => {
                        ShellState.adjustVolume(w.angleDelta.y > 0 ? 5 : -5);
                    }
                }
            }

            // Conditional Battery Pill (only when laptop/UPS battery exists — Law L08!)
            Item {
                visible: ShellState.hasBattery
                Layout.preferredWidth: visible ? (batRow.implicitWidth + 12) : 0
                Layout.preferredHeight: 22
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: batArea.containsMouse ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06)) : "transparent"
                }
                Row {
                    id: batRow
                    anchors.centerIn: parent
                    spacing: 4
                    Icon { name: "battery"; size: 15; color: ShellState.batteryCharging ? Theme.systemGreen : Theme.labelColor; anchors.verticalCenter: parent.verticalCenter }
                    Text { text: ShellState.batteryPercent + "%"; color: Theme.labelColor; font: Typography.caption1; anchors.verticalCenter: parent.verticalCenter }
                }
                MouseArea { id: batArea; anchors.fill: parent; hoverEnabled: true; onClicked: ShellState.OpenSetting("about") }
            }

            // Honest Network Status (Wi-Fi vs Ethernet vs Offline)
            Item {
                Layout.preferredWidth: 28
                Layout.preferredHeight: 22
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: wfArea.containsMouse ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06)) : "transparent"
                }
                Icon {
                    anchors.centerIn: parent
                    name: ShellState.networkType === "offline" ? "wifi-off"
                        : (ShellState.networkType === "ethernet" ? "globe" : (ShellState.wifiEnabled ? "wifi" : "wifi-off"))
                    size: 15
                    color: ShellState.networkType === "offline" ? Theme.secondaryLabelColor : Theme.labelColor
                }
                MouseArea { id: wfArea; anchors.fill: parent; hoverEnabled: true; onClicked: ShellState.toggleControlCenter() }
            }

            // Search / Quick Search Trigger
            Item {
                Layout.preferredWidth: 28
                Layout.preferredHeight: 22
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: ShellState.spotlightVisible
                        ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.10))
                        : (spArea.containsMouse ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06)) : "transparent")
                }
                Icon { anchors.centerIn: parent; name: "search"; size: 15; color: Theme.labelColor }
                MouseArea { id: spArea; anchors.fill: parent; hoverEnabled: true; onClicked: ShellState.toggleSpotlight() }
            }

            // Control Center Toggle
            Item {
                Layout.preferredWidth: 28
                Layout.preferredHeight: 22
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: ShellState.controlCenterVisible
                        ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.10))
                        : (ccArea.containsMouse ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06)) : "transparent")
                }
                Icon { anchors.centerIn: parent; name: "sliders"; size: 15; color: Theme.labelColor }
                MouseArea { id: ccArea; anchors.fill: parent; hoverEnabled: true; onClicked: ShellState.toggleControlCenter() }
            }

            // Notification Center + Tabular-Numeral Clock + Unread Badge
            Item {
                Layout.preferredWidth: Math.max(122, clockTxt.implicitWidth + (ShellState.notificationHistory.length > 0 ? 28 : 18))
                Layout.preferredHeight: 22
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: ShellState.notificationCenterVisible
                        ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.10))
                        : (clkArea.containsMouse ? (Appearance.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.06)) : "transparent")
                }
                Row {
                    anchors.centerIn: parent
                    spacing: 5
                    Text {
                        id: clockTxt
                        text: ShellState.systemTime
                        color: Theme.labelColor
                        font: Typography.menuBarClock
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Rectangle {
                        visible: ShellState.notificationHistory.length > 0
                        width: 6; height: 6; radius: 3
                        color: Theme.systemBlue
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                MouseArea { id: clkArea; anchors.fill: parent; hoverEnabled: true; onClicked: ShellState.toggleNotificationCenter() }
            }
        }
    }

    // Floating Dropdown Menu (SPEC §4.1: 12 pt radius, 8 pt item highlight #0088FF, 24 pt rows)
    function openSystemMenu() {
        root.openMenuIndex = -1;
        root.activeMenuX = 8;
        var items = [
            { "id": -10, "label": "About This Computer", "action": "about", "shortcut": "", "enabled": true },
            { "id": -97, "separator": true },
            { "id": -11, "label": "System Settings...", "action": "settings", "shortcut": "", "enabled": true },
            { "id": -18, "label": "Software...", "action": "appstore", "shortcut": "", "enabled": true },
            { "id": -99, "separator": true },
            { "id": -12, "label": "All Apps...", "action": "launcher", "shortcut": "", "enabled": true },
            { "id": -19, "label": "Force Quit...", "action": "forcequit", "shortcut": "⌥⌘⎋", "enabled": true },
            { "id": -96, "separator": true },
            { "id": -13, "label": "Sleep", "action": "suspend", "shortcut": "", "enabled": true },
            { "id": -14, "label": "Restart...", "action": "restart", "shortcut": "", "enabled": true }
        ];
        if (ShellState.windowsDualBootAvailable) {
            items.push({ "id": -140, "label": "Restart into Windows…", "action": "restartIntoWindows", "shortcut": "", "enabled": true });
        }
        ShellState.otherSystems.forEach(function(os, i) {
            items.push({ "id": -200 - i, "label": "Restart into " + os.name + "...", "action": "restartInto:" + os.entry, "shortcut": "", "enabled": true });
        });
        items.push(
            { "id": -15, "label": "Shut Down...", "action": "shutdown", "shortcut": "", "enabled": true },
            { "id": -98, "separator": true },
            { "id": -16, "label": "Lock Screen", "action": "lock", "shortcut": "⌃⌘Q", "enabled": true },
            { "id": -17, "label": "Log Out...", "action": "logout", "shortcut": "⇧⌘Q", "enabled": true }
        );
        root.activeMenuChildren = items;
    }

    function openAppMenu(xPos) {
        var name = ShellState.activeAppName || "Application";
        var hasWin = ShellState.activeWindowId !== "";
        root.openMenuIndex = -2;
        root.activeMenuX = xPos;
        root.activeMenuChildren = [
            { "id": -20, "label": "About " + name, "action": "aboutApp", "shortcut": "", "enabled": true },
            { "id": -91, "separator": true },
            { "id": -21, "label": "Settings...", "action": "settings", "shortcut": "⌘,", "enabled": true },
            { "id": -92, "separator": true },
            { "id": -22, "label": "Hide " + name, "action": "hideApp", "shortcut": "⌘H", "enabled": hasWin },
            { "id": -23, "label": "Hide Others", "action": "hideOthers", "shortcut": "⌥⌘H", "enabled": hasWin },
            { "id": -24, "label": "Show All", "action": "showAll", "shortcut": "", "enabled": true },
            { "id": -93, "separator": true },
            { "id": -25, "label": "Quit " + name, "action": "quitApp", "shortcut": "⌘Q", "enabled": hasWin }
        ];
    }

    property double lastHoverOpen: 0
    function hoverOpenedRecently() { return Date.now() - lastHoverOpen < 350; }

    function openGlobalMenu(idx, xPos, children) {
        if (!children.length) { closeMenus(); return; }
        if (root.openMenuIndex !== idx) root.lastHoverOpen = Date.now();
        root.openMenuIndex = idx;
        root.activeMenuX = xPos;
        root.activeMenuChildren = children;
    }

    GlassSurface {
        id: menuPopup
        visible: root.menuPresented
        enabled: root.menuOpen
        x: Math.max(8, Math.min(root.activeMenuX, root.width - width - 8))
        y: root.height + 2
        width: Math.min(340, Math.max(236, root.width - 16))
        height: Math.min(menuCol.implicitHeight + 12, root.parent ? Math.max(120, root.parent.height - root.height - 16) : 480)
        variant: "regular"
        cornerRadius: Geometry.radiusMenu
        shadowPreset: "popover"
        backdropItem: root.backdropItem
        compositorGlass: ShellState.layerShellMode && root.backdropItem === null
        compositorWindowTag: "topbar"
        compositorRegionId: "topbar-menu"
        opacity: root.menuOpen ? 1 : 0
        Behavior on opacity {
            id: menuFade
            NumberAnimation {
                duration: Motion.duration(menuFade.targetValue ? Motion.menuOpen : Motion.menuClose)
                easing.type: Appearance.reducedMotion ? Motion.easingReduced : Easing.InOutSine
            }
        }
        z: 999

        MouseArea {
            id: menuPopupHover
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.NoButton
            onExited: if (root.menuOpen) menuHideDelay.restart()
        }

        Flickable {
            anchors.fill: parent
            anchors.margins: 6
            contentWidth: width
            contentHeight: menuCol.implicitHeight
            clip: true

            Column {
                id: menuCol
                width: parent.width
                spacing: 1

                Repeater {
                    model: root.activeMenuChildren
                    delegate: Item {
                        width: menuCol.width
                        height: modelData.separator ? 9 : 24 // SPEC §4.1: 24 pt item rows

                        Rectangle {
                            visible: !!modelData.separator
                            anchors.centerIn: parent
                            width: parent.width - 16
                            height: 1
                            color: Theme.menuSeparatorColor
                        }

                        Rectangle {
                            visible: !modelData.separator
                            anchors.fill: parent
                            radius: 8 // SPEC §2.1: 8 pt selection highlight
                            color: itemMouse.containsMouse && (modelData.enabled !== false) ? Theme.systemBlue : "transparent"
                        }

                        RowLayout {
                            visible: !modelData.separator
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            Text {
                                text: modelData.label || ""
                                color: itemMouse.containsMouse && (modelData.enabled !== false)
                                    ? "#FFFFFF"
                                    : (modelData.enabled === false ? Theme.tertiaryLabelColor : Theme.labelColor)
                                font: Typography.body
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                            }
                            Text {
                                visible: !!(modelData.shortcut && modelData.shortcut !== "")
                                Layout.maximumWidth: 72
                                text: modelData.shortcut || ""
                                color: itemMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.82) : Theme.secondaryLabelColor
                                font: Typography.callout
                                elide: Text.ElideRight
                            }
                        }

                    MouseArea {
                        id: itemMouse
                        visible: !modelData.separator
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            if (modelData.enabled === false) return;
                            var act = modelData.action || "";
                            var id = modelData.id;
                            // Dispatch before dismissal, which may destroy this delegate immediately.
                            if (act === "settings") ShellState.OpenSetting("");
                            else if (act === "launcher") ShellState.toggleAppLauncher();
                            else if (act === "appstore") ShellState.focusApp("org.conjunction.software");
                            else if (act === "forcequit") ShellState.toggleForceQuit();
                            else if (act === "about") ShellState.OpenSetting("about");
                            else if (act === "aboutApp") ShellState.aboutCurrentApp();
                            else if (act === "hideApp") ShellState.hideCurrentApp();
                            else if (act === "hideOthers") ShellState.hideOthers();
                            else if (act === "showAll") ShellState.showAll();
                            else if (act === "quitApp") ShellState.quitCurrentApp();
                            else if (act === "closeWindow") ShellState.closeWindow(ShellState.activeWindowId);
                            else if (act === "minimizeWindow") ShellState.minimizeWindow(ShellState.activeWindowId);
                            else if (act === "restartIntoWindows") ShellState.restartIntoWindows();
                            else if (act !== "") ShellState.requestSystemAction(act);
                            else if (id !== undefined) ShellState.triggerMenuAction(id);
                            root.closeMenus();
                        }
                    }
                }
            }
        }
    }
    }
}

import QtQuick
import QtQuick.Layouts
import Conjunction.Design

// SPEC §4.2: Floating Clear Glass Dock with cosine-bell magnification (R = 3 * P0)
// and 680 ms launch bounce keyframes.
Item {
    id: root
    property Item backdropItem: null

    readonly property int totalDockItems: 3
        + (ShellState.dockItems ? ShellState.dockItems.length : 0)
        + (ShellState.minimizedWindows ? ShellState.minimizedWindows.length : 0)
        + (ShellState.mountedVolumes ? ShellState.mountedVolumes.length : 0)
    readonly property real maxAvailableW: root.parent ? Math.max(360, root.parent.width - 24) : 1200
    readonly property real baseTileSize: Math.min(ShellState.dockTileSize, Math.max(24, Math.floor((maxAvailableW - 44) / Math.max(1, totalDockItems * 1.14)))) // SPEC §4.2 nominal P0 = 54 pt (16-128)
    readonly property real maxScale: ShellState.dockMagnification ? ShellState.dockScaleMax : 1.0
    readonly property real capsuleHeight: baseTileSize + 20 // 74 pt at P0=54
    readonly property real centerSpacing: 60.0 * (baseTileSize / 54.0)
    readonly property real magRadius: 3.0 * baseTileSize // SPEC §4.2 cosine bell R = 3 * P0

    implicitHeight: Math.max(108.5, Math.round(baseTileSize * 2.02))
    height: implicitHeight
    width: Math.min(maxAvailableW + 24, Math.max(capsule.width + 80, 420))

    property bool pointerInside: dockMouse.containsMouse
    property real pointerLocalX: -9999
    property string hoveredTitle: ""
    property real hoveredCenterX: 0

    // Right-click Dock context menu (macOS behavior: Open, Keep/Remove, Hide, Quit, Empty Trash)
    property bool contextMenuOpen: false
    property real contextMenuX: 0
    property string contextMenuAppId: ""
    property var contextMenuEntries: []

    function closeContextMenu() {
        contextMenuOpen = false;
        contextMenuAppId = "";
        contextMenuEntries = [];
    }

    function openAppContextMenu(item, xCenter) {
        contextMenuAppId = item.id;
        contextMenuX = xCenter;
        var entries = [];
        entries.push({ "label": item.running ? "Show Windows" : "Open", "action": "open" });
        if (item.pinned) {
            entries.push({ "label": "Remove from Dock", "action": "unpin" });
        } else {
            entries.push({ "label": "Keep in Dock", "action": "pin" });
        }
        if (item.running) {
            entries.push({ "separator": true });
            entries.push({ "label": "Hide", "action": "hide" });
            entries.push({ "label": "Quit", "action": "quit" });
        }
        contextMenuEntries = entries;
        contextMenuOpen = true;
    }

    function openTrashContextMenu(xCenter) {
        contextMenuAppId = "trash";
        contextMenuX = xCenter;
        contextMenuEntries = [
            { "label": "Open Trash", "action": "openTrash" },
            { "separator": true },
            { "label": "Empty Trash...", "action": "emptyTrash", "enabled": ShellState.trashFull }
        ];
        contextMenuOpen = true;
    }

    // Cosine bell magnification factor w(d) = 0.5*(1 + cos(pi * d / R))
    function computeMagScale(centerXInCapsule) {
        if (!ShellState.dockMagnification || !root.pointerInside) return 1.0;
        var ptrInCap = root.pointerLocalX - capsule.x;
        var dist = Math.abs(ptrInCap - centerXInCapsule);
        if (dist >= root.magRadius) return 1.0;
        var w = 0.5 * (1.0 + Math.cos(Math.PI * dist / root.magRadius));
        return 1.0 + (root.maxScale - 1.0) * w;
    }

    // Smooth auto-hide offset when dockAutoHide is enabled
    readonly property bool dockHidden: ShellState.dockAutoHide && !pointerInside && !contextMenuOpen && !dragging
    transform: Translate {
        y: root.dockHidden ? (root.capsuleHeight + 12) : 0
        Behavior on y { NumberAnimation { duration: Motion.duration(220); easing.type: Easing.OutCubic } }
    }

    readonly property var pinnedItems: (ShellState.dockItems || []).filter(function (i) { return i.section !== "recent"; })
    readonly property var recentItems: (ShellState.dockItems || []).filter(function (i) { return i.section === "recent"; })

    // ---- Drag & drop: reorder pinned apps, pin a recent app by dropping it among the
    // pinned ones, remove by dragging it up out of the dock (macOS behaviour).
    property string dragAppId: ""
    property bool dragFromPinned: false
    property point dragPos: Qt.point(0, 0)
    readonly property bool dragging: dragAppId !== ""
    readonly property bool dragOutside: dragging && dragPos.y < capsule.y - root.baseTileSize * 0.9

    function pinnedDropIndex(xInRoot) {
        var idx = 0;
        for (var i = 0; i < pinnedRepeater.count; ++i) {
            var it = pinnedRepeater.itemAt(i);
            if (!it || it.appId === root.dragAppId) continue;
            var c = it.mapToItem(root, it.width * 0.5, 0).x;
            if (c < xInRoot) ++idx;
        }
        return idx;
    }
    function finishDrag() {
        var id = root.dragAppId;
        if (id === "") return;
        var lastPinned = pinnedRepeater.count > 0 ? pinnedRepeater.itemAt(pinnedRepeater.count - 1) : null;
        var pinnedEnd = lastPinned ? lastPinned.mapToItem(root, lastPinned.width, 0).x + 6 : capsule.x + 80;
        if (root.dragOutside) {
            if (root.dragFromPinned) ShellState.unpinApp(id);
        } else if (root.dragPos.x <= pinnedEnd) {
            ShellState.moveDockItem(id, root.pinnedDropIndex(root.dragPos.x));
        } else if (root.dragFromPinned) {
            ShellState.unpinApp(id);
        }
        root.dragAppId = "";
    }

    Component {
        id: appDelegate
        Item {
            id: appSlot
            readonly property string appId: modelData.id
            readonly property real baseW: root.baseTileSize
            readonly property real targetScale: root.dragging ? 1.0 : root.computeMagScale(x + baseW * 0.5 + 12)
            // Smooth neighbor push during magnification (macOS Dock parabolic spread)
            width: Math.round(baseW * (1.0 + (targetScale - 1.0) * 0.55))
            Behavior on width { NumberAnimation { duration: Appearance.reducedMotion ? 70 : 110; easing.type: Easing.OutCubic } }
            height: root.baseTileSize + 14
            readonly property real cx: x + width * 0.5
            property real bounceY: 0
            opacity: root.dragAppId === appId ? 0.25 : 1.0
            Behavior on opacity { NumberAnimation { duration: 120 } }

            // Report exact screen-space dock icon rect to KWin MotionEffect for authentic Genie minimize
            function syncDockRects() {
                if (!ShellState.layerShellMode || !modelData.windowIds || modelData.windowIds.length === 0) return;
                var pt = appSlot.mapToItem(null, 0, 0);
                var winX = (Screen.width - Math.max(480, root.width)) * 0.5 + pt.x;
                var winY = Screen.height - root.height + pt.y;
                for (var i = 0; i < modelData.windowIds.length; ++i) {
                    ShellState.reportWindowDockRect(modelData.windowIds[i], winX, winY, appSlot.width, appSlot.height);
                }
            }
            onXChanged: syncDockRects()
            Component.onCompleted: Qt.callLater(syncDockRects)
            Connections {
                target: ShellState
                function onDockItemsChanged() { appSlot.syncDockRects(); }
            }

            // SPEC §4.2 Launch Bounce: 680 ms keyframes 0 -> -22 -> 0 -> -10 -> 0 -> -3 -> 0 pt
            SequentialAnimation {
                id: bounceAnim
                running: false
                NumberAnimation { target: appSlot; property: "bounceY"; to: -22; duration: 150; easing.type: Easing.OutQuad }
                NumberAnimation { target: appSlot; property: "bounceY"; to: 0;   duration: 140; easing.type: Easing.InQuad }
                NumberAnimation { target: appSlot; property: "bounceY"; to: -10; duration: 120; easing.type: Easing.OutQuad }
                NumberAnimation { target: appSlot; property: "bounceY"; to: 0;   duration: 110; easing.type: Easing.InQuad }
                NumberAnimation { target: appSlot; property: "bounceY"; to: -3;  duration: 80;  easing.type: Easing.OutQuad }
                NumberAnimation { target: appSlot; property: "bounceY"; to: 0;   duration: 80;  easing.type: Easing.InQuad }
            }

            AppIcon {
                width: root.baseTileSize
                height: root.baseTileSize
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8 - appSlot.bounceY
                anchors.horizontalCenter: parent.horizontalCenter
                transformOrigin: Item.Bottom
                scale: appSlot.targetScale
                Behavior on scale {
                    NumberAnimation { duration: Appearance.reducedMotion ? 80 : 120; easing.type: Easing.OutCubic }
                }
                appId: modelData.id
                iconName: modelData.icon || ""
            }

            // Running indicator (4 pt dot, SPEC §4.2)
            Rectangle {
                visible: !!modelData.running
                width: 4
                height: 4
                radius: 2
                color: Appearance.isDark ? Qt.rgba(1, 1, 1, 0.90) : Qt.rgba(0, 0, 0, 0.72)
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 1
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                property point pressPos
                property bool movedFar: false
                onEntered: {
                    root.hoveredTitle = modelData.name || modelData.id;
                    root.hoveredCenterX = appSlot.cx + 12;
                }
                onPressed: (m) => {
                    if (m.button === Qt.RightButton) return;
                    pressPos = Qt.point(m.x, m.y);
                    movedFar = false;
                }
                onPositionChanged: (m) => {
                    if (!pressed || (m.buttons & Qt.RightButton)) return;
                    if (!movedFar && Math.abs(m.x - pressPos.x) + Math.abs(m.y - pressPos.y) > 10) {
                        movedFar = true;
                        root.dragFromPinned = modelData.section !== "recent";
                        root.dragAppId = modelData.id;
                    }
                    if (movedFar) root.dragPos = appSlot.mapToItem(root, m.x, m.y);
                }
                onReleased: { if (movedFar) root.finishDrag(); }
                onCanceled: root.dragAppId = ""
                onClicked: (m) => {
                    if (m.button === Qt.RightButton) {
                        root.openAppContextMenu(modelData, capsule.x + appSlot.cx + 12);
                        return;
                    }
                    if (movedFar) return;
                    root.closeContextMenu();
                    if (!modelData.running && !Appearance.reducedMotion) {
                        bounceAnim.restart();
                    }
                    ShellState.focusApp(modelData.id);
                }
            }
        }
    }

    // Icon following the pointer while dragging; fades when it would be removed.
    AppIcon {
        visible: root.dragging
        z: 40
        width: root.baseTileSize
        height: root.baseTileSize
        x: root.dragPos.x - width * 0.5
        y: root.dragPos.y - height * 0.5
        opacity: root.dragOutside ? 0.45 : 0.95
        scale: root.dragOutside ? 0.85 : 1.05
        Behavior on scale { NumberAnimation { duration: 120 } }
        appId: root.dragAppId
        iconName: {
            var all = ShellState.dockItems || [];
            for (var i = 0; i < all.length; ++i) if (all[i].id === root.dragAppId) return all[i].icon || "";
            return "";
        }
    }

    // Floating 26 pt Clear Glass tooltip 8 pt above magnified icon (SPEC §4.2)
    GlassSurface {
        id: tooltipPill
        visible: !root.contextMenuOpen && ((root.pointerInside && root.hoveredTitle !== "" && !root.dragging) || (root.dragOutside && root.dragFromPinned))
        x: Math.max(8, Math.min(root.width - width - 8, capsule.x + root.hoveredCenterX - width * 0.5))
        y: capsule.y - (root.baseTileSize * (root.maxScale - 1.0)) - height - 8
        width: Math.min(tipText.implicitWidth + 24, root.width - 16)
        height: 26
        variant: "clear"
        cornerRadius: 13
        shadowPreset: "pill"
        backdropItem: root.backdropItem
        compositorGlass: ShellState.layerShellMode && root.backdropItem === null && visible
        compositorWindowTag: "dock"
        compositorRegionId: "dock-tooltip"
        z: 20

        Text {
            id: tipText
            width: Math.min(implicitWidth, Math.max(20, parent.width - 16))
            anchors.centerIn: parent
            text: root.dragOutside ? (root.dragFromPinned ? "Remove from Dock" : root.hoveredTitle) : root.hoveredTitle
            color: Theme.labelColor
            font: Typography.callout
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
        }
    }

    // Floating Right-Click Context Menu above Dock icon
    GlassSurface {
        id: dockCtxMenu
        visible: root.contextMenuOpen && root.contextMenuEntries.length > 0
        width: 196
        height: ctxCol.implicitHeight + 12
        x: Math.max(8, Math.min(root.width - width - 8, root.contextMenuX - width * 0.5))
        y: capsule.y - height - 10
        variant: "regular"
        cornerRadius: Geometry.radiusMenu
        shadowPreset: "popover"
        backdropItem: root.backdropItem
        compositorGlass: ShellState.layerShellMode && root.backdropItem === null && visible
        compositorWindowTag: "dock"
        compositorRegionId: "dock-ctxmenu"
        opacity: visible ? 1.0 : 0.0
        Behavior on opacity { NumberAnimation { duration: Motion.duration(70); easing.type: Easing.OutCubic } }
        z: 50

        Column {
            id: ctxCol
            anchors.fill: parent
            anchors.margins: 6
            spacing: 1
            Repeater {
                model: root.contextMenuEntries
                delegate: Item {
                    width: ctxCol.width
                    height: modelData.separator ? 9 : 24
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
                        radius: 8
                        color: ctxMouse.containsMouse && (modelData.enabled !== false) ? Theme.systemBlue : "transparent"
                    }
                    Text {
                        visible: !modelData.separator
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        text: modelData.label || ""
                        color: ctxMouse.containsMouse && (modelData.enabled !== false)
                            ? "#FFFFFF"
                            : (modelData.enabled === false ? Theme.tertiaryLabelColor : Theme.labelColor)
                        font: Typography.body
                        elide: Text.ElideRight
                    }
                    MouseArea {
                        id: ctxMouse
                        visible: !modelData.separator
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            if (modelData.enabled === false) return;
                            var act = modelData.action || "";
                            var target = root.contextMenuAppId;
                            if (act === "open") ShellState.focusApp(target);
                            else if (act === "pin") ShellState.pinApp(target);
                            else if (act === "unpin") ShellState.unpinApp(target);
                            else if (act === "hide") ShellState.hideApp(target);
                            else if (act === "quit") ShellState.quitApp(target);
                            else if (act === "openTrash") ShellState.openTrash();
                            else if (act === "emptyTrash") ShellState.emptyTrash();
                            root.closeContextMenu();
                        }
                    }
                }
            }
        }
    }

    GlassSurface {
        id: capsule
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        width: dockRow.implicitWidth + 24
        height: root.capsuleHeight
        variant: "clear"
        cornerRadius: Math.min(height * 0.28, 24)
        shadowPreset: "popover"
        backdropItem: root.backdropItem
        compositorGlass: ShellState.layerShellMode && root.backdropItem === null && !root.dockHidden
        compositorWindowTag: "dock"
        compositorRegionId: "dock-capsule"
        z: 10
    }

    Row {
        id: dockRow
        anchors.verticalCenter: capsule.verticalCenter
        anchors.horizontalCenter: capsule.horizontalCenter
        spacing: Math.max(4, root.centerSpacing - root.baseTileSize)
        z: 15

        // App Launcher Special Icon (leading utility)
        Item {
            id: launcherSlot
            width: root.baseTileSize
            height: root.baseTileSize + 14
            readonly property real cx: x + width * 0.5
            readonly property real targetScale: root.computeMagScale(cx + 12)

            Item {
                width: root.baseTileSize
                height: root.baseTileSize
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                anchors.horizontalCenter: parent.horizontalCenter
                transformOrigin: Item.Bottom
                scale: launcherSlot.targetScale
                Behavior on scale {
                    NumberAnimation { duration: Appearance.reducedMotion ? 80 : 120; easing.type: Easing.OutCubic }
                }

                AppIcon {
                    anchors.fill: parent
                    appId: "conjunction.launcher"
                    glyph: "apps"
                    topColor: "#6FD3FF"
                    bottomColor: "#0A6CFF"
                }
            }

            Rectangle {
                visible: ShellState.appLauncherVisible
                width: 4; height: 4; radius: 2
                color: Appearance.isDark ? Qt.rgba(1, 1, 1, 0.85) : Qt.rgba(0, 0, 0, 0.70)
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 1
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                onEntered: { root.hoveredTitle = "App Launcher"; root.hoveredCenterX = launcherSlot.cx + 12; }
                onClicked: ShellState.toggleAppLauncher()
            }
        }

        // Section 1: pinned apps (always present, user ordered).
        Repeater {
            id: pinnedRepeater
            model: root.pinnedItems
            delegate: appDelegate
        }

        // Section 2: recent apps (running unpinned apps + the last few used).
        Item {
            visible: root.recentItems.length > 0
            width: visible ? 9 : 0
            height: root.baseTileSize
            anchors.verticalCenter: parent.verticalCenter
            Rectangle {
                anchors.centerIn: parent
                width: 1
                height: root.baseTileSize * 0.72
                color: Theme.separatorColor
            }
        }
        Repeater {
            id: recentRepeater
            model: root.recentItems
            delegate: appDelegate
        }

        // Hairline Divider separating Minimized Windows, Mounted Volumes & Trash
        Item {
            width: 9
            height: root.baseTileSize
            anchors.verticalCenter: parent.verticalCenter
            Rectangle {
                anchors.centerIn: parent
                width: 1
                height: root.baseTileSize * 0.72
                color: Theme.separatorColor
            }
        }

        // Minimized Windows Section
        Repeater {
            model: ShellState.minimizedWindows
            delegate: Item {
                id: minSlot
                width: root.baseTileSize
                height: root.baseTileSize + 14
                readonly property real cx: x + width * 0.5

                Item {
                    width: root.baseTileSize * 0.92
                    height: root.baseTileSize * 0.76
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 12
                    anchors.horizontalCenter: parent.horizontalCenter
                    transformOrigin: Item.Bottom
                    scale: root.computeMagScale(minSlot.cx + 12)
                    Behavior on scale { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }

                    Rectangle {
                        anchors.fill: parent
                        radius: 8
                        color: Appearance.isDark ? "#2C2E33" : "#FAFAFC"
                        border.width: 1
                        border.color: Theme.separatorColor
                        Column {
                            anchors.fill: parent
                            anchors.margins: 4
                            spacing: 3
                            Rectangle { width: parent.width; height: 6; radius: 3; color: Theme.separatorColor }
                            Rectangle { width: parent.width * 0.75; height: 4; radius: 2; color: Theme.quaternaryLabelColor }
                            Icon { name: modelData.icon || "file"; size: 16; color: Theme.systemBlue; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    onEntered: {
                        root.hoveredTitle = modelData.title || modelData.appName || "Minimized Window";
                        root.hoveredCenterX = minSlot.cx + 12;
                    }
                    onClicked: ShellState.unminimizeWindow(modelData.internalId)
                }
            }
        }

        // Mounted Disk Images / Volumes
        Repeater {
            model: ShellState.mountedVolumes
            delegate: Item {
                id: volSlot
                width: root.baseTileSize
                height: root.baseTileSize + 14
                readonly property real cx: x + width * 0.5

                Item {
                    width: root.baseTileSize
                    height: root.baseTileSize
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 8
                    anchors.horizontalCenter: parent.horizontalCenter
                    transformOrigin: Item.Bottom
                    scale: root.computeMagScale(volSlot.cx + 12)

                    AppIcon {
                        anchors.fill: parent
                        appId: "volume"
                        iconName: "drive-harddisk"
                        glyph: "drive"
                        topColor: "#C9CED6"
                        bottomColor: "#8A919C"
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    onEntered: {
                        root.hoveredTitle = modelData.name || "Mounted Disk";
                        root.hoveredCenterX = volSlot.cx + 12;
                    }
                    onClicked: ShellState.openPath(modelData.mountPoint)
                }
            }
        }

        // Trash <-> Eject Morph Tile (SPEC §4.2: Trash icon morphs to Eject on drag)
        Item {
            id: trashSlot
            width: root.baseTileSize
            height: root.baseTileSize + 14
            readonly property real cx: x + width * 0.5
            readonly property bool showEject: ShellState.isDraggingDockItem

            Item {
                width: root.baseTileSize
                height: root.baseTileSize
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                anchors.horizontalCenter: parent.horizontalCenter
                transformOrigin: Item.Bottom
                scale: root.computeMagScale(trashSlot.cx + 12)
                Behavior on scale { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }

                AppIcon {
                    anchors.fill: parent
                    visible: !trashSlot.showEject
                    appId: ShellState.trashFull ? "trash-full" : "trash"
                    glyph: "trash"
                    topColor: "#D7DBE1"
                    bottomColor: "#9097A2"
                }
                AppIcon {
                    anchors.fill: parent
                    visible: trashSlot.showEject
                    appId: "eject"
                    glyph: "eject"
                    topColor: "#5AB0FF"
                    bottomColor: "#0A6CFF"
                }
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onEntered: {
                    root.hoveredTitle = trashSlot.showEject ? "Eject Volume" : (ShellState.trashFull ? "Trash (Items)" : "Trash");
                    root.hoveredCenterX = trashSlot.cx + 12;
                }
                onClicked: (m) => {
                    if (m.button === Qt.RightButton) {
                        root.openTrashContextMenu(capsule.x + trashSlot.cx + 12);
                        return;
                    }
                    root.closeContextMenu();
                    if (trashSlot.showEject && ShellState.draggingItemId !== "") {
                        ShellState.ejectVolume(ShellState.draggingItemId);
                        ShellState.setDraggingDockItem(false);
                    } else {
                        ShellState.openTrash();
                    }
                }
            }
        }
    }

    // Track pointer position across entire dock band for smooth magnification
    MouseArea {
        id: dockMouse
        anchors.fill: capsule
        hoverEnabled: true
        acceptedButtons: Qt.NoButton
        onPositionChanged: (mouse) => {
            root.pointerLocalX = capsule.x + mouse.x;
        }
        onExited: {
            root.pointerLocalX = -9999;
            root.hoveredTitle = "";
        }
    }
}

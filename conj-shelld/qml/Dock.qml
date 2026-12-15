import QtQuick
import Conjunction.Design

Item {
    id: root
    property Item backdropItem: null
    readonly property bool layerDock: ShellState.layerShellMode && backdropItem === null
    readonly property var pinnedItems: (ShellState.dockItems || []).filter(i => i.section !== "recent")
    readonly property var recentItems: (ShellState.dockItems || []).filter(i => i.section === "recent")

    // AX reports contiguous slots, with a separator taking 45% of one pitch.
    readonly property real separatorPitch: 0.45
    readonly property real pinnedEnd: 1 + pinnedItems.length
    readonly property real recentStart: pinnedEnd + (recentItems.length ? separatorPitch : 0)
    readonly property real minimizedStart: recentStart + recentItems.length + separatorPitch
    readonly property real volumesStart: minimizedStart + (ShellState.minimizedWindows || []).length
    readonly property real pitchCount: volumesStart + (ShellState.mountedVolumes || []).length + 1

    // The layer window sizes itself to this item. Reserve the full excursion once
    // so neither its origin nor the resting centers depend on the current hover.
    readonly property real availableWidth: layerDock || !parent ? Screen.width : parent.width
    readonly property real maxScale: ShellState.dockMagnification && !reduced ? Math.max(1, ShellState.dockScaleMax) : 1
    // At three pitches each side has reached its maximum displacement.
    readonly property real spread: 2 * Motion.dockEdgeOffset(3, 1, maxScale, 1)
    readonly property real baseTileSize: Math.min(ShellState.dockTileSize,
        Math.max(1, Math.floor((availableWidth - 48) / (pitchCount + spread))))
    readonly property real maxTileSize: baseTileSize * maxScale
    readonly property real capsuleHeight: baseTileSize + 20
    readonly property real restingLeft: (width - pitchCount * baseTileSize) / 2
    implicitHeight: Math.ceil(maxTileSize + 80)
    height: implicitHeight
    width: Math.min(availableWidth, Math.max(420, 2 * Math.ceil((pitchCount + spread) * baseTileSize / 2 + 32)))

    readonly property bool reduced: Appearance.reducedMotion
    readonly property bool atEdge: hover.hovered && hover.point.position.y >= height - 4
    readonly property bool pointerInside: hover.hovered && hover.point.position.y >= height - maxTileSize - 28
        && hover.point.position.x >= restingLeft - 12 && hover.point.position.x < width - restingLeft + 12
    property bool revealed: false
    readonly property bool dockHidden: ShellState.dockAutoHide && !revealed && !contextMenuPresented && !dragging
    property real exposure: 0
    // The hidden slot starts 5 pt below the output.
    readonly property real slide: (1 - exposure) * (baseTileSize + 26)
    readonly property rect inputRect: contextMenuOpen && layerDock && parent
        ? Qt.rect(-x, -y, parent.width, parent.height)
        : exposure === 0 ? Qt.rect(0, height - 4, width, 4)
        : Qt.rect(0, height - maxTileSize - 28, width, maxTileSize + 28)

    // This handler stays on the fixed root. Child MouseAreas keep their clicks
    // and grabs, including as an icon grows under a stationary pointer.
    HoverHandler {
        id: hover
        blocking: false
    }
    Timer {
        interval: Motion.dockRevealDelay
        running: root.dockHidden && root.atEdge && root.exposure === 0
        onTriggered: if (root.atEdge) root.revealed = true
    }
    function updateReveal() {
        if (!ShellState.dockAutoHide || (!pointerInside && !atEdge)) revealed = false;
        else if (exposure > 0) revealed = true;
    }
    onPointerInsideChanged: updateReveal()
    onAtEdgeChanged: updateReveal()
    Connections {
        target: ShellState
        function onDockAutoHideChanged() {
            if (!ShellState.dockAutoHide) root.edgeReveal = false;
            root.updateReveal();
        }
    }

    function slideToTarget() {
        slideAnimation.stop();
        const target = dockHidden ? 0 : 1;
        if (reduced || exposure === target) {
            exposure = target;
            return;
        }
        slideAnimation.to = target;
        slideAnimation.duration = Math.round(Math.abs(target - exposure) * (dockHidden ? Motion.dockHide : Motion.dockShow));
        slideAnimation.start();
    }
    NumberAnimation { id: slideAnimation; target: root; property: "exposure"; easing.type: Easing.InOutSine }
    onDockHiddenChanged: if (ready) slideToTarget()
    onExposureChanged: if (exposure === 0) edgeReveal = false
    onRevealedChanged: if (revealed) edgeReveal = true
    onReducedChanged: {
        if (ready && reduced) {
            slideToTarget();
            bounceAnim.stop();
            bouncingApp = "";
            bounceProgress = 0;
        }
    }
    property bool ready: false
    Component.onCompleted: {
        exposure = dockHidden ? 0 : 1;
        ready = true;
        scheduleRects();
    }

    // Hold the last position while leaving or using a menu. Shrink the same
    // displaced edges with the slide instead of retargeting the exit.
    property real pointerLocalX: width / 2
    Binding on pointerLocalX {
        when: (root.pointerInside || root.atEdge) && !root.contextMenuPresented && !root.dragging
        value: hover.point.position.x
        restoreMode: Binding.RestoreNone
    }
    Behavior on pointerLocalX {
        enabled: root.magnification > 0 && !root.reduced
        NumberAnimation { duration: Motion.dockTrack }
    }
    readonly property bool magnifying: !reduced && ShellState.dockMagnification && !dragging
        && (pointerInside || atEdge || contextMenuPresented)
    // Auto-hide uses the slide progress for both position and magnification.
    property real hoverAmount: magnifying ? 1 : 0
    Behavior on hoverAmount {
        id: hoverAnimation
        enabled: !root.reduced && !ShellState.dockAutoHide
        NumberAnimation {
            duration: hoverAnimation.targetValue ? Motion.dockMagnifyEnter : Motion.dockMagnifyExit
            easing.type: Easing.InOutSine
        }
    }
    property bool edgeReveal: false
    readonly property real magnification: reduced || dragging || !ShellState.dockMagnification ? 0
        : exposure * (edgeReveal ? 1 : hoverAmount)
    function edge(pitch) {
        const resting = restingLeft + (Appearance.isRTL ? pitchCount - pitch : pitch) * baseTileSize;
        return resting + magnification * Motion.dockEdgeOffset(resting - pointerLocalX, baseTileSize, maxTileSize, baseTileSize);
    }

    property Item hoveredSlot: null
    readonly property string hoveredTitle: hoveredSlot ? hoveredSlot.title : ""
    readonly property real hoveredCenterX: hoveredSlot ? hoveredSlot.cx : pointerLocalX

    component Slot: Item {
        required property real startPitch
        property real span: 1
        property string title: ""
        readonly property real leftEdge: root.edge(startPitch)
        readonly property real rightEdge: root.edge(startPitch + span)
        readonly property real cx: x + width / 2
        readonly property real iconScale: width / root.baseTileSize
        x: Math.min(leftEdge, rightEdge)
        width: Math.abs(rightEdge - leftEdge)
        height: (span === 1 ? width : root.baseTileSize) + 14
        // In the trace the icon baseline is 21 pt above the screen edge.
        y: root.capsuleHeight - height - 5
        HoverHandler {
            enabled: parent.title !== ""
            blocking: false
            onHoveredChanged: {
                if (hovered) root.hoveredSlot = parent;
                else if (root.hoveredSlot === parent) root.hoveredSlot = null;
            }
        }
    }
    component Divider: Slot {
        span: root.separatorPitch
        Rectangle {
            anchors.centerIn: parent
            width: 1
            height: root.baseTileSize * 0.72
            color: Theme.separatorColor
        }
    }

    // Report icon bounds, excluding the indicator and hit area. LayerShell
    // anchors bottom-center and does not supply global window coordinates.
    readonly property point screenOrigin: Qt.point(Screen.virtualX + (Screen.width - width) / 2,
                                                    Screen.virtualY + Screen.height - height)
    property var reportedRects: ({})
    function scheduleRects() {
        if (layerDock && ready && !rectTimer.running) rectTimer.start();
    }
    onScreenOriginChanged: scheduleRects()
    onLayerDockChanged: {
        if (!layerDock) reportedRects = {};
        else scheduleRects();
    }
    onBaseTileSizeChanged: scheduleRects()
    onPitchCountChanged: scheduleRects()
    onPinnedItemsChanged: scheduleRects()
    onRecentItemsChanged: scheduleRects()
    onVisibleChanged: if (visible) scheduleRects()
    Timer { id: rectTimer; interval: 50; onTriggered: root.syncDockRects() }
    // Send a new thumbnail as soon as the delegates have been laid out. The
    // timer still coalesces position changes while the pointer is moving.
    function syncThumbnailRects() {
        if (!layerDock || !ready) return;
        rectTimer.stop();
        syncDockRects();
    }
    function syncDockRects() {
        if (!layerDock) return;
        const next = {};
        // Minimized thumbnails take precedence over their owning app.
        for (const repeater of [minRepeater, pinnedRepeater, recentRepeater]) {
            for (let i = 0; i < repeater.count; ++i) {
                const slot = repeater.itemAt(i);
                if (!slot || !slot.windowIds.length) continue;
                const icon = slot.iconItem;
                const bounds = icon.mapToItem(root, 0, 0, icon.width, icon.height);
                // Keep the destination on screen while the Dock is hidden.
                const rect = Qt.rect(screenOrigin.x + bounds.x, screenOrigin.y + bounds.y - slide,
                                     bounds.width, bounds.height);
                for (const id of slot.windowIds) {
                    if (!id || next[id]) continue;
                    next[id] = rect;
                    const old = reportedRects[id];
                    if (old && Math.abs(old.x - rect.x) < 0.01 && Math.abs(old.y - rect.y) < 0.01
                            && Math.abs(old.width - rect.width) < 0.01 && Math.abs(old.height - rect.height) < 0.01) {
                        next[id] = old;
                        continue;
                    }
                    ShellState.reportWindowDockRect(id, rect.x, rect.y, rect.width, rect.height);
                }
            }
        }
        // MotionEffect clears destinations with dimensions <= 2.
        for (const id in reportedRects) {
            if (!next[id]) ShellState.reportWindowDockRect(id, 0, 0, 1, 1);
        }
        reportedRects = next;
    }

    // Right-click Dock context menu (macOS behavior: Open, Keep/Remove, Hide, Quit, Empty Trash)
    property bool contextMenuOpen: false
    readonly property bool contextMenuPresented: contextMenuOpen || dockCtxMenu.opacity > 0
    // Reserve the tallest icon before the pointer leaves its slot for the menu.
    // The baseline is 21 points above the screen edge. Keep 10 points clear.
    readonly property real contextMenuInset: Math.max(capsuleHeight + 8, maxTileSize + 21) + 10
    readonly property int contextMenuExtent: Math.ceil(contextMenuInset + dockCtxMenu.height + 8)
    onContextMenuPresentedChanged: {
        if (!contextMenuPresented) {
            contextMenuAppId = "";
            contextMenuEntries = [];
        }
    }
    property real contextMenuX: 0
    property string contextMenuAppId: ""
    property var contextMenuEntries: []

    function closeContextMenu() {
        contextMenuOpen = false;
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

    // Drag & drop: reorder pinned apps, pin a recent app by dropping it among the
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
            if (Appearance.isRTL ? c > xInRoot : c < xInRoot) ++idx;
        }
        return idx;
    }
    function finishDrag() {
        var id = root.dragAppId;
        if (id === "") return;
        const end = root.edge(root.pinnedEnd);
        if (root.dragOutside) {
            if (root.dragFromPinned) ShellState.unpinApp(id);
        } else if (Appearance.isRTL ? root.dragPos.x >= end - 6 : root.dragPos.x <= end + 6) {
            ShellState.moveDockItem(id, root.pinnedDropIndex(root.dragPos.x));
        } else if (root.dragFromPinned) {
            ShellState.unpinApp(id);
        }
        root.dragAppId = "";
    }

    // ShellState replaces delegates when an app starts. Keep the launch
    // animation on the Dock so it survives a model refresh.
    property string bouncingApp: ""
    property int remainingBounces: 0
    property real bounceProgress: 0
    readonly property real bounceY: {
        if (!bouncingApp) return 0;
        const index = pinnedItems.findIndex(item => item.id === bouncingApp);
        const pitch = index >= 0 ? 1 + index : recentStart + recentItems.findIndex(item => item.id === bouncingApp);
        return Motion.dockBounceOffset(bounceProgress, Math.abs(edge(pitch + 1) - edge(pitch)));
    }
    onBounceYChanged: scheduleRects()
    NumberAnimation {
        id: bounceAnim
        target: root
        property: "bounceProgress"
        from: 0
        to: 1
        duration: Motion.dockBouncePeriod
        onFinished: {
            // Finish the current arc when the first window arrives. Bound
            // launches that fail or never create a window to eight cycles.
            const app = ShellState.dockItems.find(item => item.id === root.bouncingApp);
            if (app && !app.running && !root.reduced && --root.remainingBounces > 0)
                restart();
            else
                root.bouncingApp = "";
        }
    }

    Component {
        id: appDelegate
        Slot {
            id: appSlot
            required property var modelData
            required property int index
            startPitch: (modelData.section === "recent" ? root.recentStart : 1) + index
            title: modelData.name || modelData.id
            readonly property string appId: modelData.id
            readonly property var windowIds: modelData.windowIds || []
            readonly property Item iconItem: appIcon
            onXChanged: root.scheduleRects()
            onWidthChanged: root.scheduleRects()
            opacity: root.dragAppId === appId ? 0.25 : 1.0
            Behavior on opacity { NumberAnimation { duration: Motion.spatialDuration(120) } }

            AppIcon {
                id: appIcon
                width: root.baseTileSize
                height: root.baseTileSize
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8 - (root.bouncingApp === appSlot.appId ? root.bounceY : 0)
                x: (parent.width - width) / 2
                transformOrigin: Item.Bottom
                scale: appSlot.iconScale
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
                onPressed: (m) => {
                    movedFar = false;
                    if (m.button === Qt.RightButton) return;
                    pressPos = appSlot.mapToItem(root, m.x, m.y);
                }
                onPositionChanged: (m) => {
                    if (!pressed || (m.buttons & Qt.RightButton)) return;
                    const pos = appSlot.mapToItem(root, m.x, m.y);
                    if (!movedFar && Math.abs(pos.x - pressPos.x) + Math.abs(pos.y - pressPos.y) > 10) {
                        movedFar = true;
                        root.dragFromPinned = modelData.section !== "recent";
                        root.dragAppId = modelData.id;
                    }
                    if (movedFar) root.dragPos = pos;
                }
                onReleased: { if (movedFar) root.finishDrag(); }
                onCanceled: {
                    movedFar = false;
                    root.dragAppId = "";
                }
                onClicked: (m) => {
                    if (m.button === Qt.RightButton) {
                        root.openAppContextMenu(modelData, appSlot.cx);
                        return;
                    }
                    if (movedFar) return;
                    root.closeContextMenu();
                    if (!modelData.running && !Appearance.reducedMotion) {
                        root.bouncingApp = appSlot.appId;
                        root.remainingBounces = 8;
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
        Behavior on scale { NumberAnimation { duration: Motion.spatialDuration(120) } }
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
        // A rising slot can cross the pointer before its icon clears the edge.
        visible: root.exposure === 1 && !root.dockHidden && !root.contextMenuPresented
            && ((root.pointerInside && root.hoveredTitle !== "" && !root.dragging)
                || (root.dragOutside && root.dragFromPinned))
        x: Math.max(8, Math.min(root.width - width - 8, root.hoveredCenterX - width * 0.5))
        y: capsule.y - (root.hoveredSlot ? root.hoveredSlot.width - root.baseTileSize : 0) - height - 8
        width: Math.min(tipText.implicitWidth + 24, root.width - 16)
        height: 26
        variant: "clear"
        cornerRadius: 13
        shadowPreset: "pill"
        backdropItem: root.backdropItem
        compositorGlass: root.layerDock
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
        visible: root.contextMenuPresented
        enabled: root.contextMenuOpen
        width: 196
        height: ctxCol.implicitHeight + 12
        x: Math.max(8, Math.min(root.width - width - 8, root.contextMenuX - width * 0.5))
        y: Math.max(-root.y + 8, root.height - root.contextMenuInset - height)
        variant: "regular"
        cornerRadius: Geometry.radiusMenu
        shadowPreset: "popover"
        backdropItem: root.backdropItem
        compositorGlass: root.layerDock
        compositorWindowTag: "dock"
        compositorRegionId: "dock-ctxmenu"
        opacity: root.contextMenuOpen ? 1 : 0
        Behavior on opacity {
            id: menuFade
            NumberAnimation {
                duration: Motion.duration(menuFade.targetValue ? Motion.menuOpen : Motion.menuClose)
                easing.type: Easing.InOutSine
            }
        }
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
        x: Math.min(root.edge(0), root.edge(root.pitchCount)) - 12
        y: root.height - height - 8 + root.slide
        width: Math.abs(root.edge(root.pitchCount) - root.edge(0)) + 24
        visible: root.exposure > 0
        height: root.capsuleHeight
        variant: "clear"
        cornerRadius: Math.min(height * 0.28, 24)
        shadowPreset: "popover"
        backdropItem: root.backdropItem
        compositorGlass: root.layerDock
        compositorWindowTag: "dock"
        compositorRegionId: "dock-capsule"
        z: 10
    }

    Item {
        id: dockRow
        y: capsule.y
        width: root.width
        height: capsule.height
        visible: root.exposure > 0
        z: 15

        Slot {
            id: launcherSlot
            startPitch: 0
            title: "App Launcher"

            Item {
                width: root.baseTileSize
                height: root.baseTileSize
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                x: (parent.width - width) / 2
                transformOrigin: Item.Bottom
                scale: launcherSlot.iconScale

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
        Divider { visible: root.recentItems.length > 0; startPitch: root.pinnedEnd }
        Repeater {
            id: recentRepeater
            model: root.recentItems
            delegate: appDelegate
        }

        Divider { startPitch: root.recentStart + root.recentItems.length }

        Repeater {
            id: minRepeater
            onItemAdded: Qt.callLater(root.syncThumbnailRects)
            onItemRemoved: Qt.callLater(root.syncThumbnailRects)
            model: ShellState.minimizedWindows
            delegate: Slot {
                id: minSlot
                required property var modelData
                required property int index
                startPitch: root.minimizedStart + index
                title: modelData.title || modelData.appName || "Minimized Window"
                readonly property var windowIds: [modelData.internalId]
                readonly property Item iconItem: thumbnail
                onXChanged: root.scheduleRects()
                onWidthChanged: root.scheduleRects()
                Item {
                    id: thumbnail
                    width: root.baseTileSize * 0.92
                    height: root.baseTileSize * 0.76
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 12
                    x: (parent.width - width) / 2
                    transformOrigin: Item.Bottom
                    scale: minSlot.iconScale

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
                    onClicked: ShellState.unminimizeWindow(modelData.internalId)
                }
            }
        }

        // Mounted Disk Images / Volumes
        Repeater {
            model: ShellState.mountedVolumes
            delegate: Slot {
                id: volSlot
                required property var modelData
                required property int index
                startPitch: root.volumesStart + index
                title: modelData.name || "Mounted Disk"

                Item {
                    width: root.baseTileSize
                    height: root.baseTileSize
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 8
                    x: (parent.width - width) / 2
                    transformOrigin: Item.Bottom
                    scale: volSlot.iconScale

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
                    onClicked: ShellState.openPath(modelData.mountPoint)
                }
            }
        }

        // The Trash tile switches to Eject during a volume drag.
        Slot {
            id: trashSlot
            startPitch: root.pitchCount - 1
            title: showEject ? "Eject Volume" : (ShellState.trashFull ? "Trash (Items)" : "Trash")
            readonly property bool showEject: ShellState.isDraggingDockItem

            Item {
                width: root.baseTileSize
                height: root.baseTileSize
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                x: (parent.width - width) / 2
                transformOrigin: Item.Bottom
                scale: trashSlot.iconScale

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
                onClicked: (m) => {
                    if (m.button === Qt.RightButton) {
                        root.openTrashContextMenu(trashSlot.cx);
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
}

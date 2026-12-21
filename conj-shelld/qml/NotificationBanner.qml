import QtQuick
import QtQuick.Layouts
import Conjunction.Design

// Keep each row until its own exit ends. A replacement with the same ID
// updates the content in place, even if the previous exit is still running.
Item {
    id: root
    property Item backdropItem: null
    required property var banners
    property bool layerMode: false
    signal dismissRequested(double notificationId)

    readonly property bool hasBanners: rows.count > 0
    readonly property var inputRects: {
        const areas = []
        if (visible) {
            for (let i = 0; i < cards.count; ++i) {
                const card = cards.itemAt(i)
                if (card && card.enabled && card.opacity > 0)
                    areas.push(Qt.rect(x + card.slideX, y + card.y, card.width, card.height))
            }
        }
        return areas
    }

    width: Math.min(344, parent ? parent.width - 24 : 344)
    height: bannerCol.implicitHeight

    ListModel { id: rows; dynamicRoles: true }
    property bool ready: false
    Component.onCompleted: { ready = true; syncBanners() }
    onBannersChanged: if (ready) syncBanners()

    function syncBanners() {
        const incoming = new Map(banners.map(b => [b.id, b]))
        for (let i = 0; i < rows.count; ++i) {
            const id = rows.get(i).notice.id
            const next = incoming.get(id)
            if (next) {
                rows.set(i, {notice: next, active: true})
                incoming.delete(id)
            } else {
                rows.setProperty(i, "active", false)
            }
        }
        for (const notice of incoming.values()) rows.append({notice, active: true})
        Qt.callLater(prune)
    }

    function prune() {
        for (let i = cards.count - 1; i >= 0; --i) {
            const card = cards.itemAt(i)
            if (card && !card.active && card.opacity === 0) rows.remove(i)
        }
    }

    Column {
        id: bannerCol
        width: root.width
        spacing: 8
        move: Transition {
            NumberAnimation { properties: "y"; duration: Motion.spatialDuration(Motion.normal); easing.type: Easing.OutCubic }
        }

        Repeater {
            id: cards
            model: rows
            delegate: GlassSurface {
                id: card
                required property var notice
                required property bool active
                property bool started: false
                Component.onCompleted: Qt.callLater(() => { started = true })
                enabled: active
                width: root.width
                height: innerRow.implicitHeight + 24
                // Column's move transition writes both layout coordinates.
                // Keep the horizontal animation independent of that layout.
                readonly property real slideX: (Appearance.isRTL ? -1 : 1) * (width + root.anchors.rightMargin) * (1 - progress)
                transform: Translate { x: card.slideX }
                readonly property bool showing: active && started
                property real progress: Appearance.reducedMotion || showing ? 1 : 0
                Behavior on progress {
                    id: slide
                    enabled: !Appearance.reducedMotion
                    NumberAnimation {
                        duration: slide.targetValue ? Motion.notificationOpen : Motion.notificationClose
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: slide.targetValue ? Motion.curveNotificationOpen : Motion.curveNotificationClose
                    }
                }
                opacity: showing ? 1 : 0
                Behavior on opacity {
                    id: fade
                    NumberAnimation {
                        duration: Motion.duration(fade.targetValue ? 90 : Motion.notificationClose)
                        easing.type: Appearance.reducedMotion ? Motion.easingReduced
                            : (fade.targetValue ? Easing.OutCubic : Easing.InQuart)
                    }
                }
                onOpacityChanged: if (!active && opacity === 0) Qt.callLater(root.prune)
                variant: "clear"
                cornerRadius: 22
                shadowPreset: "popover"
                backdropItem: root.backdropItem
                compositorGlass: root.layerMode
                compositorWindowTag: "overlay"
                compositorRegionId: "banner-" + notice.id

                RowLayout {
                    id: innerRow
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 10

                    Rectangle {
                        width: 40; height: 40; radius: 11
                        color: Theme.systemBlue
                        Icon { anchors.centerIn: parent; name: "bell"; size: 22; color: "#FFFFFF" }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: card.notice.appName || "System"; color: Theme.secondaryLabelColor; font: Typography.subheadline; elide: Text.ElideRight; Layout.fillWidth: true; Layout.minimumWidth: 0 }
                            Text { text: "now"; color: Theme.tertiaryLabelColor; font: Typography.caption1 }
                        }
                        Text { text: card.notice.summary || ""; color: Theme.labelColor; font: Typography.headline; elide: Text.ElideRight; Layout.fillWidth: true; Layout.minimumWidth: 0 }
                        Text { text: card.notice.body || ""; color: Theme.secondaryLabelColor; font: Typography.callout; wrapMode: Text.Wrap; elide: Text.ElideRight; maximumLineCount: 2; Layout.fillWidth: true; Layout.minimumWidth: 0 }
                    }

                    Item {
                        Layout.preferredWidth: 20; Layout.preferredHeight: 20
                        Icon { anchors.centerIn: parent; name: "close"; size: 14; color: Theme.secondaryLabelColor }
                        MouseArea { anchors.fill: parent; onClicked: root.dismissRequested(card.notice.id) }
                    }
                }
            }
        }
    }
}

import QtQuick
import Conjunction.Design

// Icon of a Quick Search result: the app's or file's own artwork, or a tinted tile with a
// Material Symbol for answers and actions. The tile matches AppIcon's drawn fallback.
Item {
    id: root
    property var item: null
    property int size: 30
    readonly property bool symbol: !!item && !!item.glyph

    implicitWidth: size
    implicitHeight: size

    AppIcon {
        anchors.fill: parent
        visible: !root.symbol
        appId: root.item && root.item.kind === "app" ? (root.item.id || "") : ""
        iconName: root.item && !root.symbol ? (root.item.icon || "applications") : ""
    }

    Rectangle {
        id: tile
        anchors.fill: parent
        anchors.margins: root.size * 0.06
        visible: root.symbol
        radius: width * 0.225
        color: root.symbol ? (Theme["system" + root.item.tint] || Theme.systemGray) : "transparent"

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.24) }
                GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0.14) }
            }
            border.width: Math.max(0.75, width * 0.012)
            border.color: Qt.rgba(1, 1, 1, 0.30)
        }

        Text {
            anchors.centerIn: parent
            width: parent.width
            height: parent.height
            clip: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: root.symbol ? root.item.glyph : ""
            textFormat: Text.PlainText
            color: "#FFFFFF"
            font.family: Typography.symbolFamily
            font.pixelSize: Math.round(root.size * 0.58)
            font.variableAxes: ({ "FILL": 1, "wght": 500, "opsz": 24 })
            renderType: Text.QtRendering
        }
    }
}

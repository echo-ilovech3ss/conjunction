import QtQuick
import QtQuick.VirtualKeyboard.Styles

// One key: letters are brighter than function keys, and the accent marks return and active shift.
KeyPanel {
    id: key

    property string label: control ? (control.uppercased ? control.displayText.toUpperCase() : control.displayText) : ""
    property bool functionKey: false
    property bool accent: false
    property bool light: false
    property real unit: 1

    readonly property bool down: control ? control.pressed : false

    Rectangle {
        anchors.fill: parent
        anchors.margins: 7 * key.unit
        radius: 20 * key.unit
        opacity: key.control && key.control.enabled ? 1 : 0.45
        color: {
            if (key.accent) return key.down ? "#1D4ED8" : "#2563EB";
            if (key.light) return key.down ? "#C3CAD6" : (key.functionKey ? "#D3D9E3" : "#FFFFFF");
            if (key.down) return Qt.rgba(1, 1, 1, 0.42);
            return key.functionKey ? Qt.rgba(1, 1, 1, 0.11) : Qt.rgba(1, 1, 1, 0.21);
        }
        border.width: 1
        border.color: key.light ? Qt.rgba(0, 0, 0, 0.10) : Qt.rgba(1, 1, 1, 0.14)

        Text {
            anchors.fill: parent
            anchors.margins: 8 * key.unit
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: key.label
            color: key.light && !key.accent ? "#111827" : "#FFFFFF"
            font.family: "Inter"
            font.pixelSize: (key.functionKey ? 40 : 56) * key.unit
            font.weight: Font.Medium
            fontSizeMode: Text.Fit
            minimumPixelSize: 8
        }
    }
}

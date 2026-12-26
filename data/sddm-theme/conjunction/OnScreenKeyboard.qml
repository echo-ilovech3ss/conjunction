import QtQuick
import QtQuick.VirtualKeyboard
import QtQuick.VirtualKeyboard.Settings

// Floating glass keyboard. Main.qml loads this through a Loader because the imports above fail
// when qt6-qtvirtualkeyboard is not installed.
Item {
    id: osk

    property real maxWidth: 1000
    property real maxHeight: 320
    property bool lightMode: false
    signal dismissed()

    readonly property real pad: 8
    // InputPanel sets its own height from its width (800:2560 in the keyboard styles).
    readonly property real panelRatio: 800 / 2560

    implicitWidth: panel.width + pad * 2
    implicitHeight: panel.height + pad * 2

    Rectangle {
        anchors.fill: parent
        radius: 22
        color: osk.lightMode ? Qt.rgba(0.93, 0.95, 0.98, 0.84) : Qt.rgba(0.10, 0.11, 0.14, 0.80)
        border.width: 1
        border.color: osk.lightMode ? Qt.rgba(1, 1, 1, 0.90) : Qt.rgba(1, 1, 1, 0.20)

        // Clicks between keys must not reach the login screen behind.
        MouseArea { anchors.fill: parent }
    }

    InputPanel {
        id: panel
        x: osk.pad
        y: osk.pad
        width: Math.floor(Math.min(osk.maxWidth - osk.pad * 2, (osk.maxHeight - osk.pad * 2) / osk.panelRatio))
        onActiveChanged: if (!active) osk.dismissed()
    }

    // Qt falls back to its default style if this one cannot be found.
    Component.onCompleted: VirtualKeyboardSettings.styleName = "conjunction"
}

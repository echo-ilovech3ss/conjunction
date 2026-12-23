import QtQuick
import Conjunction.Design

// Keyboard focus outline for any control; only shows while using the keyboard.
Rectangle {
    property Item control: parent
    anchors.fill: parent
    anchors.margins: -4
    z: 10
    visible: control.visualFocus
    color: "transparent"
    border.width: 3
    border.color: Theme.accent
}

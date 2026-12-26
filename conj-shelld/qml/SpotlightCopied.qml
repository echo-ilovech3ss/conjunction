import QtQuick
import Conjunction.Design

// "Copied" with a check mark, faded in where the hint was.
Row {
    id: root
    property bool shown: false
    property color color: Theme.labelColor
    spacing: 4
    opacity: shown ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Motion.duration(Motion.fast) } }
    Accessible.role: Accessible.StaticText
    Accessible.name: "Copied"

    Icon {
        anchors.verticalCenter: parent.verticalCenter
        name: "check"
        size: 14
        color: root.color
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: "Copied"
        color: root.color
        font: Typography.caption2
    }
}

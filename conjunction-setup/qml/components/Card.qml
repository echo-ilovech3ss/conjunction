import QtQuick
import QtQuick.Layouts
import Conjunction.Design

// Plain rounded panel that sizes itself to its content.
Rectangle {
    id: card
    default property alias content: column.data
    property int padding: 16
    property alias spacing: column.spacing

    Layout.fillWidth: true
    implicitHeight: column.implicitHeight + padding * 2
    radius: 14
    color: Theme.isDark ? Qt.rgba(1, 1, 1, 0.05) : "#FFFFFF"
    border.color: Theme.separatorColor
    border.width: 1

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: card.padding
        spacing: 10
    }
}

import QtQuick
import QtQuick.Controls as QQC2
import Conjunction.Design
import Conjunction.Controls

// The tab strip under the header. With a single tab there is nothing to choose, so it is gone.
Item {
    id: root
    implicitHeight: TabsModel.count > 1 ? 34 : 0
    visible: TabsModel.count > 1

    signal newTabRequested()
    signal closeRequested(int index)

    Accessible.role: Accessible.PageTabList

    Rectangle {
        anchors.fill: parent
        color: Theme.toolbarColor
    }
    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 1
        color: Theme.separatorColor
    }

    ListView {
        id: strip
        anchors { left: parent.left; right: newTab.left; top: parent.top; bottom: parent.bottom }
        anchors { leftMargin: 8; rightMargin: 4; topMargin: 4; bottomMargin: 5 }
        orientation: ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        spacing: 4
        model: TabsModel
        currentIndex: TabsModel.currentIndex
        highlightMoveDuration: 0
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

        // Tabs share the width until they would be too narrow to read; then the strip scrolls.
        readonly property real tabWidth: Math.max(112, (width - spacing * (count - 1)) / Math.max(1, count))

        delegate: Rectangle {
            id: tab
            required property int index
            required property string title
            required property string path
            readonly property bool current: index === TabsModel.currentIndex

            width: strip.tabWidth
            height: strip.height
            radius: Geometry.radiusSmall
            color: current ? (Theme.isDark ? Qt.rgba(1, 1, 1, 0.13) : Theme.surface)
                           : (hover.hovered ? Theme.controlFillHover : "transparent")
            border.width: Appearance.shouldIncreaseContrast || (current && !Theme.isDark) ? 1 : 0
            border.color: Appearance.shouldIncreaseContrast ? Theme.highContrastBorderColor : Theme.separatorColor

            Accessible.role: Accessible.PageTab
            Accessible.name: title
            Accessible.description: path
            Accessible.selected: current
            Accessible.onPressAction: TabsModel.activate(index)

            HoverHandler { id: hover }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                onPressed: (mouse) => { if (mouse.button === Qt.LeftButton) TabsModel.activate(tab.index); }
                onClicked: (mouse) => { if (mouse.button === Qt.MiddleButton) root.closeRequested(tab.index); }
            }

            Rectangle {
                id: closeButton
                anchors { left: parent.left; leftMargin: 6; verticalCenter: parent.verticalCenter }
                width: 16
                height: 16
                radius: 5
                visible: hover.hovered
                color: closeMouse.containsMouse ? Theme.controlFillPressed : "transparent"
                Accessible.role: Accessible.Button
                Accessible.name: "Close Tab"
                Accessible.onPressAction: root.closeRequested(tab.index)

                Icon {
                    anchors.centerIn: parent
                    name: "close"
                    size: 11
                    color: Theme.secondaryLabelColor
                }
                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: root.closeRequested(tab.index)
                }
            }

            Text {
                anchors { left: parent.left; right: parent.right; leftMargin: 26; rightMargin: 26; verticalCenter: parent.verticalCenter }
                text: tab.title
                textFormat: Text.PlainText
                font: tab.current ? Typography.bodyMedium : Typography.body
                color: tab.current ? Theme.labelColor : Theme.secondaryLabelColor
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideMiddle
            }

            ToolTip {
                visible: hover.hovered && !closeMouse.containsMouse
                text: tab.path
                delay: 700
            }
        }
    }

    ToolButton {
        id: newTab
        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
        iconName: "plus"
        sizeClass: "compact"
        pillGlass: false
        focusPolicy: Qt.TabFocus
        tooltipText: "New Tab"
        onClicked: root.newTabRequested()
    }
}

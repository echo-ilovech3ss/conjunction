import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import "../components"

Page {
    id: page
    maxWidth: 700
    title: qsTr("Add some apps")
    subtitle: Net.online
        ? qsTr("Tick the ones you want. They're free to download and will install while you use your computer.")
        : qsTr("Tick the ones you want. You're not online yet, so they'll install once you are.")

    GridLayout {
        Layout.fillWidth: true
        columns: page.width >= 580 ? 2 : 1
        columnSpacing: 10
        rowSpacing: 8
        Repeater {
            model: Apps.apps.length
            delegate: ChoiceCard {
                id: appCard
                required property int index
                readonly property var app: Apps.apps[index]
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitHeight: Math.max(60, appRow.implicitHeight + 12)
                multiple: true
                enabled: !app.installed
                selected: app.selected
                text: app.name
                description: app.installed ? qsTr("Already on this computer") : app.description
                onClicked: Apps.toggle(app.id)
                contentItem: RowLayout {
                    id: appRow
                    spacing: 10
                    Rectangle {
                        Layout.leftMargin: 10
                        implicitWidth: 38; implicitHeight: 38; radius: 10
                        color: appCard.app.color
                        Text {
                            anchors.centerIn: parent
                            text: appCard.app.name.charAt(0)
                            color: "#FFFFFF"
                            font.family: Typography.sansDisplayFamily
                            font.pixelSize: 20
                            font.weight: Font.DemiBold
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text { Layout.fillWidth: true; text: appCard.app.name; font: Typography.headline; color: Theme.labelColor; elide: Text.ElideRight }
                        Text { Layout.fillWidth: true; text: appCard.description; font: Typography.callout; color: Theme.secondaryLabelColor; wrapMode: Text.Wrap }
                    }
                    Rectangle {
                        Layout.rightMargin: 14
                        implicitWidth: 24; implicitHeight: 24; radius: 7
                        readonly property bool on: appCard.app.selected || appCard.app.installed
                        color: on ? Theme.accent : "transparent"
                        border.width: on ? 0 : 2
                        border.color: Theme.secondaryLabelColor
                        Icon { visible: parent.on; anchors.centerIn: parent; name: "check"; size: 18; color: "#FFFFFF" }
                    }
                }
            }
        }
    }
    Label {
        horizontalAlignment: Text.AlignHCenter
        text: Apps.selectedCount === 0 ? qsTr("Nothing ticked. You can always get apps later from Software.")
            : Apps.selectedCount === 1 ? qsTr("1 app ticked. You can get more any time from Software.")
            : qsTr("%1 apps ticked. You can get more any time from Software.").arg(Apps.selectedCount)
        color: Theme.secondaryLabelColor
    }
}

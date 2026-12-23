import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import Conjunction.Design
import Conjunction.Controls as Controls
import "../components"

Page {
    id: page
    maxWidth: 640
    title: Setup.displayName !== "" ? qsTr("You're all set, %1").arg(Setup.displayName.split(" ")[0]) : qsTr("You're all set")
    subtitle: qsTr("Here's how things work.")
    property bool more: false

    Card {
        visible: Driver.rebootRequired
        Label { text: qsTr("Restart to finish setting up your graphics"); font: Typography.title3SemiBold }
        Label { text: qsTr("You can also do this later. Any apps you picked will install after the restart.") }
        SetupButton {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Restart now")
            onClicked: page.Window.window.finish(true)
        }
    }
    Card {
        visible: Driver.state === "installing"
        Label { text: qsTr("Your graphics software is still installing. You can finish here; it carries on by itself. Please don't turn the computer off yet.") }
    }

    Card {
        spacing: 14
        Repeater {
            model: [
                { icon: "apps", title: qsTr("Open your apps"), text: qsTr("Click a picture in the Dock, the row at the bottom of the screen.") },
                { icon: "search", title: qsTr("Find anything"), text: qsTr("Click the magnifying glass at the top of the screen and type what you're looking for.") },
                { icon: "file", title: qsTr("Windows programs"), text: qsTr("Double-click a Windows program (its name ends in .exe) to open it. Many work, but not all.") },
                { icon: "download", title: qsTr("Get more apps"), text: qsTr("Open Software in the Dock.") },
                { icon: "shield", title: qsTr("Updates"), text: qsTr("They're automatic. New versions start the next time you restart.") }
            ]
            delegate: RowLayout {
                id: tip
                required property var modelData
                Layout.fillWidth: true
                spacing: 14
                Rectangle {
                    Layout.alignment: Qt.AlignTop
                    implicitWidth: 40; implicitHeight: 40; radius: 10
                    color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.16)
                    Icon { anchors.centerIn: parent; name: tip.modelData.icon; size: 24; color: Theme.accent }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Label { text: tip.modelData.title; font: Typography.title3SemiBold }
                    Label { text: tip.modelData.text; color: Theme.secondaryLabelColor }
                }
            }
        }
    }

    SetupButton {
        Layout.alignment: Qt.AlignHCenter
        text: page.more ? qsTr("Hide more options") : qsTr("More options")
        description: qsTr("Extra settings most people don't need")
        iconName: page.more ? "chevron-up" : "chevron-down"
        onClicked: page.more = !page.more
    }

    Card {
        visible: page.more
        spacing: 14
        Label { text: qsTr("Most people can leave these alone. They're also in System Settings."); color: Theme.secondaryLabelColor }

        Label { text: qsTr("Get ready for Windows programs"); font: Typography.title3SemiBold }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 10
            rowSpacing: 10
            Repeater {
                model: [
                    { id: "minimal", name: qsTr("Not now"), text: qsTr("Set up the first time you open one. Uses the least space.") },
                    { id: "essential", name: qsTr("Everyday programs"), text: qsTr("For office and home programs.") },
                    { id: "gaming", name: qsTr("Programs and games"), text: qsTr("Best for most people.") },
                    { id: "workstation", name: qsTr("Everything"), text: qsTr("Adds extra tools. Uses the most space.") }
                ]
                delegate: ChoiceCard {
                    id: winCard
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 1
                    implicitHeight: winCol.implicitHeight + 22
                    selected: Setup.windowsCompatDepth === modelData.id
                    text: modelData.name
                    description: modelData.text
                    onClicked: Setup.windowsCompatDepth = modelData.id
                    contentItem: ColumnLayout {
                        id: winCol
                        spacing: 2
                        Text { Layout.fillWidth: true; Layout.leftMargin: 14; Layout.rightMargin: 14; Layout.topMargin: 11; text: winCard.modelData.name; font: Typography.title3SemiBold; color: Theme.labelColor; wrapMode: Text.Wrap }
                        Text { Layout.fillWidth: true; Layout.leftMargin: 14; Layout.rightMargin: 14; text: winCard.modelData.text; font: Typography.body; color: Theme.secondaryLabelColor; wrapMode: Text.Wrap }
                        Item { Layout.fillHeight: true }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 14
            Label { text: qsTr("Size of the Dock") }
            Text { text: qsTr("Small"); font: Typography.body; color: Theme.secondaryLabelColor }
            Controls.Slider {
                id: dockSlider
                Layout.preferredWidth: 180
                from: 36; to: 76; stepSize: 2
                value: Setup.dockSize
                Accessible.name: qsTr("Size of the Dock")
                onMoved: Setup.dockSize = Math.round(value)
                KeyRing { control: dockSlider; radius: 8 }
            }
            Text { text: qsTr("Large"); font: Typography.body; color: Theme.secondaryLabelColor }
        }
        SwitchRow {
            title: qsTr("Dock pictures grow when you point at them")
            checked: Setup.dockMagnification
            onToggled: function(on) { Setup.dockMagnification = on; }
        }
        SwitchRow {
            title: qsTr("Hide the Dock until I need it")
            description: qsTr("Move the pointer to the bottom of the screen to bring it back.")
            checked: Setup.dockAutoHide
            onToggled: function(on) { Setup.dockAutoHide = on; }
        }
        SwitchRow {
            title: qsTr("Make see-through areas solid")
            description: qsTr("Easier to read for some people.")
            checked: Setup.reduceTransparency
            onToggled: function(on) { Setup.reduceTransparency = on; }
        }
        SwitchRow {
            visible: Setup.otherSystems !== ""
            title: qsTr("Show your other systems in the restart menu")
            description: qsTr("Also on this computer: %1").arg(Setup.otherSystems)
            checked: Setup.dualBootWindowsHelper
            onToggled: function(on) { Setup.dualBootWindowsHelper = on; }
        }
        SwitchRow {
            title: qsTr("I'm an experienced user")
            description: qsTr("Show technical settings too.")
            checked: Setup.experienceLevel === "advanced"
            onToggled: function(on) { Setup.experienceLevel = on ? "advanced" : "simple"; }
        }
    }
}

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as Controls

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    readonly property bool canChoose: StartupDiskBackend.windowsAvailable && StartupDiskBackend.conjunctionEntryId !== ""
    // Highlighted tile; follows the current default until a tile is clicked.
    property string pickedOs: ""
    readonly property string selectedOs: canChoose && pickedOs !== "" ? pickedOs : currentOs
    // Without Windows there is only one disk to start, whatever the settings say.
    readonly property string currentOs: StartupDiskBackend.windowsAvailable ? StartupDiskBackend.defaultOs : "conjunction"

    Component.onCompleted: StartupDiskBackend.refresh()

    component DiskTile: AbstractButton {
        id: tile
        property string os: ""
        property string entryId: ""
        property string firmwareLabel: ""
        property bool present: true
        property color tint: Theme.accent
        readonly property bool selected: present && root.selectedOs === os
        readonly property bool isDefault: present && StartupDiskBackend.checked && root.currentOs === os

        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 1 // equal halves
        implicitHeight: tileCol.implicitHeight + 28
        enabled: root.canChoose && !StartupDiskBackend.busy
        focusPolicy: Qt.StrongFocus
        onClicked: root.pickedOs = os

        Accessible.role: Accessible.RadioButton
        Accessible.name: text + (isDefault ? ", default startup disk" : "")
        Accessible.checked: selected

        background: Rectangle {
            id: tileBg
            radius: Geometry.radiusCard
            color: tile.hovered && tile.enabled ? Theme.controlFillHover : Theme.controlFill
            border.color: tile.selected ? Theme.accent : Theme.separator
            border.width: tile.selected ? 2 : 1
            FocusRing { target: tileBg; active: tile.visualFocus }
        }

        contentItem: Item {
            ColumnLayout {
                id: tileCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 4
                opacity: tile.present ? 1.0 : 0.55

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.bottomMargin: 4
                    Layout.preferredWidth: 56
                    Layout.preferredHeight: 56
                    radius: 14
                    color: tile.present ? tile.tint : Theme.systemGray
                    Icon { anchors.centerIn: parent; name: "drive"; size: 30; color: "#FFFFFF" }
                }
                Text {
                    Layout.fillWidth: true
                    text: tile.text
                    font: Typography.headlineBold
                    color: Theme.textPrimary
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    text: {
                        if (!StartupDiskBackend.checked) return "Checking…";
                        if (!tile.present) return "Not found";
                        if (tile.entryId === "") return "No startup entry";
                        return "Boot" + tile.entryId + (tile.firmwareLabel !== "" ? " · " + tile.firmwareLabel : "");
                    }
                    font: Typography.caption1
                    color: Theme.textSecondary
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                }
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 4
                    Layout.maximumWidth: tileCol.width
                    opacity: tile.isDefault ? 1 : 0 // keeps both tiles the same height
                    implicitWidth: badgeText.implicitWidth + 16
                    implicitHeight: badgeText.implicitHeight + 6
                    radius: height / 2
                    color: Theme.accent
                    Text {
                        id: badgeText
                        anchors.centerIn: parent
                        text: "Default"
                        font: Typography.caption2
                        color: Theme.accentText
                    }
                }
            }
        }
    }

    component StatusRow: RowLayout {
        id: statusRow
        property string label: ""
        property string value: ""
        property string note: ""
        property bool ok: true
        Layout.fillWidth: true
        spacing: 8

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 1
            Text {
                Layout.fillWidth: true
                text: statusRow.label
                font: Typography.body
                color: Theme.textPrimary
                elide: Text.ElideRight
            }
            Text {
                visible: statusRow.note !== ""
                Layout.fillWidth: true
                text: statusRow.note
                font: Typography.caption1
                color: Theme.textSecondary
                wrapMode: Text.Wrap
            }
        }
        Rectangle {
            Layout.preferredWidth: 8
            Layout.preferredHeight: 8
            radius: 4
            color: statusRow.ok ? Theme.systemGreen : Theme.systemOrange
        }
        Text {
            Layout.maximumWidth: 180
            text: statusRow.value
            font: Typography.callout
            color: Theme.textSecondary
            elide: Text.ElideRight
        }
    }

    ColumnLayout {
        width: Math.min(root.availableWidth - 36, 480)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 16

        Item { Layout.preferredHeight: 8 }

        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 4
            text: "Startup Disk"
            font: Typography.title
            color: Theme.textPrimary
            elide: Text.ElideRight
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 4
            text: "Choose the system that starts when you turn on this computer."
            font: Typography.body
            color: Theme.textSecondary
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            DiskTile {
                os: "conjunction"
                text: "Conjunction OS"
                entryId: StartupDiskBackend.conjunctionEntryId
            }
            DiskTile {
                os: "windows"
                text: "Windows"
                present: StartupDiskBackend.windowsAvailable
                entryId: StartupDiskBackend.windowsEntryId
                firmwareLabel: StartupDiskBackend.windowsLabel
                tint: Theme.systemIndigo
            }
        }

        // Result of the last action, or why there is nothing to choose
        Rectangle {
            visible: StartupDiskBackend.statusMessage !== ""
            Layout.fillWidth: true
            implicitHeight: messageText.implicitHeight + 20
            radius: Geometry.radiusCard
            color: Theme.controlFill
            border.color: StartupDiskBackend.statusIsError ? Theme.systemOrange : Theme.separator
            border.width: 1
            Text {
                id: messageText
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 12
                text: StartupDiskBackend.statusMessage
                font: Typography.callout
                color: Theme.textPrimary
                wrapMode: Text.Wrap
            }
        }

        ColumnLayout {
            visible: root.canChoose
            Layout.fillWidth: true
            spacing: 6
            Controls.Button {
                Layout.alignment: Qt.AlignRight
                Layout.maximumWidth: parent.width
                text: "Set as Default Startup Disk"
                // Also offered when the firmware order has drifted from the saved choice.
                enabled: !StartupDiskBackend.busy
                         && (root.selectedOs !== root.currentOs || !StartupDiskBackend.bootOrderMatches)
                onClicked: StartupDiskBackend.setDefaultOs(root.selectedOs)
            }
        }

        // One-time switch
        Rectangle {
            visible: StartupDiskBackend.windowsAvailable
            Layout.fillWidth: true
            implicitHeight: restartCol.implicitHeight + 32
            radius: Geometry.radiusCard
            color: Theme.controlFill
            border.color: Theme.separator
            border.width: 1

            ColumnLayout {
                id: restartCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 16
                spacing: 8
                Text {
                    Layout.fillWidth: true
                    text: "Switch to Windows once"
                    font: Typography.headline
                    color: Theme.textPrimary
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    text: "Restarts straight into Windows this one time. Your default stays the same, and you don't need a keyboard, the BIOS or a boot menu."
                    font: Typography.callout
                    color: Theme.textSecondary
                    wrapMode: Text.Wrap
                }
                Controls.Button {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    text: "Restart into Windows…"
                    isDefault: true
                    enabled: !StartupDiskBackend.busy
                    onClicked: StartupDiskBackend.restartIntoWindows()
                }
            }
        }

        // Read-only status
        Rectangle {
            visible: StartupDiskBackend.windowsAvailable
            Layout.fillWidth: true
            implicitHeight: statusCol.implicitHeight + 28
            radius: Geometry.radiusCard
            color: Theme.controlFill
            border.color: Theme.separator
            border.width: 1

            ColumnLayout {
                id: statusCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 14
                spacing: 10
                StatusRow {
                    label: "Startup order"
                    ok: StartupDiskBackend.bootOrderMatches
                    value: ok ? "Matches your default" : "Out of step"
                    note: ok ? "" : "The computer's firmware lists the systems in a different order from your default."
                }
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.separator }
                StatusRow {
                    label: "Hardware clock"
                    ok: StartupDiskBackend.rtcMode === "local"
                    value: ok ? "Local time, like Windows" : "UTC"
                    note: ok ? "" : "Windows usually expects local time, so its clock may be wrong after switching."
                }
            }
        }

        Item { Layout.preferredHeight: 16 }
    }
}

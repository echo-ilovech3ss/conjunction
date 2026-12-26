import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as Controls

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    ColumnLayout {
        width: Math.min(root.availableWidth - 36, 480)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 20

        Item { height: 12 }

        Text {
            Layout.fillWidth: true
            text: "Bluetooth"
            font: Typography.title
            color: Theme.textPrimary
            Layout.leftMargin: 4
            elide: Text.ElideRight
        }

        Text {
            Layout.fillWidth: true
            text: "Manage wireless Bluetooth controllers, mice, keyboards, and accessories."
            font: Typography.body
            color: Theme.textSecondary
            Layout.leftMargin: 4
            wrapMode: Text.Wrap
        }

        // Adapter State Card
        Rectangle {
            Layout.fillWidth: true
            radius: 12
            color: Theme.isDark ? "#14FFFFFF" : "#08000000"
            border.color: (SettingsManager.highlightedSetting === "bluetooth.enabled") ? Theme.accent : Theme.separator
            border.width: (SettingsManager.highlightedSetting === "bluetooth.enabled") ? 2 : 1
            implicitHeight: Math.max(84, btHdrRow.implicitHeight + 32)

            RowLayout {
                id: btHdrRow
                anchors.fill: parent
                anchors.margins: 16
                spacing: 16

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 2
                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: "Bluetooth Adapter"
                        font: Typography.headline
                        color: Theme.textPrimary
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: BluetoothBackend.hasAdapter ? (BluetoothBackend.isEnabled ? "Bluetooth is active and discoverable" : "Bluetooth adapter is turned off") : "No Bluetooth hardware detected on this machine"
                        font: Typography.caption
                        color: Theme.textSecondary
                        elide: Text.ElideRight
                    }
                }

                Controls.Switch {
                    enabled: BluetoothBackend.hasAdapter
                    checked: BluetoothBackend.isEnabled
                    onToggled: {
                        BluetoothBackend.setEnabled(checked)
                        SettingsManager.setBluetoothEnabled(checked)
                    }
                }
            }
        }

        // Graceful No-Adapter Fallback Banner
        Rectangle {
            Layout.fillWidth: true
            radius: 10
            color: Theme.isDark ? "#20FF9500" : "#15FF9500"
            border.color: "#FF9500"
            border.width: 1
            visible: !BluetoothBackend.hasAdapter
            implicitHeight: noBtCol.implicitHeight + 20

            RowLayout {
                id: noBtCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 12

                Text {
                    text: "ℹ️"
                    font.pixelSize: 18
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        Layout.fillWidth: true
                        text: "Bluetooth Not Available"
                        font: Typography.headline
                        color: Theme.textPrimary
                        elide: Text.ElideRight
                    }
                    Text {
                        text: "No Bluetooth controller or radio was detected. Connect a USB Bluetooth dongle or verify kernel drivers to pair accessories."
                        font: Typography.caption
                        color: Theme.textSecondary
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                }
            }
        }

        // My Devices Section (when adapter is active)
        Text {
            text: "My Devices"
            font: Typography.headline
            color: Theme.textPrimary
            Layout.leftMargin: 4
            visible: BluetoothBackend.hasAdapter && BluetoothBackend.isEnabled
        }

        Rectangle {
            Layout.fillWidth: true
            radius: 12
            color: Theme.isDark ? "#14FFFFFF" : "#08000000"
            border.color: Theme.separator
            border.width: 1
            visible: BluetoothBackend.hasAdapter && BluetoothBackend.isEnabled
            implicitHeight: btDevCol.implicitHeight + 20

            ColumnLayout {
                id: btDevCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 10

                Repeater {
                    model: BluetoothBackend.pairedDevices
                    delegate: Rectangle {
                        Layout.fillWidth: true
                        height: 48
                        radius: 8
                        color: modelData.connected ? (Theme.isDark ? "#2A3478F6" : "#1A0066CC") : (Theme.isDark ? "#14FFFFFF" : "#08000000")
                        border.color: modelData.connected ? Theme.accent : Theme.separator
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 12

                            Text {
                                text: "🎧"
                                font.pixelSize: 14
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 1
                                Text {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: modelData.name
                                    font: Typography.body
                                    color: Theme.textPrimary
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: modelData.address
                                    font: Typography.caption
                                    color: Theme.textSecondary
                                    elide: Text.ElideRight
                                }
                            }

                            Text {
                                text: modelData.connected ? "Connected" : "Not Connected"
                                font: Typography.caption
                                color: modelData.connected ? Theme.accent : Theme.textSecondary
                            }
                        }
                    }
                }
            }
        }

        // Dual boot: copy the pairing keys from Windows
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: syncCol.implicitHeight + 32
            radius: Geometry.radiusCard
            color: Theme.controlFill
            border.color: Theme.separator
            border.width: 1

            ColumnLayout {
                id: syncCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 16
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: 40
                        Layout.preferredHeight: 40
                        radius: 10
                        color: Theme.accent
                        Icon { anchors.centerIn: parent; name: "key"; size: 22; color: "#FFFFFF" }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: "Sync Bluetooth Keys from Windows"
                            font: Typography.headline
                            color: Theme.textPrimary
                            wrapMode: Text.Wrap
                        }
                        Text {
                            Layout.fillWidth: true
                            text: "Use one keyboard or mouse in both systems without pairing it again after every switch. Pair it in Conjunction first, then in Windows, then copy the keys here."
                            font: Typography.callout
                            color: Theme.textSecondary
                            wrapMode: Text.Wrap
                        }
                    }
                }

                Text {
                    visible: !BtSyncBackend.toolAvailable
                    Layout.fillWidth: true
                    text: "This version of Conjunction can't copy Bluetooth keys yet."
                    font: Typography.callout
                    color: Theme.textSecondary
                    wrapMode: Text.Wrap
                }

                Flow {
                    visible: BtSyncBackend.toolAvailable
                    Layout.fillWidth: true
                    spacing: 8
                    Controls.Button {
                        width: Math.min(implicitWidth, parent.width)
                        text: BtSyncBackend.activity === "scan" ? "Scanning…" : "Scan Windows Drive"
                        isDefault: BtSyncBackend.devices.length === 0
                        enabled: !BtSyncBackend.busy
                        onClicked: BtSyncBackend.scan()
                    }
                    Controls.Button {
                        width: Math.min(implicitWidth, parent.width)
                        text: "Choose File…"
                        enabled: !BtSyncBackend.busy
                        onClicked: BtSyncBackend.chooseFile()
                    }
                }

                // Result of the last step
                Rectangle {
                    visible: BtSyncBackend.toolAvailable && BtSyncBackend.statusMessage !== ""
                    Layout.fillWidth: true
                    implicitHeight: syncMessage.implicitHeight + 20
                    radius: Geometry.radiusSmall
                    color: Theme.controlFill
                    border.color: BtSyncBackend.statusKind === "error" ? Theme.systemOrange
                                  : BtSyncBackend.statusKind === "success" ? Theme.systemGreen : Theme.separator
                    border.width: 1
                    Text {
                        id: syncMessage
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.margins: 12
                        text: BtSyncBackend.statusMessage
                        font: Typography.callout
                        color: Theme.textPrimary
                        wrapMode: Text.Wrap
                    }
                }

                // Only when several Windows drives are mounted
                Repeater {
                    model: BtSyncBackend.windowsDrives
                    delegate: RowLayout {
                        required property string modelData
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: modelData
                            textFormat: Text.PlainText
                            font: Typography.callout
                            color: Theme.textPrimary
                            wrapMode: Text.WrapAnywhere
                        }
                        Controls.Button {
                            text: "Use"
                            Accessible.name: "Use " + modelData
                            sizeClass: "small"
                            enabled: !BtSyncBackend.busy
                            onClicked: BtSyncBackend.scanFile(modelData)
                        }
                    }
                }

                Repeater {
                    model: BtSyncBackend.devices
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 10
                        Icon {
                            Layout.alignment: Qt.AlignVCenter
                            name: "bluetooth"
                            size: 18
                            color: Theme.textSecondary
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 1
                            Text {
                                Layout.fillWidth: true
                                text: modelData.address
                                font: Typography.body
                                color: Theme.textPrimary
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                text: (modelData.kind === "classic" ? "Bluetooth Classic"
                                       : modelData.kind === "ble" ? "Bluetooth LE" : "Bluetooth Classic and LE")
                                      + " · Adapter " + modelData.adapter
                                font: Typography.caption1
                                color: Theme.textSecondary
                                wrapMode: Text.Wrap
                            }
                        }
                        Text {
                            visible: modelData.result !== ""
                            Layout.maximumWidth: 120
                            text: modelData.result === "synced" ? "Synced" : "Not paired here"
                            font: Typography.callout
                            color: modelData.result === "synced" ? Theme.textPrimary : Theme.textSecondary
                            wrapMode: Text.Wrap
                        }
                    }
                }

                Flow {
                    visible: BtSyncBackend.devices.length > 0
                    Layout.fillWidth: true
                    spacing: 8
                    Controls.Button {
                        width: Math.min(implicitWidth, parent.width)
                        text: BtSyncBackend.activity === "sync" ? "Copying Keys…" : "Sync Keys to Conjunction"
                        isDefault: !BtSyncBackend.needsRestart
                        enabled: !BtSyncBackend.busy
                        onClicked: BtSyncBackend.sync()
                    }
                    Controls.Button {
                        visible: BtSyncBackend.needsRestart
                        width: Math.min(implicitWidth, parent.width)
                        text: "Restart Bluetooth"
                        isDefault: true
                        enabled: !BtSyncBackend.busy
                        onClicked: BtSyncBackend.restartBluetooth()
                    }
                }
            }
        }

        Item { height: 20 }
    }
}

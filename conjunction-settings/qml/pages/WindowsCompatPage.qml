import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as Controls

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    property bool showAdvanced: false

    ColumnLayout {
        width: Math.min(root.availableWidth - 36, 480)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 16

        Item { height: 8 }

        // Hero Banner
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(92, heroRow.implicitHeight + 28)
            radius: 14
            color: Theme.isDark ? "#18FFFFFF" : "#0B000000"
            border.color: Theme.separator
            border.width: 1

            RowLayout {
                id: heroRow
                anchors.fill: parent
                anchors.margins: 16
                spacing: 14

                Rectangle {
                    Layout.preferredWidth: 48
                    Layout.preferredHeight: 48
                    radius: 12
                    color: Theme.accent
                    Icon { anchors.centerIn: parent; name: "applications"; size: 24; color: "#FFFFFF" }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 2
                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: "Windows Apps"
                        font: Typography.headlineBold
                        color: Theme.textPrimary
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: "Double-click a Windows installer (.exe or .msi) to run it here."
                        font: Typography.callout
                        color: Theme.textSecondary
                        wrapMode: Text.Wrap
                    }
                }
            }
        }

        // Simple Settings Card
        Text {
            Layout.fillWidth: true
            text: "Everyday Options"
            font: Typography.headline
            color: Theme.textPrimary
            Layout.leftMargin: 4
        }

        Rectangle {
            Layout.fillWidth: true
            radius: 12
            color: Theme.isDark ? "#14FFFFFF" : "#08000000"
            border.color: Theme.separator
            border.width: 1
            implicitHeight: prefCol.implicitHeight + 24

            ColumnLayout {
                id: prefCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            text: "Pretend to be"
                            font: Typography.body
                            color: Theme.textPrimary
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: "Choose what Windows version apps see."
                            font: Typography.caption1
                            color: Theme.textSecondary
                            elide: Text.ElideRight
                        }
                    }
                    Row {
                        spacing: 6
                        Repeater {
                            model: [
                                { "id": "win11", "label": "Win 11" },
                                { "id": "win10", "label": "Win 10" },
                                { "id": "win7",  "label": "Win 7" }
                            ]
                            delegate: Controls.Button {
                                text: modelData.label
                                isDefault: WindowsBackend.windowsVersion === modelData.id
                                sizeClass: "small"
                                onClicked: WindowsBackend.windowsVersion = modelData.id
                            }
                        }
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.separator }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Controls.Button {
                        text: "Open Windows Folder"
                        sizeClass: "regular"
                        onClicked: WindowsBackend.openDriveC()
                    }
                    Item { Layout.fillWidth: true }
                    Controls.Button {
                        text: "Refresh Setup"
                        isDefault: true
                        sizeClass: "regular"
                        onClicked: WindowsBackend.provisionDefaultPrefix()
                    }
                }
            }
        }

        // One-Click Add-ons for stubborn Windows apps
        Text {
            Layout.fillWidth: true
            text: "Extra Support for Older Apps"
            font: Typography.headline
            color: Theme.textPrimary
            Layout.leftMargin: 4
        }

        Rectangle {
            Layout.fillWidth: true
            radius: 12
            color: Theme.isDark ? "#14FFFFFF" : "#08000000"
            border.color: Theme.separator
            border.width: 1
            implicitHeight: rtCol.implicitHeight + 24

            ColumnLayout {
                id: rtCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 10
                Text {
                    Layout.fillWidth: true
                    text: "Only install these if a Windows app asks for them."
                    font: Typography.caption1
                    color: Theme.textSecondary
                    wrapMode: Text.Wrap
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    Controls.Button {
                        text: "Visual C++ Support"
                        sizeClass: "regular"
                        onClicked: WindowsBackend.installRuntime("vcrun2022")
                    }
                    Controls.Button {
                        text: ".NET Desktop 8"
                        sizeClass: "regular"
                        onClicked: WindowsBackend.installRuntime("dotnetdesktop8")
                    }
                    Controls.Button {
                        text: "Windows Fonts"
                        sizeClass: "regular"
                        onClicked: WindowsBackend.installRuntime("corefonts")
                    }
                }
            }
        }

        // Advanced Disclosure Toggle (keeps DXVK / NTSYNC / Wine internals out of sight)
        Rectangle {
            Layout.fillWidth: true
            radius: 12
            color: Theme.isDark ? "#10FFFFFF" : "#06000000"
            border.color: Theme.separator
            border.width: 1
            implicitHeight: advCol.implicitHeight + 20

            ColumnLayout {
                id: advCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: "Advanced Details (Wine / DXVK / NTSYNC)"
                        font: Typography.headline
                        color: Theme.textPrimary
                        elide: Text.ElideRight
                    }
                    Controls.Button {
                        text: root.showAdvanced ? "Hide" : "Show"
                        sizeClass: "small"
                        onClicked: root.showAdvanced = !root.showAdvanced
                    }
                }

                ColumnLayout {
                    visible: root.showAdvanced
                    Layout.fillWidth: true
                    spacing: 10

                    Text {
                        Layout.fillWidth: true
                        text: WindowsBackend.wineVersion + (WindowsBackend.ntsyncAvailable ? " • NTSYNC Active" : " • Esync/Fsync")
                        font: Typography.caption1
                        color: Theme.textSecondary
                        elide: Text.ElideRight
                    }

                    Repeater {
                        model: [
                            { "label": "Kernel NTSYNC (/dev/ntsync)", "ok": WindowsBackend.ntsyncAvailable, "detail": WindowsBackend.ntsyncAvailable ? "Active" : "Fallback" },
                            { "label": "DXVK (Direct3D 8/9/10/11)", "ok": WindowsBackend.dxvkAvailable, "detail": WindowsBackend.dxvkAvailable ? (WindowsBackend.vulkanHardware ? "Vulkan Ready" : "Installed (GL Fallback)") : "Unavailable" },
                            { "label": "VKD3D-Proton (Direct3D 12)", "ok": WindowsBackend.vkd3dAvailable, "detail": WindowsBackend.vkd3dAvailable ? "Installed" : "Not Installed" },
                            { "label": "GameMode / MangoHud / Gamescope", "ok": WindowsBackend.gamemodeAvailable, "detail": (WindowsBackend.gamemodeAvailable ? "GameMode" : "") + (WindowsBackend.mangohudAvailable ? " • MangoHud" : "") + (WindowsBackend.gamescopeAvailable ? " • Gamescope" : "") }
                        ]
                        delegate: RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: modelData.label
                                font: Typography.caption1
                                color: Theme.textPrimary
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                width: 8; height: 8; radius: 4
                                color: modelData.ok ? Theme.systemGreen : Theme.systemOrange
                            }
                            Text {
                                Layout.maximumWidth: 160
                                text: modelData.detail !== "" ? modelData.detail : "Optional"
                                font: Typography.caption2
                                color: Theme.textSecondary
                                elide: Text.ElideRight
                            }
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.separator }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 1
                            Text { Layout.fillWidth: true; text: "Experimental Wine Wayland Driver"; font: Typography.caption1; color: Theme.textPrimary; elide: Text.ElideRight }
                            Text { Layout.fillWidth: true; text: "Default XWayland mode keeps standard window buttons."; font: Typography.caption2; color: Theme.textSecondary; elide: Text.ElideRight }
                        }
                        Controls.Switch {
                            checked: WindowsBackend.waylandDriver
                            onToggled: WindowsBackend.waylandDriver = checked
                        }
                    }

                    Controls.Button {
                        text: "Open Wine Config"
                        sizeClass: "small"
                        onClicked: WindowsBackend.openWineCfg()
                    }
                }
            }
        }

        Text {
            visible: WindowsBackend.statusMessage !== ""
            Layout.fillWidth: true
            text: WindowsBackend.statusMessage
            font: Typography.caption1
            color: Theme.accent
            wrapMode: Text.Wrap
        }

        Item { height: 16 }
    }
}

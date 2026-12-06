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
        spacing: 16

        Item { height: 8 }

        // Hero Banner
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(96, heroRow.implicitHeight + 28)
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
                        text: "Windows Compatibility Layer"
                        font: Typography.headlineBold
                        color: Theme.textPrimary
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: WindowsBackend.wineVersion + (WindowsBackend.ntsyncAvailable ? " • NTSYNC Active" : " • Esync/Fsync")
                        font: Typography.callout
                        color: Theme.textSecondary
                        elide: Text.ElideRight
                    }
                }
            }
        }

        // Runtime Stack Capabilities
        Text {
            Layout.fillWidth: true
            text: "Engine Capabilities"
            font: Typography.headline
            color: Theme.textPrimary
            Layout.leftMargin: 4
            elide: Text.ElideRight
        }

        Rectangle {
            Layout.fillWidth: true
            radius: 12
            color: Theme.isDark ? "#14FFFFFF" : "#08000000"
            border.color: Theme.separator
            border.width: 1
            implicitHeight: capCol.implicitHeight + 24

            ColumnLayout {
                id: capCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 10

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
                            font: Typography.body
                            color: Theme.textPrimary
                            elide: Text.ElideRight
                        }
                        Rectangle {
                            width: 8; height: 8; radius: 4
                            color: modelData.ok ? Theme.systemGreen : Theme.systemOrange
                        }
                        Text {
                            Layout.maximumWidth: 180
                            text: modelData.detail !== "" ? modelData.detail : "Optional"
                            font: Typography.caption1
                            color: Theme.textSecondary
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }

        // Prefix & Compatibility Controls
        Text {
            Layout.fillWidth: true
            text: "Default Prefix & Runtime"
            font: Typography.headline
            color: Theme.textPrimary
            Layout.leftMargin: 4
            elide: Text.ElideRight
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
                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: "Windows Version"
                        font: Typography.body
                        color: Theme.textPrimary
                        elide: Text.ElideRight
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
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 1
                        Text { Layout.fillWidth: true; Layout.minimumWidth: 0; text: "Experimental Wine Wayland Driver"; font: Typography.body; color: Theme.textPrimary; elide: Text.ElideRight }
                        Text { Layout.fillWidth: true; Layout.minimumWidth: 0; text: "Default XWayland mode uses KWin macOS traffic lights"; font: Typography.caption1; color: Theme.textSecondary; elide: Text.ElideRight }
                    }
                    Controls.Switch {
                        checked: WindowsBackend.waylandDriver
                        onToggled: WindowsBackend.waylandDriver = checked
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.separator }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Controls.Button {
                        text: "Open C: Drive"
                        sizeClass: "regular"
                        onClicked: WindowsBackend.openDriveC()
                    }
                    Controls.Button {
                        text: "Wine Config"
                        sizeClass: "regular"
                        onClicked: WindowsBackend.openWineCfg()
                    }
                    Item { Layout.fillWidth: true }
                    Controls.Button {
                        text: "Provision"
                        isDefault: true
                        sizeClass: "regular"
                        onClicked: WindowsBackend.provisionDefaultPrefix()
                    }
                }
            }
        }

        // One-Click Common Windows Runtimes
        Text {
            Layout.fillWidth: true
            text: "Install Common Runtimes"
            font: Typography.headline
            color: Theme.textPrimary
            Layout.leftMargin: 4
            elide: Text.ElideRight
        }

        Rectangle {
            Layout.fillWidth: true
            radius: 12
            color: Theme.isDark ? "#14FFFFFF" : "#08000000"
            border.color: Theme.separator
            border.width: 1
            implicitHeight: rtRow.implicitHeight + 24

            RowLayout {
                id: rtRow
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8
                Controls.Button {
                    text: "VC++ 2022"
                    sizeClass: "regular"
                    onClicked: WindowsBackend.installRuntime("vcrun2022")
                }
                Controls.Button {
                    text: ".NET Desktop 8"
                    sizeClass: "regular"
                    onClicked: WindowsBackend.installRuntime("dotnetdesktop8")
                }
                Controls.Button {
                    text: "Core Fonts"
                    sizeClass: "regular"
                    onClicked: WindowsBackend.installRuntime("corefonts")
                }
                Item { Layout.fillWidth: true }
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

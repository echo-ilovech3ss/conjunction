import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as C

// macOS-style Force Quit Applications modal (Cmd+Opt+Esc)
Item {
    id: root
    property Item backdropItem: null
    property int selectedIndex: 0

    width: Math.min(400, parent ? parent.width - 32 : 400)
    height: Math.min(360, parent ? parent.height - 120 : 360)
    focus: visible
    onVisibleChanged: if (visible) forceActiveFocus()
    Keys.onEscapePressed: ShellState.forceQuitVisible = false

    opacity: visible ? 1.0 : 0.0
    scale: visible ? 1.0 : 0.96
    Behavior on opacity { NumberAnimation { duration: Motion.duration(140); easing.type: Easing.OutCubic } }
    Behavior on scale { NumberAnimation { duration: Motion.duration(150); easing.type: Easing.OutCubic } }

    GlassSurface {
        anchors.fill: parent
        variant: "clear"
        cornerRadius: 22
        shadowPreset: "window"
        backdropItem: root.backdropItem
        compositorGlass: ShellState.layerShellMode && root.backdropItem === null && root.visible
        compositorWindowTag: "overlay"
        compositorRegionId: "force-quit"

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                TrafficLights {
                    onCloseClicked: ShellState.forceQuitVisible = false
                    canMinimize: false
                    canZoom: false
                }
                Text {
                    Layout.fillWidth: true
                    text: "Force Quit Applications"
                    color: Theme.labelColor
                    font: Typography.headlineBold
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                }
                Item { width: 52; height: 1 }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.separatorColor
            }

            ListView {
                id: procList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 4
                model: ShellState.runningProcesses
                delegate: Item {
                    width: procList.width
                    height: 40
                    readonly property bool selected: index === root.selectedIndex

                    Rectangle {
                        anchors.fill: parent
                        radius: 8
                        color: selected ? Theme.systemBlue
                            : (rowMouse.containsMouse ? (Appearance.isDark ? Qt.rgba(1,1,1,0.08) : Qt.rgba(0,0,0,0.05)) : "transparent")
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10

                        AppIcon {
                            Layout.preferredWidth: 26
                            Layout.preferredHeight: 26
                            Layout.alignment: Qt.AlignVCenter
                            appId: modelData.appId || ""
                            iconName: modelData.icon || ""
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 0
                            Text {
                                Layout.fillWidth: true
                                text: modelData.name || modelData.title || "Application"
                                color: selected ? "#FFFFFF" : Theme.labelColor
                                font: Typography.body
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                text: "PID " + modelData.pid
                                color: selected ? Qt.rgba(1,1,1,0.78) : Theme.secondaryLabelColor
                                font: Typography.caption2
                                elide: Text.ElideRight
                            }
                        }
                    }

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: root.selectedIndex = index
                    }
                }

                Text {
                    visible: procList.count === 0
                    anchors.centerIn: parent
                    text: "No running user applications"
                    color: Theme.secondaryLabelColor
                    font: Typography.callout
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    Layout.fillWidth: true
                    text: "Select an unresponsive app and click Force Quit."
                    color: Theme.secondaryLabelColor
                    font: Typography.caption1
                    elide: Text.ElideRight
                }
                C.Button {
                    text: "Close"
                    sizeClass: "regular"
                    onClicked: ShellState.forceQuitVisible = false
                }
                C.Button {
                    text: "Force Quit"
                    isDefault: true
                    enabled: ShellState.runningProcesses.length > 0 && root.selectedIndex < ShellState.runningProcesses.length
                    sizeClass: "regular"
                    onClicked: {
                        var item = ShellState.runningProcesses[root.selectedIndex];
                        if (item && item.pid) {
                            ShellState.forceQuitApp(item.pid);
                            if (root.selectedIndex >= ShellState.runningProcesses.length) {
                                root.selectedIndex = Math.max(0, ShellState.runningProcesses.length - 1);
                            }
                        }
                    }
                }
            }
        }
    }
}

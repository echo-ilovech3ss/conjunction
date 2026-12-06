import QtQuick
import QtQuick.Layouts
import Conjunction.Design

// SPEC §4.5 App Switcher HUD (Cmd+Tab): 72 pt tiles, 10 pt selection highlight box, 11 pt active name
Item {
    id: root
    property Item backdropItem: null

    readonly property var items: ShellState.dockItems || []
    width: Math.min(parent ? parent.width - 32 : 1200, Math.max(220, switcherRow.implicitWidth + 44))
    height: Math.max(138, 108 + Math.ceil(Typography.subheadlineBold.pixelSize * 1.6))
    clip: true

    opacity: visible ? 1.0 : 0.0
    scale: visible ? 1.0 : 0.96
    Behavior on opacity { NumberAnimation { duration: Motion.duration(120); easing.type: Easing.OutCubic } }
    Behavior on scale { NumberAnimation { duration: Motion.duration(130); easing.type: Easing.OutCubic } }

    GlassSurface {
        anchors.fill: parent
        variant: "clear"
        cornerRadius: 26
        shadowPreset: "window"
        backdropItem: root.backdropItem
        compositorGlass: ShellState.layerShellMode && root.backdropItem === null && root.visible
        compositorWindowTag: "overlay"
        compositorRegionId: "app-switcher"

        Flickable {
            anchors.fill: parent
            anchors.margins: 16
            contentWidth: Math.max(width, switcherRow.implicitWidth)
            contentHeight: height
            clip: true

            Row {
                id: switcherRow
                anchors.verticalCenter: parent.verticalCenter
                x: Math.max(0, Math.round((parent.width - width) * 0.5))
                spacing: 12

            Repeater {
                model: root.items
                delegate: Column {
                    width: 86
                    spacing: 6
                    readonly property bool selected: index === ShellState.appSwitcherIndex

                    Item {
                        width: 82; height: 82
                        anchors.horizontalCenter: parent.horizontalCenter

                        // SPEC §4.5: 10 pt highlight box
                        Rectangle {
                            anchors.fill: parent
                            radius: 14
                            visible: selected
                            color: Appearance.isDark ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(0, 0, 0, 0.12)
                            border.width: 2
                            border.color: Theme.systemBlue
                        }

                        // 72 pt full-color AppIcon tile
                        AppIcon {
                            anchors.centerIn: parent
                            width: 72; height: 72
                            appId: modelData.id || ""
                            iconName: modelData.icon || ""
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                ShellState.appSwitcherIndex = index;
                                ShellState.commitAppSwitcher();
                            }
                        }
                    }

                    Text {
                        visible: selected
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: modelData.name || modelData.id
                        color: Theme.labelColor
                        font: Typography.subheadlineBold
                        elide: Text.ElideRight
                        width: 86
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }
            }
        }
    }
}

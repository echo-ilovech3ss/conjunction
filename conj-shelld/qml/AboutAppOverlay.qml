import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as C

// macOS-style About <App> sheet triggered from the active Application Menu
OverlayPanel {
    id: root
    Keys.onEscapePressed: ShellState.aboutAppVisible = false

    sourceModel: ShellState.aboutAppInfo
    readonly property var info: displayedModel || ({})
    width: Math.min(340, parent ? parent.width - 32 : 340)
    height: 274

    GlassSurface {
        anchors.fill: parent
        variant: "clear"
        cornerRadius: 22
        shadowPreset: "window"
        backdropItem: root.backdropItem
        compositorGlass: ShellState.layerShellMode && root.backdropItem === null
        compositorWindowTag: "overlay"
        compositorRegionId: "about-app"

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                TrafficLights {
                    onCloseClicked: ShellState.aboutAppVisible = false
                    canMinimize: false
                    canZoom: false
                }
                Item { Layout.fillWidth: true }
            }

            AppIcon {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 64
                Layout.preferredHeight: 64
                appId: root.info.id || ""
                iconName: root.info.icon || ""
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.info.name || "Conjunction OS"
                color: Theme.labelColor
                font: Typography.title2Bold
                elide: Text.ElideRight
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: (root.info.version || "Conjunction OS 45") + (root.info.isWindows ? " • Windows Compatibility" : "")
                color: Theme.secondaryLabelColor
                font: Typography.callout
                elide: Text.ElideRight
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: (root.info.id || "")
                color: Theme.tertiaryLabelColor
                font: Typography.caption1
                elide: Text.ElideMiddle
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: "Conjunction OS · Created by Shreyas (@echo-ilovech3ss)"
                color: Theme.secondaryLabelColor
                font: Typography.caption1
                elide: Text.ElideRight
            }

            Item { Layout.fillHeight: true }

            C.Button {
                Layout.alignment: Qt.AlignHCenter
                text: "Done"
                isDefault: true
                sizeClass: "regular"
                onClicked: ShellState.aboutAppVisible = false
            }
        }
    }
}

import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as C

// SPEC §5.3 Bottom-Right Hot Corner (14): Floating Clear Glass Quick Note sheet
OverlayPanel {
    id: root
    transformOrigin: Appearance.isRTL ? Item.BottomLeft : Item.BottomRight
    Keys.onEscapePressed: ShellState.quickNoteVisible = false

    width: Math.min(340, parent ? parent.width - 32 : 340)
    height: Math.min(240, parent ? parent.height - 140 : 240)

    GlassSurface {
        anchors.fill: parent
        variant: "clear"
        cornerRadius: 22
        shadowPreset: "window"
        backdropItem: root.backdropItem
        compositorGlass: ShellState.layerShellMode && root.backdropItem === null
        compositorWindowTag: "overlay"
        compositorRegionId: "quick-note"

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                TrafficLights {
                    onCloseClicked: ShellState.quickNoteVisible = false
                    onMinimizeClicked: ShellState.quickNoteVisible = false
                    canZoom: false
                }
                Text {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: "Quick Note"
                    color: Theme.labelColor
                    font: Typography.headline
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                }
                Icon { name: "note"; size: 16; color: Theme.systemOrange }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.separatorColor
            }

            C.TextArea {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Binding on text {
                    value: ShellState.quickNoteText
                    when: root.open || !root.presented
                    restoreMode: Binding.RestoreNone
                }
                onTextChanged: {
                    if (root.open && ShellState.quickNoteText !== text) {
                        ShellState.quickNoteText = text;
                    }
                }
            }
        }
    }
}

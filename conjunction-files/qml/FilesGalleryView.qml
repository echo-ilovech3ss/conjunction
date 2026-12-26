import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as C

// SPEC §4.7 Gallery View (Cmd+4): large centered hero preview over bottom thumbnail strip
Item {
    id: root
    property int currentIndex: 0
    property var selectedItem: (FilesModel.count > 0 && currentIndex >= 0 && currentIndex < FilesModel.count)
        ? FilesModel.get(currentIndex) : null

    // Photos show themselves; everything else shows its icon.
    function picture(item) {
        if (item.bundleIcon) return "file://" + item.bundleIcon;
        if ((item.mimeType || "").indexOf("image/") === 0) return "file://" + encodeURI(item.path).replace(/#/g, "%23").replace(/\?/g, "%3F");
        return "image://icon/" + (item.iconName || "text-x-generic");
    }

    signal openRequested(var item)
    signal getInfoRequested(var item)
    signal quickLookRequested(var item)

    Rectangle {
        anchors.fill: parent
        color: "transparent"
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 14

        // Hero Preview Area
        Item {
            id: hero
            Layout.fillWidth: true
            Layout.fillHeight: true

            Rectangle {
                anchors.centerIn: parent
                width: Math.min(parent.width - 40, 420)
                height: Math.min(parent.height - 20, 320)
                color: "transparent"

                ColumnLayout {
                    anchors.centerIn: parent
                    width: parent.width - 36
                    spacing: 12

                    Image {
                        Layout.alignment: Qt.AlignHCenter
                        // Gives way in a short window so the name below stays visible.
                        Layout.preferredHeight: Math.max(48, Math.min(192, hero.height - heroName.implicitHeight - heroKind.implicitHeight - 24))
                        Layout.preferredWidth: Layout.preferredHeight
                        sourceSize: Qt.size(384, 384)
                        source: !root.selectedItem ? "" : root.picture(root.selectedItem)
                        fillMode: Image.PreserveAspectFit
                    }

                    Text {
                        id: heroName
                        Layout.alignment: Qt.AlignHCenter
                        Layout.fillWidth: true
                        text: root.selectedItem ? (root.selectedItem.isAppBundle ? root.selectedItem.name.replace(/\.app$/i, "") : root.selectedItem.name) : ""
                        color: Theme.labelColor
                        font: Typography.title2Bold
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                    }

                    Text {
                        id: heroKind
                        Layout.alignment: Qt.AlignHCenter
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        text: root.selectedItem
                            ? root.selectedItem.kind + (root.selectedItem.isDir ? "" : " · " + (root.selectedItem.sizeFormatted || ""))
                            : ""
                        color: Theme.secondaryLabelColor
                        font: Typography.callout
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    onDoubleClicked: if (root.selectedItem) root.openRequested(root.selectedItem)
                }
            }
        }

        // Bottom Thumbnail Strip (64 pt)
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 74
            radius: 12
            color: Theme.controlFill

            ListView {
                id: strip
                anchors.fill: parent
                anchors.margins: 8
                orientation: ListView.Horizontal
                spacing: 8
                clip: true
                model: FilesModel
                currentIndex: root.currentIndex

                delegate: Item {
                    width: 58; height: 58
                    readonly property bool active: index === root.currentIndex
                    Rectangle {
                        anchors.fill: parent; radius: 10
                        color: active ? (Theme.isDark ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(0, 0, 0, 0.14)) : "transparent"
                    }
                    Image {
                        anchors.centerIn: parent
                        width: 40; height: 40
                        sourceSize: Qt.size(80, 80)
                        source: root.picture(model)
                        fillMode: Image.PreserveAspectFit
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: root.currentIndex = index
                        onDoubleClicked: root.openRequested(FilesModel.get(index))
                    }
                }
            }
        }
    }
}

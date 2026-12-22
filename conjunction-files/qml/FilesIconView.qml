import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import Conjunction.Design 1.0
import Conjunction.Controls 1.0

Item {
    id: root

    property int selectedIndex: -1
    property var selectedItem: (selectedIndex >= 0 && selectedIndex < FilesModel.count) ? FilesModel.get(selectedIndex) : null

    signal openRequested(var item)
    signal getInfoRequested(var item)
    signal quickLookRequested(var item)
    signal showPackageContentsRequested(var item)

    GridView {
        id: grid
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        topMargin: 12
        bottomMargin: 12
        // Columns share the width evenly, so there is never a wide gap on one side.
        cellWidth: Math.floor(width / Math.max(1, Math.floor(width / 122)))
        cellHeight: 126
        model: FilesModel
        clip: true
        focus: true

        // Clicking empty space clears the selection; right-clicking it offers a new folder.
        MouseArea {
            anchors.fill: parent
            z: -1
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: (mouse) => {
                root.selectedIndex = -1;
                grid.forceActiveFocus();
                if (mouse.button === Qt.RightButton) emptyMenu.popup();
            }
        }
        QQC2.Menu {
            id: emptyMenu
            QQC2.MenuItem {
                text: "New Folder"
                onTriggered: FileOps.createFolder(FilesModel.currentPath, "untitled folder")
            }
            QQC2.MenuItem {
                text: FilesModel.showHidden ? "Hide Hidden Files" : "Show Hidden Files"
                onTriggered: FilesModel.showHidden = !FilesModel.showHidden
            }
        }

        delegate: Item {
            id: delegateRoot
            width: grid.cellWidth
            height: grid.cellHeight

            readonly property bool isSelected: root.selectedIndex === index
            readonly property bool isHovered: mouseArea.containsMouse

            Rectangle {
                id: tile
                anchors.horizontalCenter: parent.horizontalCenter
                y: 4
                width: 84
                height: 80
                radius: 12
                color: delegateRoot.isSelected
                       ? (Theme.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.09))
                       : (delegateRoot.isHovered ? Theme.controlFill : "transparent")

                Image {
                    anchors.centerIn: parent
                    width: 68
                    height: 68
                    // Rendered for the screen's real pixels, so icons stay sharp when scaled.
                    sourceSize: Qt.size(68 * Screen.devicePixelRatio, 68 * Screen.devicePixelRatio)
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    mipmap: true
                    asynchronous: isPhoto
                    // Photos show themselves; if one can't be read it falls back to its icon.
                    readonly property bool isPhoto: (model.mimeType || "").indexOf("image/") === 0
                    property bool unreadable: false
                    onStatusChanged: if (status === Image.Error && isPhoto) unreadable = true
                    source: {
                        if (model.bundleIcon) return "file://" + model.bundleIcon;
                        if (isPhoto && !unreadable) return "file://" + encodeURI(model.path).replace(/#/g, "%23").replace(/\?/g, "%3F");
                        return "image://icon/" + model.iconName;
                    }
                }
            }

            Rectangle {
                anchors.centerIn: nameLabel
                width: Math.min(nameLabel.width, nameLabel.contentWidth) + 12
                height: nameLabel.contentHeight + 4
                radius: 6
                visible: delegateRoot.isSelected
                color: Theme.accent
            }

            Text {
                id: nameLabel
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: tile.bottom
                anchors.topMargin: 2
                width: parent.width - 16
                // Apps are shown by name; ".app" means nothing to the person using them.
                text: model.isAppBundle ? model.name.replace(/\.app$/i, "") : model.name
                font: Typography.callout
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                maximumLineCount: 2
                elide: Text.ElideRight
                color: delegateRoot.isSelected ? "#FFFFFF" : Theme.labelColor
            }

            MouseArea {
                id: mouseArea
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton

                onClicked: (mouse) => {
                    root.selectedIndex = index;
                    grid.forceActiveFocus();
                    if (mouse.button === Qt.RightButton) {
                        contextMenu.popup();
                    }
                }

                onDoubleClicked: (mouse) => {
                    if (mouse.button === Qt.LeftButton) {
                        var it = FilesModel.get(index);
                        root.openRequested(it);
                    }
                }
            }

            QQC2.Menu {
                id: contextMenu

                QQC2.MenuItem {
                    text: "Open"
                    onTriggered: {
                        var it = FilesModel.get(index);
                        root.openRequested(it);
                    }
                }

                QQC2.MenuItem {
                    text: "Open in Terminal"
                    onTriggered: FileOps.openInTerminal(model.path)
                }

                QQC2.MenuItem {
                    text: "Show Package Contents"
                    visible: model.canShowPackageContents
                    onTriggered: {
                        var it = FilesModel.get(index);
                        root.showPackageContentsRequested(it);
                    }
                }

                QQC2.MenuSeparator {}

                QQC2.MenuItem {
                    text: "Quick Look"
                    onTriggered: {
                        var it = FilesModel.get(index);
                        root.quickLookRequested(it);
                    }
                }

                QQC2.MenuItem {
                    text: "Get Info"
                    onTriggered: {
                        var it = FilesModel.get(index);
                        root.getInfoRequested(it);
                    }
                }

                QQC2.MenuItem {
                    text: "Duplicate"
                    onTriggered: FileOps.duplicateItem(model.path)
                }

                QQC2.MenuSeparator {}

                QQC2.MenuItem {
                    text: "Move to Trash"
                    onTriggered: FileOps.moveToTrash([model.path])
                }
            }
        }
    }
}

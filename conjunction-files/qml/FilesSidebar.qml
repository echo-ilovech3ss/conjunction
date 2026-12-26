import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import Conjunction.Design
import Conjunction.Controls as C

// SPEC §4.7 Left Navigation Glass Sidebar (216 pt width, 10 pt selection pills, eject controls)
Item {
    id: root
    width: 216
    property Item backdropItem: null
    signal locationSelected(string path)
    signal ejectRequested(string mountPoint)

    Rectangle {
        anchors.fill: parent
        color: Theme.sidebarColor
    }

    // Symbols follow the accent colour, so places are easy to tell from text.
    readonly property var symbols: ({
        "user-home": "home", "user-desktop": "desktop", "folder-documents": "file",
        "folder-download": "download", "applications-other": "apps", "folder-pictures": "image",
        "folder-music": "music", "folder-videos": "video", "drive-harddisk": "computer",
        "media-removable": "drive", "drive-windows": "drive", "user-trash": "trash"
    })

    HeaderDragArea {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 52
    }
    C.WindowButtons { x: 19; y: 19 }

    ListView {
        id: sidebarList
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        model: SidebarModel
        spacing: 1
        clip: true

        section.property: "section"
        section.criteria: ViewSection.FullString
        section.delegate: Item {
            width: sidebarList.width
            required property string section
            height: 30

            Text {
                text: parent.section
                font: Typography.subheadlineBold
                color: Theme.tertiaryLabelColor
                anchors.left: parent.left
                anchors.leftMargin: 10
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 5
            }
        }

        delegate: Item {
            id: rowItem
            width: sidebarList.width
            height: 30

            property bool isCurrent: (FilesModel.currentPath === model.path)
            property bool isHovered: mouseArea.containsMouse

            Rectangle {
                anchors.fill: parent
                radius: 8
                color: rowItem.isCurrent
                    ? (Theme.isDark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 0, 0, 0.09))
                    : (rowItem.isHovered || dropArea.containsDrag ? Theme.controlFillHover : "transparent")
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 9
                anchors.rightMargin: 8
                spacing: 9

                Icon {
                    name: root.symbols[model.iconName] || "folder"
                    size: 18
                    fill: rowItem.isCurrent ? 1 : 0
                    color: Theme.accent
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                }

                Text {
                    Layout.fillWidth: true
                    text: model.name
                    textFormat: Text.PlainText
                    font: rowItem.isCurrent ? Typography.bodyMedium : Typography.body
                    color: Theme.labelColor
                    elide: Text.ElideRight
                }

                // Nothing here can change this Windows drive.
                Rectangle {
                    visible: !!model.isReadOnly
                    Layout.preferredWidth: badgeText.implicitWidth + 12
                    Layout.preferredHeight: 17
                    radius: height / 2
                    color: Theme.controlFillHover
                    Text {
                        id: badgeText
                        anchors.centerIn: parent
                        text: "Read-Only"
                        font: Typography.caption2
                        color: Theme.secondaryLabelColor
                    }
                }

                // Inline Eject button for mounted .cdmg / removable volumes (SPEC §5.2)
                Item {
                    visible: !!model.isMount
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 20
                    Rectangle {
                        anchors.fill: parent; radius: 6
                        color: ejectMouse.containsMouse ? Qt.rgba(1,1,1,0.22) : "transparent"
                    }
                    Icon {
                        anchors.centerIn: parent
                        name: "eject"
                        preferPhosphor: true
                        size: 13
                        color: Theme.secondaryLabelColor
                    }
                    MouseArea {
                        id: ejectMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            root.ejectRequested(model.path);
                        }
                    }
                }
            }

            // Drag .app onto Applications to install into /Applications or ~/Applications
            DropArea {
                id: dropArea
                anchors.fill: parent
                enabled: model.path.endsWith("/Applications")
                onDropped: (drop) => {
                    if (drop.hasUrls && drop.urls.length > 0) {
                        var p = drop.urls[0].toString().replace("file://", "");
                        if (p.endsWith(".app")) {
                            FileOps.installAppBundle(p, model.path);
                        }
                    }
                }
            }

            MouseArea {
                id: mouseArea
                anchors.fill: parent
                anchors.rightMargin: model.isMount ? 24 : 0
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                Accessible.role: Accessible.ListItem
                Accessible.name: model.name + (model.isReadOnly ? ", read-only Windows drive" : "")
                onClicked: (mouse) => {
                    if (mouse.button === Qt.MiddleButton) {
                        TabsModel.openTab(model.path);
                        return;
                    }
                    FilesModel.setPath(model.path);
                    root.locationSelected(model.path);
                }
            }

            C.ToolTip {
                visible: rowItem.isHovered && model.section === "Windows Drives"
                text: model.path + (model.isReadOnly ? "\nMounted read-only, so nothing on it can change."
                                                     : "\nFiles never changes Windows drives.")
                delay: 700
            }
        }
    }
}

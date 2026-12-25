import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import Conjunction.Design 1.0
import Conjunction.Controls 1.0
import Conjunction.Files 1.0

Item {
    id: root

    signal openRequested(var item)
    signal getInfoRequested(var item)
    signal quickLookRequested(var item)
    signal renameRequested(var paths)

    QQC2.ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        QQC2.ScrollBar.vertical.policy: QQC2.ScrollBar.AlwaysOff
        QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AsNeeded

        Row {
            id: columnsRow
            height: scroll.height
            spacing: 0

            // Column instances for each directory level
            Repeater {
                model: ColumnModel.columnPaths

                delegate: Rectangle {
                    id: colRect
                    width: 220
                    height: columnsRow.height
                    color: "transparent"

                    Rectangle {
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: 1
                        color: Theme.separatorColor
                    }

                    FilesModel {
                        id: colModel
                        currentPath: modelData
                    }

                    ListView {
                        id: colListView
                        anchors.fill: parent
                        anchors.margins: 6
                        model: colModel
                        currentIndex: -1
                        clip: true

                        delegate: Rectangle {
                            id: colItemDelegate
                            width: colListView.width
                            height: 30
                            radius: 7

                            property bool isSelected: (colListView.currentIndex === index)
                            property bool isHovered: mouseArea.containsMouse

                            color: isSelected
                                   ? Theme.accent
                                   : (isHovered ? Theme.controlFill : "transparent")

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 6
                                anchors.rightMargin: 6
                                spacing: 6

                                Image {
                                    Layout.preferredWidth: 20
                                    Layout.preferredHeight: 20
                                    sourceSize: Qt.size(40, 40)
                                    clip: true
                                    fillMode: Image.PreserveAspectFit
                                    source: (model.bundleIcon && model.bundleIcon !== "")
                                            ? ("file://" + model.bundleIcon)
                                            : ("image://icon/" + model.iconName)
                                }

                                Text {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: model.isAppBundle ? model.name.replace(/\.app$/i, "") : model.name
                                    font: Typography.body
                                    elide: Text.ElideRight
                                    color: colItemDelegate.isSelected ? "#FFFFFF" : Theme.labelColor
                                }

                                Text {
                                    visible: model.isDir && !model.isAppBundle
                                    text: "›"
                                    font.pixelSize: 14
                                    color: colItemDelegate.isSelected ? "#FFFFFF" : (isDarkTheme ? "#8E8E93" : "#C7C7CC")
                                }
                            }

                            MouseArea {
                                id: mouseArea
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton

                                onClicked: (mouse) => {
                                    colListView.currentIndex = index;
                                    ColumnModel.selectItem(colRect.index, model.path, model.isDir, model.isAppBundle);
                                    if (mouse.button === Qt.RightButton) {
                                        columnContextMenu.popup();
                                    }
                                }

                                onDoubleClicked: {
                                    var it = colModel.get(index);
                                    root.openRequested(it);
                                }
                            }

                            QQC2.Menu {
                                id: columnContextMenu

                                QQC2.MenuItem {
                                    text: "Open"
                                    onTriggered: {
                                        var it = colModel.get(index);
                                        root.openRequested(it);
                                    }
                                }

                                QQC2.MenuItem {
                                    text: "Open in New Tab"
                                    visible: model.isDir && !model.isAppBundle
                                    height: visible ? implicitHeight : 0
                                    onTriggered: TabsModel.openTab(model.path)
                                }

                                QQC2.MenuItem {
                                    text: "Rename…"
                                    onTriggered: root.renameRequested([model.path])
                                }

                                QQC2.MenuItem {
                                    text: "Open in Terminal"
                                    onTriggered: FileOps.openInTerminal(model.path)
                                }

                                QQC2.MenuItem {
                                    text: "Quick Look"
                                    onTriggered: {
                                        var it = colModel.get(index);
                                        root.quickLookRequested(it);
                                    }
                                }

                                QQC2.MenuItem {
                                    text: "Get Info"
                                    onTriggered: {
                                        var it = colModel.get(index);
                                        root.getInfoRequested(it);
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Preview Column when a file is selected
            Rectangle {
                visible: ColumnModel.hasPreview
                width: 260
                height: columnsRow.height
                color: "transparent"

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    // Large Thumbnail
                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 128
                        Layout.preferredHeight: 128
                        radius: 8
                        color: "transparent"

                        Image {
                            anchors.fill: parent
                            anchors.margins: 12
                            fillMode: Image.PreserveAspectFit
                            source: {
                                var p = ColumnModel.previewData;
                                if (p.bundleIcon && p.bundleIcon !== "") return "file://" + p.bundleIcon;
                                if (p.mimeType && p.mimeType.indexOf("image/") === 0) return "file://" + ColumnModel.previewPath;
                                return "image://icon/" + (p.iconName || "text-x-generic");
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: (ColumnModel.previewData.name || "").replace(/\.app$/i, "")
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                        color: isDarkTheme ? "#FFFFFF" : "#1D1D1F"
                    }

                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        horizontalAlignment: Text.AlignHCenter
                        text: ColumnModel.previewData.sizeFormatted ? (ColumnModel.previewData.sizeFormatted + " · " + (ColumnModel.previewData.kind || "")) : ""
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        color: isDarkTheme ? "#8E8E93" : "#86868B"
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 1
                        color: Theme.separatorColor
                    }

                    // Metadata details
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "Changed"; font.pixelSize: 11; color: isDarkTheme ? "#8E8E93" : "#86868B"; Layout.preferredWidth: 60 }
                            Text { Layout.fillWidth: true; Layout.minimumWidth: 0; elide: Text.ElideRight; text: ColumnModel.previewData.modifiedFormatted || "--"; font.pixelSize: 11; color: isDarkTheme ? "#DDD" : "#333" }
                        }
                    }

                    Item { Layout.fillHeight: true }

                    Button {
                        Layout.fillWidth: true
                        text: "Quick Look"
                        iconName: "search"
                        onClicked: {
                            var it = ColumnModel.previewData;
                            root.quickLookRequested(it);
                        }
                    }

                    Button {
                        Layout.fillWidth: true
                        text: "Open"
                        onClicked: FileOps.openItem(ColumnModel.previewPath)
                    }
                }
            }
        }
    }
}

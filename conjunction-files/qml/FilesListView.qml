import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import Conjunction.Design 1.0
import Conjunction.Controls 1.0

Item {
    id: root

    readonly property var selectedItem: FilesModel.selectedCount > 0 ? FilesModel.currentItem : null

    signal openRequested(var item)
    signal getInfoRequested(var item)
    signal quickLookRequested(var item)
    signal showPackageContentsRequested(var item)
    signal renameRequested()
    signal trashRequested()
    signal duplicateRequested()

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Table Header
        Rectangle {
            id: headerBar
            Layout.fillWidth: true
            Layout.preferredHeight: 28
            height: 28
            color: "transparent"

            Rectangle {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: Theme.separatorColor
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                spacing: 8

                // Name Column
                Rectangle {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 100
                    Layout.preferredWidth: 320
                    height: parent.height
                    color: "transparent"

                    RowLayout {
                        anchors.fill: parent
                        Text {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideRight
                            text: "Name"
                            font: Typography.subheadline
                            color: Theme.secondaryLabelColor
                        }
                        Text {
                            visible: FilesModel.sortRole === "name"
                            text: FilesModel.sortOrder === Qt.AscendingOrder ? "▲" : "▼"
                            font.pixelSize: 8
                            color: Theme.accent
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            var order = (FilesModel.sortRole === "name" && FilesModel.sortOrder === Qt.AscendingOrder)
                                        ? Qt.DescendingOrder : Qt.AscendingOrder;
                            FilesModel.setSort("name", order);
                        }
                    }
                }

                // Date Modified Column
                Rectangle {
                    Layout.preferredWidth: Math.min(150, Math.round(headerBar.width * 0.22))
                    Layout.minimumWidth: 60
                    height: parent.height
                    color: "transparent"

                    RowLayout {
                        anchors.fill: parent
                        Text {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideRight
                            text: "Date Modified"
                            font: Typography.subheadline
                            color: Theme.secondaryLabelColor
                        }
                        Text {
                            visible: FilesModel.sortRole === "date"
                            text: FilesModel.sortOrder === Qt.AscendingOrder ? "▲" : "▼"
                            font.pixelSize: 8
                            color: Theme.accent
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            var order = (FilesModel.sortRole === "date" && FilesModel.sortOrder === Qt.AscendingOrder)
                                        ? Qt.DescendingOrder : Qt.AscendingOrder;
                            FilesModel.setSort("date", order);
                        }
                    }
                }

                // Size Column
                Rectangle {
                    Layout.preferredWidth: Math.min(90, Math.round(headerBar.width * 0.14))
                    Layout.minimumWidth: 48
                    height: parent.height
                    color: "transparent"

                    RowLayout {
                        anchors.fill: parent
                        Text {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideRight
                            text: "Size"
                            font: Typography.subheadline
                            color: Theme.secondaryLabelColor
                        }
                        Text {
                            visible: FilesModel.sortRole === "size"
                            text: FilesModel.sortOrder === Qt.AscendingOrder ? "▲" : "▼"
                            font.pixelSize: 8
                            color: Theme.accent
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            var order = (FilesModel.sortRole === "size" && FilesModel.sortOrder === Qt.AscendingOrder)
                                        ? Qt.DescendingOrder : Qt.AscendingOrder;
                            FilesModel.setSort("size", order);
                        }
                    }
                }

                // Kind Column
                Rectangle {
                    Layout.preferredWidth: Math.min(140, Math.round(headerBar.width * 0.20))
                    Layout.minimumWidth: 54
                    height: parent.height
                    color: "transparent"

                    RowLayout {
                        anchors.fill: parent
                        Text {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideRight
                            text: "Kind"
                            font: Typography.subheadline
                            color: Theme.secondaryLabelColor
                        }
                        Text {
                            visible: FilesModel.sortRole === "kind"
                            text: FilesModel.sortOrder === Qt.AscendingOrder ? "▲" : "▼"
                            font.pixelSize: 8
                            color: Theme.accent
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            var order = (FilesModel.sortRole === "kind" && FilesModel.sortOrder === Qt.AscendingOrder)
                                        ? Qt.DescendingOrder : Qt.AscendingOrder;
                            FilesModel.setSort("kind", order);
                        }
                    }
                }
            }
        }

        // Table Rows
        ListView {
            id: listView
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: FilesModel
            clip: true
            focus: true
            topMargin: 4

            // Clicking below the last row clears the selection.
            MouseArea {
                parent: listView
                anchors.fill: parent
                z: -1
                onClicked: {
                    FilesModel.clearSelection();
                    listView.forceActiveFocus();
                }
            }

            delegate: Rectangle {
                id: rowDelegate
                x: 10
                width: listView.width - 20
                height: 32

                property bool isSelected: model.selected
                property bool isHovered: rowMouse.containsMouse

                color: isSelected
                       ? Theme.accent
                       : (isHovered ? Theme.controlFill : "transparent")
                radius: 7

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 8

                    // Name + Icon
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 100
                        Layout.preferredWidth: 320
                        spacing: 8

                        Image {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            sourceSize: Qt.size(44, 44)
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
                            textFormat: Text.PlainText
                            font: Typography.body
                            elide: Text.ElideRight
                            color: rowDelegate.isSelected ? "#FFFFFF" : Theme.labelColor
                        }
                    }

                    // Date Modified
                    Text {
                        Layout.preferredWidth: Math.min(150, Math.round((rowDelegate.width + 20) * 0.22))
                        Layout.minimumWidth: 60
                        text: model.modifiedFormatted
                        font: Typography.callout
                        elide: Text.ElideRight
                        color: rowDelegate.isSelected ? "#FFFFFF" : Theme.secondaryLabelColor
                    }

                    // Size
                    Text {
                        Layout.preferredWidth: Math.min(90, Math.round((rowDelegate.width + 20) * 0.14))
                        Layout.minimumWidth: 48
                        text: model.sizeFormatted
                        font: Typography.callout
                        elide: Text.ElideRight
                        color: rowDelegate.isSelected ? "#FFFFFF" : Theme.secondaryLabelColor
                    }

                    // Kind
                    Text {
                        Layout.preferredWidth: Math.min(140, Math.round((rowDelegate.width + 20) * 0.20))
                        Layout.minimumWidth: 54
                        text: model.isAppBundle ? "App" : (model.isDir ? "Folder" : model.kind)
                        font: Typography.callout
                        elide: Text.ElideRight
                        color: rowDelegate.isSelected ? "#FFFFFF" : Theme.secondaryLabelColor
                    }
                }

                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton

                    onClicked: (mouse) => {
                        if (mouse.button === Qt.MiddleButton) {
                            if (model.isDir && !model.isAppBundle) TabsModel.openTab(model.path, false);
                            return;
                        }
                        // Right-clicking something already selected keeps the rest selected too.
                        if (mouse.button === Qt.LeftButton || !model.selected) FilesModel.click(index, mouse.modifiers);
                        listView.forceActiveFocus();
                        if (mouse.button === Qt.RightButton) {
                            listContextMenu.popup();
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
                    id: listContextMenu

                    QQC2.MenuItem {
                        text: "Open"
                        onTriggered: {
                            var it = FilesModel.get(index);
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
                        text: FilesModel.selectedCount > 1 ? "Rename " + FilesModel.selectedCount + " Items…" : "Rename…"
                        onTriggered: root.renameRequested()
                    }

                    QQC2.MenuItem {
                        text: "Duplicate"
                        onTriggered: root.duplicateRequested()
                    }

                    QQC2.MenuSeparator {}

                    QQC2.MenuItem {
                        text: "Move to Trash"
                        onTriggered: root.trashRequested()
                    }
                }
            }
        }
    }
}

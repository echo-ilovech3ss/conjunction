import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls

// One header row: where you are, how it is shown, and search.
Item {
    id: root
    implicitHeight: 52
    property int currentViewIndex: 0 // 0: Icons, 1: List, 2: Columns, 3: Gallery
    property bool inspectorOpen: false
    // Drives from conj-ldm-mount need an administrator to put away, so there is no Eject for them.
    property bool canEject: FilesModel.currentPath.indexOf("/mnt/conj-") === 0
        || (FilesModel.currentPath.indexOf("/run/media") === 0 && FilesModel.currentPath.indexOf("/run/media/conjunction-ldm") !== 0)

    signal viewModeChanged(int mode)
    signal newFolderRequested()
    signal renameRequested()
    signal ejectRequested()
    signal toggleInspectorRequested()

    // Keeps the switcher right when the view changes from the keyboard.
    onCurrentViewIndexChanged: if (viewSwitcher.currentIndex !== currentViewIndex) viewSwitcher.selectIndex(currentViewIndex)

    HeaderDragArea { anchors.fill: parent }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 14
        spacing: 8

        RowLayout {
            spacing: 0
            ToolButton {
                iconName: "chevron-left"
                sizeClass: "compact"
                pillGlass: false
                tooltipText: "Back"
                enabled: FilesModel.canGoBack
                onClicked: FilesModel.goBack()
            }
            ToolButton {
                iconName: "chevron-right"
                sizeClass: "compact"
                pillGlass: false
                tooltipText: "Forward"
                enabled: FilesModel.canGoForward
                onClicked: FilesModel.goForward()
            }
        }

        Text {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: {
                var c = FilesModel.pathComponents;
                return (c && c.length > 0) ? c[c.length - 1].name : "Files";
            }
            textFormat: Text.PlainText
            color: Theme.labelColor
            font: Typography.title3SemiBold
            elide: Text.ElideRight
        }

        SegmentedControl {
            id: viewSwitcher
            inToolbar: true
            Layout.preferredWidth: 152
            currentIndex: 0
            Component.onCompleted: selectIndex(root.currentViewIndex)
            onSegmentSelected: (index) => { if (root.currentViewIndex !== index) root.viewModeChanged(index); }
            Segment { iconName: "grid"; tooltipText: "Icons" }
            Segment { iconName: "list"; tooltipText: "List" }
            Segment { iconName: "column"; tooltipText: "Columns" }
            Segment { iconName: "gallery"; tooltipText: "Gallery" }
        }

        ToolButton {
            visible: root.canEject
            iconName: "eject"
            sizeClass: "compact"
            pillGlass: false
            tooltipText: "Eject"
            onClicked: root.ejectRequested()
        }

        // With several items selected, renaming them takes the place of making a folder.
        ToolButton {
            visible: FilesModel.selectedCount > 1 && root.currentViewIndex < 2
            iconName: "edit"
            sizeClass: "compact"
            pillGlass: false
            tooltipText: "Rename " + FilesModel.selectedCount + " Items"
            onClicked: root.renameRequested()
        }

        ToolButton {
            visible: !(FilesModel.selectedCount > 1 && root.currentViewIndex < 2)
            enabled: !FileOps.isOnWindowsDrive(FilesModel.currentPath)
            iconName: "folder-add"
            sizeClass: "compact"
            pillGlass: false
            tooltipText: "New Folder"
            onClicked: root.newFolderRequested()
        }

        ToolButton {
            iconName: "panel-right"
            sizeClass: "compact"
            pillGlass: false
            checked: root.inspectorOpen
            tooltipText: root.inspectorOpen ? "Hide Details" : "Show Details"
            onClicked: root.toggleInspectorRequested()
        }

        SearchField {
            placeholderText: "Search"
            Layout.preferredWidth: Math.min(190, Math.round(root.width * 0.26))
            Layout.minimumWidth: 100
            Layout.preferredHeight: 28
            id: searchField
            onTextChanged: FilesModel.searchFilter = text
            Connections {
                target: FilesModel
                function onSearchFilterChanged() {
                    if (searchField.text !== FilesModel.searchFilter) searchField.text = FilesModel.searchFilter;
                }
            }
        }
    }
}

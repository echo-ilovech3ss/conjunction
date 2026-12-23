import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import Conjunction.Design 1.0
import Conjunction.Controls 1.0

// One window, two panes: a full-height sidebar with the window buttons, and the folder with a
// single header row above it and one quiet line below. The window has no separate title bar
// (see integratedHeader() in kwin/decoration).
Window {
    id: window
    width: (typeof initialWidth !== "undefined" && initialWidth > 0) ? initialWidth : 1000
    height: (typeof initialHeight !== "undefined" && initialHeight > 0) ? initialHeight : 640
    minimumWidth: 720
    minimumHeight: 450
    visible: true
    LayoutMirroring.enabled: Appearance.isRTL
    LayoutMirroring.childrenInherit: true
    title: {
        var comp = FilesModel.pathComponents;
        if (comp && comp.length > 0) {
            return comp[comp.length - 1].name;
        }
        return "Files";
    }
    color: Theme.windowBackgroundColor

    property int viewMode: {
        if (initialViewMode === "list") return 1;
        if (initialViewMode === "column") return 2;
        if (initialViewMode === "gallery") return 3;
        return 0;
    }
    property bool showPathBar: true
    property bool showInspector: viewMode === 3

    function syncAppearance() {
        Appearance.setMode(FilesTheme.isDark ? "dark" : "light");
        Appearance.setAccent(FilesTheme.accent);
    }

    Connections {
        target: FilesTheme
        function onThemeChanged() { window.syncAppearance(); }
    }

    Component.onCompleted: {
        window.syncAppearance();
        if (typeof initialRtl !== "undefined" && initialRtl) Appearance.setLayoutDirection(Qt.RightToLeft);
        if (typeof initialFontScale !== "undefined" && initialFontScale > 0) Appearance.setFontScale(initialFontScale);
        if (typeof initialStressMode !== "undefined" && initialStressMode) Appearance.setStressMode(true);
        if (cliQuickLookTarget && cliQuickLookTarget !== "") {
            quickLookOverlay.show(cliQuickLookTarget);
        } else if (cliGetInfoTarget && cliGetInfoTarget !== "") {
            getInfoDialog.show(cliGetInfoTarget);
        }
    }

    function setViewModeByName(name) {
        if (name === "icon") viewMode = 0;
        else if (name === "list") viewMode = 1;
        else if (name === "column") viewMode = 2;
        else if (name === "gallery") viewMode = 3;
    }

    function getActiveSelectedItem() {
        if (viewMode === 0) return iconView.selectedItem;
        if (viewMode === 1) return listView.selectedItem;
        if (viewMode === 2) return ColumnModel.hasPreview ? ColumnModel.previewData : null;
        if (viewMode === 3) return galleryView.selectedItem;
        return null;
    }

    function triggerQuickLook(item) {
        var it = item || getActiveSelectedItem();
        if (it && it.path) {
            quickLookOverlay.show(it.path);
        }
    }

    function triggerGetInfo(item) {
        var it = item || getActiveSelectedItem();
        if (it && it.path) {
            getInfoDialog.show(it.path);
        }
    }

    function openItem(item) {
        if (!item) return;
        if (item.isDir && !item.isAppBundle) {
            FilesModel.setPath(item.path);
            ColumnModel.resetToPath(item.path);
        } else {
            FileOps.openItem(item.path);
        }
    }

    function showPackageContents(item) {
        if (!item) return;
        var contentsPath = FileOps.openPackageContents(item.path);
        if (contentsPath && contentsPath !== "") {
            FilesModel.setPath(contentsPath);
            ColumnModel.resetToPath(contentsPath);
        }
    }

    function ejectCurrentOrSelected(mountPoint) {
        var tgt = mountPoint || FilesModel.currentPath;
        if (tgt && (tgt.indexOf("/mnt/conj-") === 0 || tgt.indexOf("/run/media") === 0 || tgt.indexOf("/media") === 0)) {
            if (FileOps.ejectVolume(tgt)) {
                SidebarModel.refresh();
                FilesModel.setPath("/");
            }
        }
    }

    Item {
        anchors.fill: parent
        focus: true

        Keys.onSpacePressed: (event) => {
            if (quickLookOverlay.visible) quickLookOverlay.hide();
            else window.triggerQuickLook();
            event.accepted = true;
        }

        Shortcut { sequences: ["Ctrl+1", "Cmd+1"]; onActivated: window.viewMode = 0 }
        Shortcut { sequences: ["Ctrl+2", "Cmd+2"]; onActivated: window.viewMode = 1 }
        Shortcut { sequences: ["Ctrl+3", "Cmd+3"]; onActivated: window.viewMode = 2 }
        Shortcut { sequences: ["Ctrl+4", "Cmd+4"]; onActivated: window.viewMode = 3 }
        Shortcut { sequences: ["Ctrl+I", "Cmd+I"]; onActivated: window.triggerGetInfo() }
        Shortcut { sequences: ["Ctrl+N", "Cmd+N"]; onActivated: FileOps.createFolder(FilesModel.currentPath, "untitled folder") }
        Shortcut { sequences: ["Ctrl+E", "Cmd+E"]; onActivated: window.ejectCurrentOrSelected("") }
        Shortcut { sequences: ["Ctrl+Alt+P", "Cmd+Alt+P"]; onActivated: window.showPathBar = !window.showPathBar }
        Shortcut { sequences: ["Ctrl+W"]; onActivated: window.close() }
        Shortcut { sequences: ["Ctrl+H"]; onActivated: FilesModel.showHidden = !FilesModel.showHidden }
        Shortcut { sequences: ["Alt+Left", "Ctrl+[", "Cmd+["]; onActivated: FilesModel.goBack() }
        Shortcut { sequences: ["Alt+Right", "Ctrl+]", "Cmd+]"]; onActivated: FilesModel.goForward() }
        Shortcut { sequences: ["Ctrl+Up", "Cmd+Up"]; onActivated: FilesModel.cdUp() }
        Shortcut {
            sequences: ["Ctrl+BackSpace", "Ctrl+Delete", "Cmd+Delete"]
            onActivated: {
                var it = window.getActiveSelectedItem();
                if (it && it.path) FileOps.moveToTrash([it.path]);
            }
        }
    }

    QQC2.SplitView {
        anchors.fill: parent
        orientation: Qt.Horizontal

        handle: Rectangle {
            id: splitHandle
            implicitWidth: 1
            color: Theme.isDark ? Qt.rgba(0, 0, 0, 0.45) : Qt.rgba(0, 0, 0, 0.10)
            containmentMask: Item {
                x: -4
                width: 9
                height: splitHandle.height
            }
        }

        FilesSidebar {
            id: sidebar
            QQC2.SplitView.preferredWidth: 212
            QQC2.SplitView.minimumWidth: 170
            QQC2.SplitView.maximumWidth: 300
            onLocationSelected: (path) => ColumnModel.resetToPath(path)
            onEjectRequested: (mp) => window.ejectCurrentOrSelected(mp)
        }

        Rectangle {
            QQC2.SplitView.fillWidth: true
            color: Theme.textBackgroundColor

            FilesToolbar {
                id: toolbar
                anchors { left: parent.left; right: parent.right; top: parent.top }
                height: implicitHeight
                currentViewIndex: window.viewMode
                inspectorOpen: window.showInspector
                onViewModeChanged: (mode) => window.viewMode = mode
                onNewFolderRequested: FileOps.createFolder(FilesModel.currentPath, "untitled folder")
                onEjectRequested: window.ejectCurrentOrSelected("")
                onToggleInspectorRequested: window.showInspector = !window.showInspector
            }

            Rectangle {
                anchors { left: parent.left; right: parent.right; bottom: toolbar.bottom }
                height: 1
                color: Theme.separatorColor
            }

            Item {
                id: content
                anchors { left: parent.left; right: inspector.left; top: toolbar.bottom; bottom: pathBar.top }
                clip: true

                FilesIconView {
                    id: iconView
                    visible: window.viewMode === 0
                    anchors.fill: parent
                    onOpenRequested: (it) => window.openItem(it)
                    onGetInfoRequested: (it) => window.triggerGetInfo(it)
                    onQuickLookRequested: (it) => window.triggerQuickLook(it)
                    onShowPackageContentsRequested: (it) => window.showPackageContents(it)
                }

                FilesListView {
                    id: listView
                    visible: window.viewMode === 1
                    anchors.fill: parent
                    onOpenRequested: (it) => window.openItem(it)
                    onGetInfoRequested: (it) => window.triggerGetInfo(it)
                    onQuickLookRequested: (it) => window.triggerQuickLook(it)
                    onShowPackageContentsRequested: (it) => window.showPackageContents(it)
                }

                FilesColumnView {
                    id: columnView
                    visible: window.viewMode === 2
                    anchors.fill: parent
                    onOpenRequested: (it) => window.openItem(it)
                    onGetInfoRequested: (it) => window.triggerGetInfo(it)
                    onQuickLookRequested: (it) => window.triggerQuickLook(it)
                }

                FilesGalleryView {
                    id: galleryView
                    visible: window.viewMode === 3
                    anchors.fill: parent
                    onOpenRequested: (it) => window.openItem(it)
                    onGetInfoRequested: (it) => window.triggerGetInfo(it)
                    onQuickLookRequested: (it) => window.triggerQuickLook(it)
                }

                Column {
                    anchors.centerIn: parent
                    width: parent.width - 60
                    spacing: 6
                    visible: FilesModel.count === 0 && window.viewMode !== 2
                    readonly property bool inTrash: FilesModel.currentPath.endsWith("/Trash/files")
                    readonly property bool inApps: FilesModel.currentPath.endsWith("/Applications")

                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        name: FilesModel.searchFilter !== "" ? "search" : (parent.inTrash ? "trash" : (parent.inApps ? "apps" : "folder-open"))
                        size: 48
                        opsz: 48
                        weight: 300
                        color: Theme.tertiaryLabelColor
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        color: Theme.secondaryLabelColor
                        font: Typography.title3SemiBold
                        text: FilesModel.searchFilter !== "" ? "Nothing here matches “" + FilesModel.searchFilter + "”"
                              : (parent.inTrash ? "Trash is empty" : (parent.inApps ? "No added apps yet" : "This folder is empty"))
                    }
                    Text {
                        width: parent.width
                        visible: parent.inApps && FilesModel.searchFilter === ""
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Theme.tertiaryLabelColor
                        font: Typography.body
                        text: "Get apps from Software, or open one you downloaded."
                    }
                }
            }

            // Details of the selected item, or of this folder.
            Item {
                id: inspector
                anchors { right: parent.right; top: toolbar.bottom; bottom: pathBar.top }
                width: visible ? 250 : 0
                visible: window.showInspector

                readonly property var item: visible ? window.getActiveSelectedItem() : null

                Rectangle { width: 1; height: parent.height; color: Theme.separatorColor }

                ColumnLayout {
                    anchors { fill: parent; margins: 20; topMargin: 28 }
                    spacing: 8

                    Image {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 112
                        Layout.preferredHeight: 112
                        sourceSize: Qt.size(224, 224)
                        fillMode: Image.PreserveAspectFit
                        source: inspector.item && inspector.item.bundleIcon
                                ? "file://" + inspector.item.bundleIcon
                                : "image://icon/" + (inspector.item ? inspector.item.iconName : "folder")
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.topMargin: 6
                        text: inspector.item ? (inspector.item.isAppBundle ? inspector.item.name.replace(/\.app$/i, "") : inspector.item.name) : window.title
                        color: Theme.labelColor
                        font: Typography.title3SemiBold
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        text: {
                            if (!inspector.item) return FilesModel.count === 1 ? "1 item" : FilesModel.count + " items";
                            var size = inspector.item.isDir ? "" : (inspector.item.sizeFormatted || "");
                            return (inspector.item.kind || "") + (size !== "" ? " · " + size : "");
                        }
                        color: Theme.secondaryLabelColor
                        font: Typography.callout
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignHCenter
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: !!(inspector.item && inspector.item.modifiedFormatted)
                        text: visible ? "Changed " + inspector.item.modifiedFormatted : ""
                        color: Theme.secondaryLabelColor
                        font: Typography.callout
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                    }
                    Item { Layout.fillHeight: true }
                }
            }

            // Where you are, and how much is here.
            Item {
                id: pathBar
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                height: visible ? 30 : 0
                visible: window.showPathBar

                Rectangle { width: parent.width; height: 1; color: Theme.separatorColor }

                Flickable {
                    anchors { left: parent.left; right: countLabel.left; top: parent.top; bottom: parent.bottom; leftMargin: 16; rightMargin: 16 }
                    contentWidth: pathRow.implicitWidth
                    contentX: Math.max(0, contentWidth - width)
                    clip: true

                    Row {
                        id: pathRow
                        height: parent.height
                        spacing: 4
                        Repeater {
                            model: FilesModel.pathComponents
                            delegate: Row {
                                id: crumb
                                required property var modelData
                                required property int index
                                readonly property bool last: index === FilesModel.pathComponents.length - 1
                                height: parent.height
                                spacing: 4
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: crumb.modelData.name
                                    color: crumbHover.hovered && !crumb.last ? Theme.labelColor : Theme.secondaryLabelColor
                                    font: Typography.subheadline
                                    HoverHandler { id: crumbHover; cursorShape: Qt.PointingHandCursor }
                                    TapHandler { onTapped: { FilesModel.setPath(crumb.modelData.path); ColumnModel.resetToPath(crumb.modelData.path); } }
                                }
                                Icon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    visible: !crumb.last
                                    name: "chevron-right"
                                    size: 12
                                    color: Theme.tertiaryLabelColor
                                }
                            }
                        }
                    }
                }

                Text {
                    id: countLabel
                    anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                    text: {
                        var items = FilesModel.count === 1 ? "1 item" : FilesModel.count + " items";
                        var free = FileOps.freeSpace(FilesModel.currentPath);
                        return free !== "" ? items + " · " + free : items;
                    }
                    font: Typography.subheadline
                    color: Theme.secondaryLabelColor
                }
            }
        }
    }

    QuickLookOverlay { id: quickLookOverlay }
    GetInfoDialog { id: getInfoDialog }
    ConfirmDeleteDialog { id: confirmDeleteDialog; onConfirmed: FileOps.emptyTrash() }
}

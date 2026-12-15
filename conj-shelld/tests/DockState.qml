import QtQuick

// Supply the shell context without starting desktop services or launching apps.
QtObject {
    property bool layerShellMode: false
    property bool dockAutoHide: false
    property bool dockMagnification: true
    property real dockScaleMax: 2
    property int dockTileSize: 96
    property bool isDraggingDockItem: false
    property bool appLauncherVisible: false
    property bool trashFull: false
    property var dockItems: [{ id: "files", name: "Files", pinned: true, running: true }]
    property var minimizedWindows: []
    property var mountedVolumes: []
    function appIconName() { return "" }
}

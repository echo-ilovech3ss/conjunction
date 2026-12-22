import QtQuick
import QtQuick.Window

// Empty parts of the header move the window; a double-click zooms it, like a title bar.
Item {
    id: root
    readonly property var win: Window.window

    DragHandler {
        target: null
        grabPermissions: PointerHandler.TakeOverForbidden
        onActiveChanged: if (active) root.win.startSystemMove()
    }
    TapHandler {
        gesturePolicy: TapHandler.DragThreshold
        onDoubleTapped: {
            if (root.win.visibility === Window.Maximized) root.win.showNormal();
            else root.win.showMaximized();
        }
    }
}

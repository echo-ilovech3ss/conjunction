import QtQuick
import QtTest
import Conjunction.Design
import "../qml" as Shell

Item {
    id: desktop
    width: 1120
    height: 480
    Shell.Dock {
        id: dock
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
    }

    TestCase {
        name: "DockInteraction"
        when: windowShown
        readonly property int appX: Math.round(dock.x + dock.restingLeft + 1.5 * dock.baseTileSize)
        readonly property int appY: desktop.height - 45

        function region(id) {
            return dock.children.find(child => child.compositorRegionId === id)
        }

        function cleanup() {
            mouseMove(desktop, 10, 10)
            dock.closeContextMenu()
            ShellState.dockAutoHide = false
            tryCompare(dock, "contextMenuPresented", false)
            tryCompare(dock, "exposure", 1)
            tryCompare(dock, "magnification", 0)
        }

        function test_menuClearance() {
            mouseMove(desktop, appX, appY)
            tryCompare(dock, "magnification", 1)
            compare(dock.hoveredTitle, "Files")
            const icon = dock.hoveredSlot.iconItem
            const bounds = icon.mapToItem(dock, 0, 0, icon.width, icon.height)
            fuzzyCompare(bounds.width, 192, 0.01)
            mouseClick(desktop, appX, appY, Qt.RightButton)
            const menu = region("dock-ctxmenu")
            tryVerify(() => menu.visible && menu.height > 100)
            const bottom = menu.y + menu.height
            verify(bounds.y - bottom >= 9.99)
            verify(dock.contextMenuExtent >= dock.height - menu.y + 8)
            mouseMove(desktop, appX, dock.y + menu.y + 16)
            compare(menu.y + menu.height, bottom)
            dock.closeContextMenu()
            verify(menu.visible && !menu.enabled)
            tryVerify(() => menu.opacity > 0 && menu.opacity < 1)
            compare(menu.y + menu.height, bottom)
            verify(dock.contextMenuEntries.length > 0)
            dock.openTrashContextMenu(appX - dock.x)
            compare(menu.opacity, 1)
            verify(menu.enabled)
            compare(dock.contextMenuAppId, "trash")
        }

        function test_labelDuringReveal() {
            const label = region("dock-tooltip")
            ShellState.dockAutoHide = true
            tryCompare(dock, "exposure", 0)
            compare(dock.inputRect.height, 4)
            mouseMove(desktop, appX, desktop.height - 1)
            tryVerify(() => dock.exposure > 0 && dock.exposure < 1 && dock.hoveredTitle === "Files")
            verify(!label.visible)
            tryCompare(dock, "exposure", 1)
            mouseMove(desktop, appX, appY)
            tryCompare(label, "visible", true)
            mouseMove(desktop, appX, 10)
            tryVerify(() => dock.exposure > 0 && dock.exposure < 0.85)
            mouseMove(desktop, appX, desktop.height - 1)
            verify(!label.visible)
            tryCompare(dock, "exposure", 1)
            mouseMove(desktop, appX, appY)
            tryCompare(label, "visible", true)
        }
    }
}

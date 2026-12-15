// Run with QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software qmltestrunner -import qml -input tests
import QtQuick
import QtTest
import Conjunction.Controls as C
import Conjunction.Design

Item {
    id: host
    width: 720
    height: 480

    Item { id: lowerAnchor; y: 380; width: 80; height: 24 }
    Item { id: invoker; x: 200; y: 60; width: 80; height: 24 }
    C.Popover {
        id: popover
        invokerItem: invoker
        x: 120
        y: 100
        implicitWidth: 318
        implicitHeight: 238
    }
    C.Sheet {
        id: sheet
        invokerItem: invoker
        titleText: "Save document"
        messageText: "Save before closing?"
    }
    C.Alert {
        id: alert
        invokerItem: invoker
        titleText: "Close document?"
        messageText: "Unsaved changes will be lost."
    }
    C.Menu {
        id: menu
        C.MenuItem { id: entry; text: "Open" }
    }
    C.ComboBox { id: combo; x: 120; y: 100; model: ["First", "Second"] }

    SignalSpy { id: canceled; target: sheet; signalName: "cancelTriggered" }
    SignalSpy { id: alertCanceled; target: alert; signalName: "cancelTriggered" }
    SignalSpy { id: accepted; target: alert; signalName: "defaultTriggered" }
    SignalSpy { id: selected; target: entry; signalName: "triggered" }

    TestCase {
        name: "ControlMotion"
        when: windowShown

        function cleanup() {
            for (const p of [popover, sheet, alert, menu, combo.popup]) {
                p.close()
                tryCompare(p, "visible", false)
                tryCompare(p.contentItem, "visible", false)
            }
            popover.targetAnchor = null
            Appearance.reducedMotion = false
            canceled.clear()
            alertCanceled.clear()
            accepted.clear()
            selected.clear()
        }

        function sceneY(item) {
            return item.mapToItem(host, 0, 0).y
        }

        function test_alert() {
            let peak = 0
            const record = () => { peak = Math.max(peak, alert.scale) }
            alert.open()
            verify(alert.scale < 0.04)
            alert.scaleChanged.connect(record)
            tryCompare(alert, "opened", true)
            alert.scaleChanged.disconnect(record)
            verify(peak > 1.14 && peak <= 1.21, "alert peak " + peak)
            compare(alert.scale, 1)
            compare(alert.opacity, 1)
            keyClick(Qt.Key_Return)
            compare(accepted.count, 1)
            compare(alertCanceled.count, 0)
            verify(!alert.visible)
            verify(invoker.activeFocus)
        }

        function test_alertInterrupted() {
            alert.open()
            tryVerify(() => alert.opacity > 0 && alert.opacity < 1)
            keyClick(Qt.Key_Escape)
            compare(alertCanceled.count, 1)
            compare(accepted.count, 0)
            verify(!alert.visible)
            alert.open()
            verify(alert.scale < 0.04)
            tryCompare(alert, "opened", true)
            compare(alert.scale, 1)
        }

        function test_popover() {
            popover.open()
            compare(popover.scale, 0.60)
            compare(sceneY(popover.background), 100)
            let peak = 0
            const recordScale = () => { peak = Math.max(peak, popover.scale) }
            popover.scaleChanged.connect(recordScale)
            tryCompare(popover, "opened", true)
            popover.scaleChanged.disconnect(recordScale)
            verify(peak >= 1.016 && peak <= 1.020)
            compare(popover.opacity, 1)
            compare(sceneY(popover.background), 100)
            compare(popover.scale, 1)
            keyClick(Qt.Key_Escape)
            verify(popover.visible && !popover.contentItem.enabled)
            tryCompare(popover, "visible", false)
            verify(invoker.activeFocus)
            popover.open()
            compare(popover.scale, 0.60)
            compare(popover.opacity, 0)
        }

        function test_popoverAboveAnchor() {
            popover.targetAnchor = lowerAnchor
            popover.open()
            compare(popover.background.mapToItem(host, 0, popover.height).y, 338)
            tryVerify(() => popover.scale > 0.6 && popover.scale < 1)
            fuzzyCompare(popover.background.mapToItem(host, 0, popover.height).y, 338, 0.01)
        }

        function test_sheet() {
            sheet.open()
            const start = sceneY(sheet.background)
            const contentStart = sceneY(sheet.contentItem)
            tryVerify(() => sheet.opacity === 1 && !sheet.opened)
            verify(sceneY(sheet.background) > start && sceneY(sheet.background) < start + 26)
            tryCompare(sheet, "opened", true)
            compare(sceneY(sheet.background) - start, 26)
            compare(sceneY(sheet.contentItem) - contentStart, 26)
            keyClick(Qt.Key_Escape)
            compare(canceled.count, 1)
            verify(sheet.visible && !sheet.contentItem.enabled)
            tryVerify(() => sceneY(sheet.background) < start + 26 && sheet.opacity < 1)
            tryCompare(sheet, "visible", false)
            verify(invoker.activeFocus)
        }

        function test_interrupt_data() {
            return [{ tag: "popover", popup: popover }, { tag: "sheet", popup: sheet }]
        }

        function test_interrupt(data) {
            const p = data.popup
            p.open()
            tryVerify(() => p.opacity > 0 && p.opacity < 1)
            const partial = p.opacity
            p.close()
            compare(p.opacity, partial)
            verify(p.visible && !p.contentItem.enabled)
            wait(30)
            const opacity = p.opacity
            const scale = p.scale
            const y = sceneY(p.background)
            p.open()
            compare(p.opacity, opacity)
            compare(p.scale, scale)
            compare(sceneY(p.background), y)
            verify(p.contentItem.enabled)
            tryCompare(p, "opened", true)
            compare(p.opacity, 1)
            compare(p.scale, 1)
            verify(p.activeFocus)
        }

        function test_reducedMotion() {
            Appearance.reducedMotion = true
            for (const p of [popover, sheet, alert]) {
                p.open()
                const y = sceneY(p.background)
                tryVerify(() => p.opacity > 0 && p.opacity < 1)
                compare(sceneY(p.background), y)
                compare(p.scale, 1)
                tryCompare(p, "opened", true)
                compare(sceneY(p.background), y)
                p.close()
                tryVerify(() => p.opacity < 1 && p.opacity > 0)
                compare(sceneY(p.background), y)
                compare(p.scale, 1)
                tryCompare(p, "visible", false)
            }
        }

        function test_menu() {
            menu.popup(host, 120, 170)
            verify(menu.opened)
            compare(menu.opacity, 1)
            compare(sceneY(menu.background), 170)
            keyClick(Qt.Key_Down)
            keyClick(Qt.Key_Return)
            compare(selected.count, 1)
            verify(!menu.visible && entry.visible && !entry.enabled)
            tryVerify(() => menu.fade.opacity < 1 && menu.fade.opacity > 0)
            compare(sceneY(menu.background), 170)
            menu.popup(host, 210, 220)
            verify(menu.opened && entry.enabled)
            compare(sceneY(menu.background), 220)
            wait(Motion.menuClose + 40)
            verify(menu.opened && entry.visible)
            keyClick(Qt.Key_Escape)
            tryCompare(entry, "visible", false)
            compare(selected.count, 1)
        }

        function test_combo() {
            combo.forceActiveFocus()
            keyClick(Qt.Key_Space)
            verify(combo.popup.opened)
            keyClick(Qt.Key_Down)
            keyClick(Qt.Key_Return)
            compare(combo.currentIndex, 1)
            verify(!combo.down && !combo.popup.visible)
            verify(combo.popup.contentItem.visible && !combo.popup.contentItem.enabled)
            compare(combo.popup.contentItem.count, 2)
            keyClick(Qt.Key_Space)
            verify(combo.popup.opened && combo.popup.contentItem.enabled)
            keyClick(Qt.Key_Escape)
            tryCompare(combo.popup.contentItem, "visible", false)
            compare(combo.popup.contentItem.count, 0)
        }
    }
}

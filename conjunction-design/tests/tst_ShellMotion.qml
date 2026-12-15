import QtQuick
import QtTest
import Conjunction.Design
import "../../conj-shelld/qml" as Shell

Item {
    id: host
    width: 720
    height: 480

    Shell.OverlayPanel {
        id: panel
        width: 320
        height: 120
        open: false
        openDuration: Motion.notificationOpen
        closeDuration: Motion.notificationClose
        fadeInDuration: 90
        travelIn: Motion.curveNotificationOpen
        travelOut: Motion.curveNotificationClose
    }
    Shell.NotificationBanner {
        id: stack
        anchors.right: parent.right
        anchors.rightMargin: 14
        y: 40
        banners: []
        visible: hasBanners
    }
    SignalSpy { id: dismiss; target: stack; signalName: "dismissRequested" }

    TestCase {
        name: "ShellMotion"
        when: windowShown

        function notice(id, summary) {
            return { id, summary, appName: "Files", body: "Local document" }
        }
        function card(id) {
            for (const column of stack.children) {
                for (const child of column.children) {
                    if (child.compositorRegionId === "banner-" + id) return child
                }
            }
            return null
        }
        function cleanup() {
            stack.banners = []
            panel.open = false
            tryCompare(stack, "hasBanners", false)
            tryCompare(panel, "presented", false)
            Appearance.reducedMotion = false
            Appearance.layoutDirection = Qt.LeftToRight
            dismiss.clear()
        }

        function test_overlayReversal() {
            panel.sourceModel = ["Original"]
            panel.open = true
            tryCompare(panel, "opacity", 1)
            verify(panel.spatialProgress > 0 && panel.spatialProgress < 1)
            panel.open = false
            panel.sourceModel = ["Updated"]
            verify(panel.visible && !panel.enabled)
            compare(panel.displayedModel[0], "Original")
            tryVerify(() => panel.opacity > 0 && panel.opacity < 1)
            const opacity = panel.opacity
            const pose = panel.spatialProgress
            panel.open = true
            compare(panel.opacity, opacity)
            compare(panel.spatialProgress, pose)
            compare(panel.displayedModel[0], "Updated")
            tryCompare(panel, "spatialProgress", 1)
            verify(panel.enabled)
        }

        function test_stackedBanners() {
            const first = notice(2, "Document saved")
            const second = notice(3, "Copy complete")
            stack.banners = [first]
            const top = card(2)
            verify(top !== null)
            tryVerify(() => stack.inputRects.length === 1 && top.slideX > 0)
            fuzzyCompare(stack.inputRects[0].x, top.mapToItem(host, 0, 0).x, 0.001)
            tryCompare(top, "progress", 1)
            stack.banners = [notice(2, "Updated"), second]
            compare(card(2), top)
            compare(top.notice.summary, "Updated")
            compare(top.progress, 1)
            const lower = card(3)
            tryCompare(lower, "progress", 1)
            compare(stack.inputRects.length, 2)
            verify(lower.y > top.height)
            stack.banners = [second]
            verify(!top.enabled && top.visible)
            compare(stack.inputRects.length, 1)
            compare(stack.inputRects[0].y, stack.y + lower.y)
            tryVerify(() => top.slideX > 0 && top.opacity > 0)
            tryVerify(() => card(2) === null)
            tryCompare(lower, "y", 0)
            compare(lower, card(3))
            compare(stack.inputRects[0].y, stack.y)
            mouseClick(lower, lower.width - 22, lower.height / 2)
            compare(dismiss.count, 1)
            compare(dismiss.signalArguments[0][0], 3)
            stack.banners = []
            compare(stack.inputRects.length, 0)
            verify(!lower.enabled && stack.hasBanners)
            // A Column move transition must not overwrite the slide binding.
            tryVerify(() => lower.mapToItem(stack, 0, 0).x > 0 && lower.opacity > 0)
            tryCompare(stack, "hasBanners", false)
        }

        function test_duringEntry() {
            const msg = notice(7, "First")
            stack.banners = [msg]
            const row = card(7)
            tryVerify(() => row.opacity > 0 && row.progress < 1)
            stack.banners = []
            const start = row.progress
            tryVerify(() => row.progress < start && row.progress > 0)
            const pos = row.progress
            stack.banners = [notice(7, "Replacement")]
            compare(card(7), row)
            compare(row.progress, pos)
            verify(row.enabled)
            tryCompare(row, "progress", 1)
            compare(row.notice.summary, "Replacement")
        }

        function test_sameTurnDismiss() {
            stack.banners = [notice(4, "Now")]
            stack.banners = []
            tryCompare(stack, "hasBanners", false)
            compare(stack.inputRects.length, 0)
        }

        function test_reduced() {
            Appearance.reducedMotion = true
            stack.banners = [notice(8, "Saved")]
            const row = card(8)
            tryVerify(() => row.opacity > 0 && row.opacity < 1)
            compare(row.slideX, 0)
            tryCompare(row, "opacity", 1)
            stack.banners = []
            tryVerify(() => row.opacity > 0 && row.opacity < 1)
            compare(row.slideX, 0)
            compare(stack.inputRects.length, 0)
        }

        function test_rightToLeft() {
            Appearance.layoutDirection = Qt.RightToLeft
            stack.banners = [notice(9, "Saved")]
            const row = card(9)
            tryVerify(() => row.opacity > 0 && row.slideX < 0)
            tryCompare(row, "slideX", 0)
        }
    }
}

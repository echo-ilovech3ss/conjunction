import QtQuick
import QtTest
import Conjunction.Design

Item {
    id: host
    width: 640
    height: 480

    QtObject {
        id: bridge
        property int reports: 0
        property int removals: 0
        property var last
        property string removed
        function registerGlassRegion(tag, key, x, y, w, h, radius, clear, corners, tint, alpha) {
            ++reports
            last = { tag, key, x, y, w, h, radius, clear, corners, tint, alpha }
        }
        function unregisterGlassRegion(tag, key) {
            ++removals
            removed = tag + "/" + key
        }
    }

    Rectangle { id: background; x: 8; y: 12; width: 600; height: 420; color: "steelblue" }
    Item {
        id: parentItem
        x: 100
        y: 60
        width: 400
        height: 280
        transformOrigin: Item.TopLeft
        transform: Translate { id: slide }
        NumberAnimation on x {
            id: animation
            running: false
            to: 200
            duration: 180
        }
    }
    Component {
        id: surface
        GlassSurface {
            x: 24
            y: 36
            width: 200
            height: 100
            cornerRadius: 20
            compositorGlass: true
            compositorWindowTag: "overlay"
            compositorRegionId: "panel"
            compositorBridge: bridge
        }
    }

    TestCase {
        name: "GlassMotion"
        when: windowShown
        property var panel
        function init() {
            animation.stop()
            parentItem.x = 100
            parentItem.scale = 1
            parentItem.opacity = 1
            parentItem.visible = true
            slide.x = 0
            bridge.reports = 0
            bridge.removals = 0
            bridge.last = null
            panel = surface.createObject(parentItem)
            verify(panel)
            tryVerify(() => !!bridge.last)
            compare(bridge.last.x, 124)
            compare(bridge.last.y, 96)
        }

        function cleanup() {
            if (panel) {
                panel.destroy()
                tryCompare(parentItem.children, "length", 0)
            }
        }

        function test_scaleAndOpacity() {
            parentItem.scale = 0.75
            slide.x = 19
            parentItem.opacity = 0.8
            panel.opacity = 0.5
            tryVerify(() => bridge.last.w === 150)
            compare(bridge.last.h, 75)
            compare(bridge.last.x, 137)
            compare(bridge.last.y, 87)
            compare(bridge.last.radius, 15)
            fuzzyCompare(bridge.last.alpha, 0.4, 0.0001)
            const reports = bridge.reports
            panel.syncGlass()
            panel.syncGlass()
            compare(bridge.reports, reports)
        }

        function test_liveAnimation() {
            animation.start()
            tryVerify(() => bridge.last.x > 124 && bridge.last.x < 224)
            tryVerify(() => bridge.last.x === 224)
            verify(bridge.reports >= 3)
            compare(bridge.removals, 0)
        }

        function test_captureFollowsTransform() {
            panel.compositorGlass = false
            panel.backdropItem = background
            tryCompare(panel, "captureRect", Qt.rect(68, 36, 296, 196))
            parentItem.scale = 0.5
            slide.x = 31
            tryCompare(panel, "captureRect", Qt.rect(111, 42, 148, 98))
            compare(panel.blurTexW, 148)
            compare(panel.blurTexH, 98)
            compare(bridge.removals, 1)
        }

        function test_lifetime() {
            parentItem.opacity = 0
            tryCompare(bridge, "removals", 1)
            compare(bridge.removed, "overlay/panel")
            parentItem.opacity = 1
            tryVerify(() => !!panel.registration)
            parentItem.visible = false
            compare(bridge.removals, 2)
            parentItem.visible = true
            tryVerify(() => !!panel.registration)
            panel.compositorRegionId = "second"
            compare(bridge.removals, 3)
            compare(bridge.last.key, "second")
            panel.compositorWindowTag = "dock"
            compare(bridge.removed, "overlay/second")
            compare(bridge.last.tag, "dock")
            panel.destroy()
            panel = null
            tryCompare(bridge, "removals", 5)
            compare(bridge.removed, "dock/second")
        }
    }
}

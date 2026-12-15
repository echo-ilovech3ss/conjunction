import QtQuick
import QtTest
import Conjunction.Design

TestCase {
    name: "DockMotion"

    function cleanup() { Appearance.reducedMotion = false }

    function test_recordedEdges_data() {
        // Accessibility frames on an 1800 pt display. Each pair is left and
        // width, including the two separators. The resting left edge is 117.75.
        return [
            { tag: "middle", pointer: 590, slots: [
                65.59, 105, 170.59, 106.79, 277.38, 118.53, 395.91, 128.40,
                524.31, 132, 656.31, 128.37, 784.68, 118.47, 903.15, 48.99,
                952.14, 105.02, 1057.16, 105, 1162.16, 105, 1267.16, 105,
                1372.16, 105, 1477.16, 105, 1582.16, 47.25, 1629.41, 105
            ] },
            { tag: "near separator", pointer: 1030, slots: [
                65.59, 105, 170.59, 105, 275.59, 105, 380.59, 105,
                485.59, 105, 590.59, 105.69, 696.28, 116.14, 812.42, 56.09,
                868.51, 130.01, 998.51, 131.75, 1130.26, 126.32, 1256.58, 115.18,
                1371.76, 105.40, 1477.16, 105, 1582.16, 47.25, 1629.41, 105
            ] }
        ]
    }

    function test_recordedEdges(data) {
        const edge = x => x + Motion.dockEdgeOffset(x - data.pointer, 105, 132, 105)
        let left = 117.75
        for (let i = 0; i < 16; ++i) {
            const right = left + (i === 7 || i === 14 ? 47.25 : 105)
            fuzzyCompare(edge(left), data.slots[2 * i], 0.01)
            fuzzyCompare(edge(right) - edge(left), data.slots[2 * i + 1], 0.01)
            left = right
        }
    }

    function test_tracking() {
        fuzzyCompare(Motion.dockScaleAtDistance(0, 105, 132, 105), 132, 0.001)
        fuzzyCompare(Motion.dockScaleAtDistance(105, 105, 132, 105), 128.38, 0.01)
        fuzzyCompare(Motion.dockEdgeOffset(-410, 105, 132, 105), -52.16, 0.01)
        fuzzyCompare(Motion.dockEdgeOffset(315, 105, 132, 105), 52.16, 0.01)
        compare(Motion.dockScaleAtDistance(420, 105, 132, 105), 105)
        compare(Motion.dockEdgeOffset(40, 105, 80, 105), 0)
        compare(Motion.dockEdgeOffset(40, 105, 132, 0), 0)
    }

    function test_launch() {
        compare(Motion.dockBouncePeriod, 700)
        compare(Motion.dockBounceOffset(0, 105), 0)
        fuzzyCompare(Motion.dockBounceOffset(0.25, 105), -19, 0.5)
        fuzzyCompare(Motion.dockBounceOffset(0.5, 105), -25, 0.5)
        fuzzyCompare(Motion.dockBounceOffset(0.5, 132), -31, 1)
        fuzzyCompare(Motion.dockBounceOffset(0.75, 105), -19, 0.5)
        compare(Motion.dockBounceOffset(1, 105), 0)
    }

    function test_reducedMotion() {
        Appearance.reducedMotion = true
        compare(Motion.dockScaleAtDistance(0, 105, 132, 105), 105)
        compare(Motion.dockEdgeOffset(105, 105, 132, 105), 0)
        compare(Motion.dockBounceOffset(0.5, 132), 0)
        compare(Motion.spatialDuration(Motion.dockShow), 0)
    }
}

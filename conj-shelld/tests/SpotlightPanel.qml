import QtQuick
import QtTest
import Conjunction.Design
import "../qml"

// Not named tst_*: test-dock runs every tst_* file in this folder with its own context.
Item {
    id: desktop
    width: 1000
    height: 760

    Spotlight {
        id: panel
        open: ShellState.spotlightVisible
        anchors.horizontalCenter: parent.horizontalCenter
        y: 80
    }

    TestCase {
        name: "SpotlightPanel"
        when: windowShown

        readonly property var input: findChild(panel, "spotlightInput")
        readonly property var preview: findChild(panel, "spotlightPreview")
        readonly property var list: findChild(panel, "spotlightResults")

        function type(text) {
            for (const c of text) keyClick(c)
        }
        function start(text) {
            ShellState.searchQuery = ""
            ShellState.spotlightVisible = true
            tryCompare(input, "activeFocus", true)
            type(text)
            compare(ShellState.searchQuery, text)
        }
        function cleanup() {
            ShellState.spotlightVisible = false
            tryCompare(panel, "presented", false)
            desktop.width = 1000
            Appearance.setReducedMotion(false)
        }

        function test_enterCopiesThenCloses() {
            start("10 km to mi")
            compare(panel.selection.title, "6.21371 mi")
            compare(findChild(preview, "spotlightHero").text, "6.21371 mi")
            compare(findChild(preview, "spotlightHint").text, "Press Enter to Copy")
            keyClick(Qt.Key_Return)
            verify(panel.copied && panel.open)
            tryCompare(ShellState, "spotlightVisible", false, 2000)
        }

        function test_typingAfterCopyKeepsThePanel() {
            start("2+2")
            keyClick(Qt.Key_Enter)
            verify(panel.copied)
            type("0")
            verify(!panel.copied)
            wait(1000)
            verify(ShellState.spotlightVisible)
            compare(panel.selection.title, "22")
        }

        function test_oneClickCopies() {
            start("100 c to f")
            const button = findChild(preview, "spotlightRun")
            tryVerify(() => button.visible && button.width > 0)
            tryCompare(panel, "height", 430)
            mouseClick(button)
            verify(panel.copied)
            verify(input.activeFocus)
        }

        function test_escapeClearsThenCloses() {
            start("dock")
            keyClick(Qt.Key_Escape)
            compare(input.text, "")
            verify(ShellState.spotlightVisible)
            keyClick(Qt.Key_Escape)
            verify(!ShellState.spotlightVisible)
        }

        function test_arrowsWrap() {
            start("s")
            const last = panel.filteredResults.length - 1
            verify(last > 7) // enough rows to scroll
            compare(panel.currentIndex, 0)
            keyClick(Qt.Key_Up)
            compare(panel.currentIndex, last)
            tryVerify(() => list.contentY > 0)
            tryVerify(() => list.currentIndex === last)
            keyClick(Qt.Key_Down)
            compare(panel.currentIndex, 0)
            tryVerify(() => list.contentY <= 0)
            // Holding the key stops at the end.
            panel.move(-1, true)
            compare(panel.currentIndex, 0)
        }

        function test_tabSkipsEmptyCategories() {
            start("dock")
            const seen = [panel.activeFilter]
            for (let i = 0; i < 6; ++i) {
                keyClick(Qt.Key_Tab)
                if (panel.activeFilter === "All") break
                seen.push(panel.activeFilter)
                verify(panel.filteredResults.length > 0)
                for (const r of panel.filteredResults) compare(r.category, panel.activeFilter)
            }
            compare(seen, ["All", "Files", "Settings"])
            keyClick(Qt.Key_Backtab)
            compare(panel.activeFilter, "Settings")
            verify(input.activeFocus)
        }

        function test_irreversibleActionsAskFirst() {
            start("log out")
            compare(panel.selection.id, "action.logout")
            keyClick(Qt.Key_Return)
            verify(panel.armed && ShellState.spotlightVisible)
            compare(findChild(preview, "spotlightHint").text, "Press Enter to Confirm")
            keyClick(Qt.Key_Down)
            verify(!panel.armed)
            keyClick(Qt.Key_Up)
            verify(!panel.armed)
        }

        function test_previewFollowsSelectionAndWidth() {
            start("dock-notes")
            compare(panel.selection.kind, "file")
            const snippet = findChild(preview, "spotlightSnippet")
            compare(snippet.text, "<b>bold</b> text")
            compare(snippet.textFormat, Text.PlainText)
            verify(preview.visible)
            desktop.width = 520
            tryCompare(preview, "visible", false)
            tryCompare(list, "width", panel.width)
        }

        function test_reducedMotionResizesAtOnce() {
            Appearance.setReducedMotion(true)
            start("")
            verify(panel.calm)
            compare(panel.height, 430)
        }

        function test_reopeningStartsFresh() {
            start("dock")
            keyClick(Qt.Key_Tab)
            verify(panel.activeFilter !== "All")
            ShellState.spotlightVisible = false
            ShellState.spotlightVisible = true
            compare(panel.activeFilter, "All")
            compare(panel.currentIndex, 0)
        }
    }
}

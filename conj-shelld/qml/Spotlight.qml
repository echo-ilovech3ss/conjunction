import QtQuick
import QtQuick.Layouts
import Conjunction.Design

// SPEC §4.5 Quick Search: 680x54 capsule -> expands 680x430 (20 pt radius)
OverlayPanel {
    id: root
    sourceModel: SpotlightEngine.results
    openDuration: Motion.quickSearchOpen
    closeDuration: Motion.quickSearchClose

    readonly property var filters: ["All", "Apps", "Actions", "Files", "Settings"]
    property string activeFilter: "All"
    property int currentIndex: 0
    property bool copied: false

    // Lite Mode is for slow PCs: no resizing or scrolling animation there either.
    readonly property bool calm: Appearance.reducedMotion || ShellState.liteMode
    readonly property bool expanded: rows.length > 0 || queryInput.text !== ""
    readonly property bool previewFits: width >= 560 * Math.max(1, Math.min(1.3, Appearance.fontScale))

    readonly property var rows: displayedModel || []
    readonly property var filteredResults: {
        if (activeFilter === "All") return rows;
        const out = [];
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i].category === activeFilter) out.push(rows[i]);
        }
        return out;
    }
    readonly property var selection: filteredResults.length > currentIndex ? filteredResults[currentIndex] : null
    readonly property bool armed: selection !== null && SpotlightEngine.armedId !== "" && SpotlightEngine.armedId === selection.id

    onOpenChanged: {
        settle();
        if (open) {
            activeFilter = "All";
            currentIndex = 0;
        }
    }
    onActiveFilterChanged: {
        currentIndex = 0;
        filterBar.reveal();
    }
    onFilteredResultsChanged: if (currentIndex >= filteredResults.length) currentIndex = 0
    onSelectionChanged: settle()
    onCurrentIndexChanged: resultsList.currentIndex = currentIndex

    // Moving on takes back a pending confirmation and keeps the panel open after a copy.
    function settle() {
        copied = false;
        closeAfterCopy.stop();
        SpotlightEngine.disarm();
    }

    function move(step, held) {
        const count = filteredResults.length;
        if (count === 0) return;
        const next = currentIndex + step;
        // Holding the key stops at the end; a new press wraps around.
        if (held && (next < 0 || next >= count)) return;
        currentIndex = (next + count) % count;
    }

    function hasCategory(name) {
        if (name === "All") return true;
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i].category === name) return true;
        }
        return false;
    }

    function cycleFilter(step) {
        const usable = filters.filter(name => hasCategory(name));
        const at = usable.indexOf(activeFilter);
        activeFilter = at < 0 ? "All" : usable[(at + step + usable.length) % usable.length];
    }

    function activate(index) {
        if (index < 0 || index >= filteredResults.length) return;
        if (copied && index === currentIndex) {
            ShellState.spotlightVisible = false;
            return;
        }
        currentIndex = index;
        // The engine runs the action before the panel goes away (L07).
        if (SpotlightEngine.activate(filteredResults[index].row) === "copied") {
            copied = true;
            closeAfterCopy.restart();
        }
    }

    Timer {
        id: closeAfterCopy
        interval: 800
        onTriggered: ShellState.spotlightVisible = false
    }

    Keys.onEscapePressed: {
        if (queryInput.text !== "" && !copied) {
            ShellState.searchQuery = "";
            activeFilter = "All";
            currentIndex = 0;
        } else {
            ShellState.spotlightVisible = false;
        }
    }

    width: Math.min(680, parent ? parent.width - 32 : 680)
    height: Math.min(expanded ? 430 : 54, parent ? parent.height - 148 : 430)
    Behavior on height {
        enabled: root.open && !root.calm
        NumberAnimation { duration: Motion.quickSearchOpen; easing.type: Motion.easingStandard }
    }

    GlassSurface {
        anchors.fill: parent
        variant: "clear"
        cornerRadius: 20
        shadowPreset: "window"
        backdropItem: root.backdropItem
        compositorGlass: ShellState.layerShellMode && root.backdropItem === null
        compositorWindowTag: "overlay"
        compositorRegionId: "spotlight"

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Top Input Bar (54 pt)
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 54

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 16
                    spacing: 12

                    Icon { name: "search"; size: 22; color: Theme.secondaryLabelColor }

                    TextInput {
                        id: queryInput
                        objectName: "spotlightInput"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 80
                        Binding on text {
                            value: ShellState.searchQuery
                            when: root.open || !root.presented
                            restoreMode: Binding.RestoreNone
                        }
                        color: Theme.labelColor
                        selectionColor: Theme.selectedContentBackgroundColor
                        font: Typography.makeSpecFont(20, Font.Normal, -0.002, false, false)
                        clip: true
                        focus: root.open
                        Accessible.name: "Quick Search"
                        onTextChanged: {
                            if (!activeFocus) cursorPosition = 0;
                        }
                        onTextEdited: {
                            if (ShellState.searchQuery !== text) {
                                root.settle();
                                ShellState.searchQuery = text;
                                root.currentIndex = 0;
                            }
                        }
                        Component.onCompleted: cursorPosition = 0

                        Text {
                            visible: queryInput.text === ""
                            width: parent.width
                            text: "Quick Search"
                            color: Theme.tertiaryLabelColor
                            font: parent.font
                            elide: Text.ElideRight
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        Keys.onUpPressed: event => root.move(-1, event.isAutoRepeat)
                        Keys.onDownPressed: event => root.move(1, event.isAutoRepeat)
                        Keys.onTabPressed: root.cycleFilter(1)
                        Keys.onBacktabPressed: root.cycleFilter(-1)
                        // A held Enter must not confirm its own question.
                        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.activate(root.currentIndex) }
                        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) root.activate(root.currentIndex) }
                    }

                    // Quick category filter pills (64x30 condensed pills)
                    Flickable {
                        id: filterBar
                        visible: root.height > 80
                        Layout.maximumWidth: Math.min(filterRow.implicitWidth, Math.round(root.width * 0.5))
                        Layout.preferredWidth: Layout.maximumWidth
                        Layout.preferredHeight: 28
                        contentWidth: filterRow.implicitWidth
                        contentHeight: 28
                        boundsBehavior: Flickable.StopAtBounds
                        clip: true

                        function reveal() {
                            const pill = filterRow.children[root.filters.indexOf(root.activeFilter)];
                            if (!pill) return;
                            contentX = Math.max(0, Math.min(contentWidth - width, pill.x + pill.width / 2 - width / 2));
                        }

                        Row {
                            id: filterRow
                            spacing: 4
                            Repeater {
                                model: root.filters
                                delegate: Item {
                                    id: pill
                                    required property string modelData
                                    readonly property bool active: root.activeFilter === modelData
                                    width: Math.max(48, Math.min(86, filterLabel.implicitWidth + 16))
                                    height: 28
                                    opacity: active || root.hasCategory(modelData) ? 1 : 0.45
                                    Accessible.role: Accessible.PageTab
                                    Accessible.name: modelData
                                    Accessible.selected: active
                                    Rectangle {
                                        anchors.fill: parent; radius: 14
                                        color: pill.active ? Theme.systemBlue
                                            : (Appearance.isDark ? Qt.rgba(1,1,1,0.09) : Qt.rgba(0,0,0,0.06))
                                    }
                                    Text {
                                        id: filterLabel
                                        width: Math.min(implicitWidth, parent.width - 8)
                                        anchors.centerIn: parent
                                        text: pill.modelData
                                        color: pill.active ? "#FFFFFF" : Theme.labelColor
                                        font: Typography.caption2
                                        elide: Text.ElideRight
                                        horizontalAlignment: Text.AlignHCenter
                                    }
                                    MouseArea { anchors.fill: parent; onClicked: root.activeFilter = pill.modelData }
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    visible: root.height > 80
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: Theme.separatorColor
                }
            }

            // Expanded Two-Pane Body (Left Results + Right Preview)
            RowLayout {
                visible: root.height > 80
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                ListView {
                    id: resultsList
                    objectName: "spotlightResults"
                    visible: root.filteredResults.length > 0
                    Layout.preferredWidth: preview.visible ? Math.min(340, Math.round(root.width * 0.50)) : root.width
                    Layout.minimumWidth: 160
                    Layout.fillHeight: true
                    clip: true
                    topMargin: 6
                    bottomMargin: 8
                    leftMargin: 10
                    rightMargin: 10
                    spacing: 2
                    boundsBehavior: Flickable.StopAtBounds
                    model: root.filteredResults
                    // Resetting the model moves ListView's own index.
                    onModelChanged: Qt.callLater(() => { resultsList.currentIndex = root.currentIndex })
                    highlightRangeMode: ListView.ApplyRange
                    preferredHighlightBegin: topMargin
                    preferredHighlightEnd: height - bottomMargin
                    highlightMoveVelocity: -1
                    highlightMoveDuration: root.calm ? 0 : Motion.fast
                    Accessible.role: Accessible.List
                    Accessible.name: "Results"

                    delegate: Item {
                        id: row
                        required property int index
                        required property var modelData
                        readonly property bool selected: index === root.currentIndex
                        readonly property bool answer: modelData.kind === "answer"
                        readonly property bool armed: selected && root.armed
                        readonly property bool headed: index === 0 || root.filteredResults.length <= index
                            || root.filteredResults[index - 1].section !== modelData.section
                        readonly property color detailColor: selected ? Qt.rgba(1, 1, 1, 0.80) : Theme.secondaryLabelColor

                        width: resultsList.width - 20
                        height: (headed ? heading.height : 0) + plate.height
                        opacity: modelData.disabled ? 0.55 : 1
                        Accessible.role: Accessible.ListItem
                        Accessible.name: (modelData.title || "") + ", " + subtitle.text
                        Accessible.selected: selected
                        Accessible.onPressAction: root.activate(index)

                        Text {
                            id: heading
                            visible: row.headed
                            x: 10
                            width: parent.width - 20
                            height: Math.max(22, implicitHeight + 6)
                            verticalAlignment: Text.AlignVCenter
                            text: row.modelData.section || ""
                            color: Theme.secondaryLabelColor
                            font: Typography.subheadlineBold
                            elide: Text.ElideRight
                        }

                        Rectangle {
                            id: plate
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: Math.max(row.answer ? 52 : 44, labels.implicitHeight + 10)
                            radius: 10
                            color: row.selected ? Theme.systemBlue : (rowHover.containsMouse ? Theme.controlFillHover : "transparent")

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 10

                                SpotlightIcon { item: row.modelData; size: 30 }

                                ColumnLayout {
                                    id: labels
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 0
                                    Text {
                                        text: row.modelData.title || ""
                                        textFormat: Text.PlainText
                                        color: row.selected ? "#FFFFFF" : Theme.labelColor
                                        font: row.answer ? Typography.title2Bold : Typography.headline
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                    }
                                    Text {
                                        id: subtitle
                                        text: row.armed ? row.modelData.confirm : (row.modelData.subtitle || "")
                                        textFormat: Text.PlainText
                                        color: row.detailColor
                                        font: Typography.caption1
                                        wrapMode: row.armed ? Text.Wrap : Text.NoWrap
                                        maximumLineCount: row.armed ? 2 : 1
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                    }
                                }

                                // Without the preview pane the row itself says what Enter does.
                                Text {
                                    visible: row.selected && !preview.visible && row.answer && !root.copied
                                    text: "Enter to Copy"
                                    color: row.detailColor
                                    font: Typography.caption1
                                }
                                SpotlightCopied {
                                    shown: row.selected && root.copied
                                    color: "#FFFFFF"
                                }
                            }

                            MouseArea {
                                id: rowHover
                                anchors.fill: parent
                                hoverEnabled: true
                                // Results appearing under a still pointer must not steal the selection.
                                property point last: Qt.point(-1, -1)
                                onPositionChanged: (mouse) => {
                                    const p = mapToGlobal(mouse.x, mouse.y);
                                    if (last.x >= 0 && (p.x !== last.x || p.y !== last.y)) root.currentIndex = row.index;
                                    last = p;
                                }
                                onClicked: root.activate(row.index)
                            }
                        }
                    }
                }

                Item {
                    visible: root.filteredResults.length === 0
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 48, 360)
                        spacing: 8
                        Icon {
                            Layout.alignment: Qt.AlignHCenter
                            name: "search"
                            size: 28
                            color: Theme.tertiaryLabelColor
                        }
                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: root.activeFilter === "All" ? "No Results Found" : "No Results in " + root.activeFilter
                            font: Typography.headline
                            color: Theme.labelColor
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: root.activeFilter === "All" ? queryInput.text : "Press Tab to see everything"
                            textFormat: Text.PlainText
                            font: Typography.callout
                            color: Theme.secondaryLabelColor
                            elide: Text.ElideMiddle
                        }
                    }
                }

                Rectangle {
                    visible: preview.visible
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    color: Theme.separatorColor
                }

                SpotlightPreview {
                    id: preview
                    objectName: "spotlightPreview"
                    visible: root.previewFits && root.selection !== null
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    item: visible ? root.selection : null
                    copied: root.copied
                    armed: root.armed
                    onActivated: root.activate(root.currentIndex)
                }
            }
        }
    }
}

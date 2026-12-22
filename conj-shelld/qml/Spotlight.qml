import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as C

// SPEC §4.5 Quick Search: 680x54 capsule -> expands 680x430 (20 pt radius)
OverlayPanel {
    id: root
    sourceModel: ShellState.searchResults
    openDuration: Motion.quickSearchOpen
    closeDuration: Motion.quickSearchClose
    Keys.onEscapePressed: ShellState.spotlightVisible = false

    readonly property bool hasResults: filteredResults.length > 0
    property string activeFilter: "All"
    property int currentIndex: 0
    property bool previewExpanded: ShellState.quickLookVisible

    readonly property var filteredResults: {
        var all = root.displayedModel || [];
        if (activeFilter === "All") return all;
        var out = [];
        for (var i = 0; i < all.length; ++i) {
            var cat = (all[i].category || "");
            if (activeFilter === "Apps" && (cat === "Apps" || cat === "Applications")) out.push(all[i]);
            else if (activeFilter === "Files" && cat === "Files") out.push(all[i]);
            else if (activeFilter === "Settings" && cat.indexOf("Settings") >= 0) out.push(all[i]);
        }
        return out;
    }

    onFilteredResultsChanged: {
        if (currentIndex >= filteredResults.length) currentIndex = 0;
        if (filteredResults.length > 0) previewExpanded = true;
    }

    width: Math.min(680, parent ? parent.width - 32 : 680)
    height: Math.min(hasResults || queryInput.text !== "" ? 430 : 54, parent ? parent.height - 148 : 430)
    Behavior on height {
        enabled: root.open && !Appearance.reducedMotion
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
                        onTextChanged: {
                            if (!activeFocus) cursorPosition = 0;
                        }
                        onTextEdited: {
                            if (ShellState.searchQuery !== text) {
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

                        Keys.onUpPressed: root.currentIndex = Math.max(0, root.currentIndex - 1)
                        Keys.onDownPressed: root.currentIndex = Math.min(root.filteredResults.length - 1, root.currentIndex + 1)
                        Keys.onTabPressed: (ev) => {
                            ev.accepted = true;
                            root.previewExpanded = !root.previewExpanded;
                            if (root.previewExpanded) ShellState.openQuickLook(root.currentIndex);
                        }
                        Keys.onReturnPressed: {
                            if (root.filteredResults.length > 0) {
                                var origIdx = root.displayedModel.indexOf(root.filteredResults[root.currentIndex]);
                                ShellState.activateSearchResult(origIdx >= 0 ? origIdx : root.currentIndex);
                            }
                        }
                    }

                    // Quick category filter pills (64x30 condensed pills)
                    Flickable {
                        visible: root.height > 80
                        Layout.maximumWidth: Math.min(filterRow.implicitWidth, Math.round(root.width * 0.44))
                        Layout.preferredWidth: Layout.maximumWidth
                        Layout.preferredHeight: 28
                        contentWidth: filterRow.implicitWidth
                        contentHeight: 28
                        clip: true

                        Row {
                            id: filterRow
                            spacing: 4
                            Repeater {
                                model: ["All", "Apps", "Files", "Settings"]
                                delegate: Item {
                                    width: Math.max(54, Math.min(86, filterLabel.implicitWidth + 16))
                                    height: 28
                                    Rectangle {
                                        anchors.fill: parent; radius: 14
                                        color: root.activeFilter === modelData ? Theme.systemBlue
                                            : (Appearance.isDark ? Qt.rgba(1,1,1,0.09) : Qt.rgba(0,0,0,0.06))
                                    }
                                    Text {
                                        id: filterLabel
                                        width: Math.min(implicitWidth, parent.width - 8)
                                        anchors.centerIn: parent
                                        text: modelData
                                        color: root.activeFilter === modelData ? "#FFFFFF" : Theme.labelColor
                                        font: Typography.caption2
                                        elide: Text.ElideRight
                                        horizontalAlignment: Text.AlignHCenter
                                    }
                                    MouseArea { anchors.fill: parent; onClicked: root.activeFilter = modelData }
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

            // Expanded Two-Pane Body (Left Results + Right Quick Look Inspector)
            RowLayout {
                visible: root.height > 80
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                ListView {
                    id: resultsList
                    visible: root.filteredResults.length > 0
                    Layout.preferredWidth: root.previewExpanded ? Math.min(340, Math.round(root.width * 0.50)) : root.width
                    Layout.minimumWidth: 160
                    Layout.fillHeight: true
                    clip: true
                    topMargin: 8
                    bottomMargin: 8
                    leftMargin: 10
                    rightMargin: 10
                    spacing: 2
                    model: root.filteredResults
                    currentIndex: root.currentIndex

                    delegate: Item {
                        width: resultsList.width - 20
                        height: 44

                        readonly property bool selected: index === root.currentIndex
                        Rectangle {
                            anchors.fill: parent
                            radius: 10
                            color: selected ? Theme.systemBlue : (rowHover.containsMouse ? Theme.controlFillHover : "transparent")
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10

                            AppIcon {
                                width: 30; height: 30
                                appId: (modelData.category === "Apps" || modelData.category === "Top Hits" || modelData.category === "Applications") ? (modelData.id || "") : ""
                                iconName: modelData.icon || "applications"
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 0
                                Text {
                                    text: modelData.title || ""
                                    color: selected ? "#FFFFFF" : Theme.labelColor
                                    font: Typography.headline
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                }
                                Text {
                                    text: modelData.subtitle || ""
                                    color: selected ? Qt.rgba(1,1,1,0.80) : Theme.secondaryLabelColor
                                    font: Typography.caption1
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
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
                                if (last.x >= 0 && (p.x !== last.x || p.y !== last.y)) root.currentIndex = index;
                                last = p;
                            }
                            onClicked: {
                                root.currentIndex = index;
                                var origIdx = root.displayedModel.indexOf(modelData);
                                ShellState.activateSearchResult(origIdx >= 0 ? origIdx : index);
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
                            text: "No Results Found"
                            font: Typography.headline
                            color: Theme.labelColor
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: queryInput.text
                            font: Typography.callout
                            color: Theme.secondaryLabelColor
                            elide: Text.ElideMiddle
                        }
                    }
                }

                Rectangle {
                    visible: root.previewExpanded && root.filteredResults.length > 0
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    color: Theme.separatorColor
                }

                // Quick Look / Preview Pane (SPEC §4.5)
                Item {
                    visible: root.previewExpanded && root.filteredResults.length > 0
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    readonly property var cur: root.filteredResults.length > 0 && root.currentIndex < root.filteredResults.length
                        ? root.filteredResults[root.currentIndex] : null

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 10
                        visible: parent.cur !== null

                        AppIcon {
                            Layout.alignment: Qt.AlignHCenter
                            width: 72; height: 72
                            appId: parent.parent.cur ? (parent.parent.cur.id || "") : ""
                            iconName: parent.parent.cur ? (parent.parent.cur.icon || "applications") : "applications"
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: parent.parent.cur ? (parent.parent.cur.title || "") : ""
                            color: Theme.labelColor
                            font: Typography.title2Bold
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: parent.parent.cur ? (parent.parent.cur.subtitle || "") : ""
                            color: Theme.secondaryLabelColor
                            font: Typography.callout
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            elide: Text.ElideMiddle
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: Theme.separatorColor
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            text: parent.parent.cur ? (parent.parent.cur.previewDetail || parent.parent.cur.subtitle || "") : ""
                            color: Theme.secondaryLabelColor
                            font: Typography.callout
                            wrapMode: Text.Wrap
                            elide: Text.ElideRight
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Item { Layout.fillWidth: true }
                            C.Button {
                                text: "Open"
                                isDefault: true
                                sizeClass: "regular"
                                onClicked: {
                                    var origIdx = root.displayedModel.indexOf(root.filteredResults[root.currentIndex]);
                                    ShellState.activateSearchResult(origIdx >= 0 ? origIdx : root.currentIndex);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

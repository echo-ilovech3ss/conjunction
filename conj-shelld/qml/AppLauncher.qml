import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as C

// SPEC §4.5 App Launcher: 844x584 Clear Glass modal with 26 pt continuous corners
OverlayPanel {
    id: root
    sourceModel: ShellState.appCatalog
    openDuration: Motion.launcherOpen
    closeDuration: Motion.launcherClose
    fadeInDuration: Motion.launcherFadeIn
    closeEasing: Easing.OutQuad
    // The launcher contracts past its resting size on entry. Dismissal
    // continues inward. Reset the start size only once the fade finishes.
    property real launcherScale: open ? 1 : (opacity > 0 ? 0.94 : 1.10)
    scale: Appearance.reducedMotion ? 1 : launcherScale
    Behavior on launcherScale {
        id: zoom
        enabled: !Appearance.reducedMotion && zoom.targetValue !== 1.10
        NumberAnimation {
            duration: zoom.targetValue === 1 ? Motion.launcherOpen : Motion.launcherClose
            easing.type: Easing.BezierSpline
            easing.bezierCurve: zoom.targetValue === 1 ? Motion.curveLauncher : Motion.curvePanelClose
        }
    }
    Keys.onEscapePressed: ShellState.appLauncherVisible = false

    width: Math.min(844, parent ? parent.width - 32 : 844)
    height: Math.min(584, parent ? parent.height - 140 : 584)

    property string searchFilter: ""
    property string categoryFilter: "All"

    readonly property var filteredApps: {
        var list = root.displayedModel || [];
        var q = searchFilter.trim().toLowerCase();
        var cat = categoryFilter;
        var out = [];
        for (var i = 0; i < list.length; ++i) {
            var a = list[i];
            var catOk = (cat === "All") || (a.category === cat);
            var qOk = (q === "") || (a.name || "").toLowerCase().indexOf(q) >= 0 || (a.id || "").toLowerCase().indexOf(q) >= 0;
            if (catOk && qOk) out.push(a);
        }
        return out;
    }

    GlassSurface {
        anchors.fill: parent
        variant: "clear"
        cornerRadius: 26
        shadowPreset: "window"
        backdropItem: root.backdropItem
        compositorGlass: ShellState.layerShellMode && root.backdropItem === null
        compositorWindowTag: "overlay"
        compositorRegionId: "app-launcher"

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 24
            spacing: 18

            // Top Search + Category Bar
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Text {
                    text: "Applications"
                    color: Theme.labelColor
                    font: Typography.title2Bold
                }

                Item { Layout.fillWidth: true }

                Flickable {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredHeight: 30
                    contentWidth: catRow.implicitWidth
                    contentHeight: 30
                    clip: true

                    Row {
                        id: catRow
                        spacing: 6
                        Repeater {
                            model: ["All", "Windows Apps", "Utilities", "Internet", "Development", "Games", "System"]
                            delegate: Item {
                                width: Math.min(132, catTxt.implicitWidth + 22)
                                height: 28
                                Rectangle {
                                    anchors.fill: parent; radius: 14
                                    color: root.categoryFilter === modelData ? Theme.systemBlue
                                        : (Appearance.isDark ? Qt.rgba(1,1,1,0.10) : Qt.rgba(0,0,0,0.06))
                                }
                                Text {
                                    id: catTxt
                                    width: Math.min(implicitWidth, parent.width - 12)
                                    anchors.centerIn: parent
                                    text: modelData
                                    color: root.categoryFilter === modelData ? "#FFFFFF" : Theme.labelColor
                                    font: Typography.callout
                                    elide: Text.ElideRight
                                }
                                MouseArea { anchors.fill: parent; onClicked: root.categoryFilter = modelData }
                            }
                        }
                    }
                }

                C.SearchField {
                    focus: root.open
                    Keys.onEscapePressed: ShellState.appLauncherVisible = false
                    Layout.preferredWidth: Math.min(210, Math.round(root.width * 0.30))
                    Layout.minimumWidth: 110
                    placeholderText: "Search apps"
                    text: root.searchFilter
                    onTextChanged: root.searchFilter = text
                }
            }

            // Responsive App Grid
            GridView {
                id: appGrid
                Layout.fillWidth: true
                Layout.fillHeight: true
                readonly property int cols: Math.max(3, Math.min(6, Math.floor(Math.max(120, width) / 118)))
                cellWidth: Math.floor(width / cols)
                cellHeight: Math.round(112 * Math.max(1.0, Appearance.fontScale * 0.92))
                clip: true
                model: root.filteredApps

                delegate: Item {
                    width: appGrid.cellWidth
                    height: appGrid.cellHeight

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 6
                        radius: 16
                        color: tileHover.containsMouse
                            ? (Appearance.isDark ? Qt.rgba(1,1,1,0.12) : Qt.rgba(0,0,0,0.06))
                            : "transparent"
                    }

                    ColumnLayout {
                        width: Math.max(48, parent.width - 14)
                        anchors.centerIn: parent
                        spacing: 6

                        AppIcon {
                            Layout.alignment: Qt.AlignHCenter
                            width: 60; height: 60
                            appId: modelData.id || ""
                            iconName: modelData.icon || ""
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.fillWidth: true
                            Layout.maximumWidth: appGrid.cellWidth - 16
                            text: modelData.name || modelData.id
                            color: Theme.labelColor
                            font: Typography.subheadline
                            elide: Text.ElideRight
                            maximumLineCount: 2
                            wrapMode: Text.Wrap
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }

                    MouseArea {
                        id: tileHover
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            ShellState.appLauncherVisible = false;
                            if (modelData.isBundle && modelData.bundlePath) {
                                ShellState.launchBundle(modelData.bundlePath);
                            } else {
                                ShellState.focusApp(modelData.id);
                            }
                        }
                    }
                }
            }
        }
    }
}

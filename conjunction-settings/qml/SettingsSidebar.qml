import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import Conjunction.Design
import Conjunction.Controls as Controls

// SPEC §4.8 232 pt Glass Sidebar: SearchField, User Profile Row, 4 grouped Navigation sections
Item {
    id: root

    GlassSurface {
        anchors.fill: parent
        variant: "regular"
        cornerRadius: 0
        shadowPreset: "none"
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        // Top SearchField
        Controls.SearchField {
            Layout.fillWidth: true
            placeholderText: "Search"
            text: SettingsManager.searchQuery
            onTextChanged: SettingsManager.searchQuery = text
        }

        // User Profile Summary Row (click to customize profile photo)
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 54
            radius: Geometry.radiusSidebarPill
            color: profHover.hovered ? Theme.controlFillHover : "transparent"
            HoverHandler { id: profHover }
            TapHandler { onTapped: SystemInfo.pickAvatar() }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 10

                Rectangle {
                    width: 36; height: 36; radius: 18
                    color: Theme.accent
                    clip: true

                    Text {
                        visible: !SystemInfo.hasAvatar || sideAvatarImg.status !== Image.Ready
                        anchors.centerIn: parent
                        text: SystemInfo.userDisplayName.charAt(0).toUpperCase()
                        font: Typography.headline
                        color: "#FFFFFF"
                    }

                    Image {
                        id: sideAvatarImg
                        anchors.fill: parent
                        source: SystemInfo.hasAvatar ? SystemInfo.avatarSource : ""
                        fillMode: Image.PreserveAspectCrop
                        smooth: true
                        cache: false
                        visible: false
                    }

                    Rectangle {
                        id: sideAvatarMask
                        anchors.fill: parent
                        radius: 18
                        visible: false
                        layer.enabled: true
                    }

                    MultiEffect {
                        anchors.fill: parent
                        source: sideAvatarImg
                        maskEnabled: true
                        maskSource: sideAvatarMask
                        visible: SystemInfo.hasAvatar && sideAvatarImg.status === Image.Ready
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text { text: SystemInfo.userDisplayName; font: Typography.headline; color: Theme.labelColor; elide: Text.ElideRight; Layout.fillWidth: true }
                    Text { text: SystemInfo.userName + " • Local Account"; font: Typography.caption1; color: Theme.secondaryLabelColor; elide: Text.ElideRight; Layout.fillWidth: true }
                }
            }
        }

        // Grouped Navigation List
        ListView {
            id: navList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: SettingsManager.pages
            spacing: 2

            section.property: "section"
            section.criteria: ViewSection.FullString
            section.delegate: Item {
                width: navList.width
                height: 18
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    height: 1
                    color: Theme.separatorColor
                }
            }

            delegate: Rectangle {
                width: navList.width
                height: 32
                radius: Geometry.radiusSidebarPill

                property bool isSelected: (SettingsManager.activePage === modelData.id) && (SettingsManager.searchQuery.length === 0)
                color: isSelected ? Theme.systemBlue : (itemHover.hovered ? Theme.controlFillHover : "transparent")
                HoverHandler { id: itemHover }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 9

                    Image {
                        Layout.preferredWidth: 20
                        Layout.preferredHeight: 20
                        sourceSize: Qt.size(20, 20)
                        source: "image://icon/" + modelData.icon
                        fillMode: Image.PreserveAspectFit
                    }

                    Text {
                        Layout.fillWidth: true
                        text: modelData.title
                        font: isSelected ? Typography.headline : Typography.body
                        color: isSelected ? "#FFFFFF" : Theme.labelColor
                        elide: Text.ElideRight
                    }
                }

                TapHandler {
                    onTapped: {
                        if (modelData.kcm && modelData.kcm !== "") {
                            SettingsManager.openSystemModule(modelData.kcm, modelData.title);
                        } else {
                            SettingsManager.searchQuery = "";
                            SettingsManager.setActivePage(modelData.id);
                        }
                    }
                }
            }
        }
    }
}

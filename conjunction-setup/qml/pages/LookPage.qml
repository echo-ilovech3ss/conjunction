import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import "../components"

Page {
    id: page
    maxWidth: 640
    title: qsTr("Make it look the way you like")
    subtitle: qsTr("Changes show straight away.")

    component Heading: Label { font: Typography.title3SemiBold; Layout.topMargin: 2 }
    component PictureCard: ChoiceCard {
        id: pic
        property string picture: ""
        property string fallbackPicture: ""
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        implicitHeight: 98
        contentItem: ColumnLayout {
            spacing: 4
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 6
                Layout.bottomMargin: 0
                Image {
                    id: picImg
                    anchors.fill: parent
                    property bool triedFallback: false
                    source: triedFallback ? pic.fallbackPicture : pic.picture
                    sourceSize.width: 480
                    fillMode: Image.PreserveAspectCrop
                    clip: true
                    asynchronous: false
                    onStatusChanged: {
                        if (status === Image.Error && !triedFallback && pic.fallbackPicture !== "") {
                            triedFallback = true;
                        }
                    }
                }
                Icon { visible: pic.picture === ""; anchors.centerIn: parent; name: "plus"; size: 28; color: Theme.secondaryLabelColor }
            }
            Text {
                Layout.fillWidth: true
                Layout.bottomMargin: 6
                horizontalAlignment: Text.AlignHCenter
                text: pic.text
                font: Typography.body
                color: Theme.labelColor
                elide: Text.ElideRight
            }
        }
    }

    function setMode(mode) {
        var matching = Setup.wallpaperPreset === "cosmic-dark" || Setup.wallpaperPreset === "cosmic-light";
        Setup.appearanceMode = mode;
        if (matching) Setup.wallpaperPreset = "cosmic-" + mode;
    }

    Heading { text: qsTr("Light or dark") }
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Repeater {
            model: [ { id: "light", name: qsTr("Light"), bg: "#F2F2F4", bar: "#FFFFFF", ink: "#3A3A3C" },
                     { id: "dark", name: qsTr("Dark"), bg: "#1E1E20", bar: "#323236", ink: "#E5E5EA" } ]
            delegate: ChoiceCard {
                id: modeCard
                required property var modelData
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitHeight: 56
                selected: Setup.appearanceMode === modelData.id
                text: modelData.name
                onClicked: page.setMode(modelData.id)
                contentItem: RowLayout {
                    spacing: 14
                    Rectangle {
                        Layout.leftMargin: 14
                        implicitWidth: 64; implicitHeight: 44; radius: 6
                        color: modeCard.modelData.bg
                        border.color: Theme.separatorColor
                        Rectangle { x: 6; y: 6; width: 52; height: 10; radius: 3; color: modeCard.modelData.bar }
                        Rectangle { x: 6; y: 22; width: 38; height: 4; radius: 2; color: modeCard.modelData.ink }
                        Rectangle { x: 6; y: 31; width: 28; height: 4; radius: 2; color: modeCard.modelData.ink; opacity: 0.6 }
                    }
                    Text { Layout.fillWidth: true; text: modeCard.modelData.name; font: Typography.title3SemiBold; color: Theme.labelColor }
                }
            }
        }
    }

    Heading { visible: Setup.textSizeAvailable; text: qsTr("Size of text and buttons") }
    RowLayout {
        visible: Setup.textSizeAvailable
        Layout.fillWidth: true
        spacing: 12
        Repeater {
            model: [ { id: "normal", name: qsTr("Normal"), px: 18 }, { id: "larger", name: qsTr("Larger"), px: 24 },
                     { id: "largest", name: qsTr("Largest"), px: 31 } ]
            delegate: ChoiceCard {
                id: sizeCard
                required property var modelData
                visible: Setup.textSizes.indexOf(modelData.id) >= 0
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitHeight: 62
                selected: Setup.textSize === modelData.id
                text: modelData.name
                onClicked: Setup.setTextSize(modelData.id)
                contentItem: ColumnLayout {
                    spacing: 0
                    Text {
                        Layout.fillWidth: true; Layout.fillHeight: true
                        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                        text: "Aa"; font.family: Typography.sansDisplayFamily; font.pixelSize: sizeCard.modelData.px
                        font.weight: Font.DemiBold; color: Theme.labelColor
                    }
                    Text {
                        Layout.fillWidth: true; Layout.bottomMargin: 10
                        horizontalAlignment: Text.AlignHCenter
                        text: sizeCard.modelData.name; font: Typography.title3; color: Theme.labelColor
                    }
                }
            }
        }
    }

    Heading { text: qsTr("Background picture") }
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        PictureCard {
            text: qsTr("Night")
            picture: "file:///usr/share/wallpapers/Conjunction/conjunction-dark.jpg"
            fallbackPicture: "file:///usr/share/wallpapers/Conjunction/conjunction-dark.svg"
            selected: Setup.wallpaperPreset === "cosmic-dark"
            onClicked: Setup.wallpaperPreset = "cosmic-dark"
        }
        PictureCard {
            text: qsTr("Day")
            picture: "file:///usr/share/wallpapers/Conjunction/conjunction-light.jpg"
            fallbackPicture: "file:///usr/share/wallpapers/Conjunction/conjunction-light.svg"
            selected: Setup.wallpaperPreset === "cosmic-light"
            onClicked: Setup.wallpaperPreset = "cosmic-light"
        }
        PictureCard {
            text: qsTr("My own photo…")
            picture: Setup.customWallpaperPath !== "" ? "file://" + Setup.customWallpaperPath : ""
            selected: Setup.wallpaperPreset === "custom"
            onClicked: Setup.pickCustomWallpaper()
        }
    }

    Heading { text: qsTr("Highlight colour") }
    RowLayout {
        Layout.alignment: Qt.AlignLeft
        spacing: 12
        Repeater {
            model: [ { id: "blue", name: qsTr("Blue"), hex: "#007AFF" }, { id: "teal", name: qsTr("Teal"), hex: "#00C3D0" },
                     { id: "purple", name: qsTr("Purple"), hex: "#CB30E0" }, { id: "green", name: qsTr("Green"), hex: "#34C759" },
                     { id: "pink", name: qsTr("Pink"), hex: "#FF2D55" }, { id: "amber", name: qsTr("Orange"), hex: "#E08E2B" },
                     { id: "graphite", name: qsTr("Grey"), hex: "#8E8E93" } ]
            delegate: ChoiceCard {
                id: dot
                required property var modelData
                implicitWidth: 40; implicitHeight: 40
                selected: Setup.accentColor === modelData.id
                text: modelData.name
                onClicked: Setup.accentColor = modelData.id
                background: Rectangle {
                    radius: 20
                    color: "transparent"
                    border.width: dot.selected ? 3 : 0
                    border.color: dot.modelData.hex
                    Rectangle {
                        anchors.fill: parent; anchors.margins: 6; radius: width / 2; color: dot.modelData.hex
                        Icon { visible: dot.selected; anchors.centerIn: parent; name: "check"; size: 18; color: "#FFFFFF" }
                    }
                }
            }
        }
    }
}

import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as Controls
import "../components"

Page {
    id: page
    maxWidth: 480
    title: qsTr("About you")
    subtitle: qsTr("Your name and picture appear when you sign in.")
    readonly property string initial: Setup.displayName.charAt(0).toUpperCase()

    Rectangle {
        Layout.alignment: Qt.AlignHCenter
        implicitWidth: 112; implicitHeight: 112; radius: 56
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#5EAEEB" }
            GradientStop { position: 1.0; color: "#234982" }
        }
        Accessible.role: Accessible.Graphic
        Accessible.name: Setup.hasAvatar ? qsTr("Your picture") : qsTr("No picture yet. Your initial is shown instead.")
        Text {
            visible: !Setup.hasAvatar
            anchors.centerIn: parent
            text: page.initial
            font.family: Typography.sansDisplayFamily
            font.pixelSize: 46
            font.weight: Font.DemiBold
            color: "#FFFFFF"
        }
        Image {
            anchors.fill: parent
            source: Setup.avatarSource
            sourceSize: Qt.size(224, 224)
            cache: false
        }
    }
    RowLayout {
        Layout.alignment: Qt.AlignHCenter
        spacing: 12
        SetupButton { text: qsTr("Choose a photo…"); onClicked: Setup.pickAvatarFile() }
        SetupButton { visible: Setup.hasAvatar; text: qsTr("Remove picture"); onClicked: Setup.clearAvatar() }
    }

    Label { text: qsTr("Or pick a colour"); horizontalAlignment: Text.AlignHCenter; font: Typography.body; color: Theme.secondaryLabelColor }
    RowLayout {
        Layout.alignment: Qt.AlignHCenter
        spacing: 14
        Repeater {
            model: [
                { name: qsTr("Navy"), top: "#132B57", bottom: "#090F1E" },
                { name: qsTr("Sky blue"), top: "#5EAEEB", bottom: "#234982" },
                { name: qsTr("Purple"), top: "#6D28D9", bottom: "#240C47" },
                { name: qsTr("Grey"), top: "#3A3D42", bottom: "#16181B" },
                { name: qsTr("Teal"), top: "#0D9488", bottom: "#0F292E" },
                { name: qsTr("Raspberry"), top: "#9D174D", bottom: "#3B071E" }
            ]
            delegate: ChoiceCard {
                id: swatch
                required property var modelData
                required property int index
                implicitWidth: 44; implicitHeight: 44
                selected: Setup.hasAvatar && Setup.selectedPresetAvatar === String(index)
                text: modelData.name
                onClicked: Setup.selectPresetAvatar(index)
                background: Rectangle {
                    radius: 22
                    color: "transparent"
                    border.width: swatch.selected ? 3 : 0
                    border.color: Theme.accent
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 5
                        radius: width / 2
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: swatch.modelData.top }
                            GradientStop { position: 1.0; color: swatch.modelData.bottom }
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.topMargin: 6
        spacing: 6
        Label { text: qsTr("Your name"); font: Typography.title3SemiBold }
        SetupTextField {
            Layout.fillWidth: true
            maximumLength: 80
            text: Setup.displayName
            Accessible.name: qsTr("Your name")
            onTextEdited: Setup.displayName = text
            onAccepted: nextItemInFocusChain().forceActiveFocus(Qt.TabFocusReason)
        }
    }
}

import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as Controls

RowLayout {
    id: row
    property string title: ""
    property string description: ""
    property bool checked: false
    signal toggled(bool on)

    Layout.fillWidth: true
    spacing: 16

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2
        Label { text: row.title }
        Label { visible: text !== ""; text: row.description; font: Typography.body; color: Theme.secondaryLabelColor }
    }
    Controls.Switch {
        id: sw
        checked: row.checked
        Accessible.role: Accessible.CheckBox
        Accessible.name: row.title
        Accessible.description: row.description
        onToggled: row.toggled(checked)
        KeyRing { control: sw; radius: height / 2 }
    }
}

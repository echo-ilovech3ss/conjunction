import QtQuick
import QtQuick.Templates as T
import Conjunction.Design

// A big clickable choice. Works with mouse, Tab + Space/Return, and screen readers.
T.AbstractButton {
    id: card
    property bool selected: false
    property bool multiple: false      // true = tick box, false = pick one
    property string description: ""

    activeFocusOnTab: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: multiple ? Accessible.CheckBox : Accessible.RadioButton
    Accessible.name: text
    Accessible.description: description
    Accessible.checkable: true
    Accessible.checked: selected
    Accessible.focusable: true
    Accessible.onPressAction: card.clicked()
    Accessible.onToggleAction: card.clicked()

    Keys.onReturnPressed: card.clicked()
    Keys.onEnterPressed: card.clicked()

    background: Rectangle {
        radius: 14
        opacity: card.enabled ? 1 : 0.6
        color: card.selected
            ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Theme.isDark ? 0.18 : 0.10)
            : (card.hovered && card.enabled ? Theme.controlFillHover : (Theme.isDark ? Qt.rgba(1, 1, 1, 0.05) : "#FFFFFF"))
        border.color: card.selected ? Theme.accent : Theme.separatorColor
        border.width: card.selected ? 2 : 1
    }
    KeyRing { control: card; radius: 18 }
}

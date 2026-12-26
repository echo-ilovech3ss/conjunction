import QtQuick
import QtQuick.VirtualKeyboard
import QtQuick.VirtualKeyboard.Styles

// Conjunction glass keys for Qt Virtual Keyboard. Function keys use words, so no icon files are needed.
KeyboardStyle {
    id: glass

    // "config" is SDDM's theme.conf, a context property of the greeter.
    readonly property bool light: typeof config !== "undefined" && config
        && String(config["appearance"]).toLowerCase() === "light"
    readonly property color ink: light ? "#111827" : "#FFFFFF"
    readonly property color sheet: light ? "#F3F5F9" : "#23262E"

    keyboardDesignWidth: 2560
    keyboardDesignHeight: 800
    keyboardRelativeLeftMargin: 6 / keyboardDesignWidth
    keyboardRelativeRightMargin: 6 / keyboardDesignWidth
    keyboardRelativeTopMargin: 6 / keyboardDesignHeight
    keyboardRelativeBottomMargin: 6 / keyboardDesignHeight

    // OnScreenKeyboard.qml draws the glass panel behind the keys.
    keyboardBackground: Item {}

    keyPanel: GlassKey { light: glass.light; unit: glass.scaleHint }
    backspaceKeyPanel: GlassKey { label: qsTr("delete"); functionKey: true; light: glass.light; unit: glass.scaleHint }
    enterKeyPanel: GlassKey { label: qsTr("return"); functionKey: true; accent: true; light: glass.light; unit: glass.scaleHint }
    hideKeyPanel: GlassKey { label: qsTr("hide"); functionKey: true; light: glass.light; unit: glass.scaleHint }
    shiftKeyPanel: GlassKey {
        label: InputContext.capsLockActive ? qsTr("CAPS") : qsTr("shift")
        functionKey: true
        accent: InputContext.capsLockActive || InputContext.shiftActive
        light: glass.light
        unit: glass.scaleHint
    }
    spaceKeyPanel: GlassKey { label: qsTr("space"); functionKey: true; light: glass.light; unit: glass.scaleHint }
    symbolKeyPanel: GlassKey { functionKey: true; light: glass.light; unit: glass.scaleHint }
    modeKeyPanel: GlassKey { functionKey: true; light: glass.light; unit: glass.scaleHint }
    languageKeyPanel: GlassKey {
        label: String(InputContext.locale).substring(0, 2).toUpperCase()
        functionKey: true
        light: glass.light
        unit: glass.scaleHint
    }

    // No enlarged key preview: it would show the password to anyone watching.
    characterPreviewDelegate: Item { property string text }
    navigationHighlight: Item {}

    alternateKeysListItemWidth: 120 * scaleHint
    alternateKeysListItemHeight: 150 * scaleHint
    alternateKeysListDelegate: Item {
        id: alternate
        width: glass.alternateKeysListItemWidth
        height: glass.alternateKeysListItemHeight
        Text {
            anchors.centerIn: parent
            text: model.text
            color: alternate.ListView.isCurrentItem ? "#FFFFFF" : glass.ink
            font.family: "Inter"
            font.pixelSize: 56 * glass.scaleHint
        }
    }
    alternateKeysListHighlight: Rectangle { color: "#2563EB"; radius: 16 * glass.scaleHint }
    alternateKeysListBackground: Rectangle { color: glass.sheet; radius: 20 * glass.scaleHint }

    // Off by default, and then the key silently steps through every language instead.
    languagePopupListEnabled: true
    languageListDelegate: SelectionListItem {
        id: language
        width: languageName.implicitWidth + 80 * glass.scaleHint
        height: 92 * glass.scaleHint
        Text {
            id: languageName
            anchors.left: parent.left
            anchors.leftMargin: 40 * glass.scaleHint
            anchors.verticalCenter: parent.verticalCenter
            text: language.ListView.view.model.get(index).displayName
            color: language.ListView.isCurrentItem ? "#FFFFFF" : glass.ink
            font.family: "Inter"
            font.pixelSize: 40 * glass.scaleHint
        }
    }
    languageListHighlight: Rectangle { color: "#2563EB"; radius: 16 * glass.scaleHint }
    languageListBackground: Rectangle { color: glass.sheet; radius: 20 * glass.scaleHint }
}

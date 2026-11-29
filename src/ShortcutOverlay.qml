import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Popup {
    id: root
    anchors.centerIn: Overlay.overlay
    width: Math.min(540, parent ? parent.width - 48 : 540)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    padding: 24

    background: Rectangle {
        color: theme.surfaceDialog
        border.color: theme.borderStrong
        border.width: 1
        radius: theme.radius
    }

    readonly property var shortcuts: [
        { keys: "Space / Ctrl+Space", desc: qsTr("Play or stop full script preview") },
        { keys: "Shift+Space", desc: qsTr("Play from selected line to end") },
        { keys: "Ctrl+Enter", desc: qsTr("Play selected line") },
        { keys: "Ctrl+I", desc: qsTr("Paste or import a script") },
        { keys: "Ctrl+L", desc: qsTr("Add a new line after selection") },
        { keys: "Ctrl+D", desc: qsTr("Duplicate selected line") },
        { keys: "Alt+S", desc: qsTr("Cycle speaker for selected line") },
        { keys: "Ctrl+Shift+↑ / ↓", desc: qsTr("Move selected line up or down") },
        { keys: "Ctrl+F", desc: qsTr("Find text in script") },
        { keys: "Ctrl+O", desc: qsTr("Open project (.parlocue, .recite, or .txt)") },
        { keys: "Ctrl+S / Ctrl+Shift+S", desc: qsTr("Save / Save As") },
        { keys: "Ctrl+E", desc: qsTr("Export combined MP3, clips, or subtitles") },
        { keys: "Ctrl+Z / Ctrl+Shift+Z", desc: qsTr("Undo / Redo") },
        { keys: "Esc", desc: qsTr("Cancel active audio generation or close bar") },
        { keys: "? / F1", desc: qsTr("Show or hide keyboard shortcuts") },
        { keys: "Q / Ctrl+Q", desc: qsTr("Quit ParloCue") }
    ]

    contentItem: ColumnLayout {
        spacing: 16

        RowLayout {
            Layout.fillWidth: true
            Label {
                text: qsTr("Keyboard Shortcuts")
                font.pixelSize: 18
                font.bold: true
                color: theme.textPrimary
                Layout.fillWidth: true
            }
            Button {
                text: qsTr("Close")
                flat: true
                Material.roundedScale: theme.radius
                onClicked: root.close()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 8

            Repeater {
                model: root.shortcuts
                delegate: RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        Layout.preferredWidth: 168
                        Layout.preferredHeight: 28
                        color: theme.surfacePill
                        border.color: theme.borderStrong
                        border.width: 1
                        radius: Math.min(4, theme.radius)

                        Label {
                            anchors.centerIn: parent
                            text: modelData.keys
                            font.pixelSize: 12
                            font.family: "monospace"
                            color: theme.accentText
                        }
                    }

                    Label {
                        text: modelData.desc
                        font.pixelSize: 13
                        color: theme.textSecondary
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }
}

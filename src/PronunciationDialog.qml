import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: root
    anchors.centerIn: Overlay.overlay
    width: Math.min(620, parent ? parent.width - 48 : 620)
    height: Math.min(540, parent ? parent.height - 48 : 540)
    modal: true
    title: qsTr("Pronunciation Dictionary")
    Material.roundedScale: theme.radius

    property bool projectScope: false

    onOpened: {
        matchField.text = ""
        replacementField.text = ""
        matchField.forceActiveFocus()
    }

    background: Rectangle {
        color: theme.surfaceDialog
        border.color: theme.borderStrong
        border.width: 1
        radius: theme.radius
    }

    function submitRule() {
        const m = matchField.text.trim()
        const r = replacementField.text.trim()
        if (!m || !r) return
        backend.addPronunciationRule(root.projectScope, m, r, wholeWordCheck.checked)
        matchField.text = ""
        replacementField.text = ""
        matchField.forceActiveFocus()
    }

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            text: qsTr("Override how acronyms, names, or technical terms are spoken. Applied only during TTS synthesis — your script text and exported subtitles remain unchanged.")
            wrapMode: Text.Wrap
            font.pixelSize: 12
            color: theme.textMuted
            Layout.fillWidth: true
        }

        // Scope Switcher
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Button {
                text: qsTr("Global (%1)").arg(backend.globalPronunciations.length)
                flat: root.projectScope
                highlighted: !root.projectScope
                Material.roundedScale: Math.min(4, theme.radius)
                onClicked: root.projectScope = false
            }

            Button {
                text: qsTr("This Project (%1)").arg(backend.projectPronunciations.length)
                flat: !root.projectScope
                highlighted: root.projectScope
                Material.roundedScale: Math.min(4, theme.radius)
                onClicked: root.projectScope = true
            }

            Item { Layout.fillWidth: true }

            Label {
                text: root.projectScope
                    ? qsTr("Saved inside this .parlocue file (overrides global)")
                    : qsTr("Applies across all projects")
                font.pixelSize: 11
                color: theme.textDim
            }
        }

        // Add New Rule Row
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            TextField {
                id: matchField
                Layout.fillWidth: true
                Layout.preferredWidth: 160
                placeholderText: qsTr("Term (e.g. TOEFL)")
                font.pixelSize: 13
                selectByMouse: true
                Material.roundedScale: Math.min(4, theme.radius)
                onAccepted: replacementField.forceActiveFocus()
            }

            Label {
                text: "→"
                font.pixelSize: 14
                color: theme.textMuted
            }

            TextField {
                id: replacementField
                Layout.fillWidth: true
                Layout.preferredWidth: 200
                placeholderText: qsTr("Spoken as (e.g. toh-full)")
                font.pixelSize: 13
                selectByMouse: true
                Material.roundedScale: Math.min(4, theme.radius)
                onAccepted: root.submitRule()
            }

            CheckBox {
                id: wholeWordCheck
                text: qsTr("Whole word")
                checked: true
            }

            Button {
                text: qsTr("Add")
                highlighted: true
                enabled: matchField.text.trim().length > 0 && replacementField.text.trim().length > 0
                Material.roundedScale: Math.min(4, theme.radius)
                onClicked: root.submitRule()
            }
        }

        // Rules List
        ListView {
            id: rulesList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: root.projectScope ? backend.projectPronunciations : backend.globalPronunciations

            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: Rectangle {
                width: rulesList.width - 8
                height: 44
                radius: Math.min(4, theme.radius)
                color: theme.surfaceCard
                border.color: theme.border
                border.width: 1

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 8
                    spacing: 10

                    Label {
                        text: modelData.match
                        font.pixelSize: 13
                        font.bold: true
                        color: theme.textPrimary
                    }

                    Label {
                        text: "→"
                        font.pixelSize: 13
                        color: theme.textMuted
                    }

                    Label {
                        text: modelData.replacement
                        font.pixelSize: 13
                        color: theme.accentText
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Rectangle {
                        visible: modelData.wholeWord
                        color: theme.surfacePill
                        radius: Math.min(4, theme.radius)
                        Layout.preferredHeight: 22
                        Layout.preferredWidth: wwLbl.implicitWidth + 10
                        Label {
                            id: wwLbl
                            anchors.centerIn: parent
                            text: qsTr("Whole word")
                            font.pixelSize: 10
                            color: theme.textMuted
                        }
                    }

                    Button {
                        text: "×"
                        flat: true
                        Layout.preferredWidth: 30
                        Layout.preferredHeight: 30
                        onClicked: backend.removePronunciationRule(root.projectScope, index)
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                visible: rulesList.count === 0
                text: root.projectScope
                    ? qsTr("No project-specific pronunciation rules yet.")
                    : qsTr("No global pronunciation rules yet.")
                color: theme.textMuted
                font.pixelSize: 13
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Close")
                flat: true
                Material.roundedScale: theme.radius
                onClicked: root.close()
            }
        }
    }
}

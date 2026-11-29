import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: root
    anchors.centerIn: Overlay.overlay
    width: Math.min(980, parent ? parent.width - 48 : 980)
    height: Math.min(840, parent ? parent.height - 48 : 840)
    modal: true
    padding: 0
    Material.roundedScale: theme.radius

    property url manualUrl

    onOpened: {
        manualUrl = backend.manualPdfUrl()
        if (!pdfLoader.active)
            pdfLoader.active = true
        else if (pdfLoader.item)
            pdfLoader.item.fitToViewportWidth()
    }

    background: Rectangle {
        color: theme.surfaceDialog
        border.color: theme.borderStrong
        border.width: 1
        radius: theme.radius
    }

    contentItem: ColumnLayout {
        spacing: 0

        // Header / PDF Controls Bar
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 50
            color: theme.surfaceBar
            border.color: theme.border
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 10
                spacing: 8

                Label {
                    text: qsTr("ParloCue™ User Manual")
                    font.pixelSize: 15
                    font.bold: true
                    color: theme.textPrimary
                }

                Item { Layout.fillWidth: true }

                // Page navigation
                RowLayout {
                    visible: pdfLoader.status === Loader.Ready && pdfLoader.item && pdfLoader.item.pageCount > 0
                    spacing: 4

                    Button {
                        text: "‹"
                        flat: true
                        implicitWidth: 30
                        implicitHeight: 30
                        topInset: 0; bottomInset: 0; leftPadding: 0; rightPadding: 0
                        enabled: pdfLoader.item ? pdfLoader.item.currentPage > 0 : false
                        onClicked: if (pdfLoader.item) pdfLoader.item.goPrev()
                    }

                    Label {
                        text: pdfLoader.item
                            ? qsTr("Page %1 / %2")
                                  .arg(Math.max(1, pdfLoader.item.currentPage + 1))
                                  .arg(pdfLoader.item.pageCount)
                            : ""
                        font.pixelSize: 12
                        font.family: "monospace"
                        color: theme.textSecondary
                    }

                    Button {
                        text: "›"
                        flat: true
                        implicitWidth: 30
                        implicitHeight: 30
                        topInset: 0; bottomInset: 0; leftPadding: 0; rightPadding: 0
                        enabled: pdfLoader.item ? (pdfLoader.item.currentPage + 1 < pdfLoader.item.pageCount) : false
                        onClicked: if (pdfLoader.item) pdfLoader.item.goNext()
                    }
                }

                Rectangle {
                    visible: pdfLoader.status === Loader.Ready
                    width: 1
                    height: 20
                    color: theme.border
                }

                // Zoom controls
                RowLayout {
                    visible: pdfLoader.status === Loader.Ready
                    spacing: 4

                    Button {
                        text: "−"
                        flat: true
                        implicitWidth: 28
                        implicitHeight: 30
                        topInset: 0; bottomInset: 0; leftPadding: 0; rightPadding: 0
                        onClicked: if (pdfLoader.item) pdfLoader.item.zoomOut()
                    }

                    Label {
                        text: pdfLoader.item ? (Math.round(pdfLoader.item.zoomFactor * 100) + "%") : "100%"
                        font.pixelSize: 12
                        font.family: "monospace"
                        color: theme.textSecondary
                        Layout.preferredWidth: 44
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Button {
                        text: "+"
                        flat: true
                        implicitWidth: 28
                        implicitHeight: 30
                        topInset: 0; bottomInset: 0; leftPadding: 0; rightPadding: 0
                        onClicked: if (pdfLoader.item) pdfLoader.item.zoomIn()
                    }

                    Button {
                        text: qsTr("Fit")
                        flat: true
                        implicitHeight: 30
                        topInset: 0; bottomInset: 0
                        font.pixelSize: 12
                        onClicked: if (pdfLoader.item) pdfLoader.item.fitToViewportWidth()
                    }
                }

                Rectangle {
                    width: 1
                    height: 20
                    color: theme.border
                }

                Button {
                    text: qsTr("Open External")
                    flat: true
                    implicitHeight: 32
                    topInset: 0; bottomInset: 0
                    font.pixelSize: 12
                    Material.roundedScale: Math.min(4, theme.radius)
                    onClicked: backend.openManualExternally()
                }

                Button {
                    text: qsTr("Close")
                    flat: true
                    implicitHeight: 32
                    topInset: 0; bottomInset: 0
                    Material.roundedScale: Math.min(4, theme.radius)
                    onClicked: root.close()
                }
            }
        }

        // Embedded PDF Surface
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: theme.bgBottom
            clip: true

            Loader {
                id: pdfLoader
                anchors.fill: parent
                active: false
                source: "qrc:/PdfViewerPane.qml"
                onLoaded: {
                    if (item)
                        item.sourceUrl = Qt.binding(function() { return root.manualUrl })
                }
            }

            ColumnLayout {
                anchors.centerIn: parent
                visible: pdfLoader.status === Loader.Error
                spacing: 12

                Label {
                    text: qsTr("Embedded PDF viewer is not available on this system.")
                    font.pixelSize: 14
                    font.bold: true
                    color: theme.textPrimary
                    Layout.alignment: Qt.AlignHCenter
                }

                Label {
                    text: qsTr("Click below to open the bundled ParloCue User Manual in your default PDF viewer.")
                    font.pixelSize: 12
                    color: theme.textMuted
                    Layout.alignment: Qt.AlignHCenter
                }

                Button {
                    text: qsTr("Open User Manual PDF")
                    highlighted: true
                    Layout.alignment: Qt.AlignHCenter
                    Material.roundedScale: theme.radius
                    onClicked: backend.openManualExternally()
                }
            }
        }
    }
}

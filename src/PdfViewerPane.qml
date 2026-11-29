import QtQuick
import QtQuick.Pdf

Item {
    id: pane
    property url sourceUrl
    readonly property int pageCount: doc.pageCount
    readonly property int currentPage: view.currentPage
    readonly property real zoomFactor: view.renderScale
    property bool autoFitWidth: true

    function fitToViewportWidth() {
        if (doc.status === PdfDocument.Ready && pane.width > 80) {
            autoFitWidth = true
            view.scaleToWidth(pane.width - 36, pane.height)
        }
    }

    function zoomIn() {
        autoFitWidth = false
        view.renderScale = Math.min(3.0, view.renderScale * 1.15)
    }

    function zoomOut() {
        autoFitWidth = false
        view.renderScale = Math.max(0.5, view.renderScale / 1.15)
    }

    function goPrev() {
        if (view.currentPage > 0)
            view.goToPage(view.currentPage - 1)
    }

    function goNext() {
        if (view.currentPage + 1 < doc.pageCount)
            view.goToPage(view.currentPage + 1)
    }

    PdfDocument {
        id: doc
        source: pane.sourceUrl
        onStatusChanged: {
            if (status === PdfDocument.Ready)
                fitTimer.restart()
        }
    }

    Timer {
        id: fitTimer
        interval: 40
        onTriggered: pane.fitToViewportWidth()
    }

    onWidthChanged: {
        if (autoFitWidth && doc.status === PdfDocument.Ready)
            fitTimer.restart()
    }

    PdfMultiPageView {
        id: view
        anchors.fill: parent
        document: doc
    }
}

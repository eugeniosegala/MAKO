import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    property string title
    property string description
    property string experimentalLabel: ""
    property bool compactRestartMarker: false
    // An optional setting's "(Optional)" qualifier, drawn small like the restart marker.
    property bool compactOptionalMarker: false
    // A notice about this setting's current choice, shown beside its control.
    property string notice: ""
    property bool noticeIsWarning: true
    // The width the control column asks for; a wide control such as Partitioned's split can ask for more.
    property real controlPreferredWidth: Math.max(160, Math.min(280, root.width * 0.4))
    // 1 for a row that another row's choice reveals, 2 for one revealed by such a row. Revealed rows sit in a
    // tinted band with one guide per level, indented under the row that reveals them, so they read as its options.
    property int revealDepth: 0
    readonly property color revealColor: "#83bff0"
    // One guide per level: MAKO's blue for the first, the purple of generated frames for the second, as in
    // MAKO Decky.
    readonly property var revealGuideColors: [Qt.rgba(0.514, 0.749, 0.941, 0.6), Qt.rgba(0.663, 0.545, 0.847, 0.75)]
    readonly property int revealIndent: 12
    default property alias content: inner.children

    function escapeRichText(value) {
        return value
            .replace(/&/g, "&amp;")
            .replace(/</g, "&lt;")
            .replace(/>/g, "&gt;")
            .replace(/\"/g, "&quot;");
    }

    function formattedTitle(value) {
        const match = /^(.*?)(\s*)(\([^()]+\)|（[^（）]+）)$/.exec(value);
        if (!match)
            return escapeRichText(value);

        const separator = match[2].length > 0 ? "&nbsp;" : "";
        return escapeRichText(match[1])
            + separator
            + '<span style="font-size: 72%; font-weight: normal;">'
            + escapeRichText(match[3])
            + "</span>";
    }

    id: root
    Layout.fillWidth: true
    // Report the columns' minimum widths, not the row's: the row's preferred widths follow this entry's own width, so
    // binding to them would let every relayout change the width the parent gives back.
    implicitWidth: 120 + row.spacing + 160 + row.x
    implicitHeight: row.implicitHeight

    // The band reaches half the group's row spacing above and below, so consecutive revealed rows join up.
    Rectangle {
        objectName: "group_entry_reveal_band"
        visible: root.revealDepth > 0
        x: -6
        y: -6
        width: root.width + 12
        height: root.height + 12
        color: Qt.rgba(root.revealColor.r, root.revealColor.g, root.revealColor.b, 0.05 * root.revealDepth)
    }
    Repeater {
        model: root.revealDepth
        Rectangle {
            required property int index
            objectName: "group_entry_reveal_guide"
            x: -6 + index * root.revealIndent
            y: -6
            width: 3
            height: root.height + 12
            color: root.revealGuideColors[Math.min(index, root.revealGuideColors.length - 1)]
        }
    }

    // The row takes the entry's width and keeps its own height. Filling the entry's height too would feed each
    // wrapped-text relayout back into the row through the entry's implicit height, which Qt 6.2 aborts as a polish
    // loop.
    RowLayout {
        id: row
        x: root.revealDepth * root.revealIndent
        width: root.width - x
        spacing: 12

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 120

            Label {
                Layout.fillWidth: true
                text: root.compactRestartMarker || root.compactOptionalMarker
                    ? root.formattedTitle(root.title)
                    : root.title
                textFormat: root.compactRestartMarker || root.compactOptionalMarker ? Text.RichText : Text.PlainText
                font.bold: true
                wrapMode: Text.Wrap
            }

            Label {
                visible: root.experimentalLabel.length > 0
                text: root.experimentalLabel
                textFormat: Text.PlainText
                font.pixelSize: 10
                font.bold: true
                font.capitalization: Font.AllUppercase
                leftPadding: 6
                rightPadding: 6
                topPadding: 2
                bottomPadding: 2
                background: Rectangle {
                    radius: height / 2
                    color: Qt.rgba(0.96, 0.64, 0.35, 0.16)
                    border.color: Qt.rgba(0.96, 0.64, 0.35, 0.5)
                }
            }

            Label {
                Layout.fillWidth: true
                text: root.description
                wrapMode: Text.Wrap
                font.pixelSize: 10
                color: Qt.rgba(
                    palette.text.r,
                    palette.text.g,
                    palette.text.b,
                    0.7
                )
            }

            Label {
                objectName: "group_entry_notice"
                Layout.fillWidth: true
                visible: root.notice.length > 0
                text: root.notice
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                font.pixelSize: 11
                // The app's warning colour, as the Remote Play attention message.
                color: root.noticeIsWarning ? "#f4a259" : palette.text
            }
        }

        ColumnLayout {
            id: inner
            Layout.fillWidth: true
            Layout.minimumWidth: 160
            Layout.preferredWidth: root.controlPreferredWidth
            Layout.maximumWidth: Math.max(160, root.width * 0.5)
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
            spacing: 0
        }
    }
}

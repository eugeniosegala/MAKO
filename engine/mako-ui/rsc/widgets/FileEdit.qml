import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

RowLayout {
    property string title
    property string filter
    property string allFilesFilter
    property string text
    signal update(string text)

    id: root
    spacing: 4

    TextField {
        id: field
        Layout.fillWidth: true;

        text: root.text
        onEditingFinished: root.update(text)
    }

    // A square icon button as tall as the text field beside it.
    Button {
        objectName: "file_edit_browse"
        Layout.preferredWidth: field.implicitHeight
        Layout.preferredHeight: field.implicitHeight
        icon.name: "folder-open"
        onClicked: picker.open()
    }

    FileDialog {
        id: picker
        title: root.title
        nameFilters: [root.filter, root.allFilesFilter]
        onAccepted: root.update(selectedFile.toString().replace("file://", ""))
    }
}

import QtQuick
import QtQuick.Controls

ComboBox {
    id: control
    property int selectionIndex: 0
    property int unavailableFromIndex: -1
    property var unavailableIndexes: []
    signal choiceActivated(int index)

    function unavailable(index) {
        return (unavailableFromIndex >= 0 && index >= unavailableFromIndex) || unavailableIndexes.indexOf(index) >= 0
    }

    // Replacing a ComboBox model resets its index, even if the saved choice
    // already updated during the same change of style or language.
    function restoreSelection() {
        currentIndex = Qt.binding(() => selectionIndex)
    }
    onModelChanged: Qt.callLater(restoreSelection)
    currentIndex: selectionIndex
    delegate: ItemDelegate {
        width: control.width
        text: modelData
        enabled: !control.unavailable(index)
        opacity: enabled ? 1 : 0.45
        highlighted: control.highlightedIndex === index
    }
    onActivated: index => {
        if (!unavailable(index))
            choiceActivated(index)
        // Restore the saved-value binding after keyboard or mouse activation,
        // including attempts to activate an unavailable entry.
        restoreSelection()
    }
}

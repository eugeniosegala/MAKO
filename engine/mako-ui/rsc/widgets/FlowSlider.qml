import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    property real from
    property real to
    property real value
    // Zero keeps a continuous slider; a step also snaps while dragging.
    property real stepSize: 0
    signal update(real value)

    id: root
    spacing: 4

    Slider {
        Layout.fillWidth: true;

        value: root.value
        from: root.from
        to: root.to
        stepSize: root.stepSize
        snapMode: root.stepSize > 0 ? Slider.SnapAlways : Slider.NoSnap

        onMoved: root.update(value.toFixed(2))
        onValueChanged: label.text = (value * 100).toFixed(0) + "%"
    }

    Label {
        Layout.preferredWidth: 40;

        id: label
        text: "0%"

        horizontalAlignment: Text.AlignHCenter
    }
}

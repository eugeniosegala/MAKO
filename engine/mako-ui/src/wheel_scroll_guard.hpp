/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <QObject>

class QEvent;

namespace mako::ui {

/// Keeps the mouse wheel from changing settings under the pointer.
///
/// Some Qt Quick styles let ComboBox, SpinBox and Slider take wheel input, so
/// scrolling the settings over one of them changed its value instead. KDE's
/// org.kde.desktop enables the controls' own wheel input; KDE's Breeze adds a
/// WheelHandler to ComboBox. Installed on the application, the guard declines
/// each wheel event that reaches such a control or anything inside it, and
/// switches off the wheel handlers of these controls before Qt delivers the
/// event. Qt then offers the event to the next item under the pointer, so the
/// enclosing view scrolls exactly as it does over empty space. Keyboard,
/// click and drag input still change the control.
class WheelScrollGuard final : public QObject {
public:
    using QObject::QObject;

    bool eventFilter(QObject* watched, QEvent* event) override;
};

} // namespace mako::ui

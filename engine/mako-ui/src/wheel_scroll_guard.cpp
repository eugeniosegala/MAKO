/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wheel_scroll_guard.hpp"

#include <QEvent>
#include <QList>
#include <QMetaObject>
#include <QObject>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickWindow>
#include <QString>
#include <QVariant>

#include <array>
#include <cstdint>
#include <string_view>

namespace mako::ui {
namespace {

enum class WheelRole : std::uint8_t { Other, ValueControl, ScrollArea };

// Qt Quick Controls and Flickable are private C++ classes. Their meta-object
// names identify the controls of every style without private headers.
WheelRole roleOf(const QObject& object) {
    static constexpr std::array<std::string_view, 5> valueControls{
        "QQuickComboBox", "QQuickDial", "QQuickRangeSlider", "QQuickSlider", "QQuickSpinBox"};
    for (const QMetaObject* type = object.metaObject(); type != nullptr; type = type->superClass()) {
        const std::string_view name = type->className();
        if (name == "QQuickFlickable")
            return WheelRole::ScrollArea;
        for (const std::string_view control : valueControls)
            if (name == control)
                return WheelRole::ValueControl;
    }
    return WheelRole::Other;
}

constexpr const char* guardedControl = "_makoWheelHandlersDisabled";

// Pointer handlers see a wheel event before Qt sends it to their item, so the
// item filter below never sees what a style's WheelHandler takes. KDE's Breeze
// ComboBox steps its choice in one. Switch off each wheel handler attached to
// a value control or its parts; a handler inside its open popup list belongs
// to the popup's items and keeps working. Writing through QQmlProperty also
// drops the style's binding for enabled, so the handler stays off after the
// popup opens and closes.
void disableWheelHandlers(QQuickItem& control) {
    if (control.property(guardedControl).toBool())
        return;
    control.setProperty(guardedControl, true);
    for (QObject* child : control.findChildren<QObject*>()) {
        if (!child->inherits("QQuickWheelHandler"))
            continue;
        const auto* target = child->property("parent").value<QQuickItem*>();
        if (target == &control || control.isAncestorOf(target))
            QQmlProperty::write(child, QStringLiteral("enabled"), false);
    }
}

void disableValueControlWheelHandlers(QQuickItem& root) {
    QList<QQuickItem*> pending{&root};
    while (!pending.isEmpty()) {
        QQuickItem* item = pending.takeLast();
        if (roleOf(*item) == WheelRole::ValueControl)
            disableWheelHandlers(*item);
        else
            pending.append(item->childItems());
    }
}

} // namespace

bool WheelScrollGuard::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::Wheel)
        return false;
    // The window receives each wheel event before Qt delivers it to the items
    // and pointer handlers under the pointer. Controls can appear at any time,
    // so check for new ones on every wheel event; each is handled once.
    if (auto* window = qobject_cast<QQuickWindow*>(watched)) {
        if (window->contentItem() != nullptr)
            disableValueControlWheelHandlers(*window->contentItem());
        return false;
    }
    // Qt offers a wheel event to each item under the pointer, topmost first,
    // until one accepts it. Declining it in a value control and its parts
    // passes it on to the nearest scrollable ancestor, such as the settings
    // view or a list inside it.
    for (const auto* item = qobject_cast<QQuickItem*>(watched); item != nullptr; item = item->parentItem()) {
        switch (roleOf(*item)) {
        case WheelRole::ScrollArea:
            return false;
        case WheelRole::ValueControl:
            event->ignore();
            return true;
        case WheelRole::Other:
            break;
        }
    }
    return false;
}

} // namespace mako::ui

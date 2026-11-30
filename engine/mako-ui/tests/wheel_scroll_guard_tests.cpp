/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <QByteArray>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QMetaObject>
#include <QObject>
#include <QPointF>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QtGlobal>
#include <QWheelEvent>
#include <array>
#include <exception>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

#include "wheel_scroll_guard.hpp"

namespace {

// KDE's org.kde.desktop style enables the wheel on ComboBox and SpinBox and
// handles it for Slider in a MouseArea inside the control. KDE's Breeze style
// steps ComboBox in a WheelHandler whose enabled property it binds. The
// fixture sets all of them up explicitly, so it reproduces both styles on
// every Qt and style.
QByteArray fixture() {
    return QByteArrayLiteral(R"QML(
import QtQuick
import QtQuick.Controls

Window {
    width: 400
    height: 400
    visible: true

    Flickable {
        objectName: "settings"
        width: parent.width
        height: 300
        contentHeight: 3000
        clip: true

        Column {
            width: parent.width

            ComboBox { objectName: "combo"; width: parent.width; model: ["A", "B", "C", "D"]; currentIndex: 1; wheelEnabled: true }
            SpinBox { objectName: "spin"; width: parent.width; from: 0; to: 10; value: 5; wheelEnabled: true }
            Slider {
                id: slider
                objectName: "slider"
                width: parent.width
                from: 0; to: 10; stepSize: 1; value: 5
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.NoButton
                    onWheel: wheel => wheel.angleDelta.y > 0 ? slider.increase() : slider.decrease()
                }
            }
            ComboBox {
                id: handlerCombo
                objectName: "handlerCombo"
                width: parent.width
                model: ["A", "B", "C", "D"]
                currentIndex: 1
                WheelHandler {
                    objectName: "styleWheelHandler"
                    enabled: handlerCombo.count > 1 && !handlerCombo.popup.visible
                    onWheel: handlerCombo.incrementCurrentIndex()
                }
            }
            ListView {
                objectName: "list"
                width: parent.width
                height: 100
                clip: true
                model: 50
                delegate: Label { text: index; height: 20 }
            }
        }
    }

    ComboBox { objectName: "outside"; y: 320; width: parent.width; model: ["A", "B", "C"]; currentIndex: 1; wheelEnabled: true }
}
)QML");
}

void require(bool value, const std::string& message) {
    if (!value)
        throw std::runtime_error(message);
}

void wait(int milliseconds) {
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

bool waitFor(const std::function<bool()>& condition) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 2000) {
        if (condition())
            return true;
        wait(10);
    }
    return condition();
}

// One notch down on a mouse wheel over the centre of the item.
void scrollDown(QQuickWindow& window, const QQuickItem& item) {
    const QPointF position = item.mapToScene(QPointF(item.width() / 2, item.height() / 2));
    QWheelEvent event(position, window.mapToGlobal(position), QPoint(), QPoint(0, -120),
        Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    // Flickable derives wheel velocity from event times, as real input has.
    static QElapsedTimer clock;
    if (!clock.isValid())
        clock.start();
    event.setTimestamp(static_cast<quint64>(clock.elapsed()) + 1000);
    QCoreApplication::sendEvent(&window, &event);
}

double contentY(const QObject& flickable) {
    return flickable.property("contentY").toDouble();
}

void scrollToTop(QObject& flickable) {
    QMetaObject::invokeMethod(&flickable, "cancelFlick");
    flickable.setProperty("contentY", 0.0);
    QCoreApplication::processEvents();
}

} // namespace

int main(int argc, char** argv) try {
    const QGuiApplication application(argc, argv);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(fixture(), QUrl());
    std::unique_ptr<QObject> root(component.create());
    require(root != nullptr, "fixture did not load: " + component.errorString().toStdString());
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    require(window != nullptr, "fixture is not a window");
    const auto find = [&](const char* name) {
        auto* item = root->findChild<QQuickItem*>(QString::fromLatin1(name));
        require(item != nullptr, std::string("fixture has no ") + name);
        return item;
    };
    QQuickItem* settings = find("settings");
    QQuickItem* list = find("list");
    const QQuickItem* outside = find("outside");
    struct Control { QQuickItem* item; const char* property; };
    QQuickItem* handlerCombo = find("handlerCombo");
    const std::array<Control, 4> controls{{{find("combo"), "currentIndex"}, {find("spin"), "value"},
        {find("slider"), "value"}, {handlerCombo, "currentIndex"}}};
    QCoreApplication::processEvents();

    // Without the guard the controls take the wheel, as they do under KDE.
    for (const auto& control : controls) {
        const QVariant before = control.item->property(control.property);
        scrollDown(*window, *control.item);
        require(control.item->property(control.property) != before,
            std::string("fixture does not reproduce wheel input on ") + control.item->objectName().toStdString());
        control.item->setProperty(control.property, before);
    }
    scrollToTop(*settings);

    mako::ui::WheelScrollGuard guard;
    QCoreApplication::instance()->installEventFilter(&guard);

    // With the guard the settings scroll and each value stays as it was.
    for (const auto& control : controls) {
        scrollToTop(*settings);
        const QVariant before = control.item->property(control.property);
        scrollDown(*window, *control.item);
        const std::string name = control.item->objectName().toStdString();
        require(control.item->property(control.property) == before, "wheel changed " + name);
        require(waitFor([&] { return contentY(*settings) > 0; }), "wheel over " + name + " did not scroll the settings");
    }

    // The style's wheel handler stays off once its binding inputs change.
    auto* styleHandler = root->findChild<QObject*>(QStringLiteral("styleWheelHandler"));
    require(styleHandler != nullptr && !styleHandler->property("enabled").toBool(), "the style's wheel handler is still enabled");
    handlerCombo->setProperty("model", QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")});
    handlerCombo->setProperty("currentIndex", 1);
    QCoreApplication::processEvents();
    require(!styleHandler->property("enabled").toBool(), "the style's binding enabled its wheel handler again");
    scrollToTop(*settings);
    scrollDown(*window, *handlerCombo);
    require(handlerCombo->property("currentIndex").toInt() == 1, "wheel changed handlerCombo after its model changed");

    // A list inside the settings still scrolls itself.
    scrollToTop(*settings);
    scrollDown(*window, *list);
    require(waitFor([&] { return contentY(*list) > 0; }), "wheel did not scroll the nested list");
    require(contentY(*settings) <= 0, "wheel over the nested list scrolled the settings");

    // Outside any scrollable view the wheel does nothing.
    const QVariant before = outside->property("currentIndex");
    scrollDown(*window, *outside);
    QCoreApplication::processEvents();
    require(outside->property("currentIndex") == before, "wheel changed a control outside a scrollable view");
    return 0;
} catch (const std::exception& error) {
    std::cerr << "MAKO Renderer: wheel scroll guard test failed: " << error.what() << '\n';
    return 1;
}

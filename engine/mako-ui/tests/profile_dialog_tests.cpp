/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QUrl>

#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) {
    QGuiApplication application(argc, argv);
    try {
        QQmlApplicationEngine engine;
        const auto directory = QUrl::fromLocalFile(QString::fromUtf8(MAKO_UI_DIALOGS_DIRECTORY)).toString();
        const auto widgets = QUrl::fromLocalFile(QString::fromUtf8(MAKO_UI_WIDGETS_DIRECTORY)).toString();
        engine.loadData((QStringLiteral(R"QML(
import QtQuick
import QtQuick.Controls
import ")QML") + directory + QStringLiteral("\"\nimport \"") + widgets + QStringLiteral(R"QML("
ApplicationWindow {
    width: 700
    height: 400
    visible: true
    ModelComboBox {
        objectName: "model_picker"
        model: ["MAKO FG", "LSFG 3.1 Quality", "LSFG 3.1 Performance", "LSFG Next"]
        property int savedSelection: 1
        property int writes: 0
        selectionIndex: savedSelection
        unavailableIndexes: [0]
        onChoiceActivated: index => { savedSelection = index; writes++ }
    }
    FileEdit {
        objectName: "file_edit"
        y: 60
        width: 400
    }
    CenteredDialog {
        id: profile
        objectName: "profile_dialog"
        name: "Profile"
        // Unlike any style's default, so the buttons must follow the dialog.
        padding: 23
        acceptOnConfirm: false
        property bool saved: false
        property int attempts: 0
        onConfirm: {
            attempts++;
            if (saved) close();
        }
        Label { text: "A failed save must remain visible." }
    }
    Component.onCompleted: profile.open()
}
)QML")).toUtf8());
        require(!engine.rootObjects().empty(), "unable to load profile dialog fixture");
        application.processEvents();
        auto* picker = engine.rootObjects().front()->findChild<QObject*>(QStringLiteral("model_picker"));
        require(picker, "optional model picker is missing");
        picker->setProperty("currentIndex", 0);
        require(QMetaObject::invokeMethod(picker, "activated", Q_ARG(int, 0)), "could not activate model picker");
        require(picker->property("writes").toInt() == 0 && picker->property("currentIndex").toInt() == 1,
            "an unavailable MAKO FG changed the selection");
        require(QMetaObject::invokeMethod(picker, "activated", Q_ARG(int, 2)), "could not activate available model");
        require(picker->property("savedSelection").toInt() == 2 && picker->property("writes").toInt() == 1 &&
                picker->property("currentIndex").toInt() == 2,
            "an available choice could not be selected beside an unavailable one");
        picker->setProperty("unavailableIndexes", QVariantList{});
        require(QMetaObject::invokeMethod(picker, "activated", Q_ARG(int, 0)), "could not select MAKO FG");
        require(picker->property("savedSelection").toInt() == 0 && picker->property("writes").toInt() == 2,
            "an installed MAKO FG could not be selected");
        auto* fileEdit = engine.rootObjects().front()->findChild<QObject*>(QStringLiteral("file_edit"));
        auto* browse = fileEdit ? fileEdit->findChild<QObject*>(QStringLiteral("file_edit_browse")) : nullptr;
        QObject* field = nullptr;
        for (auto* child : fileEdit ? fileEdit->findChildren<QObject*>() : QList<QObject*>{})
            if (child->inherits("QQuickTextField")) field = child;
        require(browse && field, "file picker row is missing");
        require(field->property("height").toDouble() > 0 &&
                browse->property("height").toDouble() == field->property("height").toDouble() &&
                browse->property("width").toDouble() == browse->property("height").toDouble(),
            "file picker button is not a square as tall as its text field");
        auto* dialog = engine.rootObjects().front()->findChild<QObject*>(QStringLiteral("profile_dialog"));
        require(dialog && dialog->property("visible").toBool(), "profile dialog did not open");
        require(dialog->property("width").toDouble() <= 560, "profile dialog exceeds the minimum window width");
        auto* buttons = dialog->findChild<QObject*>(QStringLiteral("dialog_buttons"));
        require(buttons, "profile confirmation buttons are missing");
        // Every popup insets its buttons by the dialog's own padding.
        for (const char* side : {"leftPadding", "rightPadding", "bottomPadding"})
            require(dialog->property(side).toDouble() == 23 &&
                    buttons->property(side).toDouble() == 23,
                "dialog buttons are not inset by the dialog padding");
        require(QMetaObject::invokeMethod(buttons, "accepted"), "unable to confirm failed save");
        application.processEvents();
        require(dialog->property("visible").toBool() && dialog->property("attempts").toInt() == 1,
            "Qt automatically closed the dialog after a failed save");
        dialog->setProperty("saved", true);
        require(QMetaObject::invokeMethod(buttons, "accepted"), "unable to retry confirmation");
        application.processEvents();
        require(!dialog->property("visible").toBool() && dialog->property("attempts").toInt() == 2,
            "successful retry did not close the dialog exactly once");
        dialog->setProperty("acceptOnConfirm", true);
        dialog->setProperty("saved", false);
        require(QMetaObject::invokeMethod(dialog, "open") && QMetaObject::invokeMethod(buttons, "accepted"),
            "unable to confirm an ordinary dialog");
        application.processEvents();
        require(!dialog->property("visible").toBool(), "ordinary dialogs stopped accepting OK");
    } catch (const std::exception& error) {
        std::cerr << "MAKO Renderer: profile dialog test failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}

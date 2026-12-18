/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <QIcon>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QUrl>
#include <exception>
#include <iostream>

#include "backend.hpp"
#include "localization.hpp"
#include "wheel_scroll_guard.hpp"

using namespace mako::ui;

int main(int argc, char* argv[]) try {
    const QGuiApplication app(argc, argv);
    // The wheel scrolls every window, including the shader editor, instead
    // of changing the control under the pointer.
    WheelScrollGuard wheelScrollGuard;
    QGuiApplication::instance()->installEventFilter(&wheelScrollGuard);
    QGuiApplication::setWindowIcon(QIcon(":/rsc/io.github.eugeniosegala.mako.png"));
    QGuiApplication::setOrganizationName("MAKO");
    QGuiApplication::setOrganizationDomain("io.github.eugeniosegala");
    QGuiApplication::setApplicationName("mako-ui");
    QGuiApplication::setApplicationDisplayName("MAKO Renderer");
    QGuiApplication::setApplicationVersion(QStringLiteral(MAKO_BUILD_VERSION));

    QQmlApplicationEngine engine;
    Backend backend;
    backend.startMakoFgShaderPreparation();
    Localization localization;

    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("localization", &localization);
    engine.setInitialProperties({{"releaseCodename", QStringLiteral(MAKO_UI_RELEASE_CODENAME)},
        {"releaseVersion", QStringLiteral(MAKO_UI_RELEASE_VERSION)}});
    engine.load("qrc:/rsc/UI.qml");
    // A missing QML module leaves no window, and the process would keep
    // running unseen. Debian and Ubuntu package each Qt Quick module apart.
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "MAKO Renderer: configuration UI failed: its Qt Quick "
                     "interface did not load; install the Qt 6 QML modules "
                     "listed under Direct Linux installation in the MAKO "
                     "Renderer README\n";
        return 1;
    }

    return QGuiApplication::exec();
} catch (const std::exception& error) {
    std::cerr << "MAKO Renderer: configuration UI failed: " << error.what() << '\n';
    return 1;
}

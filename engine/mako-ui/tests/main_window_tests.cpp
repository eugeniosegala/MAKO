/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <QColor>
#include <QDir>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QMetaObject>
#include <QObject>
#include <QPointF>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickWindow>
#include <QResizeEvent>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>
#include <QWheelEvent>
#include <algorithm>
#include <iostream>
#include <sys/file.h>
#include <utility>

#include "backend.hpp"
#include "localization.hpp"
#include "wheel_scroll_guard.hpp"

// Load the production main window exactly as mako-ui does. Every Qt that
// CTest runs on, including the Qt 6.2 portable package builder, must provide
// each QML module it imports and evaluate it without QML errors. Debian and
// Ubuntu package each Qt Quick module separately, so a missing module left
// mako-ui running without a window.
int main(int argc, char** argv) {
    // CTest points HOME and XDG directories at the build tree, so the real
    // backend never reads or writes the user's own configuration.
    for (const char* name : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME",
            "XDG_STATE_HOME", "XDG_CACHE_HOME", "XDG_RUNTIME_DIR"}) {
        const auto path = qEnvironmentVariable(name);
        if (!path.isEmpty())
            QDir().mkpath(path);
    }
    if (const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR"); !runtime.isEmpty())
        QFile::setPermissions(runtime,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

    QGuiApplication application(argc, argv);
    application.setApplicationVersion(QStringLiteral(MAKO_BUILD_VERSION));
    QTemporaryDir profileDirectory;
    if (!profileDirectory.isValid())
        return 1;
    qputenv("MAKO_CONFIG", QFile::encodeName(profileDirectory.filePath("conf.toml")));
    QStringList problems;
    mako::ui::Backend backend;
    mako::ui::Localization localization;
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlEngine::warnings,
        [&](const QList<QQmlError>& warnings) {
            for (const auto& warning : warnings) {
                // Qt resolves cyclic layouts itself and words the report by
                // version: Qt 6.2 as a binding loop, newer Qt as a recursive
                // layout rearrange. Missing modules, types and properties and
                // script errors still fail.
                const auto description = warning.description();
                if (!description.contains(QStringLiteral("Binding loop detected")) &&
                        !description.contains(QStringLiteral("Detected recursive rearrange")))
                    problems << warning.toString();
            }
        });
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("localization", &localization);
    const auto releaseCodename = QStringLiteral(MAKO_UI_RELEASE_CODENAME);
    engine.setInitialProperties({{"releaseCodename", releaseCodename}});
    backend.overlayUpdated(true);
    backend.overlayStyleUpdated(QStringLiteral("bar"));
    backend.overlayPositionUpdated(QStringLiteral("bottom-right"));
    backend.overlayBarPositionUpdated(QStringLiteral("bottom"));
    engine.load(QStringLiteral("qrc:/rsc/UI.qml"));
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "MAKO Renderer: main window test failed: UI.qml did not load\n";
        for (const auto& problem : problems)
            std::cerr << "  " << problem.toStdString() << '\n';
        return 1;
    }
    // Let startup bindings, timers and Component.onCompleted handlers run.
    QTimer::singleShot(500, &application, &QCoreApplication::quit);
    QCoreApplication::exec();
    QObject* window = engine.rootObjects().front();
    auto* releaseIdentity = window->findChild<QQuickItem*>(QStringLiteral("releaseIdentity"));
    const auto versionLabel = QStringLiteral("v" MAKO_BUILD_VERSION);
    const auto expectedIdentity = releaseCodename.isEmpty()
        ? versionLabel : versionLabel + QStringLiteral(" - ") + releaseCodename;
    if (!releaseIdentity || !releaseIdentity->isVisible() ||
            releaseIdentity->property("text").toString() != expectedIdentity) {
        problems << QStringLiteral("Main window did not display the Renderer release identity");
    } else {
        // A local development build names the release in progress, as MAKO Decky's local builds do.
        window->setProperty("releaseVersion", QStringLiteral("9.8.7"));
        window->setProperty("releaseCodename", QStringLiteral("pandora"));
        if (releaseIdentity->property("text").toString() != QStringLiteral("v9.8.7 - pandora"))
            problems << QStringLiteral("Main window did not name the release in progress");
        window->setProperty("releaseVersion", QStringLiteral(MAKO_BUILD_VERSION));
        window->setProperty("releaseCodename", QString{});
        if (releaseIdentity->property("text").toString() != versionLabel)
            problems << QStringLiteral("Main window did not display the version by itself without a codename");
    }

    // Exercise the real QML rows on each transition, including returning to Fixed.
    const auto checkRow = [&](const char* descriptionKey, bool expected) {
        const QString description = localization.strings().value(descriptionKey).toString();
        for (auto* item : window->findChildren<QObject*>()) {
            if (!description.isEmpty() && item->property("description").toString() == description) {
                if (item->property("visible").toBool() != expected)
                    problems << QStringLiteral("Wrong visibility for %1").arg(descriptionKey);
                return;
            }
        }
        problems << QStringLiteral("Missing row for %1").arg(descriptionKey);
    };
    // Each switch reveals its own child, independently of the other section.
    for (bool enabled : {false, true, false}) {
        backend.enableZinkUpdated(enabled);
        backend.frameGenerationRefreshThresholdUpdated(enabled ? 0 : backend.getFrameGenerationRefreshThresholdPreset());
        QCoreApplication::processEvents();
        checkRow("enableZinkDesc", true);
        checkRow("zinkGamescopeCompositionDesc", enabled);
        checkRow("forceAlsaAudioDesc", true);
        checkRow("refreshRateGuardDesc", true);
        checkRow("refreshRateThresholdDesc", !enabled);
    }
    backend.frameGenerationRefreshThresholdUpdated(0);
    checkRow("refreshRateThresholdDesc", false);
    backend.frameGenerationProvisionedUpdated(true);
    backend.adaptiveTargetRefreshRateUpdated(false);
    for (const char* type : {"fixed", "partitioned", "adaptive", "fixed"}) {
        backend.frameGenerationTypeUpdated(QString::fromLatin1(type));
        QCoreApplication::processEvents();
        const bool adaptive = backend.getFrameGenerationType() == QStringLiteral("adaptive");
        const bool partitioned = backend.getFrameGenerationType() == QStringLiteral("partitioned");
        if (backend.getFrameGenerationType() != QString::fromLatin1(type))
            problems << QStringLiteral("Frame Generation Type did not become %1").arg(QString::fromLatin1(type));
        // The picker lists Fixed, Adaptive, then Partitioned.
        const int expectedIndex = adaptive ? 1 : partitioned ? 2 : 0;
        if (auto* picker = window->findChild<QObject*>(QStringLiteral("frameGenerationTypePicker"));
                !picker || picker->property("currentIndex").toInt() != expectedIndex)
            problems << QStringLiteral("Frame Generation Type picker shows entry %1 for %2, not %3")
                .arg(picker ? picker->property("currentIndex").toInt() : -1).arg(QString::fromLatin1(type))
                .arg(expectedIndex);
        for (const char* key : {"fractionalAdaptiveDesc", "targetFpsDesc", "adaptiveTargetRefreshRateDesc",
                "adaptiveFpsCapDesc", "maxAdaptiveMultiplierDesc"})
            checkRow(key, adaptive);
        checkRow("baseFpsCapDesc", true);
        // Partitioned picks its multiplier from its split slider.
        checkRow("multiplierDesc", !adaptive && !partitioned);
        checkRow("partitionedRealFpsDesc", partitioned);
        checkRow("frameGenerationTypeDesc", true);
        checkRow("smoothCadenceDesc", true);
    }
    // Rows another row reveals sit in a band under it: one level for a type's or a switch's options, two for the
    // options of those; the rows that reveal them stay plain.
    const auto revealDepth = [&](const char* descriptionKey) {
        const QString description = localization.strings().value(descriptionKey).toString();
        for (auto* item : window->findChildren<QObject*>())
            if (!description.isEmpty() && item->property("description").toString() == description)
                return item->property("revealDepth").toInt();
        return -1;
    };
    for (const auto& [key, depth] : {std::pair{"frameGenerationTypeDesc", 0}, std::pair{"partitionedRealFpsDesc", 1},
             std::pair{"multiplierDesc", 1}, std::pair{"fractionalAdaptiveDesc", 1}, std::pair{"gpuHeadroomDesc", 0},
             std::pair{"gpuHeadroomTradeoff", 1}, std::pair{"ultraPerformanceDesc", 0},
             std::pair{"zinkGamescopeCompositionDesc", 1}, std::pair{"refreshRateThresholdDesc", 1}})
        if (revealDepth(key) != depth)
            problems << QStringLiteral("%1 has reveal depth %2 instead of %3")
                .arg(QString::fromLatin1(key)).arg(revealDepth(key)).arg(depth);
    // A second level adds a purple guide beside the blue one.
    {
        bool checkedSecondLevel = false;
        for (auto* item : window->findChildren<QQuickItem*>())
            if (item->property("revealDepth").toInt() == 2) {
                QStringList guides;
                for (auto* child : item->childItems())
                    if (child->objectName() == QStringLiteral("group_entry_reveal_guide"))
                        guides << child->property("color").value<QColor>().name();
                if (guides != QStringList{QStringLiteral("#83bff0"), QStringLiteral("#a98bd8")})
                    problems << QStringLiteral("A second-level row has guides %1").arg(guides.join(u','));
                checkedSecondLevel = true;
                break;
            }
        if (!checkedSecondLevel)
            problems << QStringLiteral("No second-level revealed row to check");
    }
    // Partitioned's split stays inside the settings column at any width: its labels wrap rather than widen it.
    backend.frameGenerationTypeUpdated(QStringLiteral("partitioned"));
    auto* quickWindow = qobject_cast<QQuickWindow*>(window);
    const int windowWidth = quickWindow->width();
    for (const int width : {windowWidth, 700}) {
        // The test window is never shown, so it gets no resize event of its own: send one, then render frames to
        // apply the layout the new row and width need.
        const QSize previous = quickWindow->size();
        quickWindow->resize(width, previous.height());
        QResizeEvent resized(quickWindow->size(), previous);
        QCoreApplication::sendEvent(quickWindow, &resized);
        QTimer::singleShot(100, &application, &QCoreApplication::quit);
        QCoreApplication::exec();
        for (int frame = 0; frame < 2; ++frame)
            quickWindow->grabWindow();
        auto* picker = window->findChild<QQuickItem*>(QStringLiteral("frameGenerationTypePicker"));
        auto* slider = window->findChild<QQuickItem*>(QStringLiteral("partitionedSplit"));
        auto* labels = window->findChild<QQuickItem*>(QStringLiteral("partitionedSplitLabels"));
        auto* multiplier = window->findChild<QQuickItem*>(QStringLiteral("partitionedSplitMultiplier"));
        const auto right = [](QQuickItem* item) { return item->mapToScene(QPointF(item->width(), 0)).x(); };
        if (!picker || !slider || !labels || !multiplier)
            problems << QStringLiteral("Missing a Partitioned split item");
        else if (right(slider) > right(picker) + 1 || right(labels) > right(picker) + 1 || multiplier->x() < 0 ||
                multiplier->x() + multiplier->width() > labels->width() + 1)
            problems << QStringLiteral("Partitioned's split overflows the settings column at width %1: picker ends at "
                "%2, slider at %3, labels at %4, multiplier spans %5-%6 of %7")
                .arg(width).arg(right(picker)).arg(right(slider)).arg(right(labels)).arg(multiplier->x())
                .arg(multiplier->x() + multiplier->width()).arg(labels->width());
    }
    // Partitioned's track shows each generated slot after a real frame as its own piece in its own colour.
    backend.setPartitionedSplit(50, 120);
    QTimer::singleShot(100, &application, &QCoreApplication::quit);
    QCoreApplication::exec();
    for (int frame = 0; frame < 2; ++frame)
        quickWindow->grabWindow();
    {
        auto* slider = window->findChild<QQuickItem*>(QStringLiteral("partitionedSplit"));
        QQuickItem* entry = slider;
        while (entry && !entry->property("slotCount").isValid())
            entry = entry->parentItem();
        auto* track = slider ? slider->property("background").value<QQuickItem*>() : nullptr;
        int pieces = 0;
        QSet<QString> colors;
        for (auto* child : track ? track->childItems() : QList<QQuickItem*>{}) {
            if (child->objectName() == QStringLiteral("partitionedSlotPiece") && child->isVisible() &&
                    child->width() > 0) {
                ++pieces;
                colors.insert(child->property("color").value<QColor>().name());
            }
        }
        const int slotCount = entry ? entry->property("slotCount").toInt() : 0;
        if (slotCount < 1 || pieces != slotCount || colors.size() != pieces)
            problems << QStringLiteral("Partitioned's track shows %1 generated pieces in %2 colours for %3 slots")
                .arg(pieces).arg(colors.size()).arg(slotCount);
        // A drag below the lowest real FPS clamps it and returns the handle there, and the pieces still fill the track.
        if (slider && entry && track) {
            slider->setProperty("value", 0.0);
            QMetaObject::invokeMethod(slider, "moved");
            QTimer::singleShot(100, &application, &QCoreApplication::quit);
            QCoreApplication::exec();
            for (int frame = 0; frame < 2; ++frame)
                quickWindow->grabWindow();
            double filled = 0;
            for (auto* child : track->childItems())
                if (child->isVisible() && child->width() > 0 && child->property("color").value<QColor>().alpha() == 255)
                    filled = std::max(filled, child->x() + child->width());
            const int applied = entry->property("appliedRealFps").toInt();
            if (slider->property("value").toInt() != applied || applied != entry->property("firstStop").toInt() ||
                    filled < track->width() - 1)
                problems << QStringLiteral("A clamped drag leaves the handle at %1 for %2 real FPS, pieces filling %3 of %4")
                    .arg(slider->property("value").toDouble()).arg(applied).arg(filled).arg(track->width());
            // A drag takes the nearest whole real FPS, one below the refresh rate is still a split, and the right end
            // pauses.
            const auto drag = [&](double value) {
                slider->setProperty("value", value);
                QMetaObject::invokeMethod(slider, "moved");
                QCoreApplication::processEvents();
            };
            drag(48.2);
            if (entry->property("appliedRealFps").toInt() != 48 || slider->property("value").toInt() != 48)
                problems << QStringLiteral("A drag to 48.2 sets %1 real FPS with the handle at %2, not 48")
                    .arg(entry->property("appliedRealFps").toInt()).arg(slider->property("value").toDouble());
            const int refresh = entry->property("refreshHz").toInt();
            drag(refresh - 1);
            if (!backend.property("frame_generation_enabled").toBool() ||
                    entry->property("appliedRealFps").toInt() != refresh - 1)
                problems << QStringLiteral("A drag to %1 on %2 Hz sets %3 real FPS with generation %4")
                    .arg(refresh - 1).arg(refresh).arg(entry->property("appliedRealFps").toInt())
                    .arg(backend.property("frame_generation_enabled").toBool() ? "on" : "paused");
            drag(refresh);
            if (backend.property("frame_generation_enabled").toBool() || slider->property("value").toInt() != refresh)
                problems << QStringLiteral("A drag to %1 Hz leaves generation %2 with the handle at %3")
                    .arg(refresh)
                    .arg(backend.property("frame_generation_enabled").toBool() ? "on" : "paused")
                    .arg(slider->property("value").toDouble());
            // A Real FPS saved at or above this screen's refresh rate, such as a profile from a faster display, leaves
            // nothing to generate, so it reads as paused rather than as a split one below the refresh rate.
            backend.setPartitionedSplit(entry->property("lastStop").toInt(), refresh);
            backend.setProperty("partitioned_real_fps", refresh + 10);
            QCoreApplication::processEvents();
            if (!backend.property("frame_generation_enabled").toBool() || !entry->property("paused").toBool())
                problems << QStringLiteral("A saved Real FPS of %1 on %2 Hz is not shown as paused")
                    .arg(refresh + 10).arg(refresh);
            // A Real FPS Limit below what 5x fills applies as it is, as in the Renderer, and leaves the rest of the
            // refresh rate unfilled.
            const auto step = [&](double delta) {
                slider->setProperty("value", slider->property("value").toDouble() + delta);
                QMetaObject::invokeMethod(slider, "moved");
                QCoreApplication::processEvents();
            };
            const int firstStop = entry->property("firstStop").toInt();
            if (firstStop != (refresh + 4) / 5 || slider->property("stepSize").toDouble() != 1.0)
                problems << QStringLiteral("Partitioned must start at the 5x minimum and move one FPS per step");
            backend.setPartitionedSplit(entry->property("lastStop").toInt(), refresh);
            const int lowLimit = firstStop - 2;
            backend.setGameFpsLimit(lowLimit, refresh);
            QCoreApplication::processEvents();
            if (entry->property("appliedRealFps").toInt() != lowLimit ||
                    entry->property("ratioText").toString() != QStringLiteral("5") ||
                    backend.property("multiplier").toInt() != 5 ||
                    entry->property("generatedFps").toInt() != 4 * lowLimit ||
                    !entry->property("notice").toString().contains(QString::number(lowLimit)))
                problems << QStringLiteral("A Real FPS Limit of %1 on %2 Hz shows %3 real at %4x with %5 generated and "
                    "notice '%6'")
                    .arg(lowLimit).arg(refresh).arg(entry->property("appliedRealFps").toInt())
                    .arg(entry->property("ratioText").toString()).arg(entry->property("generatedFps").toInt())
                    .arg(entry->property("notice").toString());
            // A key step right from the limit's stop pauses, and one back left resumes at that stop.
            step(1);
            if (backend.property("frame_generation_enabled").toBool())
                problems << QStringLiteral("A step right from a Real FPS Limit of %1 does not pause").arg(lowLimit);
            step(-1);
            if (!backend.property("frame_generation_enabled").toBool() ||
                    backend.property("partitioned_real_fps").toInt() != firstStop)
                problems << QStringLiteral("A step left from the pause stop under a Real FPS Limit sets %1 real FPS")
                    .arg(backend.property("partitioned_real_fps").toInt());
            // Steps from below stop at the limit, a jump past it stops there too, and the next step pauses.
            const int limitStop = firstStop + 2;
            backend.setGameFpsLimit(limitStop, refresh);
            step(1);
            step(1);
            const int steppedTo = backend.property("partitioned_real_fps").toInt();
            backend.setPartitionedSplit(firstStop, refresh);
            slider->setProperty("value", static_cast<double>(entry->property("lastStop").toInt()));
            QMetaObject::invokeMethod(slider, "moved");
            QCoreApplication::processEvents();
            const int jumpedTo = backend.property("partitioned_real_fps").toInt();
            step(1);
            if (steppedTo != limitStop || jumpedTo != limitStop || backend.property("frame_generation_enabled").toBool())
                problems << QStringLiteral("Under a Real FPS Limit of %1, steps reach %2, a jump reaches %3 and the "
                    "next step leaves generation %4")
                    .arg(limitStop).arg(steppedTo).arg(jumpedTo)
                    .arg(backend.property("frame_generation_enabled").toBool() ? "on" : "paused");
            backend.setGameFpsLimit(0, refresh);
            backend.setPartitionedSplit(50, 120);

            // A separate game window reports its own 120 Hz display and a changing Steam limit. Exercise the
            // directory watcher, including the first publication after the settings window is already open.
            const auto folder = profileDirectory.filePath("runtime-state");
            const auto path = folder + "/1-1-frame-generation-1.json";
            QFile lock(path + ".lock");
            if (!QDir().mkpath(folder) || !lock.open(QIODevice::ReadWrite) ||
                    ::flock(lock.handle(), LOCK_EX | LOCK_NB) != 0) return 1;
            const auto publish = [&](const QString& name, QJsonValue limit) {
                const QJsonObject record{{"schema_version", 5}, {"role", "frame-generation"},
                    {"applied", QJsonObject{{"name", name}}}, {"display_refresh_hz", 120},
                    {"partitioned_output_limit_fps", limit}};
                QSaveFile file(path);
                if (!file.open(QIODevice::WriteOnly) ||
                        file.write(QJsonDocument(record).toJson()) <= 0 || !file.commit())
                    problems << QStringLiteral("Could not publish the Partitioned fixture");
            };
            const auto waitForOutput = [&](int hz, int fps) {
                QEventLoop loop;
                QObject::connect(&backend, &mako::ui::Backend::partitionedOutputChanged, &loop, &QEventLoop::quit);
                QTimer::singleShot(2000, &loop, &QEventLoop::quit);
                loop.exec();
                QCoreApplication::processEvents();
                if (entry->property("refreshHz").toInt() != hz || entry->property("outputFps").toInt() != fps ||
                        slider->property("to").toInt() != fps)
                    problems << QStringLiteral("Expected the game display at %1 Hz and a %2 FPS split").arg(hz).arg(fps);
            };
            const auto profile = backend.getProfileName();
            publish(profile, 90);
            waitForOutput(120, 90);
            auto* label = window->findChild<QQuickItem*>(QStringLiteral("partitionedSplitMultiplier"));
            if (!label || !label->property("text").toString().contains(QStringLiteral("90")) ||
                    entry->property("ratioText").toString() != QStringLiteral("1.8") ||
                    entry->property("generatedFps").toInt() != 40 || backend.getPartitionedRealFps() != 50)
                problems << QStringLiteral("Steam's limit must update both the label and the split without saving");
            drag(45);
            if (entry->property("ratioText").toString() != QStringLiteral("2") ||
                    entry->property("generatedFps").toInt() != 45 || backend.property("multiplier").toInt() != 3 ||
                    track->property("filledEnd").toDouble() < track->width() - 1)
                problems << QStringLiteral("45 real + 45 generated must fill the 90 FPS track at 2x");
            publish(profile, 30);
            waitForOutput(120, 30);
            if (entry->property("generatedFps").toInt() != 0 || entry->property("appliedRealFps").toInt() != 30 ||
                    entry->property("paused").toBool())
                problems << QStringLiteral("A lower Steam cap should leave a live real-only split");
            publish(profile, QJsonValue::Null);
            waitForOutput(120, 120);
            if (entry->property("generatedFps").toInt() != 75 || backend.getPartitionedRealFps() != 45)
                problems << QStringLiteral("Lifting Steam's limit must restore the display budget at 45 real FPS");
            publish(profile + "-other", 40);
            waitForOutput(refresh, refresh);
            if (backend.displayRefreshHz() || backend.partitionedOutputLimitFps())
                problems << QStringLiteral("A different profile changed the editor's split");
            publish(profile, 90);
            waitForOutput(120, 90);
            lock.close();
            backend.refreshPartitionedOutput();
            if (backend.displayRefreshHz() || backend.partitionedOutputLimitFps())
                problems << QStringLiteral("An abandoned record changed the editor's split");
            backend.setPartitionedSplit(50, 120);
        }
    }
    const QSize narrow = quickWindow->size();
    quickWindow->resize(windowWidth, narrow.height());
    QResizeEvent restored(quickWindow->size(), narrow);
    QCoreApplication::sendEvent(quickWindow, &restored);
    backend.frameGenerationTypeUpdated(QStringLiteral("fixed"));
    // A style switch must show the saved selection even when it is not the first entry.
    auto* style = window->findChild<QObject*>("overlayStyle");
    auto* position = window->findChild<QObject*>("overlayPosition");
    const auto selected = [&](int styleIndex, int count, int index) {
        QCoreApplication::processEvents();
        if (style && style->property("count").toInt() == 3 && style->property("currentIndex").toInt() == styleIndex &&
                position && position->property("count").toInt() == count &&
                position->property("currentIndex").toInt() == index)
            return true;
        problems << QStringLiteral("Expected overlay position %1 of %2, got %3 of %4 for %5")
            .arg(index).arg(count).arg(position ? position->property("currentIndex").toInt() : -1)
            .arg(position ? position->property("count").toInt() : 0).arg(backend.getOverlayStyle());
        return false;
    };
    const auto activate = [](QObject* picker, int index) {
        return picker && QMetaObject::invokeMethod(picker, "activated", Q_ARG(int, index));
    };
    const auto language = localization.language();
    selected(1, 2, 1);
    localization.set_language(language == "de" ? "en" : "de");
    selected(1, 2, 1);
    localization.set_language(QStringLiteral("zh-TW"));
    if (selected(1, 2, 1) && style->property("currentText").toString() != QStringLiteral("水平列"))
        problems << QStringLiteral("Traditional Chinese overlay style did not reach the picker");
    localization.set_language(QStringLiteral("tr"));
    if (selected(1, 2, 1) && style->property("currentText").toString() != QStringLiteral("Yatay Çubuk"))
        problems << QStringLiteral("Turkish overlay style did not reach the picker");
    localization.set_language(language);
    if (!activate(style, 0) || !selected(0, 7, 6) || !activate(style, 1) || !selected(1, 2, 1) ||
            !activate(position, 0) || !selected(1, 2, 0) ||
            !activate(style, 2) || !selected(2, 7, 6) ||
            !activate(position, 3) || !selected(2, 7, 3) ||
            !activate(style, 0) || !selected(0, 7, 3) ||
            !activate(style, 1) || !selected(1, 2, 0))
        problems << QStringLiteral("Overlay pickers did not restore the selected position for each style");

    const auto entryNotice = [&](const char* entryName) -> QObject* {
        auto* entry = window->findChild<QObject*>(QString::fromLatin1(entryName));
        return entry ? entry->findChild<QObject*>(QStringLiteral("group_entry_notice")) : nullptr;
    };
    const auto entryPicker = [&](const char* entryName) -> QObject* {
        auto* entry = window->findChild<QObject*>(QString::fromLatin1(entryName));
        for (auto* child : entry ? entry->findChildren<QObject*>() : QList<QObject*>{})
            if (child->inherits("QQuickComboBox"))
                return child;
        return nullptr;
    };
    const auto strings = localization.strings();
    for (const char* name : {"fg_movement_input", "fg_camera_input"}) {
        auto* picker = entryPicker(name);
        int index = 0;
        for (const char* key : {"fgInputOff", "fgInputLeftStick", "fgInputRightStick"}) {
            QString label;
            if (!picker || !QMetaObject::invokeMethod(picker, "textAt", Q_RETURN_ARG(QString, label), Q_ARG(int, index)) ||
                    label != strings.value(key).toString())
                problems << QStringLiteral("%1 must show %2 at index %3").arg(name).arg(key).arg(index);
            ++index;
        }
    }

    auto* boost = window->findChild<QObject*>(QStringLiteral("fgMotionBoostSlider"));
    if (!boost || entryPicker("fg_motion_boost") || boost->property("from").toInt() != 0 ||
            boost->property("to").toInt() != 3 || boost->property("stepSize").toInt() != 1) {
        problems << QStringLiteral("Motion Boost must have a four-position slider");
    } else {
        const auto previous = backend.getFgMotionBoost();
        backend.fgMotionBoostUpdated(QStringLiteral("off"));
        const QStringList levels{"off", "medium", "strong", "extreme"};
        const QStringList keys{"fgInputOff", "fgBoostMedium", "fgBoostStrong", "fgBoostExtreme"};
        for (int index : {0, 1, 2, 3, 2, 1, 0}) {
            if (const int position = boost->property("value").toInt(); index != position) {
                QMetaObject::invokeMethod(boost, index > position ? "increase" : "decrease");
                QMetaObject::invokeMethod(boost, "moved");
            }
            QCoreApplication::processEvents();
            if (boost->property("value").toInt() != index || backend.getFgMotionBoost() != levels.at(index) ||
                    boost->property("levelName").toString() != strings.value(keys.at(index)).toString())
                problems << QStringLiteral("Motion Boost slider failed at %1").arg(levels.at(index));
        }
        backend.fgMotionBoostUpdated(previous);
    }

    // Without Lossless Scaling, LSFG and LS1 stay selectable in the real pickers,
    // and each picker's own entry says what runs instead.
    const auto makoFgNotice = [&](QStringList notices) {
        if (backend.makoFgWarning())
            notices << strings.value(QStringLiteral("makoFgMissing")).toString();
        return notices.join(QStringLiteral("\n\n"));
    };
    const auto noticeShows = [&](const char* entryName, const QString& expected) {
        QCoreApplication::processEvents();
        auto* notice = entryNotice(entryName);
        if (notice && notice->property("text").toString() == expected &&
                notice->property("visible").toBool() == !expected.isEmpty())
            return true;
        problems << QStringLiteral("%1 notice showed \"%2\" instead of \"%3\"").arg(QString::fromLatin1(entryName),
            notice ? notice->property("text").toString() : QStringLiteral("<missing>"), expected);
        return false;
    };
    backend.dllUpdated(profileDirectory.filePath(QStringLiteral("missing/Lossless.dll")));
    backend.frameGenerationModelUpdated(QStringLiteral("mako-fg"));
    backend.scalingEnabledUpdated(true);
    QCoreApplication::processEvents();
    if (!backend.isLosslessScalingMissing() || !activate(entryPicker("fg_model"), 3) ||
            backend.getFrameGenerationModel() != QStringLiteral("lossless-scaling") || !backend.getPerformanceMode() ||
            !activate(entryPicker("scaling_method"), 2) || backend.getScalingMethod() != QStringLiteral("ls1"))
        problems << QStringLiteral("LSFG or LS1 could not be selected without Lossless Scaling");
    noticeShows("fg_model", makoFgNotice({strings.value(QStringLiteral("losslessLsfgMissing")).toString()}));
    // LSFG Next is a model of its own without LSFG 3.1's lighter variant, which
    // stays saved for LSFG 3.1, and warns like it while Lossless Scaling is missing.
    auto* fgModel = entryPicker("fg_model");
    QString nextLabel;
    if (!fgModel || !QMetaObject::invokeMethod(fgModel, "textAt", Q_RETURN_ARG(QString, nextLabel), Q_ARG(int, 1)) ||
            nextLabel != strings.value(QStringLiteral("fgModelLsfgNext")).toString() || !activate(fgModel, 1) ||
            backend.getLsfgModel() != QStringLiteral("lsfg-next") ||
            backend.getFrameGenerationModel() != QStringLiteral("lossless-scaling") || backend.getPerformanceMode() ||
            fgModel->property("currentIndex").toInt() != 1)
        problems << QStringLiteral("LSFG Next could not be selected from the model picker");
    noticeShows("fg_model", makoFgNotice({strings.value(QStringLiteral("losslessLsfgMissing")).toString()}));
    backend.lsfgModelUpdated(QStringLiteral("lsfg-3.1"));
    QCoreApplication::processEvents();
    if (!backend.getPerformanceMode() || fgModel->property("currentIndex").toInt() != 3)
        problems << QStringLiteral("LSFG Next changed the saved LSFG 3.1 Performance choice");
    if (!activate(fgModel, 1) || !activate(fgModel, 2) || backend.getLsfgModel() != QStringLiteral("lsfg-3.1") ||
            backend.getPerformanceMode() || fgModel->property("currentIndex").toInt() != 2)
        problems << QStringLiteral("LSFG 3.1 Quality did not select the LSFG 3.1 model");
    noticeShows("scaling_method", strings.value(QStringLiteral("losslessLs1Missing")).toString());
    backend.frameGenerationModelUpdated(QStringLiteral("mako-fg"));
    backend.scalingMethodUpdated(QStringLiteral("mako"));
    noticeShows("fg_model", makoFgNotice({}));
    noticeShows("scaling_method", QString{});
    backend.scalingEnabledUpdated(false);

    // The groups keep the same inset on both sides, and the slim settings
    // scrollbar stays inside the trailing margin instead of covering them.
    auto* settings = window->findChild<QQuickItem*>(QStringLiteral("settings_scroll"));
    const QQuickItem* settingsBar = nullptr;
    for (auto* child : settings ? settings->childItems() : QList<QQuickItem*>{})
        if (child->inherits("QQuickScrollBar") && child->property("orientation").toInt() == Qt::Vertical)
            settingsBar = child;
    if (!settings || !settingsBar) {
        problems << QStringLiteral("Settings scroll view or its vertical scrollbar is missing");
    } else if (settingsBar->property("size").toDouble() >= 1) {
        problems << QStringLiteral("Settings fit the test window, so the scrollbar gutter went unchecked");
    } else {
        const double leading = settings->property("leftPadding").toDouble();
        const double trailing = settings->property("rightPadding").toDouble();
        const double groupsRight = settings->width() - trailing;
        if (qAbs(leading - trailing) > 0.5)
            problems << QStringLiteral("Settings groups are inset %1 px on the left and %2 px on the right").arg(leading).arg(trailing);
        if (settingsBar->x() < groupsRight - 0.5 || settingsBar->x() + settingsBar->width() > settings->width() + 0.5)
            problems << QStringLiteral("Settings scrollbar spans %1 to %2 px, outside the %3 px trailing margin")
                .arg(settingsBar->x()).arg(settingsBar->x() + settingsBar->width()).arg(trailing);
    }

    // With the guard, the wheel over a ComboBox that takes wheel input, as
    // KDE's style makes it, keeps the choice and goes to the settings view.
    // Qt Quick stops animating once the startup loop above has quit, so this
    // checks delivery; ui-wheel-scroll-guard checks that the view scrolls.
    struct WheelWitness final : QObject {
        bool seen = false;
        bool eventFilter(QObject* /*watched*/, QEvent* event) override {
            seen = seen || event->type() == QEvent::Wheel;
            return false;
        }
    } settingsWheel;
    mako::ui::WheelScrollGuard wheelScrollGuard;
    QCoreApplication::instance()->installEventFilter(&wheelScrollGuard);
    auto* flickable = settings ? settings->property("contentItem").value<QQuickItem*>() : nullptr;
    QQuickItem* picker = nullptr;
    for (auto* item : window->findChildren<QQuickItem*>()) {
        if (flickable && item->inherits("QQuickComboBox") && item->isVisible() && flickable->isAncestorOf(item)) {
            picker = item;
            break;
        }
    }
    if (!quickWindow || !picker) {
        problems << QStringLiteral("No visible settings ComboBox to scroll over");
    } else {
        // Bring it a third of the way down the view.
        const auto* content = flickable->property("contentItem").value<QQuickItem*>();
        flickable->setProperty("contentY", picker->mapToItem(content, QPointF()).y() - settings->height() / 3);
        QCoreApplication::processEvents();
        picker->setProperty("wheelEnabled", true);
        flickable->installEventFilter(&settingsWheel);
        const int index = picker->property("currentIndex").toInt();
        const QPointF position = picker->mapToScene(QPointF(picker->width() / 2, picker->height() / 2));
        QWheelEvent wheel(position, quickWindow->mapToGlobal(position), QPoint(), QPoint(0, -120),
            Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(quickWindow, &wheel);
        if (picker->property("currentIndex").toInt() != index)
            problems << QStringLiteral("The wheel changed a settings ComboBox");
        if (!settingsWheel.seen || !wheel.isAccepted())
            problems << QStringLiteral("The wheel over a settings ComboBox did not reach the settings view");
    }

    if (!problems.isEmpty()) {
        std::cerr << "MAKO Renderer: main window test failed: QML reported errors\n";
        for (const auto& problem : problems)
            std::cerr << "  " << problem.toStdString() << '\n';
        return 1;
    }
    return 0;
}

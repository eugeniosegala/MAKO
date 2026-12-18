find_package(Qt6 6.2 REQUIRED COMPONENTS Quick)

set(MAKO_UI_RELEASE_NOTES "${CMAKE_CURRENT_SOURCE_DIR}/../RELEASE_NOTES.md")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION" "${MAKO_UI_RELEASE_NOTES}")
file(STRINGS "${MAKO_UI_RELEASE_NOTES}" MAKO_UI_RELEASE_HEADING LIMIT_COUNT 1 REGEX "[^ \t]")
string(STRIP "${MAKO_UI_RELEASE_HEADING}" MAKO_UI_RELEASE_HEADING)
set(MAKO_UI_RELEASE_CODENAME "")
set(MAKO_UI_RELEASE_VERSION "${MAKO_VERSION}")
# Draft notes may describe a newer release than the version this binary carries, so a release build names only its
# own. A local development build names the release in progress, as MAKO Decky's local builds do.
option(MAKO_UI_LOCAL_RELEASE_BUILD "Show the release notes' version and codename even when they are newer than VERSION" OFF)
string(REGEX MATCH "^## What's new in MAKO Renderer v([0-9]+[.][0-9]+[.][0-9]+)$" MAKO_UI_RELEASE_HEADING_MATCH
    "${MAKO_UI_RELEASE_HEADING}")
set(MAKO_UI_NOTES_VERSION "${CMAKE_MATCH_1}")
if(MAKO_UI_LOCAL_RELEASE_BUILD AND MAKO_UI_NOTES_VERSION)
    set(MAKO_UI_RELEASE_VERSION "${MAKO_UI_NOTES_VERSION}")
endif()
if(MAKO_UI_NOTES_VERSION AND MAKO_UI_NOTES_VERSION STREQUAL MAKO_UI_RELEASE_VERSION)
    file(STRINGS "${MAKO_UI_RELEASE_NOTES}" MAKO_UI_RELEASE_CODENAME LIMIT_COUNT 1
        REGEX "^### Release codename:" ENCODING UTF-8)
    string(REGEX REPLACE "^### Release codename:" "" MAKO_UI_RELEASE_CODENAME "${MAKO_UI_RELEASE_CODENAME}")
    string(TOLOWER "${MAKO_UI_RELEASE_CODENAME}" MAKO_UI_RELEASE_CODENAME)
    string(REGEX REPLACE "[^a-z0-9]+" "-" MAKO_UI_RELEASE_CODENAME "${MAKO_UI_RELEASE_CODENAME}")
    string(REGEX REPLACE "^-|-$" "" MAKO_UI_RELEASE_CODENAME "${MAKO_UI_RELEASE_CODENAME}")
endif()
set(MAKO_UI_RELEASE_DEFINITIONS
    MAKO_BUILD_VERSION="${MAKO_VERSION}"
    MAKO_UI_RELEASE_VERSION="${MAKO_UI_RELEASE_VERSION}"
    MAKO_UI_RELEASE_CODENAME="${MAKO_UI_RELEASE_CODENAME}")

set(UI_SOURCES
    "src/backend.cpp"
    "src/mako_cli.cpp"
    "src/mako_fg_shaders.cpp"
    "src/model_inspection.cpp"
    "src/partitioned_output.cpp"
    "src/main.cpp"
    "src/process_detection.cpp"
    "src/remote_play.cpp"
    "src/utils.cpp"
    "src/wheel_scroll_guard.cpp")

set(UI_RESOURCES
    "rsc/kofi.mjs"
    "rsc/dialogs/CenteredDialog.qml"
    "rsc/dialogs/LargeDialog.qml"
    "rsc/dialogs/RunningGamesDialog.qml"
    "rsc/dialogs/ShaderParametersWindow.qml"
    "rsc/dialogs/ShaderParameterControl.qml"
    "rsc/dialogs/ShaderControlHelpers.js"
    "rsc/panes/Group.qml"
    "rsc/panes/GroupEntry.qml"
    "rsc/panes/Pane.qml"
    "rsc/widgets/FileEdit.qml"
    "rsc/widgets/FlowSlider.qml"
    "rsc/widgets/List.qml"
    "rsc/widgets/ModelComboBox.qml"
    "rsc/i18n/translations.json"
    "rsc/io.github.eugeniosegala.mako.png"
    "rsc/UI.qml")

add_library(mako-ui-localization STATIC
    "src/localization.cpp")
set_target_properties(mako-ui-localization PROPERTIES AUTOMOC ON)
target_include_directories(mako-ui-localization PUBLIC "src")
target_link_libraries(mako-ui-localization PUBLIC Qt6::Core)

qt_add_executable(mako-ui ${UI_SOURCES})

qt_add_resources(mako-ui RESOURCES
    PREFIX "/"
    FILES ${UI_RESOURCES})

set_target_properties(mako-ui PROPERTIES
    AUTOMOC ON
    AUTOUIC ON)

target_compile_options(mako-ui PRIVATE # QT-codegen warnings
    -Wno-unknown-warning-option
    -Wno-ctad-maybe-unsupported
    -Wno-unsafe-buffer-usage-in-libc-call
    -Wno-global-constructors
    -Wno-unsafe-buffer-usage)

target_link_libraries(mako-ui
    PRIVATE mako-common
    PRIVATE mako-backend
    PRIVATE mako-ui-localization
    PRIVATE Qt6::Quick)

set(MAKO_VKBASALT_SHADER_SOURCE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../../plugin/py_modules/mako_plugin/vkbasalt_shaders")
target_compile_definitions(mako-ui PRIVATE
    ${MAKO_UI_RELEASE_DEFINITIONS}
    MAKO_UI_VKBASALT_SHADER_SOURCE_DIR="${MAKO_VKBASALT_SHADER_SOURCE_DIR}")

if(BUILD_TESTING)
    add_executable(mako-ui-process-detection-tests
        "tests/process_detection_tests.cpp"
        "src/backend.cpp"
        "src/mako_cli.cpp"
        "src/mako_fg_shaders.cpp"
        "src/model_inspection.cpp"
        "src/partitioned_output.cpp"
        "src/backend.hpp"
        "src/process_detection.cpp"
        "src/remote_play.cpp")
    set_target_properties(mako-ui-process-detection-tests PROPERTIES AUTOMOC ON)
    target_include_directories(mako-ui-process-detection-tests PRIVATE "src")
    target_link_libraries(mako-ui-process-detection-tests PRIVATE mako-common Qt6::Core Qt6::Gui)
    add_test(NAME ui-process-detection COMMAND mako-ui-process-detection-tests)

    add_executable(mako-ui-backend-contract-tests
        "tests/backend_contract_tests.cpp"
        "src/backend.cpp"
        "src/mako_cli.cpp"
        "src/mako_fg_shaders.cpp"
        "src/model_inspection.cpp"
        "src/partitioned_output.cpp"
        "src/process_detection.cpp"
        "src/remote_play.cpp"
        "src/backend.hpp")
    set_target_properties(mako-ui-backend-contract-tests PROPERTIES AUTOMOC ON)
    target_include_directories(mako-ui-backend-contract-tests PRIVATE "src")
    target_link_libraries(mako-ui-backend-contract-tests
        PRIVATE mako-common
        PRIVATE mako-backend
        PRIVATE Qt6::Core
        PRIVATE Qt6::Gui)
    target_compile_definitions(mako-ui-backend-contract-tests PRIVATE
        MAKO_UI_QML_FILE="${CMAKE_CURRENT_SOURCE_DIR}/rsc/UI.qml"
        MAKO_UI_LAUNCHER="${CMAKE_CURRENT_SOURCE_DIR}/../scripts/mako-launch"
        MAKO_UI_REMOTE_PLAY_HELPER="${CMAKE_CURRENT_SOURCE_DIR}/../scripts/mako-remote-play"
        MAKO_UI_GROUP_ENTRY_QML_FILE="${CMAKE_CURRENT_SOURCE_DIR}/rsc/panes/GroupEntry.qml"
        MAKO_UI_VKBASALT_SHADER_SOURCE_DIR="${MAKO_VKBASALT_SHADER_SOURCE_DIR}")
    add_test(NAME ui-backend-contract COMMAND mako-ui-backend-contract-tests)

    add_executable(mako-ui-localization-tests
        "tests/localization_tests.cpp")
    target_link_libraries(mako-ui-localization-tests
        PRIVATE mako-ui-localization
        PRIVATE Qt6::Core)
    target_compile_definitions(mako-ui-localization-tests PRIVATE
        MAKO_UI_TRANSLATIONS_FILE="${CMAKE_CURRENT_SOURCE_DIR}/rsc/i18n/translations.json")
    add_test(NAME ui-localization-unit COMMAND mako-ui-localization-tests)

    add_executable(mako-ui-shader-window-tests "tests/shader_parameters_window_tests.cpp")
    set_target_properties(mako-ui-shader-window-tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mako-ui-shader-window-tests PRIVATE Qt6::Quick)
    target_compile_definitions(mako-ui-shader-window-tests PRIVATE
        MAKO_UI_DIALOGS_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/rsc/dialogs")
    add_test(NAME ui-shader-window COMMAND mako-ui-shader-window-tests)
    set_tests_properties(ui-shader-window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    # Some styles, KDE's among them, let value controls take the wheel; the
    # fixture reproduces that on every Qt and style CTest runs with.
    add_executable(mako-ui-wheel-scroll-guard-tests
        "tests/wheel_scroll_guard_tests.cpp"
        "src/wheel_scroll_guard.cpp")
    target_include_directories(mako-ui-wheel-scroll-guard-tests PRIVATE "src")
    target_link_libraries(mako-ui-wheel-scroll-guard-tests PRIVATE Qt6::Quick)
    add_test(NAME ui-wheel-scroll-guard COMMAND mako-ui-wheel-scroll-guard-tests)
    set_tests_properties(ui-wheel-scroll-guard PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")

    add_executable(mako-ui-profile-dialog-tests "tests/profile_dialog_tests.cpp")
    target_link_libraries(mako-ui-profile-dialog-tests PRIVATE Qt6::Quick)
    target_compile_definitions(mako-ui-profile-dialog-tests PRIVATE
        MAKO_UI_DIALOGS_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/rsc/dialogs"
        MAKO_UI_WIDGETS_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/rsc/widgets")
    add_test(NAME ui-profile-dialog COMMAND mako-ui-profile-dialog-tests)
    set_tests_properties(ui-profile-dialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    # The production main window must load on every Qt that CTest runs on,
    # including the Qt 6.2 portable package builder.
    qt_add_executable(mako-ui-main-window-tests
        "tests/main_window_tests.cpp"
        "src/backend.cpp"
        "src/mako_cli.cpp"
        "src/mako_fg_shaders.cpp"
        "src/model_inspection.cpp"
        "src/partitioned_output.cpp"
        "src/process_detection.cpp"
        "src/remote_play.cpp"
        "src/utils.cpp"
        "src/wheel_scroll_guard.cpp")
    qt_add_resources(mako-ui-main-window-tests RESOURCES
        PREFIX "/"
        FILES ${UI_RESOURCES})
    set_target_properties(mako-ui-main-window-tests PROPERTIES AUTOMOC ON)
    target_compile_options(mako-ui-main-window-tests PRIVATE # QT-codegen warnings
        -Wno-unknown-warning-option
        -Wno-ctad-maybe-unsupported
        -Wno-unsafe-buffer-usage-in-libc-call
        -Wno-global-constructors
        -Wno-unsafe-buffer-usage)
    target_include_directories(mako-ui-main-window-tests PRIVATE "src")
    target_link_libraries(mako-ui-main-window-tests
        PRIVATE mako-common
        PRIVATE mako-backend
        PRIVATE mako-ui-localization
        PRIVATE Qt6::Quick)
    target_compile_definitions(mako-ui-main-window-tests PRIVATE
        ${MAKO_UI_RELEASE_DEFINITIONS}
        MAKO_UI_VKBASALT_SHADER_SOURCE_DIR="${MAKO_VKBASALT_SHADER_SOURCE_DIR}")
    set(MAKO_UI_TEST_HOME "${CMAKE_CURRENT_BINARY_DIR}/ui-main-window-home")
    add_test(NAME ui-main-window COMMAND mako-ui-main-window-tests)
    set_tests_properties(ui-main-window PROPERTIES ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;HOME=${MAKO_UI_TEST_HOME};XDG_CONFIG_HOME=${MAKO_UI_TEST_HOME}/config;XDG_DATA_HOME=${MAKO_UI_TEST_HOME}/data;XDG_STATE_HOME=${MAKO_UI_TEST_HOME}/state;XDG_CACHE_HOME=${MAKO_UI_TEST_HOME}/cache;XDG_RUNTIME_DIR=${MAKO_UI_TEST_HOME}/runtime")
endif()

install(TARGETS mako-ui
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY "${MAKO_VKBASALT_SHADER_SOURCE_DIR}/"
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/mako-render/vkbasalt-shaders")
if(MAKO_INSTALL_XDG_FILES)
    foreach(MAKO_ICON_SIZE IN ITEMS 16 24 32 48 64 128)
        install(FILES
            "rsc/icons/${MAKO_ICON_SIZE}x${MAKO_ICON_SIZE}/io.github.eugeniosegala.mako.png"
            DESTINATION
            "${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/${MAKO_ICON_SIZE}x${MAKO_ICON_SIZE}/apps")
    endforeach()
    install(FILES "rsc/io.github.eugeniosegala.mako.png"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/256x256/apps")
    install(FILES
            "rsc/io.github.eugeniosegala.mako.desktop"
            "rsc/io.github.eugeniosegala.mako.uninstaller.desktop"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/applications")
endif()

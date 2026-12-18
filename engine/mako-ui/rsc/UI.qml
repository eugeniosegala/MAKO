import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import QtQuick.Window
import QtQuick.Dialogs
import "dialogs"
import "panes"
import "widgets"
import "kofi.mjs" as KoFi

ApplicationWindow {
    id: mainWindow
    required property string releaseCodename
    // The release this build belongs to; a local development build names the release in progress.
    property string releaseVersion: Qt.application.version
    property var t: localization.strings
    property string profileErrorText: {
        switch (backend.profile_operation_error) {
            case "invalid_name": return t.profileNameInvalid;
            case "duplicate_name": return t.profileNameExists;
            case "default_protected": return t.defaultProfileProtected;
            case "save_failed": return t.profileSaveFailed;
            default: return "";
        }
    }

    title: Qt.application.displayName
    width: 900
    height: 550
    minimumWidth: 700
    minimumHeight: 400
    visible: true
    onActiveChanged: if (active) {
        backend.refreshLosslessScaling()
        backend.refreshPartitionedOutput()
    }
    Component.onCompleted: backend.refreshRemotePlay()
    onClosing: function(close) { if (backend.remote_play_busy) close.accepted = false }

    component ShaderActionButton: Button {
        id: action
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        contentItem: Label {
            text: action.text
            font: action.font
            color: action.palette.buttonText
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.WordWrap
        }
    }

    ShaderParametersWindow {
        id: shaderEditor
        strings: t
        owner: mainWindow
    }

    RunningGamesDialog {
        id: running_games_dialog
        strings: t
        onCaptured: launch_setup_dialog.open()
    }

    CenteredDialog {
        id: supportQrDialog
        name: t.supportTitle
        width: 250

        Image {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 185
            Layout.preferredHeight: 185
            source: supportQrDialog.visible ? KoFi.qrCode : ""
            smooth: false
            Accessible.role: Accessible.Graphic
            Accessible.name: t.supportScan
        }
        Label {
            Layout.fillWidth: true
            text: t.supportScan
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
        }
    }

    CenteredDialog {
        id: launch_setup_dialog
        objectName: "launch_setup_dialog"
        name: t.gameProfileReady
        width: parent.width * 0.8

        Label {
            Layout.fillWidth: true
            text: t.gameLaunchSetup
            wrapMode: Text.WordWrap
        }
        TextField {
            Layout.fillWidth: true
            text: backend.launch_option
            readOnly: true
            selectByMouse: true
        }
        Label {
            Layout.fillWidth: true
            text: t.gameLaunchFlatpak
            wrapMode: Text.WordWrap
        }
        Button {
            Layout.fillWidth: true
            text: t.openLaunchGuide
            onClicked: Qt.openUrlExternally("https://github.com/eugeniosegala/MAKO/blob/main/engine/README.md#2-launch-the-game-with-mako")
        }
    }

    CenteredDialog {
        id: create_dialog
        objectName: "create_profile_dialog"
        name: t.createNewProfile
        acceptOnConfirm: false
        onConfirm: if (backend.createProfile(create_name.text)) close()

        Label {
            Layout.fillWidth: true
            text: t.createProfileDesc
            wrapMode: Text.WordWrap
        }

        TextField {
            id: create_name
            Layout.fillWidth: true
            placeholderText: t.chooseProfileName
            focus: true
        }
        Label {
            Layout.fillWidth: true
            text: profileErrorText
            visible: text.length > 0
            wrapMode: Text.WordWrap
        }
    }

    CenteredDialog {
        id: rename_dialog
        name: t.renameProfile
        acceptOnConfirm: false
        onConfirm: if (backend.renameProfile(rename_name.text)) close()

        TextField {
            id: rename_name
            Layout.fillWidth: true
            placeholderText: t.chooseProfileName
            focus: true
        }
        Label {
            Layout.fillWidth: true
            text: profileErrorText
            visible: text.length > 0
            wrapMode: Text.WordWrap
        }
    }

    CenteredDialog {
        id: reset_dialog
        objectName: "reset_profile_dialog"
        name: t.confirmReset
        acceptOnConfirm: false
        onConfirm: if (backend.resetProfile()) close()

        Label {
            Layout.fillWidth: true
            text: t.confirmResetMsg
            wrapMode: Text.WordWrap
        }
        Label {
            Layout.fillWidth: true
            text: profileErrorText
            visible: text.length > 0
            wrapMode: Text.WordWrap
        }
    }

    CenteredDialog {
        id: delete_dialog
        name: t.confirmDeletion
        acceptOnConfirm: false
        onConfirm: if (backend.deleteProfile()) close()

        Label {
            Layout.fillWidth: true
            text: t.confirmDeleteMsg
            horizontalAlignment: Text.AlignHCenter
        }
        Label {
            Layout.fillWidth: true
            text: profileErrorText
            visible: text.length > 0
            wrapMode: Text.WordWrap
        }
    }

    LargeDialog {
        id: active_in_dialog
        name: t.activeIn

        List {
            Layout.fillWidth: true
            Layout.fillHeight: true

            model: backend.active_in
            selected: backend.active_in_index
            onSelect: index => {
                backend.active_in_index = index;
                var idx = backend.active_in.index(index, 0);
                active_in_name.text = backend.active_in.data(idx);
            }
        }

        RowLayout {
            spacing: 8

            TextField {
                id: active_in_name
                Layout.fillWidth: true
                placeholderText: t.activeInPlaceholder
                focus: true
            }
            // Square icon buttons as tall as the text field beside them.
            Button {
                Layout.preferredWidth: active_in_name.implicitHeight
                Layout.preferredHeight: active_in_name.implicitHeight
                icon.name: "list-add"
                onClicked: backend.addActiveIn(active_in_name.text)
            }
            Button {
                Layout.preferredWidth: active_in_name.implicitHeight
                Layout.preferredHeight: active_in_name.implicitHeight
                icon.name: "list-remove"
                onClicked: backend.removeActiveIn()
            }
        }
    }

    SplitView {
        anchors.fill: parent
        orientation: Qt.Horizontal

        Pane {
            SplitView.minimumWidth: 200
            SplitView.preferredWidth: 250
            SplitView.maximumWidth: 300

            Label {
                text: t.profiles
                Layout.fillWidth: true
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
            }

            List {
                model: backend.profiles
                selected: backend.profile_index
                onSelect: index => backend.profile_index = index
            }

            Button {
                Layout.fillWidth: true
                text: t.detectRunningGame
                onClicked: running_games_dialog.open()
            }
            Button {
                Layout.fillWidth: true
                text: t.createNewProfile
                onClicked: {
                    backend.clearProfileOperationError();
                    create_name.text = "";
                    create_dialog.open();
                }
            }
            Button {
                Layout.fillWidth: true
                text: t.renameProfile
                enabled: backend.can_manage_profile
                onClicked: {
                    backend.clearProfileOperationError();
                    // Renaming edits the TOML profile name, not the friendly label.
                    rename_name.text = backend.profile_name;
                    rename_dialog.open();
                }
            }
            Button {
                Layout.fillWidth: true
                text: t.resetProfile
                enabled: backend.available
                onClicked: {
                    backend.clearProfileOperationError();
                    reset_dialog.open();
                }
            }
            Button {
                Layout.fillWidth: true
                text: t.deleteProfile
                enabled: backend.can_manage_profile
                onClicked: {
                    backend.clearProfileOperationError();
                    delete_dialog.open();
                }
            }
            Label {
                Layout.fillWidth: true
                text: profileErrorText
                visible: text.length > 0 && !create_dialog.visible && !rename_dialog.visible && !reset_dialog.visible && !delete_dialog.visible
                wrapMode: Text.WordWrap
            }
        }

        ScrollView {
            id: settings_scroll
            objectName: "settings_scroll"
            readonly property int frameInset: 12
            SplitView.fillWidth: true
            clip: true
            contentWidth: availableWidth
            leftPadding: frameInset
            rightPadding: frameInset
            topPadding: frameInset
            bottomPadding: frameInset
            // Style scrollbars, such as KDE's, are wider than the margin and
            // covered the groups' edge. A slim pill in the shader editor's
            // style fits inside the trailing margin, so the groups keep the
            // same inset on both sides in every style.
            ScrollBar.vertical: Basic.ScrollBar {
                id: settingsScrollbar
                objectName: "settings_scrollbar"
                readonly property int thumbWidth: 6
                parent: settings_scroll
                palette: settings_scroll.palette
                policy: size < 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                padding: 0
                leftPadding: (settings_scroll.frameInset - thumbWidth) / 2
                rightPadding: leftPadding
                x: settings_scroll.mirrored ? 0 : settings_scroll.width - width
                y: settings_scroll.topPadding
                height: settings_scroll.availableHeight
                contentItem: Rectangle {
                    implicitWidth: settingsScrollbar.thumbWidth
                    implicitHeight: settingsScrollbar.thumbWidth
                    radius: width / 2
                    color: settingsScrollbar.palette.text
                    opacity: settingsScrollbar.pressed || settingsScrollbar.hovered ? 0.8 : 0.58
                }
            }

            ColumnLayout {
                width: settings_scroll.availableWidth
                spacing: 12

                // The version and release codename, styled as MAKO Decky's identity line: the whole line at half
                // opacity, a muted dash and the codename in MAKO's accent.
                Row {
                    objectName: "releaseIdentity"
                    readonly property string text: "v" + mainWindow.releaseVersion
                        + (mainWindow.releaseCodename ? " - " + mainWindow.releaseCodename : "")
                    Layout.alignment: Qt.AlignHCenter
                    opacity: 0.5
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text

                    Label {
                        textFormat: Text.PlainText
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.55
                        text: "v" + mainWindow.releaseVersion
                    }
                    Label {
                        visible: mainWindow.releaseCodename.length > 0
                        leftPadding: 6
                        rightPadding: 6
                        textFormat: Text.PlainText
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: "#557f88"
                        text: "-"
                    }
                    Label {
                        visible: mainWindow.releaseCodename.length > 0
                        textFormat: Text.PlainText
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.55
                        color: "#83bff0"
                        text: mainWindow.releaseCodename
                    }
                }

                Group {
                    id: supportSection
                    name: t.supportTitle
                    label: Item {}
                    topPadding: padding
                    contentSpacing: padding

                    Button {
                        id: supportHeader
                        Layout.fillWidth: true
                        flat: true
                        checkable: true
                        checked: backend.support_expanded
                        text: supportSection.name
                        topPadding: 6
                        bottomPadding: topPadding
                        leftPadding: horizontalPadding
                        rightPadding: horizontalPadding
                        background: Rectangle {
                            radius: 4
                            color: supportHeader.down ? supportHeader.palette.mid :
                                supportHeader.hovered ? supportHeader.palette.button :
                                "transparent"
                            border.color: supportHeader.visualFocus ? supportHeader.palette.highlight : "transparent"
                            border.width: supportHeader.visualFocus ? 2 : 0
                        }
                        contentItem: Item {
                            implicitWidth: supportHeaderRow.implicitWidth
                            implicitHeight: supportHeaderRow.implicitHeight

                            Row {
                                id: supportHeaderRow
                                anchors.centerIn: parent
                                spacing: supportHeader.spacing

                                Canvas {
                                    width: 10
                                    height: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    rotation: supportHeader.checked ? 90 : 0
                                    property color strokeColor: supportHeader.palette.buttonText
                                    onStrokeColorChanged: requestPaint()
                                    onPaint: {
                                        const ctx = getContext("2d")
                                        ctx.clearRect(0, 0, width, height)
                                        ctx.strokeStyle = strokeColor
                                        ctx.lineWidth = 1.5
                                        ctx.lineCap = "round"
                                        ctx.lineJoin = "round"
                                        ctx.beginPath()
                                        ctx.moveTo(3.5, 2)
                                        ctx.lineTo(6.5, 5)
                                        ctx.lineTo(3.5, 8)
                                        ctx.stroke()
                                    }
                                }
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: supportHeader.text
                                    font: supportHeader.font
                                    color: supportHeader.palette.buttonText
                                }
                            }
                        }
                        onToggled: backend.support_expanded = checked
                    }

                    ColumnLayout {
                        visible: supportHeader.checked
                        Layout.fillWidth: true
                        spacing: 12

                        Label {
                            Layout.fillWidth: true
                            text: t.supportDescription
                            wrapMode: Text.WordWrap
                        }
                        RowLayout {
                            component SupportButton: Button {
                                font.pointSize: mainWindow.font.pointSize * 0.9
                            }
                            SupportButton {
                                text: t.supportOpen
                                onClicked: Qt.openUrlExternally(KoFi.donationUrl)
                            }
                            SupportButton {
                                text: t.supportShowQr
                                onClicked: supportQrDialog.open()
                            }
                        }
                    }
                }

                Group {
                    name: t.globalSettings

                    GroupEntry {
                        title: t.allowFp16
                        description: t.allowFp16Desc
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.allow_fp16
                            onToggled: backend.allow_fp16 = checked
                        }
                    }

                    GroupEntry {
                        title: t.losslessDllPath
                        description: t.losslessDllDesc
                        compactRestartMarker: true

                        FileEdit {
                            Layout.fillWidth: true

                            title: t.selectLosslessDll
                            filter: t.dllFilter
                            allFilesFilter: t.allFilesFilter

                            text: backend.dll
                            onUpdate: text => backend.dll = text
                        }
                    }
                }

                Group {
                    name: t.powerProfiles
                    enabled: backend.available

                    GroupEntry {
                        title: t.separatePowerModes
                        description: t.powerProfilesDesc

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.separate_power_modes
                            onToggled: backend.separate_power_modes = checked
                        }
                    }

                    GroupEntry {
                        title: t.editPowerMode
                        revealDepth: 1
                        visible: backend.separate_power_modes

                        ComboBox {
                            Layout.fillWidth: true
                            model: [t.powerShared, t.powerHandheld, t.powerDocked]
                            currentIndex: backend.power_mode
                            onActivated: backend.power_mode = currentIndex
                        }
                    }
                }

                Group {
                    name: t.profileMatching
                    enabled: backend.available

                    GroupEntry {
                        title: t.activeIn
                        description: t.activeInDesc

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: backend.matched_processes.length > 0
                                    ? backend.matched_processes
                                    : t.noMatchedProcesses
                                elide: Text.ElideMiddle
                            }

                            Button {
                                text: t.editEllipsis
                                onClicked: active_in_dialog.open()
                            }
                        }
                    }
                }

                Group {
                    name: t.frameGeneration
                    enabled: backend.available

                    GroupEntry {
                        title: t.frameGenerationProvisioned
                        description: t.frameGenerationProvisionedDesc
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.frame_generation_provisioned
                            onToggled: backend.frame_generation_provisioned = checked
                        }
                    }

                    GroupEntry {
                        objectName: "fg_model"
                        title: t.fgModel
                        description: t.fgModelDesc
                        visible: backend.frame_generation_provisioned
                        compactRestartMarker: true
                        // Every model stays selectable. The notice says what runs instead of
                        // a missing or failed LSFG, and whether MAKO FG itself is missing.
                        notice: [
                            backend.lsfg_missing ? t.losslessLsfgMissing
                                : backend.lsfg_incompatible ? t.losslessLsfgIncompatible
                                : backend.lsfg_next_unavailable ? t.losslessLsfgNextUnavailable
                                : backend.lsfg_untested ? t.losslessLsfgUntested
                                : backend.lsfg_unverified ? t.losslessInspectionWarning : "",
                            // mako-cli names a branch only for a failed or untested
                            // model, and never when the DLL is already on it. The
                            // default "public" branch means leaving a beta.
                            backend.lsfg_branch_advice === "public" ? t.losslessBranchTipPublic
                                : backend.lsfg_branch_advice !== ""
                                ? t.losslessBranchTip.split("{branch}").join(backend.lsfg_branch_advice) : "",
                            backend.mako_fg_warning ? t.makoFgMissing : ""
                        ].filter(text => text !== "").join("\n\n")
                        noticeIsWarning: !backend.lsfg_unverified || backend.mako_fg_warning

                        ModelComboBox {
                            id: fg_model_picker
                            // LSFG 3.1 Quality and Performance share the restart-bound
                            // Lossless Scaling model and differ by the live lighter
                            // variant, which Ultra Performance always forces. LSFG Next
                            // is a restart-bound model of its own without that variant,
                            // listed directly below MAKO FG.
                            readonly property var choices: backend.ultra_performance
                                ? ["mako-fg", "lsfg-next", "lsfg-performance"]
                                : ["mako-fg", "lsfg-next", "lsfg-quality", "lsfg-performance"]
                            readonly property var labels: ({
                                "mako-fg": "MAKO FG",
                                "lsfg-quality": t.fgModelLsfgQuality,
                                "lsfg-performance": t.fgModelLsfgPerformance,
                                "lsfg-next": t.fgModelLsfgNext
                            })
                            Layout.fillWidth: true
                            model: choices.map(choice => labels[choice])
                            function savedIndex() { return choices.indexOf(backend.frame_generation_model === "mako-fg"
                                ? "mako-fg"
                                : backend.lsfg_model === "lsfg-next" ? "lsfg-next"
                                : backend.performance_mode ? "lsfg-performance" : "lsfg-quality") }
                            selectionIndex: savedIndex()
                            unavailableIndexes: backend.mako_fg_unavailable ? [choices.indexOf("mako-fg")] : []
                            onChoiceActivated: index => {
                                const choice = choices[index]
                                backend.frame_generation_model = choice === "mako-fg" ? "mako-fg" : "lossless-scaling"
                                if (choice === "mako-fg")
                                    return
                                backend.lsfg_model = choice === "lsfg-next" ? "lsfg-next" : "lsfg-3.1"
                                if (choice !== "lsfg-next")
                                    backend.performance_mode = choice === "lsfg-performance"
                            }
                        }
                    }

                    GroupEntry {
                        title: t.makoFgMode
                        description: t.makoFgModeDesc
                        revealDepth: 1
                        visible: backend.frame_generation_provisioned && backend.frame_generation_model === "mako-fg"

                        ComboBox {
                            Layout.alignment: Qt.AlignRight
                            // Ultra Performance uses at least Performance.
                            readonly property var values: backend.ultra_performance
                                ? ["performance", "extra-performance"]
                                : ["quality", "balanced", "performance", "extra-performance"]
                            readonly property var labels: ({
                                "quality": t.makoFgModeQuality,
                                "balanced": t.makoFgModeBalanced,
                                "performance": t.makoFgModePerformance,
                                "extra-performance": t.makoFgModeExtraPerformance
                            })
                            model: values.map(value => labels[value])
                            currentIndex: Math.max(values.indexOf(backend.mako_fg_mode), 0)
                            onActivated: backend.mako_fg_mode = values[index]
                        }
                    }

                    GroupEntry {
                        objectName: "fg_movement_input"
                        title: t.fgMovementInput
                        description: t.fgMovementInputDesc
                        compactOptionalMarker: true
                        revealDepth: 1
                        visible: backend.frame_generation_provisioned && backend.frame_generation_model === "mako-fg"
                        // The Renderer reads input devices as the game's user, which may not read keyboards.
                        notice: !backend.fg_movement_input_unreadable ? ""
                            : backend.fg_movement_input === "wasd" || backend.fg_movement_input === "arrows"
                                ? t.fgInputKeyboardUnreadable : t.fgInputGamepadUnreadable

                        ComboBox {
                            Layout.alignment: Qt.AlignRight
                            readonly property var values: ["off", "left-stick", "right-stick", "wasd", "arrows"]
                            readonly property var labels: ({
                                "off": t.fgInputOff,
                                "left-stick": t.fgInputLeftStick,
                                "right-stick": t.fgInputRightStick,
                                "wasd": t.fgInputWasd,
                                "arrows": t.fgInputArrows
                            })
                            model: values.map(value => labels[value])
                            currentIndex: Math.max(values.indexOf(backend.fg_movement_input), 0)
                            onActivated: backend.fg_movement_input = values[index]
                        }
                    }

                    GroupEntry {
                        objectName: "fg_camera_input"
                        title: t.fgCameraInput
                        description: t.fgCameraInputDesc
                        compactOptionalMarker: true
                        revealDepth: 1
                        visible: backend.frame_generation_provisioned && backend.frame_generation_model === "mako-fg"
                        // The Renderer reads input devices as the game's user, which may not read mice.
                        notice: !backend.fg_camera_input_unreadable ? ""
                            : backend.fg_camera_input === "mouse" ? t.fgInputMouseUnreadable : t.fgInputGamepadUnreadable

                        ComboBox {
                            Layout.alignment: Qt.AlignRight
                            readonly property var values: ["off", "left-stick", "right-stick", "mouse"]
                            readonly property var labels: ({
                                "off": t.fgInputOff,
                                "left-stick": t.fgInputLeftStick,
                                "right-stick": t.fgInputRightStick,
                                "mouse": t.fgInputMouse
                            })
                            model: values.map(value => labels[value])
                            currentIndex: Math.max(values.indexOf(backend.fg_camera_input), 0)
                            onActivated: backend.fg_camera_input = values[index]
                        }
                    }

                    GroupEntry {
                        objectName: "fg_motion_boost"
                        title: t.fgMotionBoost
                        description: t.fgMotionBoostDesc
                        revealDepth: 1
                        visible: backend.frame_generation_provisioned && backend.frame_generation_model === "mako-fg"

                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: boostSlider.levelName
                        }
                        Slider {
                            id: boostSlider
                            objectName: "fgMotionBoostSlider"
                            Layout.fillWidth: true
                            readonly property var values: ["off", "medium", "strong", "extreme"]
                            readonly property var labels: [t.fgInputOff, t.fgBoostMedium, t.fgBoostStrong, t.fgBoostExtreme]
                            readonly property string levelName: labels[Math.round(value)]
                            Accessible.name: t.fgMotionBoost
                            Accessible.description: levelName
                            from: 0
                            to: values.length - 1
                            stepSize: 1
                            snapMode: Slider.SnapAlways
                            value: Math.max(values.indexOf(backend.fg_motion_boost), 0)
                            onMoved: backend.fg_motion_boost = values[Math.round(value)]
                        }
                    }

                    GroupEntry {
                        title: t.frameGenerationType
                        description: t.frameGenerationTypeDesc
                        visible: backend.frame_generation_provisioned

                        ComboBox {
                            objectName: "frameGenerationTypePicker"
                            Layout.fillWidth: true
                            // Fixed, Adaptive, then Partitioned, as in MAKO Decky.
                            readonly property var values: ["fixed", "adaptive", "partitioned"]
                            model: [t.frameGenerationTypeFixed, t.frameGenerationTypeAdaptive,
                                t.frameGenerationTypePartitioned]
                            currentIndex: Math.max(values.indexOf(backend.frame_generation_type), 0)
                            onActivated: index => backend.selectFrameGenerationType(values[index], partitionedEntry.refreshHz)
                        }
                    }

                    GroupEntry {
                        title: t.fractionalAdaptive
                        description: t.fractionalAdaptiveDesc
                        revealDepth: 1
                        visible: backend.frame_generation_provisioned && backend.adaptive

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.fractional_adaptive
                            onToggled: backend.fractional_adaptive = checked
                        }
                    }

                    GroupEntry {
                        title: backend.adaptive_target_refresh_rate
                            ? t.fallbackTargetFps : t.targetFps
                        description: backend.adaptive_target_refresh_rate
                            ? t.fallbackTargetFpsDesc : t.targetFpsDesc
                        revealDepth: 1
                        visible: backend.frame_generation_provisioned && backend.adaptive

                        SpinBox {
                            Layout.alignment: Qt.AlignRight

                            enabled: !backend.adaptive_target_refresh_rate

                            from: backend.minimum_target_fps
                            to: backend.maximum_target_fps

                            value: backend.target_fps
                            onValueModified: backend.target_fps = value
                        }
                    }

                    GroupEntry {
                        title: t.adaptiveTargetRefreshRate
                        description: t.adaptiveTargetRefreshRateDesc
                        revealDepth: 1
                        visible: backend.frame_generation_provisioned && backend.adaptive

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.adaptive_target_refresh_rate
                            onToggled: backend.adaptive_target_refresh_rate = checked
                        }
                    }

                    GroupEntry {
                        title: t.realFramePriority
                        description: backend.adaptive_fractional_real_frame_priority === "auto"
                            ? t.realFramePriorityDesc + " " + t.realFramePriorityAutoDesc
                            : t.realFramePriorityDesc + " "
                                + t.realFramePriorityActivePrefix
                                + Number(backend.adaptive_fractional_real_frame_priority_cap.toFixed(1))
                                + t.realFramePriorityActiveSuffix
                        revealDepth: 2
                        visible: backend.frame_generation_provisioned
                            && backend.fractional_adaptive

                        ComboBox {
                            Layout.fillWidth: true
                            function priorityOption(label, id, target) {
                                const cap = backend.fractionalRealFramePriorityCapFor(id)
                                return t.realFramePriorityOption
                                    .replace("{priority}", label)
                                    .replace("{cap}", Number(cap.toFixed(1)))
                                    .replace("{percent}", Math.round(cap / target * 100))
                            }
                            model: [
                                t.automatic,
                                priorityOption(t.low, "low", backend.target_fps),
                                priorityOption(t.medium, "medium", backend.target_fps),
                                priorityOption(t.high, "high", backend.target_fps),
                                priorityOption(t.veryHigh, "very-high", backend.target_fps)
                            ]
                            currentIndex: ["auto", "low", "medium", "high", "very-high"]
                                .indexOf(backend.adaptive_fractional_real_frame_priority)
                            onActivated: index => backend.adaptive_fractional_real_frame_priority =
                                ["auto", "low", "medium", "high", "very-high"][index]
                        }
                    }

                    GroupEntry {
                        title: t.adaptiveFpsCapPrefix + (backend.target_fps / 2) + t.adaptiveFpsCapSuffix
                        description: t.adaptiveFpsCapDesc
                        revealDepth: 1
                        visible: backend.frame_generation_provisioned && backend.adaptive

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.adaptive_auto_base_fps_cap
                            onToggled: backend.adaptive_auto_base_fps_cap = checked
                        }
                    }

                    GroupEntry {
                        title: t.maxAdaptiveMultiplier
                        description: t.maxAdaptiveMultiplierDesc
                        revealDepth: 1
                        visible: backend.frame_generation_provisioned && backend.adaptive

                        ComboBox {
                            Layout.fillWidth: true
                            model: ["0" + t.multiplierX, "2" + t.multiplierX, "3" + t.multiplierX, "4" + t.multiplierX, "5" + t.multiplierX]
                            currentIndex: backend.frame_generation_factor_index
                            onActivated: index => backend.frame_generation_factor_index = index
                        }
                    }

                    GroupEntry {
                        title: t.multiplier
                        description: t.multiplierDesc
                        revealDepth: 1
                        visible: backend.frame_generation_provisioned
                            && backend.frame_generation_type === "fixed"

                        ComboBox {
                            Layout.fillWidth: true
                            model: ["0" + t.multiplierX, "2" + t.multiplierX, "3" + t.multiplierX, "4" + t.multiplierX, "5" + t.multiplierX]
                            currentIndex: backend.frame_generation_factor_index
                            onActivated: index => backend.frame_generation_factor_index = index
                        }
                    }

                    GroupEntry {
                        id: partitionedEntry
                        // The real FPS that applies and the output ratio it delivers, such as 50 · 2.4x.
                        title: t.partitionedRealFps + " (" + (paused ? t.partitionedPaused
                            : appliedRealFps + " · " + ratioText + "x") + ")"
                        description: t.partitionedRealFpsDesc
                        revealDepth: 1
                        visible: backend.frame_generation_provisioned
                            && backend.frame_generation_type === "partitioned"
                        // The game may be on a different screen. Use Qt's screen only without Renderer feedback.
                        readonly property int refreshHz: backend.display_refresh_hz > 1 ? backend.display_refresh_hz
                            : Screen.refreshRate > 1 ? Math.round(Screen.refreshRate) : 120
                        readonly property int outputFps: backend.partitioned_output_limit_fps > 0
                            ? Math.min(backend.partitioned_output_limit_fps, refreshHz) : refreshHz
                        // The lowest real FPS 5x fills.
                        readonly property int firstStop: Math.ceil(outputFps / 5)
                        // The final step before pause leaves room for one generated frame.
                        readonly property int lastStop: Math.max(firstStop, outputFps - 1)
                        readonly property int maximumRealFps: backend.base_fps_cap > 0
                            ? Math.max(firstStop, Math.min(backend.base_fps_cap, lastStop)) : lastStop
                        // A temporary limit can consume the entire split without pausing generation in the profile.
                        readonly property int realFps: backend.base_fps_cap > 0
                            ? Math.min(backend.partitioned_real_fps, backend.base_fps_cap) : backend.partitioned_real_fps
                        readonly property bool paused: !backend.frame_generation_enabled || realFps >= refreshHz
                        readonly property int appliedRealFps: Math.min(realFps, outputFps)
                        // The stop the handle stands on for the real FPS that applies.
                        readonly property int appliedStop: Math.min(Math.max(appliedRealFps, firstStop), lastStop)
                        readonly property int generatedFps: Math.max(0,
                            Math.min(appliedRealFps * backend.multiplier, outputFps) - appliedRealFps)
                        readonly property string ratioText: {
                            const ratio = appliedRealFps > 0 ? (appliedRealFps + generatedFps) / appliedRealFps : 0
                            if (Number.isInteger(ratio)) return ratio.toFixed(0)
                            const rounded = ratio.toFixed(1)
                            return rounded.endsWith(".0") ? ratio.toFixed(2) : rounded
                        }
                        // How the generated frames fall after each real frame: one count per slot, the first right
                        // after a real frame, such as 50 and 20 for 50 real at 3x on 120 Hz.
                        readonly property var slots: {
                            const counts = []
                            for (let slot = 0; slot < backend.multiplier - 1; ++slot) {
                                const count = Math.min(appliedRealFps, generatedFps - slot * appliedRealFps)
                                if (count <= 0)
                                    break
                                counts.push(count)
                            }
                            return counts
                        }
                        readonly property int slotCount: paused ? 0 : slots.length
                        // Real frames in MAKO's accent and generated frames in purple, each slot in its own colour from
                        // purple to rose, as in MAKO Decky.
                        readonly property color realColor: "#83bff0"
                        readonly property color generatedColor: "#a98bd8"
                        readonly property var slotColors: [generatedColor, "#c590dd", "#dd94c8", "#e899a9"]
                        notice: !paused && realFps < backend.partitioned_real_fps && realFps < outputFps
                            ? t.partitionedLimitRelation.replace("{fps}", appliedRealFps) : ""
                        noticeIsWarning: false
                        // The split and its three labels get up to half the row.
                        controlPreferredWidth: Math.max(160, Math.min(400, width * 0.5))

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Basic.Slider {
                                id: partitionedSlider
                                objectName: "partitionedSplit"
                                Layout.fillWidth: true
                                // Both the track and its handle span the combined output.
                                from: 0
                                to: partitionedEntry.outputFps
                                // Arrow keys move one FPS. The handle snaps below to the stop that applies.
                                stepSize: 1
                                snapMode: Slider.NoSnap
                                // The handle sits at the real FPS that applies, so a lower limit moves it.
                                value: partitionedEntry.paused ? to : partitionedEntry.appliedRealFps
                                // Pressing right at the Real FPS Limit pauses generation. Dragging stops
                                // at the limit unless the user reaches the pause stop at the far right.
                                onMoved: {
                                    const pastLimit = !partitionedSlider.pressed && !partitionedEntry.paused
                                        && value > partitionedEntry.appliedRealFps
                                        && partitionedEntry.appliedStop >= partitionedEntry.maximumRealFps
                                    const target = pastLimit
                                            || value >= (partitionedEntry.lastStop + to) / 2
                                        ? to
                                        : Math.min(Math.max(Math.round(value), partitionedEntry.firstStop),
                                            partitionedEntry.maximumRealFps)
                                    if (target !== (partitionedEntry.paused ? to : partitionedEntry.appliedRealFps))
                                        backend.setPartitionedSplit(target, partitionedEntry.refreshHz)
                                    value = Qt.binding(() => partitionedEntry.paused ? to : partitionedEntry.appliedRealFps)
                                }

                                // The real piece covers the real FPS that applies, and each generated slot follows as its
                                // own piece, all sized against the output target, with a small gap between.
                                background: Item {
                                    id: partitionedTrack
                                    x: partitionedSlider.leftPadding
                                    y: partitionedSlider.topPadding + partitionedSlider.availableHeight / 2 - height / 2
                                    width: partitionedSlider.availableWidth
                                    height: 6
                                    readonly property real gap: 2
                                    readonly property real realEnd: partitionedEntry.paused
                                        ? width : span(partitionedEntry.appliedRealFps)
                                    // The track width a count of frames covers.
                                    function span(count) {
                                        return count / partitionedEntry.outputFps * width
                                    }
                                    function slotStart(index) {
                                        let before = 0
                                        for (let slot = 0; slot < index; ++slot)
                                            before += partitionedEntry.slots[slot]
                                        return realEnd + span(before)
                                    }
                                    readonly property real filledEnd: Math.min(width,
                                        slotStart(partitionedEntry.slotCount))

                                    Rectangle {
                                        width: Math.max(0, partitionedTrack.realEnd
                                            - (partitionedTrack.realEnd < partitionedTrack.width ? partitionedTrack.gap / 2 : 0))
                                        height: parent.height
                                        radius: 3
                                        color: partitionedEntry.realColor
                                    }
                                    Repeater {
                                        model: partitionedEntry.slotCount
                                        Rectangle {
                                            required property int index
                                            objectName: "partitionedSlotPiece"
                                            readonly property real start: Math.min(partitionedTrack.width,
                                                partitionedTrack.slotStart(index) + partitionedTrack.gap / 2)
                                            readonly property real end: Math.min(partitionedTrack.width,
                                                partitionedTrack.slotStart(index + 1) - partitionedTrack.gap / 2)
                                            x: start
                                            width: Math.max(0, end - start)
                                            height: partitionedTrack.height
                                            radius: 3
                                            color: partitionedEntry.slotColors[index % partitionedEntry.slotColors.length]
                                        }
                                    }
                                    // Refresh slots no frame fills, when the multiplier cannot reach the refresh rate.
                                    Rectangle {
                                        visible: !partitionedEntry.paused
                                            && partitionedTrack.filledEnd + partitionedTrack.gap < partitionedTrack.width
                                        x: partitionedTrack.filledEnd + partitionedTrack.gap / 2
                                        width: Math.max(0, partitionedTrack.width - x)
                                        height: parent.height
                                        radius: 3
                                        color: Qt.rgba(1, 1, 1, 0.12)
                                    }
                                }

                                // A light handle that stands out on both colours, as MAKO Decky's slider.
                                handle: Rectangle {
                                    x: partitionedSlider.leftPadding
                                        + partitionedSlider.visualPosition * (partitionedSlider.availableWidth - width)
                                    y: partitionedSlider.topPadding + partitionedSlider.availableHeight / 2 - height / 2
                                    implicitWidth: 18
                                    implicitHeight: 18
                                    radius: width / 2
                                    color: partitionedSlider.pressed ? "#d4dce4" : "#eef2f6"
                                    border.width: partitionedSlider.visualFocus ? 2 : 1
                                    border.color: partitionedSlider.visualFocus
                                        ? partitionedEntry.realColor : Qt.rgba(0, 0, 0, 0.35)
                                }
                            }

                            // Each count at its end of the bar and the multiplier between them, on a line of its own when
                            // the column is too narrow. The row has no width of its own, so it never widens the column.
                            Item {
                                id: partitionedLabels
                                objectName: "partitionedSplitLabels"
                                Layout.fillWidth: true
                                readonly property int gap: 8
                                readonly property bool oneLine: partitionedEntry.paused
                                    || partitionedReal.implicitWidth + partitionedMultiplier.implicitWidth
                                        + partitionedGenerated.implicitWidth + 2 * gap <= width
                                implicitHeight: partitionedReal.implicitHeight
                                    + (oneLine ? 0 : partitionedMultiplier.implicitHeight)

                                Label {
                                    id: partitionedReal
                                    width: Math.min(implicitWidth, parent.width)
                                    elide: Text.ElideRight
                                    font.pixelSize: 12
                                    text: partitionedEntry.paused ? t.partitionedSplitPaused
                                        : t.partitionedSplitReal.replace("{real}", partitionedEntry.appliedRealFps)
                                    color: partitionedEntry.realColor
                                }
                                Label {
                                    id: partitionedMultiplier
                                    objectName: "partitionedSplitMultiplier"
                                    visible: !partitionedEntry.paused
                                    width: Math.min(implicitWidth, parent.width)
                                    elide: Text.ElideRight
                                    x: partitionedLabels.oneLine
                                        ? partitionedReal.implicitWidth + (parent.width - partitionedReal.implicitWidth
                                            - partitionedGenerated.implicitWidth - width) / 2
                                        : (parent.width - width) / 2
                                    y: partitionedLabels.oneLine ? 0 : partitionedReal.implicitHeight
                                    font.pixelSize: 12
                                    text: partitionedEntry.outputFps < partitionedEntry.refreshHz
                                        ? t.partitionedSplitLimit.replace("{limit}", partitionedEntry.outputFps)
                                        : t.partitionedSplitMultiplier.replace("{multiplier}", backend.multiplier)
                                            .replace("{refresh}", partitionedEntry.refreshHz)
                                }
                                Label {
                                    id: partitionedGenerated
                                    visible: !partitionedEntry.paused
                                    anchors.right: parent.right
                                    font.pixelSize: 12
                                    text: t.partitionedSplitGenerated.replace("{generated}", partitionedEntry.generatedFps)
                                    color: partitionedEntry.generatedColor
                                }
                            }
                        }
                    }

                    GroupEntry {
                        title: t.smoothCadence
                        description: t.smoothCadenceDesc
                        visible: backend.frame_generation_provisioned

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.adaptive_stable_cadence
                            onToggled: backend.adaptive_stable_cadence = checked
                        }
                    }

                    GroupEntry {
                        title: t.gamescopeVrrMode
                        description: t.gamescopeVrrModeDesc
                        visible: backend.frame_generation_provisioned

                        ComboBox {
                            Layout.fillWidth: true
                            model: [t.gamescopeVrrFollowSteam, t.gamescopeVrrOn, t.gamescopeVrrOff]
                            currentIndex: ["follow-steam", "on", "off"].indexOf(backend.gamescope_vrr_mode)
                            onActivated: index => backend.gamescope_vrr_mode = ["follow-steam", "on", "off"][index]
                        }
                    }

                    GroupEntry {
                        title: t.gpu
                        description: t.gpuDesc
                        visible: backend.frame_generation_provisioned
                        compactRestartMarker: true

                        ComboBox {
                            Layout.fillWidth: true

                            model: backend.gpus
                            currentIndex: backend.gpu
                            onActivated: index => backend.gpu = index
                        }
                    }
                }

                Group {
                    name: t.scalingSettings
                    enabled: backend.available

                    GroupEntry {
                        title: t.scalingEnabled
                        description: t.scalingEnabledDesc + "\n\n" + t.scalingEnabledWarning
                        experimentalLabel: t.experimentalLabel
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.scaling_enabled
                            onToggled: backend.scaling_enabled = checked
                        }
                    }

                    GroupEntry {
                        objectName: "scaling_method"
                        title: t.scalingMethod
                        description: t.scalingMethodDesc
                        visible: backend.scaling_enabled
                        enabled: backend.scaling_enabled && !backend.ultra_performance
                        // Every method stays selectable. The notice says when MAKO Scaler
                        // runs instead of a missing or failed LS1.
                        notice: [
                            backend.ls1_missing ? t.losslessLs1Missing
                                : backend.ls1_incompatible ? t.losslessLs1Incompatible
                                : backend.ls1_untested ? t.losslessLs1Untested
                                : backend.ls1_unverified ? t.losslessInspectionWarning : "",
                            backend.ls1_branch_advice !== ""
                                ? t.losslessBranchTip.split("{branch}").join(backend.ls1_branch_advice) : ""
                        ].filter(text => text !== "").join("\n\n")
                        noticeIsWarning: !backend.ls1_unverified

                        ModelComboBox {
                            Layout.fillWidth: true
                            model: [t.scalingMethodNative, t.scalingMethodMako, t.scalingMethodLs1, t.scalingMethodLs1Performance]
                            id: scaling_model_picker
                            function savedIndex() { return backend.ultra_performance ? 1 : backend.scaling_method === "native" ? 0 : backend.scaling_method === "ls1" ? 2 : backend.scaling_method === "ls1-performance" ? 3 : 1 }
                            selectionIndex: savedIndex()
                            onChoiceActivated: index => {
                                backend.scaling_method = index === 0 ? "native" : index === 2 ? "ls1" : index === 3 ? "ls1-performance" : "mako"
                            }
                        }
                    }

                    GroupEntry {
                        title: t.scalingSupersampling
                        description: t.scalingSupersamplingDesc + (backend.scaling_supersampling ? "\n\n" + t.scalingSupersamplingWarning : "")
                        visible: backend.scaling_enabled
                        enabled: backend.scaling_enabled

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.scaling_supersampling
                            onToggled: backend.scaling_supersampling = checked
                        }
                    }

                    GroupEntry {
                        title: t.scalingFactor
                        description: t.scalingFactorDesc
                        visible: backend.scaling_enabled
                        enabled: backend.scaling_enabled

                        FlowSlider {
                            Layout.fillWidth: true

                            from: backend.minimum_scaling_factor
                            to: backend.maximum_scaling_factor

                            value: backend.scaling_factor
                            onUpdate: value => backend.scaling_factor = value
                        }
                    }

                    GroupEntry {
                        title: t.scalingSharpness
                        description: t.scalingSharpnessDesc
                        revealDepth: 1
                        visible: backend.scaling_enabled && backend.scaling_method !== "native"
                        enabled: backend.scaling_enabled && backend.scaling_method !== "native"

                        FlowSlider {
                            Layout.fillWidth: true

                            from: backend.minimum_scaling_sharpness
                            to: backend.maximum_scaling_sharpness

                            value: backend.scaling_sharpness
                            onUpdate: value => backend.scaling_sharpness = value
                        }
                    }

                    GroupEntry {
                        objectName: "scaling_anti_aliasing"
                        title: t.scalingAntiAliasing
                        description: t.scalingAntiAliasingDesc
                        revealDepth: 1
                        // A MAKO Scaler stage, which Ultra Performance also selects.
                        visible: backend.scaling_enabled &&
                            (backend.ultra_performance || backend.scaling_method === "mako")
                        enabled: visible

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.scaling_anti_aliasing
                            onToggled: backend.scaling_anti_aliasing = checked
                        }
                    }
                }

                Group {
                    name: t.shaderSettings
                    enabled: backend.available

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: t.shaderSettingsDesc
                        color: Qt.rgba(palette.text.r, palette.text.g, palette.text.b, 0.7)
                    }

                    GroupEntry {
                        title: t.enableShaders
                        description: t.enableShadersDesc
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight
                            checked: backend.enable_vkbasalt
                            onToggled: backend.enable_vkbasalt = checked
                        }
                    }

                    GroupEntry {
                        title: t.shaderEffects
                        description: t.shaderEffectsDesc
                        visible: backend.enable_vkbasalt

                        ColumnLayout {
                            id: effectStack
                            Layout.fillWidth: true
                            property var bundledEffectIds: ["none", "hdr_look", "clarity", "levels_plus", "vibrance", "colourfulness", "curves", "deband", "technicolor2", "dpx", "bleach_bypass", "noir", "technicolor", "monochrome", "sepia", "film_grain", "vignette", "cartoon", "nostalgia", "chromatic_aberration", "crop_stretch"]
                            property var bundledEffectLabels: [t.off, t.shaderEffectHdrLook, t.shaderEffectClarity, t.shaderEffectLevelsPlus, t.shaderEffectVibrance, t.shaderEffectColourfulness, t.shaderEffectCurves, t.shaderEffectDeband, t.shaderEffectTechnicolor2, t.shaderEffectDpx, t.shaderEffectBleachBypass, t.shaderEffectNoir, t.shaderEffectTechnicolor, t.shaderEffectMonochrome, t.shaderEffectSepia, t.shaderEffectFilmGrain, t.shaderEffectVignette, t.shaderEffectCartoon, t.shaderEffectNostalgia, t.shaderEffectChromaticAberration, t.shaderEffectCropStretch]

                            property var customEffects: backend.custom_shader_effects
                            property var missingIds: backend.vkbasalt_shader.split(":").filter(function(id) {
                                return id.indexOf("custom/") === 0 && !customEffects.some(function(effect) { return effect.id === id; });
                            })
                            property var effectIds: bundledEffectIds.concat(customEffects.map(function(effect) { return effect.id; }), missingIds)
                            property var effectLabels: bundledEffectLabels.concat(customEffects.map(function(effect) { return t.customShader + ": " + effect.name; }), missingIds.map(function(id) { return t.customShader + ": " + id.slice(7) + " (" + t.shaderDefinitionMissing + ")"; }))

                            Button {
                                Layout.fillWidth: true
                                text: t.shaderEffects + " (" + (backend.vkbasalt_shader === "none" ? 0 : backend.vkbasalt_shader.split(":").length) + ")"
                                onClicked: effectsDialog.open()
                            }

                            FileDialog {
                                id: customShaderPicker
                                title: t.addCustomShader
                                nameFilters: ["ReShade (*.fx)"]
                                onAccepted: backend.addCustomShader(selectedFile.toString())
                            }

                            Dialog {
                                id: effectsDialog
                                parent: Overlay.overlay
                                modal: true
                                focus: true
                                title: t.shaderEffects
                                width: Math.min(520, parent.width - 32)
                                height: Math.min(effectChoices.implicitHeight + effectDescription.implicitHeight + effectActions.implicitHeight + 124, parent.height - 32)
                                x: (parent.width - width) / 2
                                y: (parent.height - height) / 2

                                contentItem: ColumnLayout {
                                    spacing: 8

                                    Label {
                                        id: effectDescription
                                        Layout.fillWidth: true
                                        text: t.shaderEffectsDesc
                                        wrapMode: Text.WordWrap
                                    }

                                    ScrollView {
                                        id: effectsScroll
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        contentWidth: availableWidth
                                        contentHeight: effectChoices.implicitHeight
                                        clip: true
                                        ScrollBar.vertical.policy: ScrollBar.AsNeeded

                                        GridLayout {
                                            id: effectChoices
                                            width: effectsScroll.availableWidth
                                            height: implicitHeight
                                            columns: width >= 460 ? 2 : 1
                                            columnSpacing: 12
                                            rowSpacing: 0

                                            Repeater {
                                                model: effectStack.effectIds.slice(1)
                                                delegate: CheckBox {
                                                    required property string modelData
                                                    Layout.fillWidth: true
                                                    text: (backend.vkbasalt_shader !== "none" && backend.vkbasalt_shader.split(":").indexOf(modelData) >= 0
                                                        ? (backend.vkbasalt_shader.split(":").indexOf(modelData) + 1) + ". " : "")
                                                        + effectStack.effectLabels[effectStack.effectIds.indexOf(modelData)]
                                                    checked: backend.vkbasalt_shader !== "none" && backend.vkbasalt_shader.split(":").indexOf(modelData) >= 0
                                                    onToggled: {
                                                        const current = backend.vkbasalt_shader === "none" ? [] : backend.vkbasalt_shader.split(":")
                                                        const next = checked ? current.concat(modelData) : current.filter(effect => effect !== modelData)
                                                        backend.vkbasalt_shader = next.length ? next.join(":") : "none"
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        id: effectActions
                                        Layout.fillWidth: true
                                        Layout.topMargin: 4

                                        Button {
                                            text: t.off
                                            onClicked: backend.vkbasalt_shader = "none"
                                        }
                                        Item { Layout.fillWidth: true }
                                        Button {
                                            text: t.close
                                            onClicked: effectsDialog.close()
                                        }
                                    }
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: backend.enable_vkbasalt
                        spacing: 8

                        ShaderActionButton {
                            text: t.shaderEditorTitle
                            enabled: backend.vkbasalt_shader !== "none"
                            onClicked: { shaderEditor.profileName = backend.shader_profile_name; shaderEditor.openEditor() }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            ShaderActionButton {
                                Layout.preferredWidth: 1
                                Layout.fillHeight: true
                                text: t.addCustomShader
                                onClicked: customShaderPicker.open()
                            }
                            ShaderActionButton {
                                Layout.preferredWidth: 1
                                Layout.fillHeight: true
                                text: t.refreshCustomShaders
                                onClicked: backend.refreshCustomShaders()
                            }
                        }
                        ShaderActionButton {
                            text: t.deleteSelectedCustomShaders
                            enabled: backend.vkbasalt_shader.split(":").some(function(id) { return id.indexOf("custom/") === 0; })
                            opacity: enabled ? 1.0 : 0.45
                            palette.button: "#64253a"
                            palette.buttonText: "#fff0f5"
                            onClicked: backend.deleteSelectedCustomShaders()
                        }
                        Label {
                            Layout.fillWidth: true
                            text: t.customShaderHelp
                            wrapMode: Text.WordWrap
                            font.pixelSize: 10
                            color: Qt.rgba(palette.text.r, palette.text.g, palette.text.b, 0.7)
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: backend.shader_load_error.length > 0
                            text: backend.shader_load_error
                            wrapMode: Text.WordWrap
                        }
                    }

                    GroupEntry {
                        title: t.shaderSharpening
                        description: t.shaderSharpeningDesc
                        visible: backend.enable_vkbasalt

                        ComboBox {
                            Layout.fillWidth: true
                            model: [t.off, "CAS", "DLS"]
                            currentIndex: ["none", "cas", "dls"].indexOf(backend.vkbasalt_sharpening)
                            onActivated: index => backend.vkbasalt_sharpening = ["none", "cas", "dls"][index]
                        }
                    }

                    GroupEntry {
                        title: t.shaderSharpness
                        description: t.shaderSharpnessDesc
                        revealDepth: 1
                        visible: backend.enable_vkbasalt && backend.vkbasalt_sharpening !== "none"

                        FlowSlider {
                            Layout.fillWidth: true
                            from: backend.minimum_vkbasalt_strength
                            to: backend.maximum_vkbasalt_strength
                            value: backend.vkbasalt_sharpness
                            onUpdate: value => backend.vkbasalt_sharpness = value
                        }
                    }

                    GroupEntry {
                        title: t.shaderDlsDenoise
                        description: t.shaderDlsDenoiseDesc
                        revealDepth: 1
                        visible: backend.enable_vkbasalt && backend.vkbasalt_sharpening === "dls"

                        FlowSlider {
                            Layout.fillWidth: true
                            from: backend.minimum_vkbasalt_strength
                            to: backend.maximum_vkbasalt_strength
                            value: backend.vkbasalt_dls_denoise
                            onUpdate: value => backend.vkbasalt_dls_denoise = value
                        }
                    }

                    GroupEntry {
                        title: t.shaderAntialiasing
                        description: t.shaderAntialiasingDesc
                        visible: backend.enable_vkbasalt

                        ComboBox {
                            Layout.fillWidth: true
                            model: [t.off, "FXAA", "SMAA"]
                            currentIndex: ["none", "fxaa", "smaa"].indexOf(backend.vkbasalt_antialiasing)
                            onActivated: index => backend.vkbasalt_antialiasing = ["none", "fxaa", "smaa"][index]
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        visible: backend.enable_vkbasalt
                        spacing: 2

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.bottomMargin: 10
                            implicitHeight: 1
                            color: palette.mid
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: t.shaderAdvancedNote
                            font.pixelSize: 12
                            color: Qt.rgba(palette.text.r, palette.text.g, palette.text.b, 0.7)
                        }

                        Button {
                            Layout.fillWidth: true
                            flat: true
                            leftPadding: 0
                            rightPadding: 0
                            onClicked: backend.openVkBasaltConfig()

                            contentItem: Label {
                                text: backend.vkbasalt_config_path
                                font.pixelSize: 12
                                color: palette.link
                                font.underline: true
                                wrapMode: Text.WrapAnywhere
                                horizontalAlignment: Text.AlignLeft
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                }

                Group {
                    name: t.performanceSettings
                    enabled: backend.available

                    GroupEntry {
                        title: t.ultraPerformance
                        description: t.ultraPerformanceDesc
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.ultra_performance
                            onToggled: backend.ultra_performance = checked
                        }
                    }

                    GroupEntry {
                        title: t.flowScale
                        description: t.flowScaleDesc
                        visible: backend.frame_generation_provisioned
                        enabled: !backend.ultra_performance

                        FlowSlider {
                            Layout.fillWidth: true

                            from: backend.minimum_flow_scale
                            to: backend.maximum_flow_scale

                            value: backend.flow_scale
                            onUpdate: value => backend.flow_scale = value
                        }
                    }

                    GroupEntry {
                        title: t.antiLag
                        description: t.antiLagDesc
                        experimentalLabel: t.experimentalLabel
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight
                            checked: backend.anti_lag
                            onToggled: backend.anti_lag = checked
                        }
                    }

                    GroupEntry {
                        title: t.gpuHeadroom
                        description: t.gpuHeadroomDesc
                        CheckBox {
                            Layout.alignment: Qt.AlignRight
                            checked: backend.gpu_headroom_percent > 0
                            onToggled: backend.gpu_headroom_percent = checked ? 10 : 0
                        }
                    }
                    GroupEntry {
                        title: t.gpuHeadroomReserve
                        description: t.gpuHeadroomTradeoff
                        revealDepth: 1
                        visible: backend.gpu_headroom_percent > 0
                        ComboBox {
                            Layout.fillWidth: true
                            property var values: backend.gpu_headroom_presets.slice(1)
                            model: values.map(value => value + "%")
                            currentIndex: values.indexOf(backend.gpu_headroom_percent)
                            onActivated: index => backend.gpu_headroom_percent = values[index]
                        }
                    }

                    GroupEntry {
                        title: t.disableSteamOverlay
                        description: t.disableSteamOverlayDesc
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight
                            checked: backend.disable_steam_overlay
                            onToggled: backend.disable_steam_overlay = checked
                        }
                    }
                }

                Group {
                    name: t.compatibilitySettings

                    GroupEntry {
                        enabled: backend.available
                        title: t.gameSwapchainImages
                        description: t.gameSwapchainImagesDesc + "\n\n" + t.gameSwapchainImagesWarning
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.swapchain_image_count_compatibility
                            onToggled: backend.swapchain_image_count_compatibility = checked
                        }
                    }

                    GroupEntry {
                        visible: backend.swapchain_image_count_compatibility
                        enabled: backend.available
                        title: t.extraSwapchainImage
                        description: t.extraSwapchainImageDesc
                        compactRestartMarker: true
                        revealDepth: 1

                        CheckBox {
                            Layout.alignment: Qt.AlignRight
                            checked: backend.extra_swapchain_image
                            onToggled: backend.extra_swapchain_image = checked
                        }
                    }

                    GroupEntry {
                        enabled: backend.available
                        title: t.mailboxPresentation
                        description: t.mailboxPresentationDesc + "\n\n" + t.mailboxPresentationWarning
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.mailbox_presentation_compatibility
                            onToggled: backend.mailbox_presentation_compatibility = checked
                        }
                    }

                    GroupEntry {
                        enabled: backend.available
                        title: t.dynamicCadence
                        description: t.dynamicCadenceDesc

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.dynamic_cadence_recovery
                            onToggled: backend.dynamic_cadence_recovery = checked
                        }
                    }

                    GroupEntry {
                        visible: backend.dynamic_cadence_recovery
                        enabled: backend.available
                        title: t.dynamicCadenceProbeInterval
                        description: t.dynamicCadenceProbeIntervalDesc
                        revealDepth: 1

                        ComboBox {
                            id: dynamic_cadence_probe_interval
                            Layout.fillWidth: true
                            model: backend.dynamic_cadence_probe_interval_presets_seconds
                            currentIndex: {
                                for (let index = 0; index < model.length; ++index) {
                                    if (Math.abs(Number(model[index]) - backend.dynamic_cadence_probe_interval_seconds) < 0.001)
                                        return index
                                }
                                return -1
                            }
                            displayText: currentIndex >= 0 ? Number(Number(model[currentIndex]).toFixed(2)) + t.secondsSuffix : Number(backend.dynamic_cadence_probe_interval_seconds.toFixed(2)) + t.secondsSuffix
                            onActivated: backend.dynamic_cadence_probe_interval_seconds = Number(model[index])
                        }
                    }

                    GroupEntry {
                        title: t.enableZink
                        description: t.enableZinkDesc
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight
                            checked: backend.enable_zink
                            onToggled: backend.enable_zink = checked
                        }
                    }

                    GroupEntry {
                        visible: backend.enable_zink
                        title: t.zinkGamescopeComposition
                        description: t.zinkGamescopeCompositionDesc
                        revealDepth: 1
                        compactRestartMarker: true

                        CheckBox {
                            objectName: "zinkGamescopeComposition"
                            Layout.alignment: Qt.AlignRight
                            checked: backend.zink_gamescope_composition
                            onToggled: backend.zink_gamescope_composition = checked
                        }
                    }

                    GroupEntry {
                        title: t.forceAlsaAudio
                        description: t.forceAlsaAudioDesc
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight
                            checked: backend.force_alsa_audio
                            onToggled: backend.force_alsa_audio = checked
                        }
                    }
                }

                Group {
                    name: t.advancedSettings

                    GroupEntry {
                        objectName: "base_fps_cap"
                        title: t.baseFpsCap
                        description: t.baseFpsCapDesc
                        visible: backend.frame_generation_provisioned
                        readonly property bool steadyOwnsLimit: backend.adaptive && backend.adaptive_auto_base_fps_cap
                        readonly property bool priorityOwnsLimit: backend.fractional_adaptive
                            && backend.adaptive_fractional_real_frame_priority !== "auto"
                        // The Renderer applies no limit at a 0x Frame Generation factor.
                        enabled: backend.available && backend.frame_generation_enabled
                            && !steadyOwnsLimit && !priorityOwnsLimit
                        // As in MAKO Decky: which setting owns the limit, or what changing it turns off.
                        notice: steadyOwnsLimit
                            ? t.baseFpsCapSteadyRelation.replace("{fps}", backend.target_fps / 2)
                            : priorityOwnsLimit
                                ? t.baseFpsCapPriorityRelation.replace("{fps}",
                                    Number(backend.adaptive_fractional_real_frame_priority_cap.toFixed(1)))
                                : backend.dynamic_cadence_recovery ? t.baseFpsCapRecoveryRelation : ""
                        noticeIsWarning: false

                        SpinBox {
                            Layout.alignment: Qt.AlignRight

                            from: backend.minimum_base_fps_cap
                            to: backend.maximum_base_fps_cap
                            editable: true

                            value: backend.base_fps_cap
                            textFromValue: function (value) {
                                return value === 0 ? t.off : value + t.fps;
                            }
                            valueFromText: function (text) {
                                var parsed = parseInt(text);
                                return isNaN(parsed)
                                    ? backend.minimum_base_fps_cap
                                    : Math.max(
                                        backend.minimum_base_fps_cap,
                                        Math.min(backend.maximum_base_fps_cap, parsed)
                                    );
                            }
                            onValueModified: backend.setGameFpsLimit(value, partitionedEntry.refreshHz)
                        }
                    }

                    GroupEntry {
                        title: t.enableHdr
                        description: t.enableHdrDesc
                        experimentalLabel: t.experimentalLabel
                        compactRestartMarker: true

                        CheckBox {
                            Layout.alignment: Qt.AlignRight
                            checked: backend.enable_hdr
                            onToggled: backend.enable_hdr = checked
                        }
                    }

                    GroupEntry {
                        visible: backend.enable_hdr
                        title: t.hdrQuality
                        description: t.hdrQualityDesc
                        revealDepth: 1

                        ComboBox {
                            Layout.alignment: Qt.AlignRight
                            model: [t.hdrQualityQuality, t.hdrQualityBalanced, t.hdrQualityPerformance]
                            property var values: ["quality", "balanced", "performance"]
                            currentIndex: values.indexOf(backend.hdr_quality)
                            onActivated: backend.hdr_quality = values[index]
                        }
                    }

                    GroupEntry {
                        title: t.makoOverlay
                        description: t.makoOverlayDesc

                        CheckBox {
                            Layout.alignment: Qt.AlignRight
                            checked: backend.overlay
                            onToggled: backend.overlay = checked
                        }
                    }

                    GroupEntry {
                        visible: backend.overlay
                        title: t.overlayStyle
                        description: t.overlayStyleDesc
                        revealDepth: 1

                        ModelComboBox {
                            objectName: "overlayStyle"
                            Layout.alignment: Qt.AlignRight
                            model: [t.overlayStyleRectangle, t.overlayStyleBar, t.overlayStyleFpsOnly]
                            property var values: ["rectangle", "bar", "fps-only"]
                            selectionIndex: values.indexOf(backend.overlay_style)
                            onChoiceActivated: index => backend.overlay_style = values[index]
                        }
                    }

                    GroupEntry {
                        visible: backend.overlay
                        title: t.overlayPosition
                        description: t.overlayPositionDesc
                        revealDepth: 1

                        ModelComboBox {
                            objectName: "overlayPosition"
                            Layout.alignment: Qt.AlignRight
                            readonly property bool bar: backend.overlay_style === "bar"
                            readonly property var values: bar ? ["top", "bottom"] : ["top-left", "top-center", "top-right", "center", "bottom-left", "bottom-center", "bottom-right"]
                            model: bar ? [t.overlayBarTop, t.overlayBarBottom] : [t.overlayTopLeft, t.overlayTopCenter, t.overlayTopRight, t.overlayCenter, t.overlayBottomLeft, t.overlayBottomCenter, t.overlayBottomRight]
                            selectionIndex: values.indexOf(bar ? backend.overlay_bar_position : backend.overlay_position)
                            onChoiceActivated: index => {
                                if (bar)
                                    backend.overlay_bar_position = values[index]
                                else
                                    backend.overlay_position = values[index]
                            }
                        }
                    }

                    GroupEntry {
                        visible: backend.overlay
                        title: t.overlaySize
                        description: t.overlaySizeDesc
                        revealDepth: 1

                        ModelComboBox {
                            Layout.alignment: Qt.AlignRight
                            model: [t.overlaySizeSmall, t.overlaySizeMedium, t.overlaySizeLarge]
                            property var values: ["small", "medium", "large"]
                            selectionIndex: values.indexOf(backend.overlay_size)
                            onChoiceActivated: index => backend.overlay_size = values[index]
                        }
                    }

                    GroupEntry {
                        visible: backend.overlay
                        title: t.overlayOpacity
                        description: t.overlayOpacityDesc
                        revealDepth: 1

                        FlowSlider {
                            Layout.fillWidth: true

                            from: backend.minimum_overlay_opacity / 100
                            to: backend.maximum_overlay_opacity / 100
                            stepSize: 0.05

                            value: backend.overlay_opacity / 100
                            onUpdate: value => backend.overlay_opacity = Math.round(value * 100)
                        }
                    }

                    GroupEntry {
                        enabled: backend.available
                        title: t.refreshRateGuard
                        description: t.refreshRateGuardDesc

                        CheckBox {
                            Layout.alignment: Qt.AlignRight

                            checked: backend.frame_generation_refresh_threshold > 0
                            onToggled: backend.frame_generation_refresh_threshold = checked
                                ? backend.frame_generation_refresh_threshold_preset
                                : 0
                        }
                    }

                    GroupEntry {
                        visible: backend.frame_generation_refresh_threshold > 0
                        enabled: backend.available
                        title: t.refreshRateThreshold
                        description: t.refreshRateThresholdDesc
                        revealDepth: 1

                        SpinBox {
                            Layout.alignment: Qt.AlignRight
                            from: 1
                            to: backend.maximum_frame_generation_refresh_threshold
                            editable: true

                            value: backend.frame_generation_refresh_threshold
                            textFromValue: function (value) {
                                return value + " Hz";
                            }
                            valueFromText: function (text) {
                                var parsed = parseInt(text);
                                return isNaN(parsed) ? 1 : Math.max(
                                    1,
                                    Math.min(
                                        backend.maximum_frame_generation_refresh_threshold,
                                        parsed
                                    )
                                );
                            }
                            onValueModified: backend.frame_generation_refresh_threshold = value
                        }
                    }
                }

                Group {
                    name: t.externalTools
                    objectName: "externalToolsGroup"

                    GroupEntry {
                        title: t.enableMangoHud
                        description: t.enableMangoHudDesc
                        compactRestartMarker: true

                        CheckBox {
                            objectName: "enableMangoHud"
                            Layout.alignment: Qt.AlignRight
                            enabled: backend.available && !backend.mangohud_checking &&
                                     (backend.mangohud_available || backend.enable_mangohud)
                            checked: backend.enable_mangohud
                            onToggled: backend.enable_mangohud = checked
                        }
                    }
                    GroupEntry {
                        visible: backend.enable_mangohud
                        title: t.mangoHudCountRealFrames
                        description: t.mangoHudCountRealFramesDesc
                        revealDepth: 1
                        compactRestartMarker: true

                        CheckBox {
                            objectName: "mangoHudCountRealFrames"
                            Layout.alignment: Qt.AlignRight
                            enabled: backend.available
                            checked: backend.mangohud_count_real_frames
                            onToggled: backend.mangohud_count_real_frames = checked
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: t.mangoHudLaunchHelp
                        color: Qt.rgba(palette.text.r, palette.text.g, palette.text.b, 0.7)
                    }
                    Label {
                        visible: !backend.mangohud_available
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: backend.mangohud_checking ? t.mangoHudChecking : t.mangoHudUnavailable
                    }
                    ShaderActionButton {
                        text: t.refreshMangoHud
                        enabled: !backend.mangohud_checking
                        onClicked: backend.refreshMangoHud()
                    }
                }

                Group {
                    name: t.remotePlay
                    objectName: "remotePlayGroup"
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ShaderActionButton {
                            Layout.preferredWidth: 1
                            text: backend.remote_play_managed ? t.restoreSteamClient : t.overrideRemotePlay
                            Layout.fillHeight: true
                            enabled: !backend.remote_play_busy && !backend.remote_play_running &&
                                     (backend.remote_play_managed || backend.remote_play_available)
                            onClicked: backend.setRemotePlayOverride(!backend.remote_play_managed)
                        }
                        ShaderActionButton {
                            Layout.preferredWidth: 1
                            text: t.refreshRemotePlay
                            Layout.fillHeight: true
                            enabled: !backend.remote_play_busy
                            onClicked: backend.refreshRemotePlay()
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: t.remotePlayDesc
                        font.pixelSize: 12
                        color: Qt.rgba(palette.text.r, palette.text.g, palette.text.b, 0.7)
                    }
                    Rectangle {
                        id: remoteStatus
                        objectName: "remotePlayStatus"
                        property bool attention: !backend.remote_play_busy && backend.remote_play_message.length > 0
                        property string stateText: backend.remote_play_busy ? t.remotePlayWorking :
                            attention ? t.remotePlayAttention :
                            backend.remote_play_running ? t.remotePlayRunning :
                            backend.remote_play_installed ? t.remotePlayEnabled :
                            !backend.remote_play_available ? t.remotePlayUnavailable : t.remotePlayDisabled
                        property color indicatorColor: attention || (!backend.remote_play_busy && !backend.remote_play_available) ? "#f4a259" :
                            backend.remote_play_busy || backend.remote_play_running || backend.remote_play_installed ? "#83bff0" : "#738891"
                        Layout.fillWidth: true
                        implicitHeight: remoteStatusContent.implicitHeight + 20
                        color: palette.base
                        border.color: palette.mid
                        radius: 4

                        ColumnLayout {
                            id: remoteStatusContent
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 8
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Rectangle {
                                    width: 7
                                    height: 7
                                    radius: 3.5
                                    color: remoteStatus.indicatorColor
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3
                                    Label {
                                        text: t.remotePlayStatus
                                        font.pixelSize: 11
                                        color: Qt.rgba(palette.text.r, palette.text.g, palette.text.b, 0.6)
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: remoteStatus.stateText
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }
                                }
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 1
                                color: palette.mid
                                visible: remoteStatus.attention
                            }
                            Label {
                                Layout.fillWidth: true
                                text: backend.remote_play_message
                                textFormat: Text.PlainText
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                                color: "#f4a259"
                                visible: remoteStatus.attention
                            }
                        }
                    }
                }

                // One cache serves every MAKO FG profile, so this section does not follow the selected profile. It is
                // hidden without MAKO FG, including in the sandboxed app.
                Group {
                    name: t.makoFgShaders
                    objectName: "makoFgShadersGroup"
                    visible: backend.mako_fg_shader_state !== "unavailable"

                    GroupEntry {
                        objectName: "mako_fg_shaders"
                        title: t.makoFgShadersStatus
                        // Why the last preparation failed, as the app's other warnings: after the description.
                        description: !backend.mako_fg_shader_requested && backend.mako_fg_shader_state === "failed"
                            && backend.mako_fg_shader_error !== ""
                            ? t.makoFgShadersDesc + "\n\n" + t.makoFgShadersFailedReason.replace("{reason}", backend.mako_fg_shader_error)
                            : t.makoFgShadersDesc

                        // The status wraps beside the button within the settings column.
                        RowLayout {
                            Layout.fillWidth: true

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignRight
                                rightPadding: prepareButton.visible ? 0 : 8
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: {
                                    if (backend.mako_fg_shader_requested)
                                        return t.makoFgShadersStarting
                                    switch (backend.mako_fg_shader_state) {
                                    case "ready": return t.makoFgShadersReady
                                    case "preparing": return t.makoFgShadersPreparing
                                        .replace("{completed}", backend.mako_fg_shader_completed_steps)
                                        .replace("{total}", backend.mako_fg_shader_total_steps)
                                    case "failed": return t.makoFgShadersFailed
                                    default: return t.makoFgShadersNotPrepared
                                    }
                                }
                            }

                            Button {
                                id: prepareButton
                                objectName: "mako_fg_shaders_prepare"
                                text: t.makoFgShadersPrepare
                                visible: !backend.mako_fg_shader_requested && (backend.mako_fg_shader_state === "failed"
                                    || backend.mako_fg_shader_state === "not-prepared")
                                onClicked: backend.prepareMakoFgShaders()
                            }
                        }
                    }
                }

                Group {
                    name: t.interfaceSettings

                    GroupEntry {
                        title: t.language
                        description: t.languageDesc

                        ComboBox {
                            Layout.fillWidth: true

                            model: localization.language_names
                            currentIndex: localization.language_index
                            onActivated: index => localization.language_index = index
                        }
                    }
                }
            }
        }
    }
}

/* SPDX-License-Identifier: GPL-3.0-or-later */
// MAKO FG installation, mapped-control access and shader preparation in the Qt app. The app looks for mako-fg-host as
// the Renderer does, and for readable input devices of the kinds the Renderer classifies.
// mako-cli prepare-mako-fg compiles the shaders into the cache that every mako-fg-host shares and records its progress
// in prepared.json; the app starts it and shows that record.
// plugin/tests/test_mako_fg_shader_contract.py keeps this reader in agreement with the writer and MAKO Decky.

#include "backend.hpp"
#include "mako_cli.hpp"
#include "mako-common/helpers/paths.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <cerrno>
#include <cmath>
#include <filesystem>
#include <optional>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

using namespace mako::ui;

namespace {
    constexpr int recordSchema = 1;
    constexpr const char* recordFile = "prepared.json";
    constexpr const char* lockFile = "prepare.lock";
    constexpr int preparingPollMs = 2000;
    constexpr int idlePollMs = 15000;
    // After a request, poll quickly until the preparation reports.
    constexpr qint64 requestPollMs = 6000;

    struct ShaderStatus {
        QString state{QStringLiteral("not-prepared")};
        int completed{};
        int total{};
        QString error;
    };

    // A preparation holds the lock; a shared lock taken and released at once cannot be mistaken for one, which
    // retries its exclusive lock briefly.
    bool preparationRunning(const std::filesystem::path& folder) {
        const int descriptor = ::open((folder / lockFile).c_str(), O_RDONLY | O_CLOEXEC);
        if (descriptor < 0) return false;
        const bool held = ::flock(descriptor, LOCK_SH | LOCK_NB) != 0 && errno == EWOULDBLOCK;
        ::close(descriptor);
        return held;
    }

    std::optional<int> count(const QJsonValue& value) {
        if (!value.isDouble()) return std::nullopt;
        const double number = value.toDouble();
        if (number < 0 || number > 1000 || std::floor(number) != number) return std::nullopt;
        return static_cast<int>(number);
    }

    // The program the Renderer of this app's install starts. A sandboxed app sees neither the host's install nor its
    // cache, so it cannot tell.
    bool makoFgMissing() {
        if (QFileInfo::exists(QStringLiteral("/.flatpak-info"))) return false;
        const auto program = ls::makoFgHostProgram(QCoreApplication::applicationDirPath().toStdString());
        std::error_code problem;
        return !program || !std::filesystem::is_regular_file(*program, problem);
    }

    // Missing, damaged, foreign and interrupted records all mean the shaders compile at the next game launch.
    ShaderStatus readStatus() {
        ShaderStatus status;
        // A sandboxed app sees neither the host's cache nor its mako-cli.
        if (QFileInfo::exists(QStringLiteral("/.flatpak-info"))) return {QStringLiteral("unavailable")};
        const auto folder = ls::makoFgShaderCachePath();
        if (!folder) return status;
        QFile file(QString::fromStdString((*folder / recordFile).string()));
        if (!file.open(QIODevice::ReadOnly)) return status;
        const auto document = QJsonDocument::fromJson(file.read(65536));
        if (!document.isObject()) return status;
        const auto record = document.object();
        const auto completed = count(record.value(QStringLiteral("completed_steps")));
        const auto total = count(record.value(QStringLiteral("total_steps")));
        if (record.value(QStringLiteral("schema")).toInt(-1) != recordSchema || !completed || !total ||
                *completed > *total) return status;
        const auto state = record.value(QStringLiteral("state")).toString();
        if (state == QStringLiteral("preparing") ? !preparationRunning(*folder)
                : state != QStringLiteral("ready") && state != QStringLiteral("failed") &&
                    state != QStringLiteral("unavailable"))
            return status;
        const auto error = record.value(QStringLiteral("error"));
        return {state, *completed, *total, error.isString() ? error.toString() : QString()};
    }
}

void Backend::initializeMakoFgShaders() {
    m_mako_fg_shader_timer.setSingleShot(true);
    connect(&m_mako_fg_shader_timer, &QTimer::timeout, this, &Backend::refreshMakoFgShaderStatus);
    refreshMakoFgShaderStatus();
}

void Backend::startMakoFgShaderPreparation() {
    if (QFileInfo::exists(QStringLiteral("/.flatpak-info"))) return;
    // The command returns at once when the cache already matches the installed release, GPU and driver, or when
    // another preparation holds it. It inherits this app's environment, as games started from this session do, and
    // continues after the app closes.
    QProcess process;
    process.setProgram(makoCliCommand());
    process.setArguments({QStringLiteral("prepare-mako-fg"), QStringLiteral("--background")});
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    if (process.startDetached())
        QTimer::singleShot(500, this, &Backend::refreshMakoFgShaderStatus);
}

void Backend::prepareMakoFgShaders() {
    m_mako_fg_shader_requested = true;
    m_mako_fg_shader_requested_until = QDateTime::currentMSecsSinceEpoch() + requestPollMs;
    emit makoFgShaderStatusChanged();
    startMakoFgShaderPreparation();
    QTimer::singleShot(200, this, &Backend::refreshMakoFgShaderStatus);
}

// The model picker keeps the saved choice; the warning follows what Frame Generation would run.
bool Backend::makoFgWarning() const {
    if (!m_mako_fg_unavailable || !isValidProfileIndex() || !editingProfile().frame_generation_provisioned)
        return false;
    return editingProfile().frame_generation_model == ls::FrameGenerationModel::MakoFg || isLsfgUnavailable();
}

namespace {
    // A mapped control whose device kind is connected but readable by no device of that kind.
    bool unreadable(const std::optional<ls::FgInputDeviceAccess>& access, const uint8_t kinds) {
        return access && kinds && (access->present & kinds) && !(access->readable & kinds);
    }
}

void Backend::refreshFgInputAccess() {
    if (QFileInfo::exists(QStringLiteral("/.flatpak-info"))) return;
    m_fg_input_access = ls::fgInputDeviceAccess();
}

bool Backend::isFgCameraInputUnreadable() const {
    if (!isValidProfileIndex() || !editingProfile().frame_generation_provisioned ||
            editingProfile().frame_generation_model != ls::FrameGenerationModel::MakoFg)
        return false;
    return unreadable(m_fg_input_access, ls::fgInputKindsNeeded(editingProfile().fg_camera_input, ls::FgMovementInput::Off));
}

bool Backend::isFgMovementInputUnreadable() const {
    if (!isValidProfileIndex() || !editingProfile().frame_generation_provisioned ||
            editingProfile().frame_generation_model != ls::FrameGenerationModel::MakoFg)
        return false;
    return unreadable(m_fg_input_access, ls::fgInputKindsNeeded(ls::FgCameraInput::Off, editingProfile().fg_movement_input));
}

void Backend::refreshMakoFgShaderStatus() {
    // Installing or removing a MAKO Renderer while the app is open shows at the next poll.
    if (const bool missing = makoFgMissing(); missing != m_mako_fg_unavailable) {
        m_mako_fg_unavailable = missing;
        emit refreshUI();
    }
    // So do connected devices and changed access, such as a new udev rule.
    const auto previousAccess = m_fg_input_access;
    refreshFgInputAccess();
    if (m_fg_input_access.has_value() != previousAccess.has_value() || (m_fg_input_access && previousAccess &&
            (m_fg_input_access->present != previousAccess->present || m_fg_input_access->readable != previousAccess->readable)))
        emit refreshUI();
    // Without the program there is nothing to prepare.
    const auto status = m_mako_fg_unavailable ? ShaderStatus{QStringLiteral("unavailable")} : readStatus();
    const bool waiting = QDateTime::currentMSecsSinceEpoch() < m_mako_fg_shader_requested_until;
    const bool requested = m_mako_fg_shader_requested && waiting && status.state != QStringLiteral("preparing");
    if (status.state != m_mako_fg_shader_state || status.completed != m_mako_fg_shader_completed_steps ||
            status.total != m_mako_fg_shader_total_steps || status.error != m_mako_fg_shader_error ||
            requested != m_mako_fg_shader_requested) {
        m_mako_fg_shader_state = status.state;
        m_mako_fg_shader_completed_steps = status.completed;
        m_mako_fg_shader_total_steps = status.total;
        m_mako_fg_shader_error = status.error;
        m_mako_fg_shader_requested = requested;
        emit makoFgShaderStatusChanged();
    }
    m_mako_fg_shader_timer.start(status.state == QStringLiteral("preparing") || waiting ? preparingPollMs : idlePollMs);
}

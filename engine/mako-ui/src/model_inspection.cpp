/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "backend.hpp"
#include "mako_cli.hpp"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>

#include <chrono>
#include <sys/stat.h>

using namespace mako::ui;

namespace {
qint64 now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Detect replacements even when size and modification time have been restored.
QString fileIdentity(const QString& path) {
    struct stat status{};
    if (path.isEmpty() || ::stat(QFile::encodeName(path).constData(), &status) != 0)
        return path + QStringLiteral(":missing");
    return QFileInfo(path).canonicalFilePath() + ':' +
        QString::number(status.st_dev) + ':' + QString::number(status.st_ino) + ':' +
        QString::number(status.st_size) + ':' + QString::number(status.st_mtim.tv_sec) + ':' +
        QString::number(status.st_mtim.tv_nsec) + ':' + QString::number(status.st_ctim.tv_sec) + ':' +
        QString::number(status.st_ctim.tv_nsec);
}

}

bool Backend::lsfgNextSelected() const {
    return isValidProfileIndex() && editingProfile().lsfg_model == ls::LsfgModel::Next;
}

const Backend::ModelInspection& Backend::lsfgInspection() const {
    return lsfgNextSelected() ? m_lsfg_next_inspection : m_lsfg_inspection;
}

bool Backend::inspectionShown(const ModelInspection& inspection) const {
    if (&inspection == &m_ls1_inspection) return losslessScalingShown();
    return losslessFrameGenerationShown() && &inspection == &lsfgInspection();
}

bool Backend::isLsfgUnavailable() const {
    return m_lossless_scaling_missing || lsfgInspection().state == ModelInspectionState::Unavailable;
}

// Warnings follow the visible selection, which neither a missing DLL nor a
// check ever changes, and every model stays selectable. The Renderer runs MAKO
// FG or MAKO Scaler instead of a missing or failed model, and the saved choice
// resumes once the DLL returns or a later check passes.
bool Backend::isLsfgMissing() const {
    return m_lossless_scaling_missing && losslessFrameGenerationShown();
}

bool Backend::isLs1Missing() const {
    return m_lossless_scaling_missing && losslessScalingShown();
}

bool Backend::isLsfgIncompatible() const {
    return !m_lossless_scaling_missing && losslessFrameGenerationShown() && !lsfgNextSelected() &&
        m_lsfg_inspection.state == ModelInspectionState::Unavailable;
}

// LSFG Next runs only when Lossless.dll contains it; otherwise MAKO FG runs.
bool Backend::isLsfgNextUnavailable() const {
    return !m_lossless_scaling_missing && losslessFrameGenerationShown() && lsfgNextSelected() &&
        m_lsfg_next_inspection.state == ModelInspectionState::Unavailable;
}

bool Backend::isLs1Incompatible() const {
    return !m_lossless_scaling_missing && losslessScalingShown() &&
        m_ls1_inspection.state == ModelInspectionState::Unavailable;
}

bool Backend::isLsfgUntested() const {
    return !m_lossless_scaling_missing && losslessFrameGenerationShown() &&
        lsfgInspection().state == ModelInspectionState::Available && lsfgInspection().untested;
}

bool Backend::isLs1Untested() const {
    return !m_lossless_scaling_missing && losslessScalingShown() &&
        m_ls1_inspection.state == ModelInspectionState::Available && m_ls1_inspection.untested;
}

QString Backend::lsfgBranchAdvice() const {
    return isLsfgIncompatible() || isLsfgNextUnavailable() || isLsfgUntested()
        ? lsfgInspection().branchAdvice : QString{};
}

QString Backend::ls1BranchAdvice() const {
    return isLs1Incompatible() || isLs1Untested() ? m_ls1_inspection.branchAdvice : QString{};
}

bool Backend::isLsfgUnverified() const {
    return !m_lossless_scaling_missing && losslessFrameGenerationShown() &&
        lsfgInspection().state == ModelInspectionState::Unknown;
}

bool Backend::isLs1Unverified() const {
    return !m_lossless_scaling_missing && losslessScalingShown() &&
        m_ls1_inspection.state == ModelInspectionState::Unknown;
}

// Missing and inconclusive notices follow the visible selection. The FG picker
// needs provisioning, and Ultra Performance forces MAKO Scaler.
bool Backend::losslessFrameGenerationShown() const {
    return isValidProfileIndex() && editingProfile().frame_generation_provisioned &&
        editingProfile().frame_generation_model == ls::FrameGenerationModel::LosslessScaling;
}

bool Backend::losslessScalingShown() const {
    return isValidProfileIndex() && editingProfile().scaling_enabled &&
        ls::licensedScalingModelRequested(ls::effectiveScalingMethod(editingProfile()));
}

void Backend::initializeModelInspection() {
    m_model_inspection_timer.setSingleShot(true);
    m_model_inspection_timer.setInterval(200);
    connect(&m_model_inspection_timer, &QTimer::timeout, this, &Backend::inspectSelectedModels);
    connect(this, &Backend::refreshUI, this, [this] {
        if (isValidProfileIndex()) updateModelInspectionKeys();
        m_model_inspection_timer.start();
    });
    m_model_inspection_timer.start();
}

void Backend::updateModelInspectionKeys() {
    m_model_cli = makoCliCommand();
    const auto profile = getProfileName();
    const auto identity = QString::number(profile.size()) + ':' + profile + '\n' +
        QString::number(getPowerMode()) + '\n' +
        fileIdentity(m_model_dll_path) + '\n' + fileIdentity(m_model_cli);
    const auto update = [&](ModelInspection& inspection, const QStringList& arguments) {
        const auto key = identity + '\n' + arguments.join('\n');
        if (inspection.key != key || (inspection.checkedAt && now() - inspection.checkedAt >= 300000))
            inspection = {key, arguments};
    };
    QStringList fg{QStringLiteral("--lsfg")};
    if (!getAllowFP16()) fg.append(QStringLiteral("--no-fp16"));
    update(m_lsfg_inspection, fg);
    // Only LSFG Next names its model, so older inspectors still check LSFG 3.1.
    fg << QStringLiteral("--lsfg-model") << QString::fromUtf8(ls::lsfgModelName(ls::LsfgModel::Next));
    update(m_lsfg_next_inspection, fg);
    // Retain the checked LS1 variant after the player picks another method so
    // reselecting a failed choice warns at once, until its DLL, sharpness, or
    // inspector changes.
    auto method = getScalingMethod();
    if (method != QStringLiteral("ls1") && method != QStringLiteral("ls1-performance"))
        method = m_ls1_inspection.arguments.value(1, QStringLiteral("ls1"));
    update(m_ls1_inspection, {QStringLiteral("--ls1"), method, QStringLiteral("--sharpness"),
        QString::number(getScalingSharpness(), 'g', 9), QStringLiteral("--no-fp16")});
}

void Backend::inspectSelectedModels() {
    if (!isValidProfileIndex()) {
        if (m_model_inspection_process) m_model_inspection_process->kill();
        return;
    }
    // File presence and inspection caches share the same refresh owner. No idle
    // polling: settings changes and window activation schedule bounded work.
    refreshLosslessScaling();
    m_model_inspection_timer.stop();
    if (m_lossless_scaling_missing) {
        if (m_model_inspection_process) m_model_inspection_process->kill();
        return;
    }
    if (m_model_inspection_process) {
        if (m_model_inspecting->key != m_model_inspection_request_key || !inspectionShown(*m_model_inspecting))
            m_model_inspection_process->kill();
        return;
    }
    const auto needsCheck = [this](const ModelInspection& inspection) {
        return inspectionShown(inspection) && (inspection.state == ModelInspectionState::Unchecked ||
            (inspection.state == ModelInspectionState::Unknown && now() - inspection.checkedAt >= 30000));
    };
    auto* const fg = lsfgNextSelected() ? &m_lsfg_next_inspection : &m_lsfg_inspection;
    auto* const target = needsCheck(*fg) ? fg : needsCheck(m_ls1_inspection) ? &m_ls1_inspection : nullptr;
    if (!target) return;
    auto& inspection = *target;
    inspection.state = ModelInspectionState::Checking;
    const auto key = inspection.key;
    auto* process = new QProcess(this);
    m_model_inspection_process = process;
    m_model_inspection_request_key = key;
    m_model_inspecting = target;
    process->setStandardErrorFile(QProcess::nullDevice());
    const auto output = std::make_shared<QByteArray>();
    const auto rejected = std::make_shared<bool>(false);
    const auto finish = [this, process, target, key](ModelInspectionState state, bool untested,
            const QString& branchAdvice) {
        if (m_model_inspection_process != process) return;
        m_model_inspection_process = nullptr;
        m_model_inspecting = nullptr;
        process->disconnect(this);
        process->deleteLater();
        updateModelInspectionKeys();
        auto& result = *target;
        // Bind the result to the edited profile, power mode, model and inputs.
        if (result.key == key) {
            const bool selected = inspectionShown(result);
            result.state = selected ? state : ModelInspectionState::Unchecked;
            result.checkedAt = result.state == ModelInspectionState::Unchecked ? 0 : now();
            result.untested = selected && untested;
            result.branchAdvice = selected ? branchAdvice : QString();
        }
        emit refreshUI();
    };
    connect(process, &QProcess::readyReadStandardOutput, this, [process, output, rejected] {
        output->append(process->readAllStandardOutput());
        if (output->size() > 65536) { *rejected = true; output->clear(); process->kill(); }
    });
    connect(process, &QProcess::errorOccurred, this, [process, rejected, finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(ModelInspectionState::Unknown, false, {});
        else { *rejected = true; process->kill(); }
    });
    connect(process, &QProcess::finished, this, [process, output, rejected, finish](int code, QProcess::ExitStatus status) {
        output->append(process->readAllStandardOutput());
        const auto document = QJsonDocument::fromJson(*output);
        const auto result = document.object();
        const auto compatible = result.value(QStringLiteral("compatible"));
        const auto schema = result.value(QStringLiteral("schema_version"));
        const bool valid = !*rejected && output->size() <= 65536 && status == QProcess::NormalExit &&
            document.isObject() && schema.isDouble() && schema.toDouble() == 1 && compatible.isBool() &&
            code == (compatible.toBool() ? 0 : 1);
        // Older inspectors omit tested and branch_advice; malformed values are
        // ignored without discarding the compatibility result.
        const auto tested = result.value(QStringLiteral("tested"));
        const auto advice = result.value(QStringLiteral("branch_advice")).toString();
        static const QRegularExpression branchName(QStringLiteral("^[a-z0-9._-]{1,32}$"));
        if (!valid) {
            finish(ModelInspectionState::Unknown, false, {});
            return;
        }
        finish(compatible.toBool() ? ModelInspectionState::Available : ModelInspectionState::Unavailable,
            compatible.toBool() && tested.isBool() && !tested.toBool(),
            branchName.match(advice).hasMatch() ? advice : QString());
    });
    auto* timeout = new QTimer(process);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, process, [process, rejected] { *rejected = true; process->kill(); });
    auto arguments = inspection.arguments;
    arguments.prepend(m_model_dll_path);
    arguments.prepend(QStringLiteral("--dll"));
    arguments.prepend(QStringLiteral("inspect-dll"));
    process->start(m_model_cli, arguments);
    timeout->start(15000);
}

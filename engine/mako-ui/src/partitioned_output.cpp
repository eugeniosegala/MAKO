/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "backend.hpp"

#include <QDir>
#include <QFile>
#include <QJsonDocument>

#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace mako::ui;

namespace {
    // Status and liveness records are local files. Never wait on a pipe or follow a link.
    bool openRecord(QFile& file, const QString& path) {
        const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        if (fd < 0) return false;
        struct stat info{};
        if (::fstat(fd, &info) == 0 && S_ISREG(info.st_mode) &&
                file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
            return true;
        ::close(fd);
        return false;
    }

    uint rate(const QJsonValue& field) {
        const int value = field.toInt();
        return value > 0 && value <= 1000 ? static_cast<uint>(value) : 0;
    }

    // The Renderer atomically replaces each context's JSON while holding its exclusive lock. The lock also
    // identifies running games across Steam Runtime PID namespaces. Ignore abandoned records after a crash.
    std::pair<uint, uint> readOutput(const QDir& directory, const QString& profile) {
        if (profile.isEmpty()) return {};
        constexpr qint64 maxBytes = 64 * 1024;
        const auto records = directory.entryInfoList({QStringLiteral("*-frame-generation-*.json")},
            QDir::Files | QDir::NoSymLinks, QDir::Time);
        for (const auto& record : records) {
            const auto path = record.filePath();
            QFile lock;
            if (!openRecord(lock, path + QStringLiteral(".lock")) ||
                    ::flock(lock.handle(), LOCK_SH | LOCK_NB) == 0 || errno != EWOULDBLOCK)
                continue;
            QFile file;
            if (!openRecord(file, path) || file.size() > maxBytes) continue;
            const auto state = QJsonDocument::fromJson(file.read(maxBytes)).object();
            if (state.value(QStringLiteral("schema_version")).toInt() != 5 ||
                    state.value(QStringLiteral("role")).toString() != QStringLiteral("frame-generation") ||
                    state.value(QStringLiteral("applied")).toObject().value(QStringLiteral("name")).toString() != profile)
                continue;
            return {rate(state.value(QStringLiteral("display_refresh_hz"))),
                rate(state.value(QStringLiteral("partitioned_output_limit_fps")))};
        }
        return {};
    }
}

void Backend::initializePartitionedOutput() {
    // Watch the directory because every publish replaces the file. Coalesce a burst of context changes.
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, &Backend::refreshPartitionedOutput);
    connect(&m_runtime_watcher, &QFileSystemWatcher::directoryChanged, this, [timer] {
        if (!timer->isActive()) timer->start(100);
    });
    connect(this, &Backend::refreshUI, this, [this] {
        if (m_runtime_profile != getProfileName()) refreshPartitionedOutput();
    });
    refreshPartitionedOutput();
}

void Backend::refreshPartitionedOutput() {
    const auto config = QString::fromStdString(m_config_path.parent_path().string());
    const QDir directory(QDir(config).filePath(QStringLiteral("runtime-state")));
    const auto watch = directory.exists() ? directory.path() : config;
    const auto watched = m_runtime_watcher.directories();
    if (!watched.contains(watch)) {
        if (!watched.isEmpty()) m_runtime_watcher.removePaths(watched);
        if (QDir(watch).exists()) m_runtime_watcher.addPath(watch);
    }
    m_runtime_profile = getProfileName();
    const auto [refresh, limit] = readOutput(directory, m_runtime_profile);
    if (refresh == m_display_refresh_hz && limit == m_partitioned_output_limit_fps) return;
    m_display_refresh_hz = refresh;
    m_partitioned_output_limit_fps = limit;
    emit partitionedOutputChanged();
}

/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako_cli.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

QString mako::ui::makoCliCommand() {
    const auto sibling = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("mako-cli"));
    const QFileInfo siblingInfo(sibling);
    if (siblingInfo.isFile() && siblingInfo.isExecutable()) return sibling;
    const auto onPath = QStandardPaths::findExecutable(QStringLiteral("mako-cli"));
    if (!onPath.isEmpty()) return onPath;
    return QDir::home().filePath(QStringLiteral(".local/share/mako-render/bin/mako-cli"));
}

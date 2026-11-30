/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <QString>

namespace mako::ui {

    /// The mako-cli beside this app, else on PATH, else in the default
    /// installation, which need not exist.
    QString makoCliCommand();

}

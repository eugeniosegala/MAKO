/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

namespace mako::cli::prepare_mako_fg {

    /// options for the "prepare-mako-fg" command
    struct Options {
        /// Compile even when the record shows this cache ready for the installed release, driver and GPU.
        bool force{false};
        /// Run at idle CPU and I/O priority, for MAKO Decky and the Qt app to start unattended.
        bool background{false};
    };

    /// Compile MAKO FG's GPU shaders into the cache every mako-fg-host shares, so the first game launch after an
    /// installation or a driver update does not wait for them.
    /// @return 0 when ready or already being prepared, 1 when preparation failed, 2 when MAKO FG is unavailable
    int run(const Options& opts);

}

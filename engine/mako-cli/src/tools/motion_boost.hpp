/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include "mako-backend/mako.hpp"
#include "mako-common/configuration/config.hpp"
#include "mako-common/helpers/errors.hpp"

#include <cstdlib>

namespace mako::cli {
    // Keep offscreen quality and cost measurements on the same per-batch control.
    inline backend::FrameInput motionBoostInput(bool makoFg) {
        backend::FrameInput input{};
        if (!makoFg) return input;
        if (const char* value = std::getenv("MAKO_FG_MOTION_BOOST")) {
            const auto boost = ls::fgMotionBoostFromName(value);
            if (!boost) throw ls::error("unknown MAKO FG Motion Boost level");
            input.motionBoost = static_cast<uint32_t>(*boost);
        }
        return input;
    }
}

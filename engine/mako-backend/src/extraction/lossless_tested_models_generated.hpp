/* SPDX-License-Identifier: GPL-3.0-or-later */
// Generated from engine/mako-backend/lossless-tested-models.json; do not edit.
// Regenerate: python3 engine/scripts/generate-lossless-tested-models.py
#pragma once

#include <array>
#include <string_view>

namespace mako::backend::detail {
    struct TestedLosslessModel {
        std::string_view lane;
        std::string_view sha256;
    };

    inline constexpr std::array<TestedLosslessModel, 6> testedLosslessModels{{
        {"lsfg-spirv-fp32", "6d02362088dd1e1b626332e26659366447bdd3e21375b13f7577df338e4d5674"},
        {"lsfg-spirv-fp16", "00720ed05addd3d296e5cd578848a55723c6ef5bdd5f6ea7e7539b95462e4eb3"},
        {"lsfg-dxbc", "6897760afcf83eae52a13d7a6f7d2d271bc97b35f7d9bba69657f51f3e91f6cc"},
        {"lsfg-4.0-dxbc", "740feb004b73e37d7fb7d311b070473441fc82f5d4ab62e4668b7036725d38d4"},
        {"ls1-quality", "680ab81b77c39abfa90891cc689963833cb64d0cdea32ea2defebeed471df35b"},
        {"ls1-performance", "d4a3a35e84ce4aba2c4b486c97fea131619e18dfaecf86b6496b7959c0a9196e"},
    }};
}

/* SPDX-License-Identifier: GPL-3.0-or-later */
// prepared.json, which MAKO Decky and the Qt app also read: the fields they rely on and the identity check that decides
// whether the shared MAKO FG shader cache must be prepared again.
#include "tools/prepare_record.hpp"

#include <cassert>
#include <string>

using namespace mako::cli::prepare_mako_fg;

int main() {
    Record record{.state = "preparing", .identity = "schema=1;gpus=0x1002:0x7480:1:00ff:AMD \"Fake\" \\ GPU\n,",
        .completedSteps = 1, .totalSteps = 2, .startedAt = 1794535548};
    const auto preparing = serialize(record);
    assert(preparing.find("\"schema\": 1,") != std::string::npos);
    assert(preparing.find("\"state\": \"preparing\",") != std::string::npos);
    assert(preparing.find("\"completed_steps\": 1,") != std::string::npos);
    assert(preparing.find("\"total_steps\": 2,") != std::string::npos);
    assert(preparing.find("\"started_at\": 1794535548,") != std::string::npos);
    assert(preparing.find("\"finished_at\": null,") != std::string::npos);
    assert(preparing.find("\"seconds\": null,") != std::string::npos);
    assert(preparing.find("\"error\": null\n}") != std::string::npos);
    // Escaped text reads back exactly, so an identity compares equal to the one that was saved.
    assert(recordString(preparing, "identity") == record.identity);
    assert(!preparedFor(preparing, record.identity));

    record.state = "ready";
    record.completedSteps = 2;
    record.finishedAt = 1794535577;
    record.seconds = 28.46;
    const auto ready = serialize(record);
    assert(ready.find("\"finished_at\": 1794535577,") != std::string::npos);
    assert(ready.find("\"seconds\": 28.5,") != std::string::npos);
    assert(preparedFor(ready, record.identity));
    // Another driver, GPU, Renderer or MAKO FG release prepares again.
    assert(!preparedFor(ready, record.identity + "x"));
    std::string otherSchema = ready;
    otherSchema.replace(otherSchema.find("\"schema\": 1,"), 12, "\"schema\": 2,");
    assert(!preparedFor(otherSchema, record.identity));

    record.state = "failed";
    record.error = std::string("GPU lost\tduring \"FP16\"");
    const auto failed = serialize(record);
    assert(failed.find("\"error\": \"GPU lost\\u0009during \\\"FP16\\\"\"\n}") != std::string::npos);
    assert(!preparedFor(failed, record.identity));

    // A damaged or foreign file reads as unprepared.
    for (const std::string damaged : {"", "{", "{\"state\": \"ready\"}", "{\"identity\": \"unterminated"})
        assert(!preparedFor(damaged, record.identity));
    assert(!recordString("{\"identity\": \"bad \\q escape\"}", "identity"));
    return 0;
}

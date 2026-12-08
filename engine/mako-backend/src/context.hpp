/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "mako-backend/mako.hpp"
#include <chrono>
namespace mako::backend {
// Internal runtime boundary; the public handle remains opaque.
class ContextImpl {
public:
    virtual ~ContextImpl() = default;
    virtual void scheduleFrames() = 0;
    // The interval is the time between the batch's two real frames, zero when unknown (Instance::scheduleFrames).
    virtual void scheduleFrames(std::span<const float>, std::chrono::nanoseconds realFrameInterval) = 0;
    virtual void scheduleFrameHistory(std::chrono::nanoseconds realFrameInterval) = 0;
    virtual bool waitForIdle(uint64_t) const = 0;
    virtual void enableFrameProfiling() = 0;
    virtual FrameProfile readFrameProfile() const = 0;
    // Sets what releases application work waiting on this context, for a separate program that stops. A context
    // that already lost its program runs it at once; an empty handler withdraws an earlier one.
    virtual void setLossHandler(std::function<void()>) {}
    // Mapped controls for the next scheduled batch (Instance::setFrameInput); only MAKO FG reads them.
    virtual void setFrameInput(const FrameInput&) {}
    // The camera view the latest batch used (Instance::contextCameraView); only MAKO FG reports one.
    [[nodiscard]] virtual CameraViewReport cameraView() const { return {}; }
    // Whether this context's separate program stopped, so its work will never finish.
    [[nodiscard]] virtual bool lost() const { return false; }
    // Which start of that program this context belongs to.
    [[nodiscard]] virtual uint32_t generation() const { return 0; }
};
}

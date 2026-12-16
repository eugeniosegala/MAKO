/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
// The socket messages between the Renderer and mako-fg-host, a separate program with its own declaration of this
// format. It is host-endian, and 32-bit Renderers talk to the same 64-bit program, so each message keeps one layout on
// both. Change hostProtocol with any change here; packaging compares it with the program.
#include <cstddef>
#include <cstdint>
namespace mako::backend::fg_host {
constexpr uint32_t hostProtocol=3;
constexpr size_t maxOutputs=32;
constexpr int hostDescriptor=3;
enum Op:uint32_t {Hello=1,Devices,Supports,Open,Schedule,Ready,EnableProfiling,ReadProfile};
// Schedule's `interval` is the time in seconds between the batch's two real frames, 0 when unknown.
// Schedule also carries optional mapped input in fields that only Open otherwise reads, so a Renderer without a mapped
// control leaves them zero and an older host ignores them: `period` holds the FrameInput flags and the last four
// `times` slots, from inputSlot, hold camera x/y and movement x/y. A batch with input has at most inputSlot timestamps.
// Schedule width selects Motion Boost (0 off, 1 medium, 2 strong, 3 extreme). This optional use
// of an existing Open field leaves the message layout intact. Earlier peers send zero or ignore it.
// The second reply word echoes an accepted Motion Boost level, or zero for an earlier or incompatible host.
// A Schedule reply's first value is the camera view the host used, which this Renderer ignores.
constexpr size_t inputSlot=maxOutputs-4;
struct alignas(8) Request {
    uint32_t op,count;uint64_t timeout;int32_t device,encoding,period;uint32_t half,width,height;
    float flow,times[maxOutputs],interval;
};
struct Reply {int32_t failed;uint32_t first,second;char text[4084];};
struct GpuInfo {int32_t index;uint32_t vendor,id;char pci[32],name[256];uint8_t driverUuid[16],deviceUuid[16];};
struct alignas(8) ProfileData {
    double previousWait,submit,input,analysis,span,synthesis[maxOutputs],output[maxOutputs],generated[maxOutputs];
    uint32_t validBits,synthesisCount,outputCount,generatedCount;float period;
};
static_assert(sizeof(Request)==176&&sizeof(ProfileData)==832);
}

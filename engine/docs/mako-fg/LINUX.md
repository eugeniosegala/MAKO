# MAKO FG on Linux and SteamOS

For MAKO users, the installer includes the model and runtime. The steps below integrate the runtime into another application. Run compiler commands from the downloaded release directory.

Download the [model and runtime](https://huggingface.co/eugeniosegala/MAKO-FG). The steps below link the Vulkan library into a separate helper or, where your licence permits, directly into your app. The library handles motion search, HUD processing and the order of the model stages. You may write your own non-commercial runtime, but the file formats are undocumented and unsupported.

**Requirements**

- Linux on 64-bit x86 (`runtime/x64`) or 32-bit x86 (`runtime/x86`), as new as Ubuntu 22.04 or newer (glibc 2.35, GCC 11), and a C++20 compiler.
- A Vulkan 1.1 GPU and driver with push descriptors (`VK_KHR_push_descriptor`), timeline semaphores, and external memory and semaphores as opaque file descriptors (`VK_KHR_external_memory_fd`, `VK_KHR_external_semaphore_fd`). The library loads Vulkan at run time and creates its own device on the GPU you choose; frames are shared with it as exported Vulkan images.

**Steps**

1. Build with the headers and the library, for example `g++ -std=c++20 -Iruntime/x64/include app.cpp runtime/x64/lib/libmako-fg-runtime.a -lpthread -ldl -lvulkan` (`-lvulkan` for your own Vulkan code), and include `external.hpp`.
2. Load the model with `mfg::readPackageDirectory("model")`, or with `mfg::packageFromFiles(weights, ops, transport, mixture)` when its files are already in memory.
3. Choose a GPU from `mfg::devices()` and open the same GPU in your own Vulkan code: its `device_uuid` is the `deviceUUID` of `VkPhysicalDeviceIDProperties`. On it, create two source images and one output image per generated frame, at the frame size, with optimal tiling, exactly storage and sampled usage, exclusive sharing and dedicated memory, in `VK_FORMAT_R8G8B8A8_UNORM` for 8-bit SDR (`mfg::supportsEncoding` and `external.hpp` list the HDR formats), and a timeline semaphore. Export each as an opaque file descriptor.
4. Create `mfg::ExternalContext context(model, device_index, half_storage, width, height, source_a, source_b, outputs, timeline, flow_scale, mfg::Encoding::Sdr8)`. It takes ownership of the file descriptors. `half_storage = true` selects half-precision storage, `flow_scale` (0.25 to 1) the motion-analysis resolution.
5. Keep a timeline value `v`, starting at 1. For each real frame: once the previous frame's generated frames are finished (`context.ready()`), write the frame into source A on even frames and source B on odd frames, signal the timeline to `v` after the write, and call `context.schedule(times, interval)` with the generated times in increasing order between 0 and 1, for example `{0.5f}` for 2x or `{0.25f, 0.5f, 0.75f}` for 4x, and the seconds since the previous real frame (0 when unknown). Frames that generate nothing call `context.schedule({}, interval)`. Generated frame `i` (counting from 1) is in its output image when the timeline reaches `v + i`; then add `times.size() + 1` to `v`. The first frame only primes the model.
6. Keep every image in `VK_IMAGE_LAYOUT_GENERAL` and pass it through `VK_QUEUE_FAMILY_EXTERNAL`. Creating the context sets the layouts, so write the first frame after it. Acquire a source from `VK_QUEUE_FAMILY_EXTERNAL` before writing it and release it back before signalling `v`; acquire an output once the timeline reaches its value and release it back before signalling the next frame.

Create and keep the context outside the frame loop. The first context compiles GPU pipelines for the selected driver. Keeping the driver's shader cache across launches shortens later starts, including when the resolution changes. For its first 600 generated batches (about ten seconds at 60 FPS) a context times equivalent ways to run its motion search and frame building on the GPU and keeps the faster, with identical frames; set `MAKO_FG_TUNE=0` to keep the defaults.

**Motion-estimation frequency**

After creating the context, call `setMotionPeriod(period)` before scheduling frames to select the same motion-estimation frequency as MAKO FG Mode. For example, to match MAKO's default Balanced preset, pass `0.8f` as the constructor's `flow_scale` and call:

```cpp
context.setMotionPeriod(2);
```

| MAKO FG Mode | Standalone call | Motion estimation at 2x and 3x |
| --- | --- | --- |
| Quality | `context.setMotionPeriod(1)` | Every real-frame pair, except one right after a solve when frames arrive evenly at about 40 FPS or more and recent solves agreed |
| Balanced (MAKO default) | `context.setMotionPeriod(2)` | One pair in two, or fewer on steady motion; the others corrected (twice at 30 FPS) |
| Performance | `context.setMotionPeriod(3)` | One pair in three, or fewer on steady motion; the others corrected |
| Extra Performance | `context.setMotionPeriod(4)` | One pair in four; the others moved forward while frames arrive evenly and corrected otherwise |

The standalone API defaults to `1` (Quality). MAKO selects `2` (Balanced) by default. You can change modes between completed batches without recreating the context. Each output uses the current two real frames, even when the runtime reuses motion. Fast reversals can show artifacts outside Quality.

Pass the time in seconds between real frames to `schedule(times, interval)`. Use `0` if the interval is unknown. The runtime then assumes even spacing. Uneven timing or a scene cut can trigger a fresh motion estimate. At 4× and 5×, GPU time also varies with the scene.

Camera correction needs steady timing and recent motion estimates. For example, at 5× a steady 24 FPS source meets the timing requirement, while an 18 FPS source does not.

**Other calls**

`external.hpp` also declares `input(flags, camera_x, camera_y, movement_x, movement_y)` and `view()`. With V1.33's model, `input()` passes mapped camera and movement controls (flags 1, 2 and 4): when a mapped control starts, stops, reverses or changes speed sharply, motion is searched afresh for that pair and the next two, at a small GPU cost. Without mapped controls the frames are unchanged. The view flags (8, 16 and 32) have no effect, and `view()` returns `0`.

Use `context.setMotionBoost(level)` to change Motion Boost independently of camera and movement controls. Levels are 0 (Off, the default), 1 (Medium), 2 (Strong) and 3 (Extreme). The setting persists until changed. The runtime adjusts the effect to the frame resolution. A return value of `false` means the level or model is unsupported and the effect stays off. Set it before priming to prepare it up front. If first enabled during play, generation continues with Off until the effect is ready. Motion Boost can smooth the appearance of low frame rates at the cost of some moving detail. It does not reduce input latency.

`external.hpp` documents each call. Use outside MAKO must follow the [licence and terms](MODEL_CARD.md#licence-and-terms).

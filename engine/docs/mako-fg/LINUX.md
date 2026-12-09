# MAKO FG on Linux and SteamOS

For MAKO users, the installer includes the model and runtime. The steps below integrate the runtime into another application. Run compiler commands from the downloaded release directory.

MAKO FG also runs standalone. Download the model and the prebuilt runtime from [Hugging Face](https://huggingface.co/eugeniosegala/MAKO-FG); other software runs it through the runtime library in `runtime/`. The files in `model/` need it: the motion search, the HUD stage and the order of all stages live in the library. The licence also allows your own non-commercial runtime, but the model's file formats are not documented or supported.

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
| Quality | `context.setMotionPeriod(1)` | Every real-frame pair, except one right after a solve when frames arrive evenly at 45 FPS or more and recent solves agreed |
| Balanced (MAKO default) | `context.setMotionPeriod(2)` | One pair in two, or fewer on steady motion; the others corrected (twice at 30 FPS); lighter frame building |
| Performance | `context.setMotionPeriod(3)` | One pair in three, or fewer on steady motion; the others corrected, every third moved forward; lighter frame building |
| Extra Performance | `context.setMotionPeriod(4)` | One pair in four, or fewer on steady motion; the others moved forward while frames arrive evenly (corrected at 4x and above); lightest frame building |

The standalone default is `1` (Quality). Change the period between completed batches without recreating the context. Between full solves the runtime reuses motion and the HUD map, but every output is rebuilt from the current two real frames; on steady motion it can carry motion up to two extra pairs. Fast reversals can show artifacts outside Quality.

Pass real-frame intervals in seconds to `schedule(times, interval)`. Carried motion is scaled by the ratio of consecutive intervals. Across four consecutive intervals, the runtime allows uncorrected reuse within 1.1× variation, carrying and correction up to 1.5×, and a full solve beyond that. An interval of `0` assumes even spacing. Scene cuts force the next pair to solve. At 4x and above, Balanced corrects instead of solving only when there is enough image detail and little change between frames, so its cost depends on the scene; Performance and Extra Performance correct there whenever recent motion agrees.

**Camera view and mapped controls**

Before each `schedule` call, `input(flags, camera_x, camera_y, movement_x, movement_y)` can report the game's camera view and its mapped controls, as MAKO does. Without it, the runtime rebuilds every frame for a third-person view and reads no controls. To match MAKO's default Automatic Camera View with no mapped controls, call this before every `schedule`:

```cpp
context.input(32, 0, 0, 0, 0);
```

| Flag | Meaning |
| --- | --- |
| `32` | Detect the view from the frames (Automatic); pass it with every call |
| `16` | The view is reported: third person, or first person when `8` is also set; a reported view lasts until the next report |
| `1` / `2` | A camera / movement control is mapped and readable |
| `4` | The camera control is a mouse |

`context.view()` returns the view the latest frames used: `0` before a batch reports one, `1` third person, `2` first person, with `4` added when the runtime detected it from the frames.

Stick and key values are the mean deflection over the last real-frame interval, from -1 to 1; mouse values are counts per millisecond. A mapped control that starts, stops, reverses or changes speed sharply makes motion solve afresh for that pair and the next two. Frames never depend on input alone, so a wrong mapping can only add motion searches.

`external.hpp` documents each call. Use outside MAKO must follow the [licence and terms](MODEL_CARD.md#licence-and-terms).

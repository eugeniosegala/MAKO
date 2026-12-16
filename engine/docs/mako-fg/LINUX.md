# MAKO FG on Linux and SteamOS

MAKO already includes the model and runtime. Follow this guide to integrate MAKO FG into another application.

Download the [MAKO FG model and runtime](https://huggingface.co/eugeniosegala/MAKO-FG/tree/main). Keep `model/` and `runtime/` together. You can [run the host as a separate process](https://github.com/eugeniosegala/MAKO/blob/main/engine/mako-backend/src/mako_fg.cpp) or, where your licence permits, link the Vulkan library to your helper or application. The examples below use the C++ API in `external.hpp`.

## Requirements

- Linux or SteamOS with glibc 2.35 or later, a C++20 compiler and Vulkan headers. Use `runtime/x64` for 64-bit x86 or `runtime/x86` for 32-bit x86.
- A Vulkan 1.1 GPU and driver with push descriptors (`VK_KHR_push_descriptor`), timeline semaphores (`VK_KHR_timeline_semaphore`) and opaque file descriptor support for external memory and semaphores (`VK_KHR_external_memory_fd`, `VK_KHR_external_semaphore_fd`).

## Quick start

Include `external.hpp` in `app.cpp`. From the downloaded directory, build your 64-bit client with the runtime and link your own Vulkan calls against the loader.

```sh
g++ -std=c++20 -Iruntime/x64/include app.cpp runtime/x64/lib/libmako-fg-runtime.a -lpthread -ldl -lvulkan
```

## Create a stream

1. Choose a GPU from `mfg::devices()`. Match its `device_uuid` to `VkPhysicalDeviceIDProperties::deviceUUID` in your application. The runtime creates its own Vulkan device on that GPU.
2. Allocate two input images and one image per output slot. Use the same dimensions and format for every image, optimal tiling, exclusive sharing, dedicated memory and exactly `VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT`.
3. Create a timeline semaphore starting at zero. Export each image allocation and the semaphore as distinct opaque file descriptors. The constructor takes ownership of all descriptors, even on failure.
4. Load the model and create one context outside the frame loop. This example uses MAKO’s default **Balanced mode at 80% Flow Scale** with 8-bit SDR.

```cpp
auto model = mfg::readPackageDirectory("model");
mfg::ExternalContext context(model, device_index, false, width, height,
                             source_a, source_b, outputs, timeline,
                             0.8f, mfg::Encoding::Sdr8);
context.setMotionPeriod(2);
```

If the model files are already in memory, use `mfg::packageFromFiles(weights, ops, transport, mixture)` instead. The first context compiles GPU pipelines. Keeping the driver’s shader cache speeds up later starts.

## Stream options

| Argument | Values | Effect |
| --- | --- | --- |
| `device_index` | `index` from `mfg::devices()` | Selects the GPU that owns the shared images. |
| `width`, `height` | 2–8192 pixels per axis, up to 8,294,400 pixels total | Sets the size of both input and output frames. |
| `outputs` | 1–15 image descriptors | Sets the maximum number of generated frames per pair. Reserve three for 4×. |
| `flow_scale` | `0.25f` to `1.0f` (API default `1.0f`) | Lower values reduce the resolution used to estimate motion. Output resolution stays the same. |
| `half_storage` | `false` for FP32, `true` for FP16 storage | Changes internal storage precision independently of the frame format. |
| `encoding` | `mfg::Encoding` (default `Sdr8`) | Selects how the runtime interprets every shared image. |

## Frame formats

Check `mfg::supportsEncoding(device_index, encoding)` before allocating images. Preserve the encoded values when sharing frames. Your application handles presentation and HDR metadata.

| Frame values | `mfg::Encoding` | Vulkan format |
| --- | --- | --- |
| 8-bit SDR | `Sdr8` | `VK_FORMAT_R8G8B8A8_UNORM` |
| High-precision SDR | `SdrHighPrecision` | `VK_FORMAT_R16G16B16A16_SFLOAT` |
| Packed BT.2020 HDR10 PQ | `Hdr10PqPacked` | `VK_FORMAT_A2B10G10R10_UNORM_PACK32` |
| BT.2020 HDR10 PQ | `Hdr10Pq` | `VK_FORMAT_R16G16B16A16_SFLOAT` |
| Linear scRGB, 1.0 = 80 nits | `ScRgbLinear` | `VK_FORMAT_R16G16B16A16_SFLOAT` |

## Submit frames

Call `context.schedule(times, interval)` once per real frame. Pass a span of strictly increasing `float` values between 0 and 1, excluding both endpoints. `interval` is the time in seconds since the previous real frame, or `0` if unknown. Pass it even when requesting no output.

| Request | `times` | Outputs |
| --- | --- | --- |
| Prime or advance history | Empty span | 0 |
| 2× | `0.5f` | 1 |
| 3× | `1.0f / 3.0f`, `2.0f / 3.0f` | 2 |
| 4× | `0.25f`, `0.5f`, `0.75f` | 3 |

Start with timeline value `v = 1`. The context initializes all images in `VK_IMAGE_LAYOUT_GENERAL`. Keep that layout and transfer ownership through `VK_QUEUE_FAMILY_EXTERNAL`.

1. Wait until `context.ready()` returns `true`. Acquire input A for the first frame, B for the second and alternate thereafter. Write the frame, release it back to the runtime and signal `v` on the GPU.
2. Prime with `context.schedule({}, 0)` on the first frame. For each later frame, request at most one time per output slot. For 2× at 30 real FPS, use `const float times[] = {0.5f};` followed by `context.schedule(times, 1.0 / 30.0);`.
3. Acquire output `i` (zero-based) when the timeline reaches `v + i + 1`. Release each output back before signalling the next input. Advance `v` by one plus the number of requested outputs, including for empty batches.

## Motion estimation

Call `context.setMotionPeriod(period)` before the first frame or between completed batches. The standalone API defaults to Quality. MAKO defaults to Balanced. The period controls how often the runtime estimates motion again. Every output still uses the current pair of real frames.

| Mode | Period | Typical motion estimation at 2× and 3× |
| --- | --- | --- |
| Quality | `1` | Every pair, with occasional reuse at steady frame rates around 40 FPS or higher. |
| Balanced | `2` | One pair in two, or fewer with steady motion. The runtime corrects motion on the other pairs. |
| Performance | `3` | One pair in three, or fewer with steady motion. The runtime corrects motion on the other pairs. |
| Extra Performance | `4` | One pair in four. The runtime carries motion forward when timing is steady and corrects it otherwise. |

The API accepts periods from 1 to 8. Uneven timing or scene cuts can trigger a fresh estimate. If you pass `0` for the interval, the runtime assumes even spacing. Fast reversals can show artifacts in modes that reuse motion.

At 4× and 5×, GPU time also varies with the scene. Camera correction needs steady timing and recent motion estimates. At 5×, a steady 24 FPS source meets the timing requirement, while an 18 FPS source does not.

## Mapped controls

Call `context.input(flags, camera_x, camera_y, movement_x, movement_y)` before each `schedule()` that has control data. Combine flags with bitwise OR. Omit the call when no controls are mapped.

| Flag | Input | Values |
| --- | --- | --- |
| `1` | Camera | Mean stick deflection over the last real-frame interval, from −1 to 1 per axis. |
| `2` | Movement | Mean stick or key input over the same interval, from −1 to 1 per axis. |
| `4` with `1` | Mouse camera | Mouse counts per millisecond on each camera axis. |

When a mapped control starts, stops, reverses or changes speed sharply, V1.33 estimates motion again for that pair and the next two. This uses extra GPU time. V1.33 ignores view flags `8`, `16` and `32`, and `context.view()` returns `0`.

## Motion Boost

Call `context.setMotionBoost(level)` to soften moving detail in generated frames. This can make camera turns look smoother at low frame rates. The effect scales with resolution and works independently of motion estimation and mapped controls. It does not reduce input latency.

| Level | Setting | Effect |
| --- | --- | --- |
| `0` | Off (default) | Preserves the original generated frames. |
| `1` | Medium | Applies the lightest smoothing. |
| `2` | Strong | Softens more moving detail. |
| `3` | Extreme | Applies the most smoothing. |

The level persists until changed. A return value of `false` means the level or model is unsupported and the effect stays off. Set the level before priming to prepare the pipeline up front. If first enabled during play, the effect stays off until the pipeline is ready.

## Timing and diagnostics

| Call or setting | When to use it |
| --- | --- |
| `context.ready(timeout_ns)` | Poll with `0` (default) or wait up to the specified number of nanoseconds for the batch to finish. |
| `context.geometry()` | Inspect the padded frame size and motion-analysis grid. |
| `context.enableProfiling()` | Call once before the first submission to enable GPU timestamps. |
| `context.profile()` | After a generated batch completes, read `spanUs` for the batch and `generatedUs` for individual outputs, in microseconds. |
| `MAKO_FG_TUNE` | Set to `0` to disable automatic tuning during the first 600 generated batches. Profiling disables tuning unless you set it to `1`. |

Custom non-commercial runtimes are allowed, but the model file formats are undocumented and unsupported. Use outside MAKO must follow the [licence and terms](MODEL_CARD.md#licence-and-terms).

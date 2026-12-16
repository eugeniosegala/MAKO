# MAKO FG on macOS

**MAKO FG V1.33 is not available on macOS yet.** This guide covers the V1.30 Metal runtime. This download does not support Motion Boost.

[Download the V1.30 Metal ZIP](https://huggingface.co/eugeniosegala/MAKO-FG/resolve/54e08490e19b3dab3eb3391f7d28617a0b01d300/runtime/macos-arm64/MAKO-FG-macos-arm64.zip) from the [archived release files](https://huggingface.co/eugeniosegala/MAKO-FG/tree/54e08490e19b3dab3eb3391f7d28617a0b01d300/runtime/macos-arm64). The ZIP includes the model, a Metal helper that runs as an XPC service and a sample client.

## Requirements

- An Apple Silicon Mac running macOS 13 or later.
- The sample and helper use ad hoc signatures. Testing covered offscreen generation on an M3 Pro running macOS 27.2.1. Developer ID signing and notarization are untested.

## Quick start

Run these commands from the directory containing the ZIP. The first example generates one midpoint per pair in SDR. The second generates three frames per pair in HDR10 using **Balanced mode at 80% Flow Scale**.

```sh
ditto -x -k MAKO-FG-macos-arm64.zip .
sample=./MAKOFGSample.app/Contents/MacOS/mako-fg-metal-sample
"$sample" --encoding sdr8 --factor 2 --frames 4
"$sample" --encoding pq10 --factor 4 --flow 0.8 --period 2 --half --frames 4
```

The sample prints separate process IDs for the client and helper. Both examples run offscreen. Find `MAKOFGProtocol.h` and the Objective-C++ client in `MAKOFGSample.app/Contents/Resources/Client/`.

## Create a stream

1. Copy `MAKOFGSample.app/Contents/XPCServices/MAKOFGHost.xpc` into your app’s `Contents/XPCServices/` before signing the app. Keep the helper’s resources and notices together.
2. Open an `NSXPCConnection` to `org.mako-fg.FrameGeneration` with `initWithServiceName:`. Set its remote interface to `MAKOFGInterface()` and resume the connection.
3. Allocate two fresh Metal shared events and an array of distinct, nonplanar IOSurfaces. Put the two inputs first, followed by the output slots. Give all surfaces the same dimensions and format. Use shared textures with shader-read and shader-write usage.
4. Call `openVersion:device:encoding:surfaces:input:output:flow:halfStorage:reply:` with protocol version `1`, the device’s `registryID`, the surfaces and both event handles. Wait for a successful reply.

For clients outside an app bundle, a per-user launch agent can register a Mach service and start the helper with `--mach-service NAME`. Connect with `initWithMachServiceName:options:` using that name.

## Stream options

| Argument | Sample option | Effect |
| --- | --- | --- |
| Surface dimensions | `--width`, `--height` | Set the input and output size. The sample defaults to 320 × 180. |
| Output slots | `--factor` | Use 2× to 16×. Reserve one to fifteen output surfaces, one per generated frame. |
| `flow` | `--flow` | Use `0.25` to `1.0` (sample default `1.0`). Lower values reduce motion-analysis resolution while preserving output size. |
| `halfStorage` | `--half` | Use FP16 storage internally. The sample defaults to FP32 storage. |
| `encoding` | `--encoding` | Choose the format of every shared surface. |

## Frame formats

| Frame values | `MAKOFGEncoding` | Sample | IOSurface FourCC | Metal format |
| --- | --- | --- | --- | --- |
| 8-bit SDR | `MAKOFGSDR8` | `sdr8`, `bgra8` | `RGBA`, `BGRA` | `RGBA8Unorm`, `BGRA8Unorm` |
| High-precision SDR | `MAKOFGSDRHighPrecision` | `sdr16` | `RGhA` | `RGBA16Float` |
| Packed BT.2020 HDR10 PQ | `MAKOFGHDR10Packed` | `pq10` | `l10r` | `BGR10A2Unorm` |
| BT.2020 HDR10 PQ | `MAKOFGHDR10PQ` | `pq16` | `RGhA` | `RGBA16Float` |
| Linear scRGB, 1.0 = 80 nits | `MAKOFGScRGB` | `scrgb` | `RGhA` | `RGBA16Float` |

Preserve the encoded values in the texture view. Packed PQ uses Core Video’s little-endian ARGB2101010 layout. Your app handles frame pacing, the drawable colour space and HDR metadata.

## Submit frames

Call `submit:times:interval:period:reply:` once per real frame. Pass strictly increasing times between 0 and 1, excluding both endpoints. `interval` is the time in seconds since the previous real frame, or `0` if unknown.

| Request | `times` | Outputs |
| --- | --- | --- |
| Prime or advance history | `@[]` | 0 |
| 2× | `@[@0.5]` | 1 |
| 3× | `@[@(1.0 / 3.0), @(2.0 / 3.0)]` | 2 |
| 4× | `@[@0.25, @0.5, @0.75]` | 3 |

1. Start at sequence `n = 1`. Write input slot `(n - 1) % 2`, then signal input-ready value `n` on the GPU.
2. Submit sequence `n` with empty times for the first frame. For later frames, request at most one time per output slot. Keep one batch in flight.
3. A successful reply confirms output-done value `n`. Read surface `2 + i` for `times[i]` and finish using the outputs before their next write.

Open and prime a fresh stream after a failed submission, disconnect or change of device, size, encoding or surface pool.

## Motion estimation

Pass `period` on every submission. The helper accepts values from 1 to 8. The sample defaults to Quality. Higher periods let the helper reuse motion estimates across more pairs.

| Mode | Period | Sample option |
| --- | --- | --- |
| Quality | `1` | `--period 1` |
| Balanced | `2` | `--period 2` |
| Performance | `3` | `--period 3` |
| Extra Performance | `4` | `--period 4` |

The XPC interface does not accept mapped camera or movement controls. See the licence and third-party notices bundled with the helper before distributing your app.

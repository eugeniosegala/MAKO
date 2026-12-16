# MAKO FG on macOS

**MAKO FG V1.33 is not available on macOS yet.** The Metal runtime runs V1.30, downloadable from the V1.30 release files; the steps below apply to it.

On Apple Silicon Macs, MAKO FG uses Metal to generate intermediate frames between two consecutive GPU frames at their original resolution. The macOS release includes the model weights, an XPC service for your application and a standalone sample client.

## Run the prebuilt sample

The binaries target macOS 13 or later and were tested on an M3 Pro running macOS 27.2.1. The sample and helper are ad hoc signed. Developer ID signing and notarized distribution have not been tested.

Download `runtime/macos-arm64/MAKO-FG-macos-arm64.zip` from the release files. Run these commands from the directory containing the ZIP.

```sh
ditto -x -k MAKO-FG-macos-arm64.zip .
sample=./MAKOFGSample.app/Contents/MacOS/mako-fg-metal-sample
"$sample" --encoding sdr8 --factor 2 --frames 4
"$sample" --encoding pq10 --factor 4 --flow 0.8 --period 2 --half --frames 4
```

The sample prints distinct client and helper process IDs. The first real frame primes the stream. Each later pair produces one midpoint in the SDR example and three frames in the HDR10 example. Both examples run offscreen. The application supplies display metadata and chooses the drawable colour space when presenting HDR.

## Integrate the helper

1. Copy `MAKOFGSample.app/Contents/XPCServices/MAKOFGHost.xpc` into your application's `Contents/XPCServices/` before signing the outer app. Keep the helper's resources and notices together. The public Objective-C protocol and a working Objective-C++ client are in `MAKOFGSample.app/Contents/Resources/Client/`.
2. Open an `NSXPCConnection` to `org.mako-fg.FrameGeneration` with `initWithServiceName:`. Set its remote interface to `MAKOFGInterface()` and resume it. On the chosen Metal device, allocate two fresh shared events and two input IOSurfaces followed by one to fifteen output IOSurfaces. All surfaces must be distinct and nonplanar, with the same dimensions and layout. Use shared Metal textures with shader-read and shader-write usage.
3. Call `openVersion:device:encoding:surfaces:input:output:flow:halfStorage:reply:` with version `1`, the device's `registryID`, both event handles, and Flow Scale from 0.25 to 1.0. Half storage is optional. Wait for a successful reply.
4. Number real frames starting at 1. Write frame `n` into input slot `(n - 1) % 2` and signal input-ready value `n` on the GPU after the write. Call `submit:times:interval:period:reply:` for that sequence. Send empty times for the first frame. Then use `[0.5]` for 2× or `[0.25, 0.5, 0.75]` for 4×. Times must strictly increase inside (0, 1). Pass the real-frame interval in seconds, or zero when unknown. Motion periods 1, 2, 3 and 4 select Quality, Balanced, Performance and Extra Performance.
5. A successful reply means the helper has completed the batch and signaled output-done value `n`. Read output slot `2 + i` for time `times[i]`. Finish consuming the output slots before their next write. Keep one submission in flight. After a disconnect, failure or change of device, size, encoding or surface pool, open and prime a fresh stream.

### Motion Boost

With a matching helper and `MAKOFGProtocol.h`, call `submit:times:interval:period:motionBoost:reply:` and pass a `MAKOFGMotionBoost` on **every** batch. Use `MAKOFGMotionBoostOff` (0, default), `MAKOFGMotionBoostMedium` (1), `MAKOFGMotionBoostStrong` (2) or `MAKOFGMotionBoostExtreme` (3). Changes apply to all generated frames in that batch. The original selector always uses Off. Use that selector with earlier helpers, which lack the new method. Camera Control and Movement Control are separate MAKO settings and are unavailable over this XPC interface.

Try `--motion-boost medium` in the sample. The other values are `off`, `strong` and `extreme`. The sample also accepts the earlier name `mild`. The effect scales with the input frame resolution. Motion Boost can make turns look smoother by softening moving detail, especially when the game runs below 45 real FPS. It does not increase the frame rate or reduce input latency. The first enabled batch may need to prepare a Metal pipeline. The previous macOS measurements cover Off only.

For a client outside an application bundle, a per-user launch agent can register a Mach service and start the helper executable with `--mach-service NAME`. Connect with `initWithMachServiceName:options:` using that registered name. The frame protocol is the same.

| Sample encoding | Frame values | IOSurface FourCC | Metal pixel format |
| --- | --- | --- | --- |
| `sdr8`, `bgra8` | Encoded SDR | `RGBA`, `BGRA` | `RGBA8Unorm`, `BGRA8Unorm` |
| `sdr16` | High-precision SDR | `RGhA` | `RGBA16Float` |
| `pq10` | Packed BT.2020 HDR10 PQ | `l10r` | `BGR10A2Unorm` |
| `pq16` | BT.2020 HDR10 PQ | `RGhA` | `RGBA16Float` |
| `scrgb` | Linear scRGB, 1.0 = 80 nits | `RGhA` | `RGBA16Float` |

Preserve the encoded values when creating the texture view. Packed PQ uses Core Video's little-endian ARGB2101010 layout. The application owns presentation, including HDR metadata and frame pacing.

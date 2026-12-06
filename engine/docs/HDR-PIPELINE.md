# HDR pipeline architecture

This guide defines MAKO Renderer's colour handling and its Gamescope HDR boundary. [WSI isolation](WSI-ISOLATION.md) owns Vulkan-layer discovery and presentation ownership.

<!-- prettier-ignore -->
> [!IMPORTANT]
> HDR is experimental and disabled by default. Enable it through MAKO’s isolated Gamescope bridge with **Gamescope WSI** off. HDR10/PQ and linear scRGB support Scaling, Frame Generation and Shaders; display accuracy, game compatibility and performance require [hardware qualification](#hardware-qualification).

## Separate colour and presentation decisions

Two independent decisions are involved:

1. The game swapchain encoding, cross-device exchange format, and model working space define the colour pipeline. Stable compositor feedback may replace these private resources while the process runs.
2. The isolated surface bridge uses MAKO’s existing ordered presentation for both SDR and HDR. The legacy full-Gamescope-WSI HDR transport remains separate. Transport is selected before the swapchain is created and cannot change live.

Do not treat a private colour-resource transition as permission to add Gamescope WSI or reinterpret an existing swapchain's transport.

## Toggle and launch contract

The normal managed launch establishes this policy before Vulkan starts:

```text
DISABLE_GAMESCOPE_WSI=1
MAKO_DISABLE_HDR_EXPOSURE=1
DXVK_HDR unset
```

Turning **Enable HDR (Restart)** on exports `MAKO_DISABLE_HDR_EXPOSURE=0` and `DXVK_HDR=1`, retaining `DISABLE_GAMESCOPE_WSI=1`. The control is off by default and displays the inverse of the existing `disable_hdr_exposure` setting, preserving saved choices and its default of `true`. Decky stores the choice per profile; Qt stores it globally in `launcher.conf`. A game restart applies it. HDR alone can provision the bridge without allocating Scaling or Frame Generation resources.

With HDR disabled, the bridge performs no HDR capability query, format exposure, metadata emulation or protocol request. Scaling can still use its surface association; with both Scaling and HDR disabled, no isolated bridge connection is provisioned.

Steam Deck OLED and external HDR displays use the same output-capability check in Gaming Mode. Gamescope owns panel calibration and display output; MAKO forwards the application’s encoding and metadata. HDR must be allowed in Gamescope, but HDR content need not already be active. Steam Deck LCD’s built-in panel remains SDR.

At surface creation, `GamescopeScalingSurface` validates the X11 window, Gamescope identity and Wayland peer, then reads `GAMESCOPE_HDR_OUTPUT_FEEDBACK`. A newly created game Xwayland server may lack that property. Only a missing property on a nonzero server permits one server-zero query through `GamescopeHdrFeedbackReader`, with the same nonzero Gamescope PID and server-zero identity verified before and after. Explicit SDR, invalid values, failed reads or identity checks, and disabled HDR never permit fallback.

User opt-in, confirmed output capability and lower-driver format support are all required to expose HDR10/PQ packed 10-bit or linear scRGB/RGBA16F pairs. The game must select an explicit HDR colour space. Per-swapchain feedback retains that original pair; only the driver-facing colour-space field becomes nonlinear sRGB. Pixels are never reinterpreted. Capability changes require a new surface or game restart; presentation adds no HDR polling or round trips.

Both Vulkan surface-format query entrypoints apply this exposure policy. `vkGetPhysicalDeviceSurfaceFormats2KHR` forwards the caller's input constraints to the lower native X11 and private Wayland queries before selecting formats; an input `pNext` chain must not bypass HDR exposure. Supported compression-property output chains retain the matching Wayland storage-format properties, including for virtual HDR pairs, and preserve caller-owned structure headers and links. Count-only and populated queries use the same list and ordinary `VK_INCOMPLETE` semantics. Unknown output chains and failed lower queries retain lower dispatch without partially modifying the caller's output.

The layer manifest declares `VK_EXT_swapchain_colorspace`. The connected HDR bridge advertises `VK_EXT_hdr_metadata`, consumes it if the driver lacks it, and forwards metadata to the owning Gamescope swapchain in CTA-861 units. It suppresses wire-identical quantized metadata before submission and flushing, ignores SDR/retired objects, and gives replacements fresh metadata ownership.

With **Enable HDR** off, the isolated bridge rejects HDR swapchain creation. On other surface paths, MAKO retains the existing disabled-HDR policy: no generation for an explicit HDR swapchain, with real-frame passthrough.

Native Steam Remote Play additionally enforces SDL3 sRGB renderer creation through its process-scoped packaged helper. `MAKO_DISABLE_HDR_EXPOSURE` is MAKO policy and does not itself override an application's SDL colourspace selection. The shared [Remote Play owner](../../plugin/docs/REMOTE-PLAY.md#sdr-output) supplies that startup policy for both Decky and Qt; it does not relabel HDR pixels or change the Renderer colour classifier. HDR stream input and SDL tone mapping still require independent hardware validation.

## Gamescope application-HDR evidence

The isolated bridge uses the original application colour space, without compositor-wide reclassification or periodic HDR reads. Its background reader still monitors extent, refresh, VRR and focus; the on-demand capability fallback leaves cached application-HDR state unchanged. The legacy full-WSI path uses `GamescopeHdrFeedbackReader` for compositor colour properties and accepts server-zero fallback only within the same Gamescope process. The following evidence order and stabilization rules apply to that legacy path.

Evidence has this precedence:

1. Process-start policy: disabled exposure is confirmed SDR.
2. `GAMESCOPE_COLOR_APP_WANTS_HDR_FEEDBACK`: primary application intent.
3. Application HDR metadata when the Boolean property is unavailable.
4. `GAMESCOPE_HDR_OUTPUT_FEEDBACK`: diagnostic display capability only.
5. `DXVK_HDR`: exposure information, not sufficient application intent. `DXVK_HDR=0` is SDR; `DXVK_HDR=1` alone does not activate HDR.

Feedback can initially describe a previous Gamescope commit. `StableBooleanFeedback` requires 750 ms of uninterrupted evidence before changing the confirmed state; unknown samples cancel the pending change. Sampling runs every 250 ms under Gamescope and every second elsewhere. `vkQueuePresentKHR` reads the latest result and never performs an X11 query.

## Swapchain classification

`classifySwapchainColor()` evaluates the complete Vulkan format and colour-space pair. Bit depth alone never establishes HDR semantics.

| Vulkan input | Required evidence | Encoding | Exchange format |
| --- | --- | --- | --- |
| 8-bit RGBA/BGRA with nonlinear sRGB | None | `Sdr8` | `R8G8B8A8_UNORM` |
| 8-bit RGBA/BGRA with pass-through | Native Wayland Zink surface, sRGB assumption enabled, no confirmed application HDR | `Sdr8` | `R8G8B8A8_UNORM` |
| Packed 10-bit or RGBA16F with nonlinear sRGB | No confirmed HDR | `SdrHighPrecision` | `R16G16B16A16_SFLOAT` |
| Packed 10-bit with HDR10/ST2084 | Explicit colour space | `Hdr10Pq` | `R16G16B16A16_SFLOAT`, or validated packed transport |
| RGBA16F with extended linear sRGB | Explicit colour space | `ScRgbLinear` | `R16G16B16A16_SFLOAT` |
| Packed 10-bit or RGBA16F normalized to nonlinear sRGB by Gamescope WSI | Confirmed application HDR | Recovered HDR10/PQ or scRGB | Format-dependent |
| HLG, Dolby Vision, invalid format/colour-space pairs, or unvalidated wide colour | N/A | Unsupported | Real-frame passthrough |

Mesa Zink requests pass-through for native Wayland windows. MAKO's 8-bit default follows Wayland's recommendation to treat surfaces without an image description as sRGB. The assumption is internal and preserves the game's swapchain colour space. An application can set a different Wayland image description outside Vulkan, where MAKO's classifier cannot see it. For that game, set `MAKO_ZINK_WAYLAND_SDR=0` in its launch options to preserve real-frame passthrough. Packed 10-bit and RGBA16F pass-through also keep real frames because pass-through leaves the transfer function and primaries unspecified. [Mesa Zink surface selection](https://chromium.googlesource.com/external/gitlab.freedesktop.org/mesa/mesa/+/59ff7962e14b17ce4c80b0aaf101edd348005609/src/gallium/drivers/zink/zink_kopper.c#297) · [Wayland colour management](https://github.com/wayland-mirror/wayland-protocols/blob/main/staging/color-management/color-management-v1.xml#L666-L697)

Gamescope WSI can consume the application's original HDR colour space before a lower layer sees the create structure. MAKO recovers that meaning only when Gamescope reports application-owned HDR intent and the normalized format is one of the validated HDR formats. It never promotes an ordinary 8-bit swapchain to HDR.

## Colour flow

The application-facing and private backend devices may differ, so exchange images cross an external-memory boundary with an explicit `FrameEncoding`. The following flow describes the LSFG backend:

```text
game swapchain image
    -> application-device exchange image
    -> PQ BT.2020 to linear scRGB BT.709 when input is HDR10
    -> private RGBA16F model images
    -> linear scRGB BT.709 to PQ BT.2020 when output is HDR10
    -> application-device generated image
    -> game swapchain
```

HDR10 uses ST 2084 normalized to 10,000 nits, scRGB uses 80 nits per unit, and conversion includes BT.2020/BT.709 primaries. Linear scRGB already matches the model working representation. High-precision SDR can use RGBA16F transport without gaining HDR transfer semantics. Non-`Sdr8` encodings select the high-precision generation shader; only HDR10 and scRGB use HDR model constants. MAKO FG instead delegates encoding conversion to its own runtime; non-8-bit SDR and HDR frames use a 10-bit working space. See [MAKO FG](MAKO-FG.md).

### Packed HDR10 transport

With Scaling off, HDR10 can use `A2B10G10R10_UNORM_PACK32` when both devices support the external-image and format features, extended storage-image formats are available, and the backend supplies its packed-output shader. This halves exchange storage from eight to four bytes per pixel, with RGBA16F fallback. Full-precision model intermediates remain RGBA16F; [HDR quality](#hdr-quality) also changes interpolation.

## Presentation transport and transitions

The isolated bridge display-size path uses the existing Native Resolution resize after Frame Generation when HDR is allowed on the isolated variable-surface bridge, Scaling is disabled and FG resources are provisioned. It applies whether the game currently presents HDR or SDR: a source-sized SDR image would otherwise make Gamescope rescale every refresh, delaying bridge frames into missed refreshes that the Adaptive scheduler reads as a lower base rate. It retains the game/FG source size and requests the proven display size, without changing saved scaling settings. Equal aspect ratio, a target within the existing 2× limit, surface/format support and ordinary memory admission are required; a rejected or partial fit keeps the current native geometry. As with explicit SDR/HDR scaling, a successfully allocated split remains recorded on the same surface across a window-mode hop to that exact native display extent, so returning to the original source can reuse the existing memory envelope while driver budget accounting settles. Native-only launches create no such proof; unrelated extents clear it, and source growth still requires live headroom. Explicit user scaling, disabled HDR and full Gamescope WSI retain their existing paths. This preserves source-resolution Frame Generation at every display size; admission uses that same post-FG resource graph. Window-mode recovery remains game-owned and cannot waive memory admission. On 8-bit RGBA/BGRA and RGBA16F swapchains, including SDR games on the bridge, the resize is one linear blit straight into the swapchain image; packed 10-bit HDR10 keeps the private output and its copy-back. See [Scaling](SCALING.md#pipeline-placement).

The internal Native output resize follows the same private-resource drain for live HDR Quality changes as explicit Scaling. Saved scaler method, factor and sharpness remain dormant while Scaling is off; a precision update cannot activate those saved choices or replace them with Native.

`selectPresentationTransport()` makes one create-time choice:

- `OrderedSdr` owns FIFO ordering and filters Gamescope's dynamic MAILBOX override. This is the supported release transport.
- `GamescopeHdr` preserves the experimental WSI bridge and admits generated images nonblockingly so an unavailable synthetic image cannot hold the real frame.

The isolated HDR bridge retains `OrderedSdr` and its Fixed/Adaptive scheduling; only `GamescopeHdr` requires full Gamescope WSI.

Stable SDR/HDR feedback may rebuild private exchange images, backend resources, and colour conversions. It cannot recreate the game swapchain or change its transport. The replacement waits for MAKO-owned completion evidence, retains real-frame passthrough on failure, and retries on the bounded private-resource schedule described in [Runtime configuration transitions](RUNTIME-TRANSITIONS.md).

## Scaling and shaders

Full-precision HDR scaling uses RGBA16F boundaries. Native Resolution and MAKO Scaler preserve source encoding. MAKO Scaler's optional [anti-aliasing](SCALING.md#anti-aliasing) detects edges in gamma-encoded SDR luma, so HDR10 PQ and linear scRGB frames scale without it and report why. LS1 caches a high-precision reconstruction shader while retaining model-defined feature formats. For linear scRGB, it converts to bounded PQ BT.2020 before reconstruction and back afterwards; only this path needs extra storage/sampling usages. Where available, the final conversion writes directly into FG input, avoiding a full-resolution copy. Private output remains available for FG-off and transitions. Scaling retains RGBA16F FG transport so live scaler changes preserve compatible bindings.

### HDR quality

`hdr_quality` selects `quality`, `balanced`, or `performance` (default) per profile, including Handheld/Docked sets. Both UIs show it while launch HDR is allowed. Quality uses full-precision shader/scaling resources. Balanced uses compact shader/scaling buffers. With LSFG, both retain linear-light generation and full motion analysis; Performance additionally enables approximate HDR10 generation and coarser motion analysis. The environment equivalent is `MAKO_HDR_QUALITY`. The setting never enables HDR or changes swapchain encoding, output resolution or presentation; SDR ignores it. Only buffer precision changes for scRGB; scRGB generation stays unchanged.

In Balanced and Performance, HDR10 scaling replaces RGBA16F source images with supported packed RGB10A2 inputs without changing output formats, direct FG bindings or arithmetic, or adding copies or conversions. Linear-scRGB scaler inputs remain RGBA16F.

For LSFG in Performance, HDR10 Frame Generation interpolates PQ BT.2020 values directly, omitting linear working images and PQ↔scRGB conversion passes. Packed exchange uses a context-local RGB10A2 output shader from the storage-format patcher; Scaling retains RGBA16F output bindings. Motion analysis uses half the requested Flow Scale after presets, bounded at 0.25: the default 0.8 becomes 0.4, reducing motion-grid pixels by 75%. This reduces model allocations and dispatch work through the existing flow pipeline; it does not downsample the real frames or final reconstruction. A requested Flow Scale already at 0.25 gets no further motion reduction. Model selection, tensor formats, source/output resolution, output count and FP16/FP32 arithmetic remain unchanged. Coarser motion can increase ghosting or lose fine moving detail. The saved Flow Scale is preserved and restored in Quality or Balanced. Interpolating in PQ can alter bright edges compared with linear light; packed output also clips overshoot. scRGB and SDR generation are unchanged.

MAKO FG processes the frame encoding in its own runtime. Its [resolution-based Flow Scale adjustment](MAKO-FG.md#test-a-game) applies to HDR as well as SDR. The additional HDR10 Flow Scale reduction above applies only to LSFG. HDR Quality still controls the applicable scaling and shader buffers.

Precision is selected per private context, adding no per-frame branch, allocation or format query. Live FG changes use prepare/drain/commit independently of Scaling. Each owner tracks its committed precision so another owner’s commit or unrelated edit cannot cancel pending work. Reverting discards the candidate; preparation failure retains old resources and uses bounded retries.

Balanced and Performance request compact shader buffers; Quality requests full precision. The optional `makoSetSwapchainHdrPrecisionV1(VkDevice, VkSwapchainKHR, VkBool32) -> VkBool32` hook receives the setting at creation and on changes. It validates ownership and Boolean values, then queues a live graph transaction. Supported HDR graphs use RGB10A2 PQ intermediates and ReShade backbuffers after format validation; a missing hook or unsupported format retains full precision. scRGB keeps its boundary conversions. Application images, output encoding, explicitly declared custom textures and shader arithmetic retain their formats and behavior. Compact storage clips overshoot and has two-bit alpha, which can change blending and multi-effect chains or add banding.

When the graph format matches HDR10 output exactly, the final effect writes directly to output, removing a copy and one image per swapchain slot. Format fallback and alternate packed channel order retain the copy; scRGB retains its conversion.

Shader precision changes prepare a complete graph, drain the queue and retire the old graph only on success. Failure preserves old resources; an uncertain final drain retains the candidate until safe retirement. Unchanged requests add no per-frame work. Scaling follows its own private-resource transition. Runtime records distinguish requested/applied precision; HDR diagnostics retain scaler formats and shader-handoff acceptance, and vkBasalt logs the graph’s `working_format`. `HDR generation precision` reports `pq-code-values` and `pq_conversion=0` for approximate interpolation, plus `requested_flow_scale`, `motion_flow_scale`, `motion_width` and `motion_height` for the actual motion grid. Profile Flow Scale diagnostics remain the requested value after presets; memory admission retains its conservative full-flow envelope. Validate transitions, fallback, rollback, pixels and GPU time separately.

### Performance boundaries

Allowing HDR can provision the bridge even if the game selects SDR. In-game HDR changes do not replace that transport. With FG provisioned, the shared [compositor-readiness policy](WSI-ISOLATION.md#private-bridge-presentation-wait-compatibility) also applies: application wait capabilities remain available, and CPU arrival gaps do not become GPU-readiness estimates. HDR colour processing and metadata remain independent of that presentation policy. Compare launch HDR exposure separately from in-game encoding when measuring overhead.

Storage precision is separate from arithmetic: SDR exchange uses RGBA8 (four bytes per pixel), full-precision HDR scaling uses RGBA16F (eight), and supported FG-only HDR10 exchange uses packed 10-bit (four). MAKO Scaler and LSFG retain selected FP16/FP32 arithmetic; LS1 remains FP32. HDR does not require RGBA32F.

Native Resolution and MAKO Scaler add no transfer-function pass; linear-scRGB LS1 adds two. For LSFG, Quality and Balanced HDR10 convert PQ↔linear; Performance omits those passes. Shader cost applies to every real and generated output; empty chains add no conversion. HDR10 chains starting with CAS, DLS or ReShade skip the input copy; chains ending with CAS or DLS skip the output copy. Either sharpener alone needs neither an intermediate image nor a copy. Linear-scRGB shader chains require two boundary conversions. Bandwidth, conversions, resolution and effect selection can still lower FPS; measure GPU cost and delivered cadence on the intended hardware.

Before exposing images, the colour-aware vkBasalt fork receives the original colour space through `makoSetSwapchainColorSpaceV1(VkDevice, VkSwapchainKHR, VkColorSpaceKHR) -> VkBool32`. Full-precision graphs use RGBA16F PQ BT.2020 intermediates; reduced precision can use packed 10-bit. Every real/generated frame uses the same chain. Older binaries without the colour-space handoff reject isolated HDR. Custom shaders may remap or clip colours or declare low-precision textures, so their appearance needs separate testing.

CAS and DLS apply HDR contrast and denoise limits in an sRGB-like signal referenced to 203 nits, retaining BT.2020 primaries. A reversible RGB-wide scale places bright neighbourhoods at a 0.5 local maximum, matching the filters' SDR midrange response without mistaking HDR detail for clipped white. Darker neighbourhoods retain their original range, and the scale is reversed before PQ output to preserve HDR brightness. This correction stays within the existing pass; CAS reuses neighbourhood extrema to reduce work. SDR math is unchanged. The fork owns transfer-approximation accuracy and SDR contrast-equivalence tests; compare visual sharpening at matched game settings.

For the internal bridge display resize, MAKO supplies the admitted source extent to `makoSetSwapchainSharpenSourceExtentV1` before image exposure. CAS/DLS keep a one-source-pixel sampling footprint instead of shrinking to one output pixel; shader-only, native-size and explicit Scaling paths retain their existing footprint. The optional hook rejects invalid ownership, late calls, aspect changes and extents beyond the existing 2× bound. Missing support retains the old sampling. Live effect and precision graph replacements reuse the swapchain-owned extent; a new swapchain starts without it. This adds no pass, image, synchronization or per-frame update.

## Hardware qualification

Test Steam Deck OLED and external HDR displays with HDR10/scRGB, HDR on/off, SDR games, HDR-only, and Scaling/FG/Shaders individually and combined. Verify display mode, highlight/black levels, extents, real/generated delivery, metadata, recreation and shutdown. Include LCD/SDR displays and missing-capability cases. Switching HDR/SDR outputs requires a new surface or restart; startup tests do not qualify live docking.

Required real-hardware evidence includes native Vulkan, DXVK, and VKD3D-Proton; explicit HDR10 and scRGB; Gamescope-normalized colour recovery and metadata; packed and RGBA16F transport; FP32 and FP16; Fixed and Adaptive scheduling; focus, overlay, resolution, recreation, metadata transition, hitch, and shutdown paths; and each claimed Steam Runtime, Flatpak, architecture, GPU, and driver boundary. Unit tests and loader discovery do not establish colour correctness or pacing.

Release blockers include washed-out or crushed output, coloured motion artifacts, SDR interpreted as PQ, stale application intent, repeated rebuild loops, blocked real presents, unexplained cadence loss, or unexpected layers.

Keep these invariants:

- Output HDR capability is not application HDR intent.
- A 10-bit format is not PQ without an HDR colour space or confirmed application feedback.
- An isolated process never loads full Gamescope WSI or changes its presentation transport to enable HDR.
- Discovery is not proof of `MAKO render -> Gamescope WSI -> optional MAKO spatial` call order.
- Presentation transport never changes for a live swapchain.
- Generated images never take priority over the real frame on the HDR bridge.
- Unsupported encodings and failed private transitions remain on real-frame passthrough.
- Packed transport and model precision are independent; validate FP32 and FP16 separately.

## Code and test ownership

| Responsibility | Source of truth |
| --- | --- |
| Process-start HDR/WSI policy and transport | `mako-render/src/presentation_policy.hpp` |
| Isolated HDR surface, format exposure, metadata and lifetime | `mako-render/src/gamescope_scaling_surface.cpp` |
| Gamescope discovery, feedback, and diagnostics | `mako-render/src/gamescope_hdr_feedback.cpp` |
| Feedback stabilization | `mako-render/src/runtime_transition.hpp` |
| Format and colour-space classification | `mako-render/src/color_pipeline.cpp` |
| Swapchain resources and private transitions | `mako-render/src/swapchain/resources.cpp` |
| Native-first experimental presentation | `mako-render/src/swapchain/present.cpp`, `mako-render/src/swapchain/present/real_frames.cpp` |
| Backend encodings and conversion shaders | `mako-backend/src/mako.cpp`, `mako-backend/src/shaders/` |
| Embedded shader generation and freshness | `scripts/generate-color-conversion-spirv.py`, portable CTest |
| Deterministic policy coverage | `mako-render/tests/color_pipeline_tests.cpp`, `mako-render/tests/presentation_policy_tests.cpp`, related Renderer tests |

Follow [Collect diagnostics](COLLECT_DIAGNOSTICS.md) to capture a session. For a narrower technical report, replace the collector’s `all` argument with `hdr`, `layers`, or `recovery`; `mako-diagnostics --help` lists presets.

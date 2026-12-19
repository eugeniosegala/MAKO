# Spatial scaling architecture

MAKO Renderer can reconstruct a lower-resolution Vulkan swapchain to the presentation extent, with or without Frame Generation. Scaling defaults to off and works with all three Frame Generation types. [Configuration](CONFIGURATION.md) owns user settings; [runtime transitions](RUNTIME-TRANSITIONS.md) owns live, deferred, and restart boundaries. [Memory management](MEMORY-MANAGEMENT.md) explains allocation, pooling, accounting, and resource cleanup around the admission policy below.

## Scaling methods

| Method | Implementation | Requirements |
| --- | --- | --- |
| `native` — Native Resolution | Model-free linear reconstruction through Vulkan blits | None beyond the normal Renderer requirements |
| `mako` — MAKO Scaler | Repository-owned single-pass spatial reconstruction with sharpening and anti-ringing, with optional [SMAA anti-aliasing](#anti-aliasing) of the source | None beyond the normal Renderer requirements |
| `cross12` — Cross12 | Exact-ratio phase reconstruction with optional fused sharpening | Exact 2×, 3:2, 4:3, 5:4 or 6:5 per axis, SDR 8-bit |
| `cross12-smaa` — Cross12 + SMAA | SMAA 1× at source resolution, then exact-ratio Cross12 reconstruction with optional fused sharpening | Exact 2×, 3:2, 4:3, 5:4 or 6:5 per axis, SDR 8-bit |
| `ls1` — LS1 Quality | Complete proprietary LS1 graph | A lawful, user-supplied `Lossless.dll` and an architecture-matched `libvkd3d-shader.so.1` |
| `ls1-performance` — LS1 Performance | Lower-cost proprietary LS1 graph | A lawful, user-supplied `Lossless.dll` and an architecture-matched `libvkd3d-shader.so.1` |

Cross12 reconstructs exact `p/(p-1)` ratios: 2× (period 2), 3:2 / 1.5× (period 3), 4:3 (period 4), 5:4 / 1.25× (period 5) and 6:5 / 1.2× (period 6). The 3:2 path uses the measured folded 24×8 phase-pair kernel; 2× writes a 4×2 block per lane with compile-time phase-table literals and folded outer rows; 4:3, 5:4 and 6:5 use vertical-first rolling four-column windows with full outer rows. Tables are trained on the CGVQD corpus; anything outside those exact ratios or SDR RGBA8 falls back to MAKO Scaler. Cross12 honours `allow_fp16` for colour arithmetic on the 1.5× path when `shaderFloat16` is enabled on the application device; the 2×, 4:3, 5:4 and 6:5 kernels stay FP32. Phase coordinates, weights, shared source storage and residual math stay FP32, and storage stays RGBA8. `scaling_sharpness` optionally fuses a bounded source-space Laplacian detail term into the reconstruction store: zero keeps the exact unsharpened reconstruction; the default 0.8 maps to an internal strength of 0.5, with a ±0.10 detail cap and a small box-margin halo clamp for UI/text safety.

MAKO never packages, uploads, or modifies `Lossless.dll`. It reads the selected resources from the user's file, validates their containers and bindings, translates supported LS1 or LSFG DirectX bytecode during setup, and keeps the resulting shader modules inside the process. Compatibility is capability-based rather than tied to an allowlist of DLL versions. `mako-cli inspect-dll --dll <path>` performs the GPU-independent checks; Vulkan pipeline construction remains device-specific.

Checks that pass cannot show that changed shaders still behave as MAKO expects. [`lossless-tested-models.json`](../mako-backend/lossless-tested-models.json) therefore records each qualified Lossless Scaling build and the SHA-256 fingerprint of every shader lane MAKO consumes from it: native FP32 and FP16 LSFG, DirectX LSFG, and LS1 Quality and Performance. It holds only digests, never shader bytes. A fingerprint covers every stage of a lane in both modes, or all five LS1 variants, read through the resolved table, so a relocated table keeps its identity. A model whose fingerprint is not recorded still loads; MAKO Decky and the Qt app only warn that it is untested. The full `inspect-dll` report prints each lane's fingerprint and tested state, and `just generate-lossless-tested-models` regenerates the Renderer's list after the record changes.

LS1 and LSFG use the shared resolver in `mako-backend/src/extraction/model_resources.cpp`. It first checks the requested model at the established resource IDs, including known LS1 reflection when present. If those resources do not match, it searches for a unique complete supported table whose IDs have shifted by one common offset. LS1 discovery requires all five variants of both modes and their SM5.0 reflected interfaces; LSFG discovery requires both modes, both precision lanes, matching descriptor interfaces, and the established precision order. The runtime LSFG registry resolves both modes together so their shared stages come from one table. Extra unrelated resources and changed file hashes do not prevent loading. Resolution successes and failures are cached on the immutable process-local archive, outside the frame path; replacing the DLL creates a new archive and resolution cache.

When no supported Vulkan LSFG registry exists at the selected precision, `mako-backend/src/extraction/lsfg_shader_set.cpp` validates the existing DirectX LSFG graph and translates it through the same dynamically loaded `libvkd3d-shader.so.1` owner used by LS1. Its canonical and relocated DirectX tables require exact SM5.0 resource reflection, and relocation requires both modes together. The Vulkan registry remains preferred. Ordinary builds translate DirectX only when FP16 is off; an FP16 request requires a supported native FP16 registry and fails explicitly if it is missing. The separately selected [experimental native build](BUILDING-FROM-SOURCE.md#experimental-forced-lsfg-fp16) uses the same FP16 setting to convert a supported FP32-only graph, including DirectX translation, to explicit half arithmetic. Native FP16 still takes priority and FP16-off never invokes conversion. Conversion is unqualified for image quality and logs that status. MAKO never silently substitutes FP32 for an FP16 request. Translation and conversion are confined to initialization and cached on the immutable DLL archive in process memory; replacing the DLL gets a fresh cache. Neither the DLL nor its resources are rewritten or saved.

Discovery is bounded to 4,096 resources and rejects partial or ambiguous relocated tables. It does not infer arbitrary stage reorderings, new model architectures, or compatibility from similar hashes or binding counts alone. Translation and Vulkan pipeline checks still apply. This supports compatible resource relocation on fresh installations without retaining an older DLL, but cannot guarantee compatibility with every future Lossless Scaling update or its separate `lsfg-vk.dll` backend.

### Lossless Scaling inspection

`mako-cli inspect-dll --dll <path> --lsfg` checks the requested LSFG precision through the runtime shader loader without GPU setup or LS1 translation. Add `--no-fp16` for FP32, including the DirectX fallback. DirectX-only DLLs require an architecture-matched translator.

`mako-cli inspect-dll --dll <path> --ls1 ls1 --sharpness 0.8` (or `--ls1 ls1-performance`) checks the selected LS1 variant. On the established resource layout, unrelated LSFG families or other LS1 variants do not affect the result. Relocated-table discovery requires the full LS1 table described above.

Both probes emit one JSON line with `schema_version: 1`, `compatible`, `tested` and `branch_advice`. Exit `0` means compatible. Exit `1` with a valid incompatible result means model setup failed. An unavailable inspector, unsupported option or malformed output leaves compatibility unknown. Older consumers read only `schema_version` and `compatible`. `tested` is `null` for an incompatible model. The `lsfg-vk` advice applies to failed or untested models unless the Steam manifest already shows that branch or a different DLL would leave the failure in place. This includes a missing LS1 translator or a translation error on previously tested LS1 shaders. A DLL outside a Steam library or with an unreadable manifest can still get the advice.

MAKO Decky runs the checks off its event loop after a 500 ms control debounce. It checks file identities every 30 seconds while the controls are visible and caches one result per model family for up to five minutes. The next identity check invalidates the cache on DLL or inspector replacement, including replacements with unchanged size and modification time. Cache expiry also retries translator changes. Neither probe rewrites profiles or saves licensed resources. [Warnings and fallback choices](../../plugin/docs/CONFIGURATION.md#lossless-scaling-availability)

If LS1 discovery, translation, format support or pipeline creation fails, the swapchain retains the request and tries MAKO Scaler at the configured precision. It records the active method and [fallback reason](#driver-compatibility-and-fallback). The Renderer retries LS1 only when it next constructs the private scaler, keeping translation off the frame path.

The LSFG backend stores a Vulkan pipeline cache in `$XDG_CACHE_HOME`, then `~/.cache`, with `/tmp` as the last fallback. The files are `mako_pipeline_cache.bin` for 64-bit games and `mako_pipeline_cache-32.bin` for 32-bit games. Flatpak apps use their own copies. Writes atomically replace the checksummed cache, and invalid or old-format files trigger recompilation.

## Anti-aliasing

`scaling_anti_aliasing` adds SMAA 1x before MAKO Scaler: edge detection, blending weights and neighbourhood blending run over the game's source-resolution frame, and MAKO Scaler then reconstructs the anti-aliased copy instead of the raw one. It smooths staircase edges in games without their own anti-aliasing, at the source resolution, where it costs least and before reconstruction can widen them. It is off by default.

The stage is a compute port of [SMAA](https://github.com/iryoku/smaa) at commit `71c806a838bdd7d517df19192a20f0c61b3ca29d`, using the HIGH preset and luma edge detection without predication or temporal reprojection. `mako-render/src/shaders/smaa.comp` keeps upstream's MIT notice and literals. Its lookup tables are generated from the pinned upstream textures by `engine/scripts/generate-smaa-lookup-tables.py`, which keeps only the 160×80 subsample-offset-zero band of the area table that SMAA 1x reads. Scaler passes upload the 27 KB of tables from host staging until a submitted pass that carried the upload has signalled its completion fence. Passes recorded after that re-record without it and read the resident tables. A pass submitted before that fence signals still carries the upload, so no frame reads tables an earlier submission may not have written. Marking the tables resident never waits: it follows a fence that has already signalled. Real-frame passes submit on the game's presentation queue during its present; after Frame Generation, generated-frame passes submit on MAKO's own queue, and semaphores order them with the real-frame passes. A replaced scaler starts with the upload again.

- **Method:** only MAKO Scaler applies it, including MAKO Scaler under Ultra Performance. With Native Resolution or LS1 selected, the saved choice stays dormant, so changing it rebuilds nothing; LS1's MAKO Scaler fallback does not apply it either. The log reports `anti_aliasing=smaa`, `unavailable` with a detail, or `off`. Runtime status publishes `anti_aliasing_active` and an `anti_aliasing_inactive_reason` code: `hdr-output`, `setup-failed` or `scaler-unavailable` (MAKO Scaler fell back to Native Resolution). The scaler also defines `method` and `input-format` as defensive codes; the Renderer requests anti-aliasing only for MAKO Scaler and always gives it RGBA8 or RGBA16F SDR input, and `mako-cli` stops with the detail when `--anti-aliasing` cannot run.
- **Colour:** luma edge detection needs gamma-encoded colour, so it runs for 8-bit and high-precision SDR frames. The source copy of an sRGB-format swapchain (`R8G8B8A8_SRGB` or `B8G8R8A8_SRGB`) decodes it to linear light, so edge detection re-encodes those texels before taking luma and the blend pass blends in linear light, as upstream recommends for sRGB input. HDR10 PQ and linear scRGB would need separately tuned thresholds; MAKO Scaler runs without anti-aliasing there and reports why.
- **Precision and memory:** the passes always use FP32 arithmetic. Edges and blending weights are RGBA8 and the anti-aliased copy keeps the source format, at most 16 bytes per source pixel, which fits the per-pixel allowance memory admission already charges for spatial source resources. A failed setup keeps MAKO Scaler on the raw source and records the reason.
- **Frame Generation:** in the pre-Frame Generation placement each real frame is anti-aliased once, so generated frames interpolate the anti-aliased frames. Above the placement threshold every delivered real or generated image is anti-aliased before reconstruction, so the cost grows with the multiplier.
- **Transitions:** toggling it replaces only the private scaler, like sharpness.

On an RX 7600 at 1280×800 → 1920×1200 the stage adds 38–48 µs (median) to MAKO Scaler's 129–192 µs, at either precision and with either transport, once its lookup tables are resident. Measure the target GPU with `mako-cli spatial-profile --anti-aliasing`, which times that steady state.

## Arithmetic precision

The [experimental forced-LSFG build](BUILDING-FROM-SOURCE.md#experimental-forced-lsfg-fp16) converts eligible feature arithmetic to FP16 while retaining precision-sensitive image stages, sampling, and bit-pattern dependencies at FP32; that guide owns the conversion rules and observed procedural failures.

The global `allow_fp16` setting is a restart-bound precision choice for Frame Generation and MAKO Scaler, including Ultra Performance, swapchain recreation, live scaler replacement, and fallback construction. MAKO FG uses half-precision storage and, on supported GPUs, half-precision motion-search comparisons. See [MAKO FG](MAKO-FG.md) for the model’s precision contract. MAKO Scaler has generated FP32 and FP16 colour variants for both RGBA8 and RGBA16F storage. Pixel coordinates and cubic sample locations remain FP32 to preserve subpixel accuracy at large extents; SDR storage stays RGBA8 rather than expanding merely because arithmetic is FP16. Native Resolution uses the driver's blit path without a configurable arithmetic precision.

Scaling requests `shaderFloat16` on the application device only when its feature and extension are supported, reuses an existing Vulkan 1.2 or extension feature structure without duplicating it, and copies known feature-chain prefixes without modifying application input storage. An unknown prefix preserves the original request instead of truncating a Vulkan structure. A physical support bit alone is not proof that FP16 was enabled on the logical device. If FP16 is unavailable on that logical device, MAKO Scaler reports the limitation and uses the existing Native Resolution blit, preserving the source/presentation geometry without substituting FP32 compute. Select FP32 to enable compute scaling on that device.

LS1 Quality and LS1 Performance always translate and run at FP32, independently of `allow_fp16` and the logical device's FP16 support. `inspect-dll --ls1` uses the same fixed-FP32 loader. MAKO Decky explicitly passes `--no-fp16` for compatibility with older inspectors and retains the RPC's precision argument without applying it to LS1. The [LS1 fallback](#driver-compatibility-and-fallback) follows `allow_fp16`. If MAKO Scaler cannot use the requested FP16 precision, the recorded reason describes that limitation. Spatial quality and profiling commands also accept `--allow-fp16` and `--no-fp16` for MAKO Scaler. Combined validation applies the selected precision to LSFG and MAKO Scaler while LS1 remains FP32.

## Activation and ownership

Scaling must be enabled before the process starts because it changes layer membership and swapchain geometry. Frame Generation provisioning is an independent process-start choice: a Scaling-only profile keeps the combined Renderer but omits Frame Generation device interop, backend ownership, and generated-frame resources. Once a scaled process is provisioned, method and sharpness changes replace only private scaler resources. A factor or supersampling change may need a game-owned swapchain recreation when it changes the effective source/presentation pair.

Standalone `mako-launch` and MAKO Decky with Gamescope WSI off use one combined Renderer role, even inside Gamescope. Enabling Scaling leaves the WSI setting unchanged.

When MAKO Decky admits [full Gamescope WSI with Scaling](WSI-ISOLATION.md#full-wsi-admission-and-layer-order), the lower spatial role virtualizes surface capabilities and expands the lower swapchain extent. It performs no presentation-time GPU work. The upper render role owns reconstruction, optional Frame Generation, private resources and runtime status. The launcher must select the order explicitly and the Renderer must [verify both roles](WSI-ISOLATION.md#scaling-ownership-proof).

With Scaling on and Gamescope WSI off, the combined Renderer provisions a minimal X11-to-Wayland surface association at process start. The application sees concrete X11 extents and the shared format intersection. Only internal driver queries use variable Wayland geometry. The application request sets the source size and scaler policy selects the output.

The [isolated bridge](WSI-ISOLATION.md#guarded-gamescope-wsi-paths) uses one protocol object per swapchain, preserves distinct generated and real output timing and adds no WSI layer or limiter. Only an explicit HDR opt-in adds colour-space and metadata requests. Missing session, protocol, library or window proof preserves native handling. A confirmed [Wine offscreen window](WSI-ISOLATION.md#wine-offscreen-windows) keeps native X11 geometry with both Scaling and Frame Generation inactive. If an already associated window moves offscreen, swapchain preparation returns `VK_ERROR_SURFACE_LOST_KHR` so the game can recreate the surface.

## Pipeline placement

With Scaling enabled, the Renderer selects the pipeline order once per swapchain. At or below 2,304,000 presentation pixels (1920×1200), it reconstructs once before Frame Generation.

```text
application source -> reconstruction -> real frame
                                   -> Frame Generation -> generated frame(s)
                                   -> ordered presentation
```

Above that budget, the Renderer runs Frame Generation at the source extent and reconstructs each delivered image before presentation.

```text
application source -> Frame Generation -> source-size real/generated images
                                      -> reconstruction -> presentation
```

The threshold is a pixel budget, not a width/height clamp. It keeps Deck and 1080p-class output to one reconstruction per application frame while avoiding presentation-sized Frame Generation resources at higher resolutions. Multiplier and Frame Generation Type changes do not alter the selected placement. With Frame Generation off, each real frame is reconstructed once. The HDR bridge’s internal display resize applies only with Scaling off and always follows Frame Generation, regardless of pixel count.

The pre-Frame Generation path can write directly into the exported Frame Generation source when the device proves the required usage and format support. Otherwise it uses the private-output copy path. This is an optimization only; failure does not change the source/presentation contract.

### Writing to the presentation image

For scaling alone or reconstruction after Frame Generation, the Renderer can skip the private output and its copy-back when the result is identical. The `spatial scaling presentation transport` log records the selected mode.

| Mode | Method | Eligible working and presentation formats |
| --- | --- | --- |
| `mode=direct-reconstruction` | MAKO Scaler, Cross12, Cross12 + SMAA, or either LS1 mode | RGBA8 into RGBA/BGRA8 UNORM, or RGBA16F into RGBA16F including linear scRGB. Cross12 requires R8G8B8A8_UNORM for that path. Only FP16 MAKO Scaler can also write RGBA16F results straight to packed 10-bit. |
| `mode=direct-blit` | Native Resolution, including internal bridge display resize | One linear blit from RGBA8 into RGBA/BGRA8 UNORM or from RGBA16F into RGBA16F. Only transfer usage is needed. |
| `mode=copy-private-output` | Any method | Includes sRGB, packed 10-bit with blitting or FP32 arithmetic (including LS1), and other cases where direct output would change rounding or lacks driver support. |

Only a swapchain created for an eligible reconstruction method gets storage usage. Switching live from Native Resolution to a reconstruction method uses the copy path until the game recreates its swapchain. The private output stays allocated for live method changes.

With Shaders, vkBasalt supplies intermediate images. The Renderer requests storage usage only when the layer advertises `makoSwapchainStorageUsageSupportedV1`, available in bundled releases since `mako-v0.3.2.10-24`. Older builds keep the copy path.

### Driver compatibility and fallback

The Renderer requests `shaderStorageImageWriteWithoutFormat` when scaling is provisioned. Direct reconstruction requires all of the following.

- The device enables that feature and exposes Vulkan 1.3 or `VK_KHR_format_feature_flags2` with a usable format-query entrypoint.
- The output format supports optimal-tiled storage and advertises `VK_FORMAT_FEATURE_2_STORAGE_WRITE_WITHOUT_FORMAT_BIT`. The core device feature alone does not cover BGRA8 or A2R10G10B10. See Vulkan's [formats without shader storage format](https://docs.vulkan.org/spec/latest/chapters/formats.html#formats-without-shader-storage-format).
- The surface supports storage usage and the image-format query admits the application's create flags, actual output extent, one mip level, one array layer and a single sample.

| Missing capability or failed setup | Result |
| --- | --- |
| Optional direct-output feature, output format, surface storage usage, image limits, or compatible shader layer | Keep the selected scaler and its private-output copy path; the optimization is lost, not reconstruction quality. |
| Direct-output pipeline, view or descriptor setup | Discard the incomplete direct bindings and keep the private-output copy path. |
| Requested MAKO Scaler FP16 cannot be enabled on the application's device | Use Native Resolution linear blitting and report the reason; selecting FP32 restores MAKO compute scaling where supported. |
| LS1 model, translator, formats or pipeline cannot be constructed | Try MAKO Scaler at the requested precision, with the FP16 fallback above. |
| Required surface, queue, format, extent or memory admission cannot be proven | Retain native geometry when rejected before committing a source/output split. |

These fallbacks do not guarantee recovery from device loss, exhausted memory or every driver error. Once the application has been given a smaller source rectangle and the lower swapchain has larger presentation images, failure to construct even the fallback scaler fails swapchain creation; presenting the source unchanged would expose an incomplete frame. Device names are not capability proof: qualify the actual GPU, driver, compositor, architecture and runtime used by a release.

<a id="extent-ownership"></a>

## Extent policy

Each active scaled swapchain has two extents:

- **Source:** the image size presented to the application and sampled by the scaler.
- **Presentation:** the physical lower WSI size and final output resolution.

Dimensions greater than one are rounded down to even values. Scaling remains inactive when the factor is 1.0, the extents cannot differ safely, or a required capability cannot be proven. An enabled 1.0 profile retains the live reconstruction lane but uses Frame Generation-only WSI relief topology until a factor above 1.0 can activate scaling.

### Fixed-extent surfaces

For a surface with a concrete `currentExtent`, MAKO advertises a source extent derived from the presentation extent and configured factor. Swapchain creation activates scaling only when the application requests the exact advertised source under the current surface and policy contract. If the application instead requests the native presentation extent, MAKO preserves that choice and creates a native context.

In the managed split chain, the upper and lower roles exchange capability and create decisions through same-thread, one-shot relays because Gamescope WSI may replace the surface handle between them. A missing, stale, or mismatched lower decision fails closed instead of creating a transient context with the wrong geometry.

The lower split role requires a Wayland surface. A native Wayland application can supply it directly, and an X11 application needs Gamescope WSI to supply it. If the lower role sees XCB or Xlib, scaling stays native with `inactive_reason=gamescope-wsi-surface-unproven`. This proof applies to the split layout. See [scaling ownership proof](WSI-ISOLATION.md#scaling-ownership-proof).

### Variable-extent surfaces

For a surface whose `currentExtent` is variable, the application request is the source. MAKO enlarges it by one aspect-preserving effective factor, subject to Vulkan surface limits and memory admission.

The managed Gamescope split chain and the combined Renderer's isolated Gamescope surface adapter require a positively identified output target from the server-zero feedback resolver and treat it as the normal presentation ceiling. If the source already fills that target, scaling stays native with `inactive_reason=gamescope-presentation-target-no-headroom`. Quality Supersampling may exceed the target, but it cannot bypass Vulkan limits, memory admission, or the requirement to prove the Gamescope target. Ordinary combined surfaces use available Gamescope target feedback without requiring this adapter-specific proof. Direct non-Gamescope operation applies the factor without inventing a compositor target.

For the isolated X11 surface adapter, applications continue to query a concrete live window size through both Vulkan capability APIs. The private Wayland surface remains variable only inside the Renderer, where the existing source/output and unsupported-scaling checks apply. This preserves startup compatibility for XCB/Xlib applications without a game-specific exclusion. See [WSI isolation](WSI-ISOLATION.md) for the contract and diagnostic fields.

The adapter observes window geometry at capability queries and swapchain protocol creation. Extents matching those observations follow the window contract; stale window-bound swapchains return `VK_ERROR_OUT_OF_DATE_KHR` before lower acquisition can signal application synchronization. An intentional rendering override remains valid when it matches neither observation, and explicit presentation scaling retains the lower driver contract. Invalidation persists until replacement, including if the window returns to its earlier size. There is no per-frame geometry polling. [WSI isolation](WSI-ISOLATION.md#guarded-gamescope-wsi-paths) owns both acquire entrypoints, protocol retirement, return codes, and diagnostics.

The memory policy admits a presentation extent from device-local heap size and, when available, the driver's live budget and usage. For a null-old replacement whose predecessor the application already destroyed, complete the existing fence-protected retirement before sampling that budget. Query the driver again without subtracting guessed released bytes; a delayed budget update can still require native fallback. When a live source-resolution change is rejected only by that live estimate, its requested output remains inside the same-placement presentation envelope already proven on the surface, and the native replacement presents successfully with maintenance1 retirement protection, MAKO preserves the proof and requests one further game-owned recreation after three seconds to re-sample the driver. Output growth, placement changes, cold starts, other inactive reasons, and a second rejection cannot use this retry. The policy otherwise preserves already proven envelopes across safe live transitions and fails closed when the enlarged swapchain and private resources do not fit. Runtime status reports the requested and effective factor plus the active constraint or inactive reason; it does not promise an exact free-memory measurement.

A native hop to the exact proven display extent preserves the preceding split for both explicit SDR/HDR scaling and automatic bridge display resizing on the same variable surface. A native-only launch does not create split proof, an unrelated extent clears it, and growing the source still requires live headroom. Memory-only retries use the display-clamped requested output, including when Scaling is disabled and the HDR-capable bridge requests an internal display resize; each source/policy episode retains its single retirement-protected retry.

The static memory envelope keeps a 3840×2160 compatibility floor for unified-memory apertures; the live budget has no such floor. Separate graph estimates charge Frame Generation at presentation resolution through 1920×1200 pixels and source resolution above it. Both retain a conservative full-Flow Quality allowance for live changes, and 5× reserves four generated outputs. FP16 changes arithmetic rather than these SDR allocation formats. Proven-envelope reuse requires the same Frame Generation placement; a post-FG-to-pre-FG downshift needs fresh admission even when its dimensions shrink. Source growth is charged at the conservative 256-byte resource rate independently of cheaper output-only pixels.

Memory admission is a conservative allocation estimate, not a measurement of spare GPU execution time or a promise that a scaling factor will sustain the target FPS. It uses the selected application's Vulkan device and its largest device-local heap, not GPU-name tiers, clock rates, or total system RAM. The [Vulkan memory-budget contract](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceMemoryBudgetPropertiesEXT.html) defines budget and usage as changing estimates; the reserve and static fallback cannot guarantee allocation success, predict driver-specific tiling/alignment, or model every multi-heap/cross-device topology. Actual resource creation and the existing failure handling remain authoritative. MAKO Gym compares the cold graph estimate against observed private Vulkan allocations plus nominal WSI bytes, and exercises live memory pressure separately from performance tests.

## Swapchain and queue requirements

Scaling supports ordinary opaque, unprotected, single-array-layer swapchains. The selected source format must support the sampled, transfer, and storage operations used by the active method; LS1 uses RGBA8 for ordinary SDR and RGBA16F reconstruction for HDR/high-precision pipelines. Linear-scRGB LS1 inputs use the colour conversion boundary described in [HDR handling](HDR-PIPELINE.md#scaling-and-shaders).

The application must create a queue from a surface-supported family with both graphics and compute capabilities, then present on a registered queue from that family. MAKO accepts queues created with zero flags or only `VK_DEVICE_QUEUE_CREATE_INTERNALLY_SYNCHRONIZED_BIT_KHR`. Libplacebo can request that flag when the device exposes the feature. See [libplacebo 7.387.0 device creation](https://github.com/haasn/libplacebo/blob/v7.387.0/src/vulkan/context.c#L1237-L1256).

Unsupported shapes, formats, queues, protected presentation, shared-present modes, or managed multi-swapchain present batches fail closed before consuming application waits. Native real-frame presentation remains a fallback only when it preserves the application's image geometry; an active source/output split still needs a working scaler.

Frame Generation normally reserves WSI images for the largest configured generated batch. The restart-only Game Swapchain Images compatibility option preserves the application's requested minimum instead; generated output can then be skipped under compositor pressure because no reserved image is guaranteed. [WSI isolation](WSI-ISOLATION.md) owns the presentation and image-count policy.

## Configuration

```toml
[[profile]]
name = "Scaled game"
active_in = ["Game.exe"]

scaling_enabled = true
scaling_method = "ls1"
scaling_factor = 1.5
scaling_supersampling = false
scaling_sharpness = 0.8
scaling_anti_aliasing = false
```

Set `frame_generation_provisioned = false` before launch for scaling alone. Use `frame_generation_enabled = false` to pause generation live while retaining its resources. See the [scaling fields](CONFIGURATION-REFERENCE.md#scaling) for defaults and ranges and [environment-only configuration](CONFIGURATION-REFERENCE.md#environment-only-configuration) for the corresponding `MAKO_SCALING_*` variables.

`MAKO_VKD3D_SHADER_PATH=/absolute/path/to/libvkd3d-shader.so.1` overrides the shared LS1/LSFG DirectX translator discovery for a nonstandard installation. It affects setup only.

Check [runtime transitions](RUNTIME-TRANSITIONS.md#transition-matrix) before changing factor, supersampling, method, sharpness or anti-aliasing during play.

## Validation

Portable CTest covers configuration, fixed and variable extent policy, Gamescope target handling, memory admission, swapchain shape and queue requirements, pipeline placement, direct presentation format and usage policy, private transitions, and embedded shader and SMAA lookup-table freshness. These tests do not prove Vulkan image quality, layer order, presentation, or hardware memory behavior.

On a GPU, `mako-cli spatial-profile --presentation-format <rgba8|bgra8|a2b10g10r10|a2r10g10b10|rgba16f|scrgb>` selects the application image format and encoding. `--direct-output` times the direct presentation graph, and `--compare-direct-output` fails unless direct and copy-back output are byte-identical, for MAKO Scaler, Cross12, Cross12 + SMAA, both LS1 modes and the Native Resolution blit. `--anti-aliasing` adds MAKO Scaler's SMAA stage to `spatial-profile`, `spatial-quality-regression` and `combined-quality-regression`, and fails if it cannot run. `--warmup-ms <0-60000>` repeats the `--warmup` batch until that much time has passed, so automatic GPU clock management settles before timing however cheap one graph is; a fixed iteration count leaves small graphs timed at whatever clock the GPU happens to be at. The application image carries colour-attachment usage like a swapchain image, so the comparison also covers driver-compressed targets. Compare both transports at identical extents, precision, and format.

Real-Vulkan changes need proportionate MAKO Gym evidence for both FP32 and FP16 where Frame Generation is involved. Select the applicable suites from [Testing MAKO](../../TESTING.md), including quality, spatial performance, synchronization, Gamescope, recovery, native Vulkan, DXVK, VKD3D-Proton, direct desktop, and supported Flatpak/runtime paths. Record unavailable hardware and matrix rows as not tested.

Require an active source/presentation split and one upper reconstruction owner; a selected method alone does not prove scaling ran. The [WSI presentation-evidence checklist](WSI-ISOLATION.md#presentation-evidence) owns loader order, lower-surface provenance, and isolated-bridge proof. Compare paths at identical source/output sizes, scaler, Frame Generation settings, scene, and refresh rate; native fallback is not a scaling performance improvement. Follow [Collect diagnostics](COLLECT_DIAGNOSTICS.md) and select `scaling`, `layers`, or `recovery` for a focused report.

## Code and test ownership

| Responsibility | Source of truth |
| --- | --- |
| Extent, placement, format, queue, and memory policy | `mako-render/src/spatial_scaling_policy.hpp` |
| Surface interception and split-role relays | `mako-render/src/entrypoint.cpp` |
| Swapchain activation and resources | `mako-render/src/instance.cpp`, `mako-render/src/swapchain/create.cpp`, `mako-render/src/swapchain/resources.cpp` and `mako-render/src/spatial_scaler.cpp` |
| MAKO Scaler anti-aliasing | `mako-render/src/spatial_anti_aliasing.cpp`, `mako-render/src/shaders/smaa.comp` |
| Scaling-only and combined presentation | `mako-render/src/swapchain/present.cpp`, `mako-render/src/swapchain/present/real_frames.cpp` |
| MAKO and SMAA shader sources and generated payloads | `mako-render/src/shaders/`, `scripts/generate-spatial-scaling-spirv.py` |
| SMAA lookup tables | `mako-render/src/shaders/smaa_lookup_tables.hpp`, `scripts/generate-smaa-lookup-tables.py` |
| Shared LS1/LSFG resource resolution, validation, and DirectX translation | `mako-backend/src/extraction/`, `mako-cli inspect-dll` |
| Portable policy and transition coverage | `mako-render/tests/spatial_scaling_policy_tests.cpp`, `mako-render/tests/profile_update_tests.cpp` |
| GPU quality and runtime evidence | `mako-cli/src/tools/quality.cpp`, private MAKO Gym suites |

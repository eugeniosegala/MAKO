# Renderer memory management

MAKO Renderer allocates private Vulkan resources when a swapchain or processing context is constructed, reuses them during presentation, and releases them after the owning GPU work completes. Live resource changes can temporarily keep both the active and replacement contexts allocated. Frame Generation `0x` retains startup-provisioned resources for live reactivation, while disabling Frame Generation provisioning before launch omits Frame Generation interop and backend ownership. For LSFG, the layer retains its private Vulkan device until process exit. MAKO FG owns its device in the separate `mako-fg-host` process.

This guide owns the allocation, ownership, and accounting overview. [Spatial scaling](SCALING.md#extent-policy) owns memory-admission policy, [runtime transitions](RUNTIME-TRANSITIONS.md) owns replacement decisions, [lifecycle](LIFECYCLE.md#destruction-and-retirement) owns swapchain retirement, and [HDR](HDR-PIPELINE.md) owns transport and working-image formats. Those policies remain authoritative for their thresholds and compatibility rules.

## Resource owners

| Resource | Owner and lifetime |
| --- | --- |
| Application device and lower WSI swapchain images | The application and Vulkan WSI own their creation/destruction contract. MAKO may defer lower-swapchain destruction under the retirement policy; these image allocations are outside its private memory counters. |
| Exported real-frame and generated-output images, shared synchronization, private scaler, and presentation resources | One `Swapchain` in `mako-render/src/swapchain/`; a private replacement may retire a subset before the game recreates its swapchain. |
| Imported exchange images, model intermediates, constant buffers, and backend command resources | A backend `ContextImpl`: LSFG's in `mako-backend/src/mako.cpp`, or the MAKO FG client's in `mako-backend/src/mako_fg.cpp`, whose model resources live in the separate `mako-fg-host` program. `backend::Instance` closes it after its work completes or retains it for later retirement. |
| Internal model-image blocks | One `vk::ImageMemoryPool` per backend context, shared by the LSFG shader chains that explicitly request pooled images. Bound images also retain their block owner. |
| LSFG Vulkan device and shader registry | The lazily constructed process-wide LSFG backend instance. The layer enables the device-retention exception described below. |
| MAKO Overlay staging buffers, blend images, and copy objects | One `PerformanceOverlay` per enabled `Swapchain`; see [MAKO Overlay resources](#mako-overlay-resources). |
| Host containers and setup data | Their C++ owners. These allocations are not counted by Vulkan device-memory accounting. Licensed model inputs and translated resources stay in process memory, as [Spatial scaling](SCALING.md#scaling-methods) describes. |

The application-facing device and private backend device can differ. Export/import connects their exchange images; it does not create two independent copies of the same image payload. A source, format, or synchronization change must preserve that cross-device contract.

### Test frame recording

When recording is armed, each Frame Generation swapchain creates its own [`FrameRecorder`](../mako-render/src/frame_recorder.cpp) on first use. It allocates and persistently maps host-coherent copy buffers directly. Neither those Vulkan allocations nor the writer’s in-memory history appear in `DeviceMemoryAccounting`.

For [rolling capture](MAKO-FG.md#record-test-frames), a 32-bit game charges the actual Vulkan buffer allocations, including padding, against the ring budget before sizing history. A 64-bit game budgets the copy buffers separately. The ring needs room for at least three history frames. If the writer runs out of memory, it releases held and spare frames and drains submitted copies. A timed-out copy still needs fence confirmation before slot reuse or retirement.

### MAKO Overlay resources

The overlay uploads its panel through up to two host-visible staging buffers. Each grows to fit the largest panel upload it has held: 4 bytes per pixel for 8-bit and packed 10-bit output, or 8 for RGBA16F. Disabling the overlay releases each staging buffer after its last copy.

A translucent panel is blended on the GPU, with its opacity passed as a push constant. The first translucent frame creates two device-local blend images, one for the backdrop and one for the panel, with their own one-set descriptor pool and storage-image bindings. All present slots share them; one queue's submission order and a leading barrier serialize their use. Their capacity rounds up to multiples of 64 pixels so small layout changes reuse them. When a new layout outgrows them, the replacement takes the rounded size of the new layout, and the old set retires after its last blend completes. Returning to 100% opacity or disabling the overlay releases idle blend images. The worker-built blend pipeline and the per-image command buffers, semaphores and fences live until the swapchain context ends.

## Allocation paths

`mako-common` owns the Vulkan wrappers. `Vulkan::findMemoryTypeIndex()` selects the first compatible memory type with the requested properties: device-local for images, or host-visible and host-coherent for buffers. Selection uses the resource's Vulkan `memoryTypeBits`; it does not classify GPUs by name or treat system RAM as an interchangeable allocation target.

| Path | Allocation behavior |
| --- | --- |
| Internal image with an explicit pool | Bind a unique aligned range from a context-local block. The image retains shared ownership of that block. |
| Internal image without a pool | Allocate a separate `VkDeviceMemory` handle using the image's reported requirements and bind at offset zero. Spatial-scaler images use this path. |
| Exported or imported image | Use a separate allocation with the external-memory and dedicated-image allocation structures. External images cannot use the internal pool. |
| Buffer | Allocate a separate host-visible, host-coherent memory handle, then map/copy/unmap for upload or readback. Buffers do not use the image pool. |

Allocation or binding failure propagates to the owning construction path. A successful allocation call returning a null memory handle is also rejected. The allocator does not evict another context, alias live images, or move a failed device-local request into a different storage policy.

Transfer-only images, including Native Resolution scratch images, omit image views because Vulkan does not permit them for transfer-only usage. Sampled, storage and attachment images retain their views; import/export ownership is unchanged.

### Internal image pooling

`ImageMemoryPool` reduces separate Vulkan allocation calls for the many LSFG model intermediates. Each block has one memory type and a linear cursor. Binding searches existing blocks of the selected type, aligns the cursor to the image requirement, and reserves a non-overlapping range. The cursor rejects invalid alignment, arithmetic overflow, and requests that do not fit without changing its position.

The default minimum block size is 4 MiB. With that default, a request up to 8 MiB gets a new block sized to the larger of 4 MiB or four times its requirement. Requests above 8 MiB through 32 MiB get a 32 MiB block; a single image larger than 32 MiB gets a block sized to its own requirement. The final block size is aligned to the image requirement. These are block-sizing rules, not a total context or device-memory cap.

There is no free-list, compaction, or individual range reuse. Destroying an image does not rewind the cursor. A failed Vulkan bind after range reservation also leaves that range consumed until the block is released. The pool retains its blocks, and each successfully bound image retains its block independently; a block is freed only when the pool and all image references to it are gone. This favors context-wide construction and retirement rather than repeated individual image allocation/deallocation.

Pooling is opt-in, not a global allocator for all Renderer images. The LSFG shader chains use the context pool, while exchange images, host-visible buffers, spatial-scaler images, and other images constructed without a pool keep their separate allocations. Pooling reduces allocation count; it does not reduce image dimensions or alias model intermediates. Unused block capacity and alignment padding remain allocated and appear in memory accounting.

### Recorded spatial-pass commands

Each application-image spatial pass reuses its recorded commands when the application image, the optional Frame Generation source, and whether the recording carries the SMAA lookup-table upload are all unchanged, so each pass re-records once after the [tables become resident](SCALING.md#anti-aliasing). Its existing completion fence still guards every reuse, and recordings use sequential-resubmission flags. A changed image pair, scaler replacement, or direct-output descriptor reconfiguration invalidates the recording. Failed recording leaves no valid cache key. This applies to scaling-only real frames, post-Frame Generation real frames, pre-Frame Generation source preparation, and acquired-image retirement; generated-output presentation keeps its existing recording path. The cache retains one command buffer per existing pass and does not change pixels, image allocations, shaders, or GPU synchronization.

### Model scratch lifetimes

The scratch, dispatch and cached model-command details in the following subsections describe LSFG 3.1. MAKO FG owns its model resources and scheduling in its separate runtime. LSFG 4 (`shaderchains/lsfg4.*`) allocates its own images from the same context pool, zeroes them once at context creation, and sizes its own descriptor pool from the passes it records. Its forward and backward motion chains, feature levels and second sink use separate scratch so they can run as independent dispatch batches. It never borrows LSFG 3.1 chain images, and the context's LSFG 3.1-sized descriptor pool then serves only colour conversion.

The shared 4×4 black image supplies zero prior motion to the first refinement stages. Context initialization explicitly clears it once and makes the transfer writes visible to compute sampling before the context can run. A layout transition from `UNDEFINED` does not initialize pixels; allocating new device memory must never substitute for the clear. Other model intermediates are written by their owning passes before use.

The model graph reuses existing same-format, same-extent images only after their earlier contents have reached their last reader. Beta1 borrows the first two Alpha0 outputs at the finest pyramid level after Alpha1 consumes them; after Beta1's first dispatch consumes Beta0, the next dispatch reuses Beta0's outputs as its second scratch bank. Both banks remain owned and initialized by Alpha0/Beta0. Gamma1 then borrows Alpha0's output images after the prepass. Delta1 already borrows Gamma1's second scratch set; after its first dispatch consumes Gamma0's outputs, it also reuses those outputs and the unused tail of Gamma1's first scratch set. Gamma1's first `m` images remain intact until Delta1's second half consumes them. `helpers/delta_scratch.hpp` owns that split for both model sizes and rejects incomplete or overlapping input sets.

Generated outputs in one context execute sequentially on the same compute queue and share one set of Gamma0, Gamma1 and Delta1 intermediate images at each pyramid level. The first output allocates those images; later outputs retain shared ownership, so pass-vector relocation and partial construction cannot invalidate their image references. Only the first output contributes these shared images to initialization. Output destinations, descriptor sets and timestamp buffers remain distinct for every generated output. A lower requested output count does not allocate new scratch, and a replacement context owns an independent set.

These are sequential uses of the same `VkImage`, not overlapping bindings of different images to the same memory range. For a single generated output, an explicit memory dependency orders generation after preprocessing in the same submission. Multiple outputs retain the prepass semaphore and their independent completion signals; compute dependencies order scratch reads/writes within and across passes. The context completion fence keeps the next prepass and resource retirement behind all generated work. Those dependencies must remain intact if recording, submission or concurrency changes; concurrent generated passes would require independent scratch. Temporal quality and synchronization validation must cover changing output counts, history-only steps and repeated source/history phases.

### Independent compute dispatches

The prepass records the seven Alpha pyramid levels by stage: each of Alpha0's three stages and Alpha1's history update has one combined image dependency followed by seven independent dispatches. This retains all 28 dispatches and their original shader inputs, outputs and extents, while reducing those stages from 28 compute barriers to four. Delta0's two independent preparation dispatches also share one dependency.

Delta1 can run its two four-stage branches together by borrowing the next coarser Alpha0 level's dead half-resolution temporary banks for the second branch. Those RGBA8 banks already exist in the context; no images or memory blocks are added. The constructor requires the exact count and extent, disjoint banks and no overlap with live refinement inputs or outputs. Odd pyramid rounding or an incompatible bank retains the original serial branch and scratch layout. The first branch still preserves Gamma1's live prefix. Each paired stage retains a combined image dependency before its two dispatches.

`helpers/independent_dispatch.hpp` rejects a grouped recording when any dispatch writes an image accessed by another dispatch. Shared read-only images are allowed; image-layout and queue-ownership transitions are not grouped. The checks and barrier collection occur only when creating the six cached command phases, with no additional steady-frame allocation. These are independent dispatches within one generated output; generated outputs still execute sequentially, and the preprocessing dependency, output timeline and completion fence protect scratch reuse and the next frame. Validation must include changing output counts, history-only work, odd dimensions, both model sizes and HDR paths.

### Recorded model commands

Each context lazily records its prepass and generated-output commands for each combined source/history phase. `helpers/temporal_phases.hpp` owns Alpha1's history counts and derives the six-phase recording period from those counts and the two source-image slots. All missing generated recordings are completed before the prepass is submitted, so a cold-cache allocation or recording failure cannot leave partial GPU work behind. The previous completed fence stays intact during recording; immediately before the first submission it is reset and the context is marked as submitted, preserving retirement protection if a later submission fails. Reuse preserves shaders, descriptors, dispatches, barriers, timeline values and completion-fence placement. Timestamp changes still update each output's uniform buffer only after previous work completes; they do not change recorded descriptor bindings. Context replacement creates a new recording set, and retirement retains old commands with their images until work completes. Retaining recordings trades a small driver command-memory allocation for lower CPU recording cost; image reuse and command-memory costs must be measured together.

When exactly one output is requested, preprocessing, a cached dependency command and generation share one `VkSubmitInfo`. The dependency uses an all-commands memory barrier covering preprocessing compute writes and blits. The context records this small dependency once, independently of its six phase recordings, and uses a fixed local command-handle array at submission. Multiple outputs retain separate submissions waiting on the prepass semaphore, allowing the driver to preserve their existing overlap and per-output completion signals; chaining each output behind the previous completion would serialize more work. History-only work retains its fenced prepass without a generated-output signal. The LSFG single-output optimization applies to both Quality and Performance models and precisions, independently of Gamescope and presentation mode.

CLI frame profiling enables a query pool only on a fresh unscheduled backend context. Its queries are recorded into the same cached preprocessing, output and source-release commands; the existing timeline values, submissions, image ownership and completion fence remain intact. The query owner outlives those command recordings. The CLI establishes GPU completion through its normal output wait before retrieving results; profile reads add no fence wait or blocking query-result flag and reject unavailable results. Ordinary contexts allocate no pool and perform no profiling clock reads. [Frame Generation profiling](FRAME-PROFILING.md) defines the diagnostic measurement boundary.

## Ownership and cleanup

The wrappers use C++ ownership to release Vulkan handles. `vk::Image` declares memory before image and image-view members so normal destruction releases the view, then the image, then its allocation or pooled-block reference. `vk::Buffer` similarly releases the buffer before its memory. `ls::owned_ptr` supplies the move-only handle owner and custom deleter; it is not a GPU-completion mechanism. The owning Vulkan device must outlive every wrapper that calls its destruction functions.

`vk::Shader` releases its input shader module after compute-pipeline creation succeeds. The compiled pipeline, layouts and model registry remain available for context reuse and live mode changes. Vulkan explicitly permits [destroying shader modules while their pipelines remain in use](https://docs.vulkan.org/refpages/latest/refpages/source/vkDestroyShaderModule.html); failure during construction still unwinds through the same handle owners.

For LSFG's native FP16 Quality model on AMD RADV, five four-output convolutions can use two write-disjoint pipelines. `extraction/spirv_output_split.*` accepts only a straight-line, read-only-input graph with exactly one write to each required output; unfamiliar instructions, descriptor layouts, mutable memory, storage-image reads and subgroup-dependent inputs retain the original shader. Each variant removes only the other output pair's writes and unused handle loads, allowing the driver to eliminate dead arithmetic and reduce register pressure without changing model weights, precision or Flow Scale. Preparation stays in memory at registry creation; no licensed payload is persisted. The extra compiled pipelines share the original layouts and use the existing disjoint scratch banks, compute dependencies and cached command phases, with no new images, queue submissions or steady-frame allocation. Other drivers, FP32, Performance and translated models use the original path. Changes require paired capacity/GPU-time evidence plus byte comparisons, temporal quality and synchronization validation; compiler and hardware gains are not universal.

`Swapchain::FrameGenerationResources` keeps source images, destination images, and the shared semaphore together with the backend-context owner. Its declaration order closes the context before releasing the exported resources it imports. Live handoff first establishes that the old backend and application-device work are idle, then moves the whole resource group. Preserve this order when adding members or changing replacement code.

The backend context call consumes exported file descriptors on entry. A successful Vulkan import transfers descriptor ownership to Vulkan, even if a later bind or view creation fails. See [external descriptor ownership](RUNTIME-TRANSITIONS.md#external-descriptor-ownership-during-resource-construction) for export order, failure cleanup, and test coverage.

Shared image contents also cross Vulkan instance ownership. `mako-common/vulkan/external_image.hpp` owns the `GENERAL` layout boundary and `VK_QUEUE_FAMILY_EXTERNAL` release/acquire barriers. Renderer and CLI source uploads release their writes before signalling the shared timeline; the backend acquires both source slots and releases them after the generated batch or history-only work. Each generated output is released before its timeline signal and acquired by the consumer before readback, blitting or post-generation scaling. Full source uploads and output generation discard prior contents with `UNDEFINED` on reuse, after the existing completion guards establish that previous reads are finished. Semaphores order these operations but do not replace ownership transfers. Cached backend commands retain these handoffs without adding queue submissions, and the profiled batch span includes the final source release. Context creation initializes layouts, so source uploads follow context creation. This applies independently of Gamescope, the bridge, VRR and presentation mode; scaling without Frame Generation retains local image ownership.

## Admission and peak memory

Scaling admission samples the selected application's device-local heap and, when available, live budget/usage before accepting a resource envelope. It reserves non-MAKO headroom and can reduce the effective scale or leave scaling inactive. [Extent policy](SCALING.md#extent-policy) defines the static fallback, graph estimates, pre/post-Frame Generation placement, generated-output allowance, and conditions for reusing a proven envelope.

Admission is an estimate, not an allocation reservation, performance guarantee, or continuously enforced memory cap. Driver requirements, pool padding, other processes, and the separate backend device can affect allocation success. Budget queries occur at admission boundaries. [Extent policy](SCALING.md#variable-extent-surfaces) owns the one delayed, retirement-protected retry for a transient budget rejection within a previously proven envelope; it cannot bypass admission, grow the output, or loop. Gameplay FPS alone cannot authorize recreation.

Steady-state usage and replacement peaks answer different questions. A live Flow Scale, model, capacity, or scaler change constructs a complete candidate while the current resources remain usable. Until drain and handoff finish, both sets contribute to the live counters. Deferred backend contexts and lower WSI swapchains can extend that overlap. Do not interpret the cold graph estimate as an exact prediction of this transient peak.

Frame Generation `0x` stops generation work while retaining resources when provisioning succeeded, so selecting it is not a request to reclaim memory. A Scaling-only process that never created a Frame Generation backend does not have that retained FG allocation. FP16 arithmetic also does not imply that SDR image allocation sizes are halved; image formats, geometry, graph selection, and output capacity determine the allocation demand.

## Replacement, retirement, and process exit

Private replacement follows the existing prepare/drain/commit coordinator. Preparation failure discards the candidate, keeps the active resources, and schedules a retry. A superseded candidate is discarded. Completion checks concern MAKO-owned work; private transitions do not introduce a device-wide `vkDeviceWaitIdle`. See the [private replacement contract](RUNTIME-TRANSITIONS.md#private-replacement-contract) for the complete policy.

[`Instance::closeContext()`](../mako-backend/src/mako.cpp) detaches the loss handler before the caller can destroy its timeline. It releases a lost context immediately. Otherwise it requests an idle wait with a 250 ms GPU budget. If completion is uncertain, it retains the context for later opens and closes to check with a zero GPU wait budget. Collection removes completed or lost entries. If two or more remain, a new context cannot open.

LSFG waits on its own completion fence. For MAKO FG, even a zero GPU wait requires a socket reply from a live host. Normal destruction also waits for the host to close its end of the context socket. The GPU budget therefore does not bound total call time. See [host loss and recovery](MAKO-FG.md#host-loss-and-recovery).

The application-device render fence is resolved before any generated-image preacquisition or acquire-semaphore reuse. If its bounded wait expires, the current plan holds no generated images and can present the real frame natively. Recovery polls the outstanding work without blocking before warming history and resuming generation; it never recycles an unresolved fence or command buffer.

Lower WSI swapchain retirement is separate. Maintenance fences, same-surface replacement progress, compositor grace, custom allocator callbacks, and terminal surface/device destruction determine when those handles can be released. The [lifecycle destruction policy](LIFECYCLE.md#destruction-and-retirement) owns those conditions; backend completion alone does not prove presentation retirement.

Renderer instance state owns the optional `GamescopeScalingSurface` connection when Scaling or HDR opt-in needs an isolated Gamescope X11-to-Wayland association. Each Vulkan surface owns one Wayland surface, while each Vulkan swapchain owns a separate protocol association object. Application swapchain destruction releases its association; lower Vulkan resources retain their independent deferred-retirement proof. Lower destruction and same-surface retirement complete before the Wayland surface itself is released. An association is bound on first present so preparing a replacement cannot retire the current window image early. The connection and client libraries outlive all of these objects and are released after the final Vulkan instance. This CPU-side bookkeeping is outside the private GPU allocation counters. One event-driven feedback reader belongs to the connection and is joined before callback state, queues, the display, or client libraries are released; associations add only an optional fixed-capacity diagnostic timing accumulator, not a per-swapchain worker. [WSI isolation](WSI-ISOLATION.md#guarded-gamescope-wsi-paths) owns the reader and shutdown contract. Retirement requests application-owned recreation; failed presents enqueue their wait/fence obligations without submitting an image to the retired association.

The layer calls `backend::makeLeaking()` after provisioning Frame Generation to preserve the private backend Vulkan owner during teardown and avoid loader-destruction hazards in mixed layer stacks. The backend instance destructor moves that Vulkan owner into deliberately retained storage. The operating system reclaims it when the process exits. This exception is distinct from ordinary context retirement and does not make all per-context images permanent. MAKO FG needs no such exception: its Vulkan device and model live in the separate `mako-fg-host` program. Ordinary model/context resources still use their completion and retirement owners. Standalone backend consumers do not enable it merely by constructing an instance.

## Reading memory evidence

`DeviceMemoryAccounting` tracks `VkDeviceMemory` allocations made through MAKO's wrappers and image pools. MAKO FG backend memory accounting is unavailable; these counters do not include its runtime allocations. Each `vk::Vulkan` owner has its accounting state; application-device and backend-device records must be read with their device/context scope in mind.

| Counter category | Meaning |
| --- | --- |
| `internal` | Non-external allocations, including full pool blocks and host-visible buffers. This is not exclusively VRAM. |
| `exported` | MAKO allocations exported for sharing with another Vulkan device. |
| `imported` | Imported memory handles and their mapped sizes. These are tracked separately because their backing storage has already been allocated by the exporter. |
| `peak*` | Historical high-water marks for live bytes and allocation count in each category. Freeing resources reduces current totals, not these peaks. |

Count each shared payload once when estimating MAKO-owned memory: combine the relevant internal and exported allocations, and report imported mappings separately. Adding imported bytes to the corresponding export double-counts that payload. A pool block counts as one allocation regardless of how many images use it.

These counters do not measure total process RSS, all driver allocations, physical residency, WSI image storage, or exact free GPU memory. Per-field atomic snapshots are observations, not an atomic transaction across every counter; byte and allocation peaks can occur at different times. Context creation deltas are most useful at controlled construction boundaries.

With `MAKO_PRESENT_DIAGNOSTICS=1`, `mako-render/src/runtime_health.*` samples the same shared atomic accounting for the application-facing and private backend devices alongside proc/sysfs health fields every five seconds. `backend::Instance::deviceMemoryAccounting()` exposes only retained read-only accounting, not the backend or Vulkan device. Workers make no Vulkan calls and do not enumerate or lock live contexts. They are registered once per accounting owner after successful swapchain construction, survive swapchain replacement, and are joined before Root's remaining members are destroyed. A retained counter cannot collide with a new device's counter after handle reuse. Registration is capped at four application accounting owners per layer Root; reaching that cap emits one unavailable record. No worker is created with diagnostics disabled. Driver file reads occur off presentation; an outstanding read can delay worker teardown. Every file read is limited to 16 KiB and rejects special files; directory scans and FD enumeration are bounded. Missing measurements are unknown rather than zero, and failed collection/output cannot change frame or recovery policy. With MAKO FG the backend has no accounting owner, so its `mako_backend_*` health fields remain unknown. Whole-device VRAM/GTT and process RSS remain separate from MAKO-owned allocations; do not add imported mappings, repeated layer records, or shared-memory heap totals together.

The diagnostic worker's own collection wall/CPU and previous output wall costs remain visible in each health record. Slow collection/output backs off its polling to 30 seconds without changing game scheduling. CPU-policy and GPU-memory clocks, process storage I/O, and CPU/memory/I/O pressure are observations alongside accounting, not allocation owners. One-second private-present phase windows maintain a small fixed set of statistics on the frame path; they add no GPU queries and complement the existing application-boundary timers. Validate the complete enabled log path with MAKO Gym's paired diagnostics-overhead mode, since background sampling alone does not prove logging is inexpensive.

Existing records include:

- `MAKO Renderer: backend-memory operation=context-open`: an LSFG context's allocation deltas, model/precision, output count, and backend live/peak internal totals.
- `MAKO Renderer: mako-fg operation=context-open`: a MAKO FG context's extent, output count, encoding, precision, model and analysis size, with `memory_accounting=unavailable` in place of allocation totals.
- `MAKO Renderer: renderer-memory operation=swapchain-context-create`: application-side allocation deltas, context and layer role, extents, and live/peak totals.
- `MAKO Renderer: renderer-memory operation=private-context-prepared` and `operation=private-context-applied`: application-side totals at Frame Generation replacement boundaries.

Use [standalone diagnostics](COLLECT_DIAGNOSTICS.md) or the [MAKO Decky collection guide](../../plugin/docs/COLLECT_DIAGNOSTICS.md) to retain these records with transition and retirement evidence. Compare repeated equivalent states after warmup and completed retirement. A temporary overlap, pool slack, retained Off state, or unchanged high-water mark alone is not evidence of a leak. Repeated growth in settled live allocations, descriptor counts, or process memory needs investigation against the owning lifetime.

## Validation and change ownership

[Testing MAKO](../../TESTING.md) owns the required portable gates and hardware-suite selection. Full Renderer CTest includes the following focused coverage:

| Test | Evidence |
| --- | --- |
| `frame-recorder` | Rolling capture limits, 32-bit buffer padding and draining outstanding copies on allocation failure. |
| `image-memory-pool` | Linear-cursor alignment, capacity rejection, and invalid-alignment behavior; it does not exercise real Vulkan block allocation/binding. |
| `device-memory-accounting` | Separate ownership categories, balanced allocation/free totals, and retained high-water marks. |
| `external-fd-ownership` | Partial export/import failures, descriptor-number reuse, and recorded external-image upload/readback handoffs with internal-image isolation. |
| `profile-update`, `runtime-transition`, `spatial-scaling-policy`, `swapchain-retirement` | Deterministic policy and lifetime decisions, including admission and replacement boundaries. |
| `backend-hot-path`, `command-buffer-submit-storage`, `generated-frame-plan` | Bounded storage and reuse contracts for frame scheduling/submission. These do not prove that every driver or present path is allocation-free. |

For allocator or resource-lifetime code changes, run the full Renderer tests and appropriate sanitizer coverage, then select MAKO Gym evidence in proportion to the boundary: `runtime-overhead` for private allocation and CPU/RSS observations, `sustained-health` for repeated-resource plateaus, `sync-validation` for completion/ownership changes, and the applicable feature, recovery, or compositor suites. Hardware qualification also includes the selected `constraints` cases under [Testing MAKO](../../TESTING.md). Exercise both FP32 and FP16 for affected AMD Frame Generation paths, and record untested architectures, drivers, runtimes, and rows explicitly. Documentation-only changes do not establish new hardware evidence.

| Responsibility | Source of truth |
| --- | --- |
| Image pool and cursor | [`image_memory_pool.hpp`](../mako-common/include/mako-common/vulkan/image_memory_pool.hpp), [`image_memory_pool.cpp`](../mako-common/src/vulkan/image_memory_pool.cpp) |
| Allocation, memory-type selection, and handle ownership | [`image.cpp`](../mako-common/src/vulkan/image.cpp), [`buffer.cpp`](../mako-common/src/vulkan/buffer.cpp), [`vulkan.cpp`](../mako-common/src/vulkan/vulkan.cpp), [`pointers.hpp`](../mako-common/include/mako-common/helpers/pointers.hpp) |
| Allocation counters | [`device_memory_accounting.hpp`](../mako-common/include/mako-common/vulkan/device_memory_accounting.hpp), [`device_memory_accounting.cpp`](../mako-common/src/vulkan/device_memory_accounting.cpp) |
| Swapchain resource groups and replacement | [`swapchain.hpp`](../mako-render/src/swapchain/swapchain.hpp), [`resources.cpp`](../mako-render/src/swapchain/resources.cpp), [`create.cpp`](../mako-render/src/swapchain/create.cpp) |
| Backend construction, pools, and deferred context close | [`mako.cpp`](../mako-backend/src/mako.cpp), [`utils.hpp`](../mako-backend/src/helpers/utils.hpp), [`shaderchains/`](../mako-backend/src/shaderchains/) |
| Scaling admission and resource formats | [`spatial_scaling_policy.hpp`](../mako-render/src/spatial_scaling_policy.hpp), [`spatial_scaler.cpp`](../mako-render/src/spatial_scaler.cpp) |

Extend these owners when changing memory behavior. Keep the allocator, accounting, failure cleanup, focused tests, and owning boundary guide aligned; do not add a second allocator or treat a policy estimate as completion or allocation proof.

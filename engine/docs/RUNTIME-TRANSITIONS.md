# Runtime configuration transitions

This guide defines how a saved profile becomes running Renderer state. The [configuration reference](CONFIGURATION-REFERENCE.md) defines fields, [Adaptive validation](ADAPTIVE-VALIDATION.md) owns scheduling, [Spatial scaling architecture](SCALING.md) owns extent policy, [HDR pipeline architecture](HDR-PIPELINE.md) owns colour transitions, and [WSI isolation](WSI-ISOLATION.md) owns process-start discovery. [Memory management](MEMORY-MANAGEMENT.md) explains allocation ownership, replacement peaks, and accounting.

## Lifetime boundaries

A setting belongs to the earliest boundary that can safely establish all state it affects.

| Boundary | State | Completion |
| --- | --- | --- |
| Process start | Frame Generation provisioning, Scaling enablement, Game Swapchain Images and Mailbox Presentation compatibility, layer membership and order, Gamescope WSI isolation, HDR exposure, Zink and its Gamescope composition choice, audio compatibility, and the shared FP16 precision choice | Start a new game process |
| Process-wide backend | Frame Generation model, DLL, GPU, and Ultra Performance policy | Construct a new backend, normally by restarting the process |
| Game-owned swapchain | Spatial extents, generated-output headroom and pacing shape | Natural recreation, or one eligible maintenance1-backed extent or capacity request |
| Private spatial context | Scaling method, sharpness, MAKO Scaler anti-aliasing and HDR10 input precision | Prepare, drain MAKO-owned work, and atomically replace |
| Private FG context | Flow Scale, MAKO FG Mode, lighter model, and generated-output capacity | Prepare, drain MAKO-owned work, and atomically replace |
| Live policy | Frame Generation `0x`/active execution state, refresh guard, Fixed, Adaptive or Partitioned policy, target, caps, and cadence controls | Next successful reload and application present; policy edits received during confirmed Steam UI focus coalesce until gameplay returns |
| Compositor feedback | Confirmed refresh, explicit VRR/tearing state, and application HDR state | Background sample, independent of profile reload. Outside Gamescope, the X11 window's RandR refresh is read once at swapchain creation and changes only with a new swapchain |
| Dormant value | A setting for an inactive mode or unavailable private resource | Save now; apply when its owning mode or resource becomes active |

The process-wide backend is created lazily when the first active swapchain needs it. FP16 is captured at process start even when the backend is still dormant, so MAKO Scaler and a later FG backend cannot disagree after a config reload. LS1 always uses FP32 independently of that baseline. Once built, pending DLL, GPU, and Ultra changes are compared with the actual construction baseline, not merely the previous file.

## Update flow

`Root::update()` is reached from application presentation, but work is bounded and change-driven:

1. Compositor refresh, presentation, and HDR feedback update their owned state independently.
2. Configuration is checked at most every 250 ms. When any saved profile has AC/battery sets, the watcher requests a background system-supply reading at most every two seconds and consumes the last confirmed source through an atomic cache. Startup allows up to 50 ms for the first reading, then uses Base if it is still unavailable. No power-supply I/O or worker join runs in presentation; a stalled read retains confirmed state and cannot accumulate requests or workers. Watchers without power sets create no sampler. Removing the sets leaves an existing worker idle after its outstanding read; re-enabling them requests a fresh sample. The worker is joined at watcher teardown before its code and state can be unloaded; that lifetime join can wait for an outstanding driver read to return. An unchanged file is not reparsed.
3. A changed file is parsed and profile matching is repeated. A confirmed power-source change repeats matching against the existing configuration, without a file write or parse. The resolved power set retains the profile identity and enters the same transition planner.
4. Process-static fields are projected back to their applied values while compatible fields continue.
5. Each live swapchain receives a `ProfileUpdatePlan` based on its applied profile, private resources, generated capacity, and current extent support.
6. The live-safe merge is applied with only the necessary state resets; other values stay pending at their owning boundary.

Every application-owned swapchain creation forces one configuration freshness check so a replacement cannot combine new upper-layer policy with a stale lower-layer snapshot.

AC/battery selection resolves the complete `GameConf` before this update flow; it does not maintain a separate list of live settings or apply a second transition policy. New Renderer fields use the normal parser, writer, editor, and lifetime owner and travel with their selected power set. `power-profile-update` exercises matching, saved inactive-mode edits, same-name power changes, mixed live/private/restart requests, pending extents, reversion, and missing startup provisioning through these production owners. Shared shader edits continue through their existing vkBasalt owner rather than becoming power-specific Renderer fields.

Native Remote Play follows the ordinary saved `current_profile` selection through the existing configuration watcher when its launcher sets `MAKO_FOLLOW_CURRENT_PROFILE=1`. Saving a clone under a new name changes the runtime profile identity without resetting unchanged live policy. Subsequent edits and power-source changes use the same projection and live-update planner as local games; selecting a new profile does not bypass startup resources, private handoffs, or restart requirements. Ordinary local matching remains unchanged. The [Remote Play lifecycle](../../plugin/docs/BACKEND-ARCHITECTURE.md#native-remote-play-lifecycle) documents selection-following shader cache updates in the editors.

Shader files follow the bundled vkBasalt owner rather than the Renderer transition planner. Its existing 250 ms configuration watcher applies bundled and custom effect selections, order, paths, and configuration options after layer activation at launch. It prepares a complete replacement graph while retaining the previous graph, drains its graphics queue before retirement, and releases intermediate images when the chain becomes shorter. A missing shader, include, or texture, or an invalid compilation keeps the previous graph; a later configuration save retries. Source/include/texture edits alone are not watched; **Refresh** advances `makoReloadGeneration` after pending saves finish and rebuilds the selected graph without changing effect selection. The [backend code map](../../plugin/docs/BACKEND-ARCHITECTURE.md) owns the independent editor bindings and generation contract. Layer activation remains process-start state.

## Requested, applied, and pending state

The transition engine keeps three facts distinct:

| Fact | Owner | Meaning |
| --- | --- | --- |
| Requested profile | `Root::active_profile` | Latest matching saved profile |
| Applied profile | `Swapchain::profile` | Values true for this live context |
| Backend baseline | `Root::backendGlobal`, `Root::backendProfile` | Process-wide inputs used to construct the backend |

`ProfileUpdatePlan::appliedProfile` is a merge. It starts from the requested profile, restores values that cannot cross the current boundary, then classifies the remaining effective differences. A pending restart or recreation must not block an independent live update.

With `adaptive_target_refresh_rate` enabled, the applied Adaptive target is projected from the display refresh (confirmed Gamescope refresh, or outside Gamescope the RandR refresh read at swapchain creation) at swapchain creation, profile application, refresh transitions, and private FG resource commit. The commit uses the current matching choice, latest requested fallback, and current display feedback, so resource preparation cannot leave a newly activated Adaptive scheduler using a stale Fixed target. The requested `target_fps` retains the saved fallback; missing or zero feedback restores it. Scheduler policy, caps, bridge output, and pacing consume the applied target together. A changed effective target resets scheduling even when Smooth Cadence is off, without allocating resources or writing configuration. When the applied target stays the same and Smooth Cadence is off, Fractional still takes the latest Gamescope refresh for recovery. A changed or lost report discards timing evidence tied to the old rate while preserving the validated multiplier, target clock and retry delays. Scheduler rebuilds during confirmed Steam UI suspension use the existing policy-reset gate and coalesce until gameplay returns. Fixed mode leaves the option dormant.

For example, a write that changes Real FPS Limit and Flow Scale applies the cap while preparing a private FG replacement. The old Flow Scale remains applied until handoff. Selecting `0x` later still applies immediately, and reverting Flow Scale before handoff cancels the replacement.

## Transition matrix

| Setting or input | Boundary | Effect |
| --- | --- | --- |
| Frame Generation provisioning | Restart | Adds or removes Frame Generation application-device interop, backend ownership, and private resources. Scaling-only processes retain the combined Renderer without those FG resources. |
| Frame Generation `0x` or Partitioned slider pause | Live | Releases the effective base cap, resets relevant scheduler and recovery state, and takes the real-frame path without Frame Generation work. |
| Frame Generation Fixed, Adaptive or Partitioned after a pause | Live when startup provisioning succeeded; otherwise restart | Reuses retained interop and private resources, then warms temporal history where required. |
| Refresh threshold and Gamescope refresh | Live | Re-evaluates effective enablement and refresh-targeted scheduling. A refresh pause releases Steady and target-derived Fractional caps while retaining Real FPS Limit and, outside Adaptive, Partitioned’s Real FPS; resuming restores Adaptive cap ownership. Explicit `0x` still makes all caps dormant. Outside Gamescope the threshold pauses on the RandR refresh read at swapchain creation. Only that paused state reaches the rules fed by Gamescope refresh. [Desktop Fractional recovery at 2×](ADAPTIVE-VALIDATION.md#desktop-fractional-at-half-refresh) reads RandR separately. Fixed without a real-FPS limit and Zink pacing keep their desktop behaviour. |
| Gamescope VRR and Allow Tearing feedback | Live | Explicit requested/capable/active VRR can change Steady Adaptive's higher-multiplier cap eligibility, enable full-batch FIFO for a validated higher Steady rung, or hand an already accepted constant Fractional rung to FIFO. Eligible [Zink cadences](ADAPTIVE-VALIDATION.md#zink-fifo-pacing) use refresh-derived source pacing with VRR off or on. Only affected pacing helpers reset; Allow Tearing is diagnostic only. |
| Per-profile Gamescope VRR choice | Live during a matched MAKO launch | A separate launch helper temporarily changes Gamescope's live VRR value for On or Off and restores the prior value when the game ends. Follow Steam does nothing. MAKO Renderer observes the resulting feedback on its normal sampling cycle. |
| Frame Generation Type, multiplier or ceiling | Live within current capacity; otherwise private FG replacement or recreation | Dormant mode values are saved without resetting the active mode. |
| Adaptive target, display-refresh matching, ceiling, Smooth Cadence, Fractional Real Frame Priority, and Dynamic Cadence Recovery | Live within capacity | Rebuilds only the scheduler and real-frame pacing state whose assumptions changed. Automatic adds no priority cap; qualified native presentation follows the [Fractional policy](ADAPTIVE-VALIDATION.md#fractional-real-frame-priority). |
| Dynamic Cadence probe interval | Live | Reschedules an inactive probe without discarding validated cadence or an active confirmation. |
| GPU Headroom reserve | Live while Frame Generation is active | Resets only headroom and source-pacing state; no private resource replacement. Off, stale telemetry, refresh pause, confirmed menu suspension and ordered-acquire recovery release its cap. Scaling-only profiles keep it dormant. |
| Real FPS Limit, Partitioned Real FPS, Adaptive auto-cap, and explicit Fractional priority cap | Live within capacity, dormant at `0x` | Resets the real-frame pacer and affected scheduler policy. Outside Adaptive, Partitioned's Real FPS is another real-frame limit, and the lower of it and the Real FPS Limit applies. Changing either real-frame limit can also change the saved Partitioned ceiling and require more generated-output capacity. Fractional/Steady switches reset scheduler policy even when their numeric caps match, so VRR pacing uses the new mode. Explicit Fractional priority owns the effective cap only in Fractional Adaptive. |
| Scaling enable | Restart | Existing and naturally recreated contexts retain process-start scaling and layer membership. |
| Game Swapchain Images and Extra Swapchain Image | Restart | The process retains both choices across profile changes and swapchain replacements. Switching modes live leaves the current pool intact. A new swapchain checks the [eligible mode](WSI-ISOLATION.md#presentation-and-swapchain-policy) again. |
| Mailbox Presentation compatibility | Restart | Existing and naturally recreated contexts retain the process-start lower present mode. |
| Anti-Lag | Restart | The launcher reads the profile and sets the translation-layer environment before startup. Saving a different value leaves the running process’s launch settings in place. The MAKO Overlay can report **Anti-Lag (not applied)** when a supported game is running without the launch marker and the edited profile requests it. [Status meanings](CONFIGURATION-REFERENCE.md#anti-lag) |
| Scaling method | Private spatial replacement when active; dormant otherwise | Applies at the next present, retains extents and WSI objects, and keeps the old method on failure. |
| Scaling sharpness | Private spatial replacement when active; dormant otherwise | Coalesces edits for 500 ms before replacement. |
| Anti-Alias Before Scaling | Private spatial replacement when MAKO Scaler is active; dormant otherwise | Coalesces like sharpness. Under Native Resolution or LS1 the saved choice applies immediately without rebuilding their scaler. |
| HDR Quality | Private FG and spatial replacements for HDR10; live shader graph replacement | Defaults to Performance. Quality/Balanced retain full HDR10 motion analysis and linear-light generation; Balanced/Performance share compact buffers. Only affected owners rebuild, tracking committed precision independently. Reverting cancels its candidate; failed preparation retains old resources. SDR, scRGB FG and WSI formats are unchanged. See [HDR precision](HDR-PIPELINE.md#hdr-quality). |
| Scale Factor | Extent no-op or game-owned recreation | Applies immediately when effective extents stay identical. Otherwise, an eligible spatial owner may request one recreation after a retirement-fenced present; other paths wait for natural recreation. |
| Quality Supersampling | Extent no-op or game-owned recreation | Uses the same extent boundary as Scale Factor on a variable managed Gamescope surface; fixed and direct geometry are unaffected. |
| Flow Scale, MAKO FG Mode, and LSFG 3.1 Quality/Performance | Private FG replacement | Coalesces for 500 ms, prepares a complete candidate, drains MAKO-owned work, switches atomically, and warms history. |
| Generated-output capacity | Private FG replacement when the current WSI pool fits; otherwise recreation | Keeps the old active policy until enough resources and WSI headroom exist. The layer that owns frame generation and the scaler then requests one recreation after a retirement-fenced present, including on managed Gamescope; the legacy split and a context without retirement proof wait for natural recreation. |
| Pacing | Natural recreation | Does not change a live swapchain or its transport. |
| MAKO Overlay, style, position, size and opacity | Live | The first eligible present starts the worker. Off stops drawing on the next present and releases idle staging and blend resources. Position applies to the next copy of the corresponding style. Style, size and opacity apply on the next redraw. An overlay enabled at swapchain creation requests transfer-destination and transfer-source usage where supported. A current swapchain without destination usage must be recreated before it can draw the panel. Missing transfer-read or blend support keeps the panel opaque. [Overlay resources and transitions](RENDERER-ARCHITECTURE.md#mako-overlay) |
| DLL, FP16, GPU, and Ultra Performance | Restart | Existing contexts retain the actual backend baseline. |
| MAKO FG camera and movement controls | Live | The next generated or history-only batch reads the new mapping. Turning off both mappings closes the input devices on that batch. A device that appears later is found within two seconds. [Mapped controls](MAKO-FG.md#mapped-controls) |
| MAKO FG Motion Boost | Live | Each batch reads the profile level, even with both input mappings off. The first live enable may take a moment. No restart or history reset is required. |
| Steam overlay removal, WSI compatibility, external layer, HDR exposure, Zink, Zink's Gamescope composition, and ALSA | Restart | These affect discovery or application initialization. The composition lease reads its request only when the game starts. |
| Stable HDR application feedback | Private colour transition | May rebuild MAKO-owned colour and backend resources, never the game-owned transport. |
| Active profile match | Live for compatible fields | Losing the match disables generation immediately; static differences remain pending. |

Normal profiles reserve the larger of the Fixed multiplier (also the Partitioned ceiling) and the Adaptive ceiling. Ultra Performance reserves only its startup-active policy. Private replacement can increase capacity if the lower WSI pool has `application minimum + generated capacity` images. FG-only ordered presentation requests one extra image when Game Swapchain Images compatibility is off. Surface limits and the actual image count determine whether the next multiplier fits.

Growth beyond that pool can trigger [one game-owned recreation](#recreation-and-retirement). If no request is possible or the game ignores it, the MAKO Overlay and **Live Status** show the pending Fixed multiplier, Partitioned split or Adaptive ceiling. Live Status updates on the next present after an ignored request. To keep changes within the reserved capacity, choose the highest multiplier or lowest Partitioned real FPS you plan to use before launch.

Scaling with Gamescope WSI off provisions the optional surface association at process start. Changing scaler method or suspending private scaling does not replace that connection or switch to full WSI. On the next game launch, the independent Scaling/WSI combination chooses the combined surface adapter, the existing full WSI chain, or ordinary surface handling.

## Private replacement contract

Private spatial, FG, and colour changes use one last-value-wins coordinator:

1. Coalesce the request when required.
2. Construct a complete candidate while the old resources remain usable.
3. Poll only MAKO-owned work; never call `vkDeviceWaitIdle`.
4. Commit atomically after drain proof.
5. Warm temporal history when the replacement affects Frame Generation.
6. Retain the old resources and retry later if construction or drain fails.

Private transitions never destroy the application swapchain or replace its WSI-facing synchronization. During a drain, presentation uses native or reconstructed real frames. A superseded candidate is discarded rather than partially applied.

## Recreation and retirement

Frame Generation keeps one presentation-ready binary semaphore per swapchain image across private context changes. Generated copies, real-frame history warmup, and recovery signal the semaphore for the image they present after its acquire dependency. Intermediate copies use separate pass semaphores that the next copy or recovery submission consumes. A live multiplier change can therefore resize the backend outputs without waiting for the presentation queue to become idle.

If the swapchain rejects a generated image acquire or present, for example during a resize, MAKO Renderer stops acquiring images, returns every image it already holds, and forwards the application's original present once. If the backend has already scheduled outputs, the final copy also waits for the last of them before MAKO Renderer reuses its resources.

On the managed Gamescope split, a Scale Factor or Quality Supersampling extent change may request application-visible recreation only from the upper spatial-resource owner. The layer that owns both frame generation and the scaler, as in direct launches and MAKO Decky's combined split, may request one for generated-output growth that cannot fit the current WSI pool, on managed Gamescope as on a compatible non-Gamescope maintenance1 context. The legacy split's upper role keeps waiting for natural recreation. Flow Scale, MAKO FG Mode and LSFG 3.1 Quality/Performance changes use private contexts. Switching between MAKO FG and LSFG, or between LSFG 3.1 and LSFG Next, requires a restart. Recovery requests use the same successful, retirement-protected lower-present boundary; MAKO never destroys the active game-owned swapchain itself.

A confirmed Gamescope Steam-menu return or live generation-policy transition arms one transport-recovery permission. Policy writes received during confirmed Steam UI focus coalesce; gameplay return constructs the final scheduler policy once and supplies the single permission. The first generated-image acquire batch completed within its configured budget consumes it without action. `VK_TIMEOUT`, `VK_NOT_READY`, budget exhaustion, or a cumulative acquire-deadline overrun may instead consume it by requesting one retirement-protected recreation. Replacement contexts start from the current Gamescope return sequence so an old event cannot rearm a loop. Ordinary FPS, cadence loss, scaling or post-processing cost, target deficit, and slow successful lower presents never authorize recreation. Backend/fence and acquire safety remain independent. [Transport recovery](ADAPTIVE-VALIDATION.md#transport-recovery) owns the qualifying transitions, direct-outcome state machines, and negative cases.

Presentation retirement follows the resources and transport owned by Frame Generation, scaling or the isolated bridge, including HDR-only and shader-only bridge use. Supported maintenance1 devices supply per-image fences. Other devices rely on natural recreation. Natural and requested recreation remove the old context from live updates immediately. Deferred lower WSI destruction requires a 50 ms compositor grace period and completed retirement fences.

Same-surface presents can finish deferred retirement. A null `oldSwapchain` create with a retained predecessor on the same device and surface completes its retirement before querying the memory budget or selecting scaling extents for the replacement. This keeps old WSI and private buffers out of the replacement’s budget. A non-null `oldSwapchain` retains its application-owned lifetime. Surface destruction is the terminal same-surface boundary.

A scaled null-old replacement presents its first acquired application image directly before private spatial work. On the isolated Gamescope scaling surface, every replacement also creates a fresh compositor protocol object and publishes the replacement's actual image count and format before its first present; the old compositor pacing lifetime is not reused. A known replacement with Frame Generation active then presents real frames for 250 ms and warms three new history frames inside scheduler stabilization. A replacement created while Frame Generation is Off does not arm that FG-only interval.

The immutable pre/post-FG spatial placement is selected from source and presentation extents at swapchain creation. A live method, sharpness, mode, multiplier, Flow Scale, or model change cannot alter that geometry.

## State resets

Reset only state whose assumptions changed:

- enable/disable clears affected pacing, admission, acquire recovery, and history state;
- mode, target, ceiling, Smooth Cadence, or recovery-policy changes rebuild scheduler policy and affected real-frame pacing, coalesced into one final reset on return when confirmed Steam UI focus owns the transition;
- configured cap changes reset the real-frame pacer and scheduler observations; a bounded scheduler rescue changes only its effective automatic cap and output clock, with rollback owned by the same rescue;
- source-interval spacing restarts its measurement, including its slowdown retry history, when the mode, multiplier, generation policy, cap, GPU Headroom reserve or enable state changes, or when private Frame Generation resources are replaced;
- probe-interval-only changes update only the timer;
- an explicit Gamescope VRR pacing-owner change resets the fixed-refresh budget and real-frame pacing helpers, but not scheduler history, validated multiplier, acquire recovery, or recreation authority;
- applied 3x–5x integer pacing may verify its real-frame cost against a recent trial baseline or obtain a fresh adjacent lower-load sample through the existing efficiency probe after a delayed handoff; a measured rejection restores the adjacent lower workload and output clock without history warm-up, resource replacement, or transport recovery, while interrupted evidence is discarded;
- private-resource, mode, multiplier, refresh, or transport-recovery changes clear transient transport evidence when its assumptions are no longer valid; and
- dormant or deferred values reset nothing until they apply.

A broad “configuration changed” reset would discard validated cadence after unrelated edits and is not allowed.

## Frame Generation provisioning, 0x, and Ultra Performance

Disabling Frame Generation provisioning before launch omits Frame Generation device interop and backend/private generation ownership. A Scaling-only profile still loads the combined Renderer because it owns reconstruction, but it creates no Frame Generation resources. Decky can omit the Renderer layer when Frame Generation provisioning, Scaling and HDR exposure are all off; a selected post-processing layer remains independent. HDR-only launches retain the Renderer for its surface bridge without provisioning FG or scaling resources.

The `0x` execution state submits no model work, generated-image acquisition, or generated presents. The saved cap is dormant. When provisioning is on, the process retains interop, backend, private images, and synchronization so `0x` can return to an active factor live. Failed provisioning leaves real-frame or independent scaling active and reports restart pending.

Ultra Performance remains a process-start policy for either FG model: the global FP16 choice, Flow Scale 0.6 for MAKO FG before its [resolution adjustment](MAKO-FG.md#flow-scale) and 0.7 for Lossless Scaling, at least the Performance MAKO FG Mode, active-policy-sized capacity, MAKO Scaler when scaling is enabled, and the lighter model for Lossless Scaling. It never enables scaling. Compatible live controls still work, but changing Ultra itself waits for restart and cannot partially mutate the active backend.

## Runtime status and diagnostics

With diagnostics enabled, `runtime-transition-pending`, `runtime-transition-prepared`, `runtime-transition-failed`, `runtime-transition-applied`, and `runtime-transition-recreation-requested` identify the configuration boundary and result. `gamescope-focus` and `ordered-acquire-*` show observed focus, acquire failure, bounded retry and transition-scoped recreation. The diagnostics helper also recognizes retired slow-acquire, lower-present and performance-watchdog names in older logs.

Every collector preset retains `swapchain-destroy-observed`. It counts observed acquires, presents and signals (`VK_SUBOPTIMAL_KHR` or errors MAKO returned to the game) for the destroyed swapchain. The first signal includes `signal_result`, `signal_call`, `signal_origin` and `signal_after_presents`, the count of presents before it. `signal_origin` uses the `swapchain-recreation-observed` source names, adds `surface-bridge` for bridge invalidation and `layer-error` for failed MAKO work, and uses `upstream-or-driver` for lower bridge results. `recreation_signal=none` means the bounded tracker recorded no signal for that handle. Compare it with the observed call counts and the application or translation-layer log to investigate the replacement.

### Steam frame limit

[MAKO Decky](../../plugin/docs/BACKEND-ARCHITECTURE.md#steam-frame-limit) can publish the current game's Steam limit in `runtime-state/steam-frame-limit` beside the Renderer configuration. The record is one ASCII line `<app ID> <FPS>\n` with unsigned decimal fields. FPS ranges from 0 (disabled) to 1000. The Gamescope background monitor checks the record only for Partitioned on a verified server-zero root with a resolved app ID. It requires a matching app, a regular file owned by the current user and the publisher's live exclusive lock. Missing, invalid or expired readings restore [Gamescope feedback](ADAPTIVE-VALIDATION.md#real-frame-limits-and-partitioned). An explicit zero suppresses estimation. The scaling bridge keeps its own timing source.

When the effective output limit changes, `Swapchain::updatePartitionedOutputLimit()` resets the Fixed refresh budget, output deadlines and source-interval spacing, then publishes `partitioned-output-limit`. The real-frame cap, saved profile and private resources stay intact.

### Context records

Each context publishes an atomic schema-5 record under `runtime-state/` with process identity, requested and applied profiles, transition phase, pending boundaries, effective generation and scaling state, extents, method, factor, placement, fallback and active constraint. Teardown removes the record and its lock.

- `pending.frame_generation_policy` is `null` when no policy is waiting. Otherwise `adaptive` and `multiplier` identify the requested Fixed multiplier or Adaptive ceiling. A positive `partitioned_real_fps` identifies a pending Partitioned split and `multiplier` is its ceiling. Older records can omit the policy or the Partitioned field.
- `display_refresh_hz` reports Gamescope or desktop RandR refresh. `partitioned_output_limit_fps` reports a lower limit applied to Partitioned. Each rate can be `null` or absent in older records.

If [MAKO FG recovery](MAKO-FG.md#host-loss-and-recovery) stops after repeated failures, the swapchain publishes `reason="frame-generation-stopped"`, `phase="failed"` and `frame_generation_active=false`. The saved model stays selected.

If frame-generation startup fails and the game keeps its native swapchain, that swapchain owns a record with `phase="failed"`, `reason="swapchain-create"`, `frame_generation_active=false`, and the startup cause in `error`. When the backend rejects a GPU, `requested.gpu` retains the selection, `applied.gpu` is null, and `applied.frame_generation_enabled` is false. Independent scaling can remain active. If the game starts at 0x, the log records the backend startup error and the status record shows the error if the player enables generation. Destroying the swapchain removes its record.

`spatial_scaling.active` requires both private spatial work and Scaling enabled in the applied profile. HDR's internal display-size resize does not activate the user-facing Scaling feature, including across window-mode replacements. A requested toggle waiting for restart does not change the applied state. Extents and pipeline details retain the actual transport geometry even when the Scaling feature is off.

Before the first primary context publishes, one process-wide pass removes only unlocked stale MAKO runtime files from that exact directory. It is non-recursive and best-effort; held locks, unrelated names, symlinks, ownership uncertainty, and failures are preserved and never block startup. Status I/O is observational and cannot change presentation.

Follow [Collect diagnostics](COLLECT_DIAGNOSTICS.md) to capture a session; use `mako-diagnostics --list` to select a narrower `config`, `startup`, `recovery`, or `performance` report.

## Adding a setting

Before adding or changing a field, define:

1. its schema and validation owner;
2. the earliest safe lifetime boundary;
3. requested, applied, and construction-baseline state;
4. behavior in mixed writes and inactive modes;
5. the smallest scheduler, pacing, history, recovery, or resource reset;
6. behavior inside an active Ultra Performance process;
7. diagnostics that prove application; and
8. portable, sanitizer, Vulkan, hardware, and package evidence.

Extend `ProfileUpdatePlan` and the existing transition owner rather than adding a second reload path.

## Validation

Run portable and sanitizer coverage from `engine/`:

```bash
scripts/test-adaptive-scheduler.sh
MAKO_ENABLE_SANITIZERS=ON scripts/test-adaptive-scheduler.sh
```

`profile_update_tests.cpp` must cover a field alone, mixed with live and deferred fields, superseded or reverted requests, insufficient resources, inactive modes, and process-static baselines as applicable. Vulkan-facing changes also need the MAKO Gym suites selected by [Testing MAKO](../../TESTING.md). Mark unavailable hardware rows **not tested**.

### External descriptor ownership during resource construction

Image export follows creation, binding and any required image-view creation. Exported image-memory and timeline-semaphore descriptors stay scoped until the backend context call. [`Instance::openContext()`](../mako-backend/src/mako.cpp) takes the complete batch on entry, including early rejection, and closes unconsumed descriptors on failure.

- LSFG hands each descriptor to an importing Vulkan wrapper. The wrapper closes it on failure before import succeeds. After successful import the driver owns it, so later bind or view failures must never close that descriptor number again.
- [MAKO FG](../mako-backend/src/mako_fg.cpp) passes descriptors to the host over the control socket with `SCM_RIGHTS`. The client closes its local copies even if the host rejects the context.

This contract covers initial provisioning, live private replacements and CLI setup. Portable fault tests exercise partial export/import and descriptor-number reuse. MAKO Gym owns repeated real-resource plateau evidence.

## Code and test ownership

| Responsibility | Source of truth |
| --- | --- |
| Parsing, watched configuration, and background power sampling | `mako-common/src/configuration/config.cpp`, `mako-common/src/configuration/power_source.*`, `mako-common/include/mako-common/configuration/config.hpp` |
| Polling, profile selection, and backend baselines | `mako-render/src/instance.*` |
| Merge and transition classification | `mako-render/src/profile_update.hpp` |
| Private transitions and live application | `mako-render/src/runtime_transition.hpp`, `mako-render/src/swapchain/resources.cpp`, `mako-render/src/swapchain/profile.cpp` |
| Real-frame and generated presentation | `mako-render/src/swapchain/present.cpp`, `mako-render/src/swapchain/present/` |
| Process-start transport policy | `mako-render/src/presentation_policy.hpp`, `scripts/mako-launch` |
| Status and diagnostics | `mako-render/src/runtime_status.*`, `mako-render/src/present_diagnostics.*` |
| Deterministic tests | `mako-render/tests/profile_update_tests.cpp`, `runtime_transition_tests.cpp`, `runtime_status_tests.cpp` |

## Frame generation backend selection

`frame_generation_model` is process-static, and so is `lsfg_model` while the Lossless Scaling backend is selected. Profile matching, power-mode changes and natural swapchain recreation preserve the loaded backend until restart. A pending model change does not block unrelated live controls. Requested/applied runtime snapshots include the model identifier, and Decky shows the applied model in Live Status. MAKO FG uses the selected Flow Scale within its package limits and its own graph regardless of saved LSFG-only tuning; switching back retains those saved values.

If the requested Lossless Scaling backend fails to initialize, including an LSFG Next that the DLL does not provide, the Renderer tries bundled MAKO FG once and records it as the applied model. The backend profile keeps the saved LSFG model, so asking for the same model again is not pending, while another LSFG model chosen after the fallback waits for a restart. When the fallback starts, live settings apply to it immediately. A process restart retries the saved model. Both editors retain the requested choice if `Lossless.dll` is missing or fails inspection. LS1 has a separate [fallback policy](SCALING.md#driver-compatibility-and-fallback) and retries at the next [private scaler construction](SCALING.md#lossless-scaling-inspection).

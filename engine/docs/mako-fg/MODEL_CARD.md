<p align="center"><img src="mako-fg-banner.webp" width="100%" alt="MAKO FG: video frame interpolation model" /></p>

# MAKO FG V1.33

**Model card · Version V1.33 (1.33) · Released 2026-12-12**

For non-commercial research and education, **you can [integrate MAKO FG into your app](#outside-mako) without separate permission** under the [licence terms](#licence-and-terms). This includes open-source tools for games, videos and gameplay recordings.

## Model details

- **Developer:** Eugenio Segala
- **Model type:** Real-time video frame interpolation (frame generation) for games
- **Size:** 211 learned parameters (under 1 KB of weights)
- **Inputs:** Two consecutive real frames on the GPU, SDR (8-bit or high precision) or HDR (HDR10 or scRGB), and the requested times between them
- **Outputs:** One generated frame per requested time, at the input resolution (three for 4x, one for 2x)
- **Precision:** full precision (FP32); half-precision storage with full-precision arithmetic
- **Distribution:** Open weights, GPU shaders and a prebuilt runtime for non-commercial research and education. The source code is private.
- **Licence:** [Creative Commons Attribution-NonCommercial 4.0 International (CC BY-NC 4.0)](https://creativecommons.org/licenses/by-nc/4.0/)

## Model description

MAKO FG is the open-weight frame generation model bundled with [**MAKO**](https://github.com/eugeniosegala/MAKO).

**MAKO FG V1.33 introduces Spectral Edge v2.** It estimates camera and object movement from two real frames using **synthetic motion vectors**. This works without access to the game engine.

**Moving edges.** All four modes use the updated filter to soften trailing outlines and preserve detail on moving surfaces. They can also use recent camera motion to stabilize repeating textures during jumps, braking and turns, including at 4× and 5×. The correction needs steady timing and fresh motion estimates. It pauses after cuts, gaps and abrupt control changes. Extra Performance can use it less often when it reuses motion at 2× or 3×.

**GPU time.** The camera correction keeps each mode’s motion search schedule. Its cost varies by scene. [See the measured effect and earlier V1.30 comparisons](#evaluation).

**Controls and defaults.** MAKO defaults to Balanced at 80% Flow Scale. Optional Camera Control and Movement Control mappings trigger a fresh motion search when the player starts, stops or changes direction.

Training used motion supervision from the open-source Practical-RIFE 4.25 lite model.

## Intended use

MAKO FG generates intermediate frames for smoother motion. You can use it with MAKO or run it independently through Vulkan on Linux and SteamOS or Metal on Apple Silicon Macs.

### Target devices

MAKO FG targets Steam Deck, other PC handhelds, Steam Machine and desktop Vulkan GPUs on SteamOS and Linux. A game holding 30 FPS can target 60 FPS at 2×, 90 FPS at 3× or 120 FPS at 4× if the GPU and display can keep up. At 60 real FPS, 2× targets 120 FPS.

The GPU timings below come from an AMD Steam Machine. Actual frame rates on Steam Deck depend on the game, GPU load, display refresh rate and frame generation settings.

On macOS, the Metal runtime was tested offscreen on an M3 Pro (macOS 27.2.1) against the Linux runtime on 133 generated frames; some moving images differ in pixel values. Live gameplay, frame pacing and HDR display output are untested on macOS, and the gaming results below were measured on Linux.

On macOS, the Metal runtime still runs MAKO FG V1.30; the V1.33 changes apply to Linux and SteamOS.

### Out of scope

Commercial use; medical or safety-critical imaging.

Generated frames are estimates and may contain artifacts. They should not be relied on as an exact visual record of an event.

## How to use

### In MAKO

1. Install [MAKO](https://github.com/eugeniosegala/MAKO) on SteamOS or Linux. MAKO packages include MAKO FG; there is nothing else to download.
2. MAKO FG is the default model. To select it, open the game's profile in MAKO Decky or the MAKO app and set the Frame Generation Model to MAKO FG.
3. Choose Fixed frame generation (for example 2x or 4x) or Adaptive frame generation; the model generates any requested times between two real frames. SDR and HDR games are both supported.
4. Optionally map Camera Control and Movement Control to the game's controls so MAKO FG reacts the moment they change. MAKO reads them without taking them from the game.
5. Restart the game. MAKO's log names the loaded release in its `fg-model selected=` line.

### Outside MAKO

[MAKO Renderer](https://github.com/eugeniosegala/MAKO/blob/main/engine/mako-backend/src/mako_fg.cpp) runs `mako-fg-host` as a separate process. The Renderer keeps its GPL licence and MAKO FG keeps its own. Check that your app’s licence allows this arrangement.

- **Model.** Credit “MAKO FG by Eugenio Segala”, link to [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/) and say whether you changed the model.
- **Prebuilt runtime.** Show “MAKO FG” where users select the model or enable frame generation. Ship the runtime unmodified and free of charge with MAKO FG’s [`LICENSE`](LICENSE) and third-party notices.

Both runtimes take two real frames and an ordered list of intermediate times. A midpoint at 0.5 gives 2× frame generation. Times of 0.25, 0.5 and 0.75 give 4×.

| Platform | Integration |
| --- | --- |
| [Linux and SteamOS](LINUX.md) | Run `mako-fg-host` or link the C++20 Vulkan library where your licence allows. Share images and a timeline semaphore through file descriptors. |
| [macOS on Apple Silicon](MACOS.md) (V1.30) | Bundle the Metal helper as a separate XPC service. Share IOSurfaces and Metal events over XPC. |

## Architecture

MAKO FG combines a small learned blending stage with motion estimation and image filters.

- **Motion.** The model estimates how regions moved between the two input frames and shares that estimate across all generated frames for the pair. Depending on the mode and timing, it can correct or reuse a recent estimate between full searches.
- **Moving edges.** The model blends aligned samples from the two frames. Spectral Edge v2 uses nearby colours to soften secondary outlines. The filter limits detail correction near the centre of the screen, where the main character often appears.
- **Overlays.** The model tracks static elements such as text, crosshairs and health bars separately. Translucent overlays and moving scenery can still cause errors.
- **Thin objects.** At 4× and above, the model can refine the position of wires, poles and similar details at each generated time.

Fast changes of direction can leave artifacts until the next full motion estimate. At a cut or a fade to or from black, the model can crossfade between the input frames.

## Training

The learned blending stage was trained on real high-frame-rate video: given two real frames, it predicts a real frame recorded between them and is scored against that recorded frame. During the final training stage, the motion it blended along came from a separate learned network, distilled from motion computed by the open-source RIFE model (Practical-RIFE 4.25 lite) on the training footage; that network learned from teacher motion only, never from target frames, and is not part of this release. Training also used composites of moving layers cut from the same footage, and static overlays drawn by our own code (text-like marks, crosshairs, meters, panels and icons) to teach HUD handling. The shipped motion, HUD and thin-object stages use fixed, non-learned algorithms.

### Training data

| Name | Used for | Terms | Release rights |
| --- | --- | --- | --- |
| [REDS (120 FPS originals, training split)](https://seungjunnah.github.io/Datasets/reds.html) | Real intermediate-frame targets; footage for teacher motion labels | CC BY 4.0 | cleared |
| [X4K1000FPS (X-TRAIN, reviewed subset)](https://github.com/JihyongOh/XVFI#x4k1000fps) | Real intermediate-frame targets; footage for teacher motion labels | The dataset is available for research and education only. Commercial use of the dataset requires formal permission. | non-commercial |

### Teacher models

| Name | Used for | Terms | Release rights |
| --- | --- | --- | --- |
| [Practical-RIFE 4.25 lite](https://github.com/hzwer/Practical-RIFE) | Motion labels for the coarse-motion network used during the blending stage's final training, computed on the training footage above; that network is not part of this release | MIT licence; the official README extends it to the released model files. The checkpoint's own training data is not documented by its authors | cleared |

### Training procedure

PyTorch on a single NVIDIA L4 GPU. Blending stage: a final 8,000 updates on 256-pixel crops at batch 8 in mixed precision (about 40 minutes), with half of the natural samples carrying static overlays, after the earlier development stages. The coarse-motion network used during that final training stage was an earlier RIFE-distilled model trained for 8,000 steps. A later coarse-motion network trained for 40,000 steps was substituted after the blending stage had been trained. The current release uses fixed motion algorithms and includes neither coarse-motion network.

### Not used for training

No video game footage or game assets; no code, weights, shaders, binaries or generated outputs from proprietary or commercial models; no frames captured from users or players; no web-scraped video. Game scenes and gameplay recordings appear only in evaluation.

## Evaluation

### Camera correction across modes

The previous V1.33 build used camera history only in 2× and 3× Quality. We compared that build with this one on the same inputs. All four modes ran at 2× through 5× on two rendered rooftop paths at 1280×720, full Flow Scale and a 120 Hz timeline. We tracked how much the brightness error changed between frames at the same points on the roof. The root mean square of that change fell by **11.5–17.6% at 4×** and **9.4–18.0% at 5×** across those paths and modes. On a separate abrupt reversal the reductions ranged from 0.9% to 10.8%.

We also compared generated frames with withheld frames from three recorded 3840×2160 sequences at 2× and 3×. With the recorded timing and full Flow Scale, whole-frame brightness RMS error fell by 1.6% in Balanced, 1.2% in Performance and 0.5% in Extra Performance. Each mode used the same 126 reference frames and a one-in-16 pixel sample. These recordings do not measure 4× or 5×.

In a separate 2× and 3× Quality check, 743 of 747 outputs matched the previous build exactly. The four differences occurred in a 3× facade pan. Mean absolute RGB error over its 12 reference frames rose from 0.356 to 0.357 in 8-bit levels.

**GPU time per real-frame pair.** The table includes all generated frames and excludes game rendering. We averaged three rounds of offscreen replays on an AMD Steam Machine with RADV NAVI33, automatic clocks and some background activity. We alternated build order. Small differences can vary between runs. A 5× pair contains four generated frames.

| Scene and mode | Flow Scale | Earlier V1.33 (ms) | This build (ms) | Change |
| --- | ---: | ---: | ---: | ---: |
| 1280×800 drive · 2× Performance | 80% | 0.673 | 0.680 | +1.1% |
| 1280×800 drive · 3× Extra Performance | 80% | 0.851 | 0.849 | −0.3% |
| 1280×800 drive · 4× Quality | 80% | 1.711 | 1.717 | +0.3% |
| 1280×800 drive · 4× Balanced | 80% | 1.710 | 1.739 | +1.7% |
| 1280×800 drive · 4× Performance | 80% | 1.276 | 1.308 | +2.5% |
| 1280×800 drive · 4× Extra Performance | 80% | 1.305 | 1.353 | +3.7% |
| 2560×1440 mountain drive · 3× Balanced | 100% | 4.085 | 4.174 | +2.2% |
| 1280×720 rooftop · 3× Balanced | 100% | 1.077 | 1.056 | −2.0% |
| 1280×720 rooftop · 4× Extra Performance | 100% | 1.407 | 1.405 | −0.2% |
| 1280×720 rooftop · 5× Quality | 100% | 2.087 | 2.120 | +1.6% |

The largest increase in mean time was on the 1440p mountain drive. On the 800p drive in 4× Balanced, the 95th percentile rose from 2.304 to 2.519 ms. These offscreen results do not establish in-game costs or Steam Deck performance.

### Earlier V1.30 and V1.33 comparison

The remaining results compare V1.30 with the earlier V1.33 build, before camera correction was extended beyond 2× and 3× Quality. They provide baseline measurements for that build. The table above measures the effect of this update.

#### Frame generation GPU time

**V1.30 → V1.33.** Each cell shows milliseconds per real-frame pair and the change from V1.30. Lower is better. The GPU generates one frame per pair at 2×, two at 3× and three at 4×. The timings include all generated frames and exclude game rendering.

| Mode at 1280×800 | 2× | 3× | 4× |
| --- | ---: | ---: | ---: |
| Quality | 0.949 → 0.820 (−13.6%) | 1.283 → 1.181 (−7.9%) | 1.938 → 1.602 (−17.4%) |
| Balanced | 0.651 → 0.633 (−2.7%) | 0.912 → 0.869 (−4.7%) | 1.643 → 1.480 (−9.9%) |
| Performance | 0.619 → 0.592 (−4.3%) | 0.921 → 0.892 (−3.2%) | 1.673 → 1.185 (−29.2%) |
| Extra Performance | 0.448 → 0.461 (+3.0%) | 0.765 → 0.769 (+0.6%) | 1.964 → 1.189 (−39.5%) |
| Balanced · uneven input | 0.871 → 0.833 (−4.3%) | 1.086 → 0.986 (−9.2%) | 1.913 → 1.596 (−16.5%) |

At 1280×800 we used 80% Flow Scale. The table shows mean times. In 4× Quality, the 95th percentile went from 2.704 to 2.271 ms. At 3× in Extra Performance the two means differed by less than 0.005 ms.

| Mode at 2560×1440 | Flow Scale | Mean (ms) | 95th percentile (ms) |
| --- | ---: | ---: | ---: |
| 2× Balanced · drive and close-up | 80% | 1.753 → 1.733 (−1.1%) | 2.513 → 2.592 (+3.2%) |
| 3× Quality · mountain drive | 80% | 4.175 → 4.301 (+3.0%) | 5.040 → 5.208 (+3.3%) |
| 3× Quality · mountain drive | 100% | 4.430 → 4.785 (+8.0%) | 4.712 → 5.795 (+23.0%) |
| 3× Extra Performance · mountain drive | 100% | 3.279 → 3.386 (+3.3%) | 5.574 → 5.831 (+4.6%) |

On the mountain drive, reducing Flow Scale from 100% to 80% lowered V1.33’s mean cost from 4.785 to 4.301 ms. The output resolution stayed at 2560×1440. The 3× test used a different scene from the 2× test.

**Test conditions.** We used an AMD Steam Machine running RADV NAVI33 with Mesa 26.2.0-devel, SDR and half-precision storage. Each release received the same inputs and timestamps for each setting. We varied the order of the builds over three rounds, with two warm-up passes and three measured passes per round. Clocks adjusted automatically and some background GPU activity remained. Small differences can vary between runs.

The 1280×800 tests used a drive and a character close-up. Steady 2× in all modes and steady 3× and 4× in Balanced also included a facade pan and a character crossing the screen. We resized those 960×540 renders to the test resolution. The mountain drive used native 2560×1440 renders. The steady tests used 60, 40 and 30 real frames per second at 2×, 3× and 4× respectively. Uneven tests mixed those intervals with intervals one tick longer on a 120 Hz timeline. These are offscreen measurements. In-game frame rates and Steam Deck GPU times require separate tests.

#### Image accuracy

We compared both releases with 511 reference frames across 55 rendered scenes, including camera turns, driving, vegetation and first-person views. The model received source frames and timestamps. We reserved the reference frames and masks for scoring. The scores below compare V1.30 → V1.33 at the same settings. MAE is mean absolute RGB error in 8-bit levels. Lower MAE and higher PSNR indicate closer agreement with the reference.

| Mode and Flow Scale | Frames per build | Whole-frame MAE | PSNR (dB) | False edge pixels |
| --- | ---: | ---: | ---: | ---: |
| 2× Balanced · 80% | 146 | 4.40 → 4.04 | 26.19 → 26.82 | 8,022 → 4,709 |
| 3× Quality · 100% | 146 | 5.45 → 4.98 | 24.71 → 25.29 | 13,641 → 8,777 |
| 4× Balanced · 80% | 219 | 6.71 → 6.26 | 23.65 → 24.14 | 23,591 → 13,726 |

**Trailing edges and detail.** We counted strong edges just outside the player or vehicle where the reference was smooth. A counted pixel had an estimated brightness gradient of at least 20 levels per pixel and a reference brightness range of at most six levels in its 3×3 neighbourhood. The count fell from 45,254 to 27,212 (**39.9% fewer**). This measures one kind of error. A separate measure counted background pixels whose colour shifted towards the player. That count fell 1.9%.

Across these frames, whole-frame MAE fell 7.6%. The player region and HUD were less accurate. Player MAE rose from 3.035 to 3.106 and HUD MAE rose from 3.577 to 3.701. The model preserved less contrast at the correct outline positions, down from 67.0% to 65.8%. Fine edges can look softer.

#### Additional checks

Each comparison uses V1.30 → the earlier V1.33 build unless the row names an independent reference. The roof tests, recorded sequences and mountain drive are separate from the 511-frame set.

| Benchmark | Setting | Metric | Result | Notes |
| --- | --- | --- | --- | --- |
| Roof tiles during jumps and turns | 2× and 3× Quality, 1280×720, full Flow Scale | RMS change in brightness error at fixed points on the roof | 21.4% to 36.7% lower across seven rendered tests | In a separate abrupt 3× reversal, the share of error changes of at least 24 brightness levels rose from 0.397% to 0.520%. |
| Mountain drive | 3× Quality, full Flow Scale, 80 frames | False edge pixels around the car | 1,198 → 494 | Whole-frame MAE fell from 9.026 to 7.555. Car-region MAE fell from 2.026 to 2.007. |
| Seven recorded third-person sequences | 2× and 3× Quality, 3840×2160, full Flow Scale | Sampled brightness RMS error | 2× 22.50 → 20.41, 3× 27.97 → 25.74 | 126 held-out frames at 2× and 168 at 3× with recorded frame timing. We sampled one pixel in 16. Error fell in 13 of 14 comparisons and rose 0.5% on a 2× railing sequence. |
| Dense sprite crowds | 160 moving sprites, three layouts, 2× to 4× Balanced at 80% Flow Scale | Whole-frame MAE | 4.157 → 4.186 | On 138 frames, the count of false edge pixels fell 12.3%, while whole-frame error rose 0.7%. |
| Rendered head turn | 4× | Head change MAE | 25.07 → 26.07 | Rapid head turns can still flicker. Error rose in this test. |
| GPU output versus independent reference | Six standalone test cases per precision | Worst peak / mean absolute RGB error | 0.37233 / 0.000280 | Full precision on a 0–1 scale. Half storage measured 0.56564 / 0.038919. Both exceeded the strict numerical tolerances. Seven additional recorded image pairs also exceeded the direct-image tolerance in both releases. |

## Licence and terms

**[Creative Commons Attribution-NonCommercial 4.0 International (CC BY-NC 4.0)](https://creativecommons.org/licenses/by-nc/4.0/)**

The MAKO FG weights and GPU shaders in `model/` are licensed under CC BY-NC 4.0. You may use, copy, share and adapt the model for non-commercial research and educational use only. This includes integrating it into another application, such as an open-source frame interpolation tool, or porting it to another runtime.

Credit "MAKO FG by Eugenio Segala", link to the licence and say whether you made changes. In an app, you can include this information in the credits or accompanying notices.

### Runtime library

If your application uses the prebuilt MAKO FG runtime and has a model selector or a setting where users enable frame generation, you must display the name "MAKO FG" in that selector or setting.

This requirement applies to copies supplied under these runtime terms. Earlier copies retain their original licence.

Linux and SteamOS

The prebuilt MAKO FG runtime in `runtime/` (the `mako-fg-host` program, `libmako-fg-runtime.a` and its headers) may be used, run or linked from your own software and redistributed unmodified, free of charge and for non-commercial purposes only, to run MAKO FG models. It is published in binary form; its source code is not published. It contains ncnn and glslang under the licences reproduced in `runtime/THIRD_PARTY_NOTICES`; keep that file with every copy of the runtime and of software built with it.

Apple Silicon macOS

The macOS helper is a prebuilt MAKO FG runtime distributed under the same runtime terms. Its third-party components and licences are listed in the helper's Resources directory in THIRD_PARTY_NOTICES and SPIRV-Cross-LICENSE. Keep both notices with the helper.

The model and the runtime library are provided "as is", without warranty of any kind, express or implied, including fitness for a particular purpose. Generated frames are synthetic approximations of the real frames between two inputs. In no event are the authors liable for any claim, damages or other liability arising from their use.

## Acknowledgements

MAKO FG learned from X4K1000FPS, the 4K, 1000 FPS video dataset created by Hyeonjun Sim, Jihyong Oh and Munchurl Kim at KAIST (Korea Advanced Institute of Science and Technology) for their paper XVFI: eXtreme Video Frame Interpolation, an oral presentation at ICCV 2021. MAKO FG also learned from REDS, created by Seungjun Nah and colleagues for the NTIRE 2019 challenge, and the motion it trained with was distilled from Practical-RIFE by Zhewei Huang and colleagues. These acknowledgements do not mean that the authors or their institutions endorse MAKO FG.

## Citations

- S. Nah, S. Baik, S. Hong, G. Moon, S. Son, R. Timofte and K. M. Lee. NTIRE 2019 Challenge on Video Deblurring and Super-Resolution: Dataset and Study. CVPR Workshops, 2019.
- Hyeonjun Sim, Jihyong Oh and Munchurl Kim. [XVFI: eXtreme Video Frame Interpolation](https://openaccess.thecvf.com/content/ICCV2021/papers/Sim_XVFI_eXtreme_Video_Frame_Interpolation_ICCV_2021_paper.pdf). In Proceedings of the IEEE International Conference on Computer Vision (ICCV), 2021.
- Z. Huang, T. Zhang, W. Heng, B. Shi and S. Zhou. Real-Time Intermediate Flow Estimation for Video Frame Interpolation. ECCV, 2022.

```bibtex
@inproceedings{sim2021xvfi,
  title={XVFI: eXtreme Video Frame Interpolation},
  author={Sim, Hyeonjun and Oh, Jihyong and Kim, Munchurl},
  booktitle={Proceedings of the IEEE International Conference on Computer Vision (ICCV)},
  year={2021}
}
```

## Release notes

MAKO FG V1.33 introduces Spectral Edge v2 to soften trailing outlines. All four modes can now stabilize repeating details during jumps, braking and turns at 2× through 5× when motion and frame timing are reliable.

## Files and integrity

- `model/`: the model, `weights.bin`, `ops.spv`, `transport.spv`, `mixture.spv` (the weights and the GPU shaders), under the licence above.
- `runtime/x64/` and `runtime/x86/`: the prebuilt MAKO FG runtime for 64-bit and 32-bit Linux: the library `lib/libmako-fg-runtime.a` with its headers in `include/`, and for x64 `bin/mako-fg-host`, the program MAKO runs for 32-bit and 64-bit games; `runtime/RUNTIME.json` records how it was built and `runtime/THIRD_PARTY_NOTICES` holds the licences of the third-party software it contains.
- `LICENSE`: the licence terms of the model and the runtime library.
- `MANIFEST.json` lists every published file with its SHA-256 hash, the licence, the distribution category and the release-rights status.
- Runtime: MAKO builds with MAKO FG support (package protocol `mako-fg-external-v1`), SDR (8-bit or high precision) and HDR (HDR10 or scRGB) input, Flow Scale 25% to 100%, at most 8,192 pixels per axis and 8,294,400 pixels in total.

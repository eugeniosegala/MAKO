<p align="center"><img src="mako-fg-banner.webp" width="100%" alt="MAKO FG: video frame interpolation model" /></p>

# MAKO FG V1.31

**Model card · Version V1.31 (1.31) · Released 2026-12-09**

**Free, non-commercial research release.** You can use MAKO FG in other applications, including open-source projects, for non-commercial research and educational use under the [licence terms below](#licence-and-terms).

## Model details

- **Developer:** Eugenio Segala
- **Model type:** Real-time video frame interpolation (frame generation) for games
- **Size:** 211 learned parameters (under 1 KB of weights)
- **Inputs:** Two consecutive real frames on the GPU, SDR (8-bit or high precision) or HDR (HDR10 or scRGB), and the requested times between them
- **Outputs:** One generated frame per requested time, at the input resolution (three for 4x, one for 2x)
- **Precision:** full precision (FP32); half-precision storage with full-precision arithmetic
- **Distribution:** Open weights from a non-commercial research project: free for non-commercial use; the source code is not published
- **Licence:** [Creative Commons Attribution-NonCommercial 4.0 International (CC BY-NC 4.0)](https://creativecommons.org/licenses/by-nc/4.0/)

## Model description

MAKO FG is a state-of-the-art, fast, memory-efficient, open-weight frame-generation (video frame interpolation) model for games. It generates frames on the GPU between consecutive real frames. [**MAKO**](https://github.com/eugeniosegala/MAKO), the free, open-source graphics layer for frame generation, scaling and shaders, includes the model. **At 3x, two generated frames share one motion estimate**, so 30 FPS can become 90 FPS or 40 FPS can become 120 FPS when the game and GPU sustain it. MAKO FG also supports 2x, 4x and other schedules, including Adaptive frame generation.

**New in V1.31: Spectral Edge v2.** MAKO FG never receives a game's motion vectors, so Spectral Edge v2 builds **virtual motion vectors**: it estimates how the picture moves from the two real frames, fits the camera's own movement, follows the real frame pacing and rebuilds each frame for the camera view it detects, first or third person. Mapped controls make it re-estimate motion the moment the camera or character starts, stops or turns. V1.31 scores higher than V1.30 on most rendered benchmarks and, on rendered camera paths, costs less in every mode at 3x and 4x. See [Evaluation](#evaluation).

Flow Scale sets motion-analysis resolution and MAKO FG Mode how often motion is solved; MAKO defaults to Balanced at 80% Flow Scale. Reusing motion saves GPU time but can add artifacts when motion changes quickly. The model has 211 learned parameters (under 1 KB of weights).

MAKO FG is a free, non-commercial research project. Training used motion supervision from the open-source Practical-RIFE 4.25 lite model. The weights and GPU shaders carry a non-commercial licence. The project distributes a prebuilt runtime and keeps its model, runtime and training source code private.

## Intended use

Generate intermediate frames for smoother motion in non-commercial applications. MAKO FG uses Vulkan on Linux and SteamOS and Metal on Apple Silicon Macs. Applications choose the output times between each pair of real frames. MAKO offers Fixed and Adaptive frame generation on SteamOS and Linux.

### Target devices

Steam Deck and similar PC handhelds, Steam Machine and desktop GPUs, on SteamOS and Linux with a Vulkan GPU. The main use is 30 to 120 FPS (4x) on handhelds and Steam Machine; 60 to 120 FPS (2x) is a separate target with fewer artifacts. This release was measured on a Steam Machine-class AMD GPU; the other devices are design targets until they are measured.

On macOS, the Metal runtime was tested offscreen on an M3 Pro (macOS 27.2.1) against the Linux runtime on 133 generated frames; some moving images differ in pixel values. Live gameplay, frame pacing and HDR display output are untested on macOS, and the gaming results below were measured on Linux.

On macOS, the Metal runtime still runs MAKO FG V1.30; the V1.31 changes apply to Linux and SteamOS.

### Out of scope

Commercial use; medical or safety-critical imaging.

Generated frames are estimates and may contain artifacts. They should not be relied on as an exact visual record of an event.

## How to use

### In MAKO

1. Install [MAKO](https://github.com/eugeniosegala/MAKO) on SteamOS or Linux. MAKO packages include MAKO FG; there is nothing else to download.
2. MAKO FG is the default model. To select it, open the game's profile in MAKO Decky or the MAKO app and set the Frame Generation Model to MAKO FG.
3. Choose Fixed frame generation (for example 2x or 4x) or Adaptive frame generation; the model generates any requested times between two real frames. SDR and HDR games are both supported.
4. Camera View defaults to Automatic, which detects first or third person from the picture; you can also fix it per game. Optionally map Camera Control and Movement Control to the game's controls so MAKO FG reacts the moment they change. MAKO reads them without taking them from the game.
5. Restart the game. MAKO's log names the loaded release in its `fg-model selected=` line.

### Outside MAKO

Both runtimes take two real frames and an ordered list of intermediate times. A midpoint at 0.5 gives 2× frame generation. Times of 0.25, 0.5 and 0.75 give 4×.

| Platform | Integration |
| --- | --- |
| [Linux and SteamOS](LINUX.md) | Use the prebuilt host or link the C++20 Vulkan runtime. The client shares images and a timeline semaphore through file descriptors. |
| [macOS on Apple Silicon](MACOS.md) (V1.30) | Embed the Metal service in your application. The client shares IOSurfaces and Metal events over XPC. |

## Architecture

A compact model: one small learned stage surrounded by fixed, non-learned algorithms.

- **Motion: virtual motion vectors.** A coarse-to-fine search finds how each part of the picture moved, starting at very low resolution to catch fast turns and guided by a fit of the camera's own movement, so repeating stairs, railings and road markings do not tear. It continues from the previous pair's motion, scaled to the real time between frames, carries motion into the frame's edges and starts afresh when a mapped control changes.
- **Blending.** A small learned stage blends motion-compensated pixels from the two real frames. Spectral Edge v2 then rebuilds moving edges for the camera view: scenery stays out of a third-person character, first-person weapons and reticles stay sharp, and a smoothing filter fades in at a ghost's edges. At a cut or fade to or from black, generated frames crossfade the two real frames instead.
- **Camera View.** A cheap check on one pair in four looks for shapes that stay fixed on screen while the scene moves: a standing figure means third person, a weapon or dashboard at the bottom edge first person. It starts in third person and switches only on clear evidence, so a first-person view with nothing of the player on screen, or with a weapon that sways quickly with the camera, stays in third person.
- **HUD.** A fixed stage keeps static overlays such as text, crosshairs, health bars, subtitles and translucent reticles in place while the scenery moves behind them.
- **Several generated frames.** At 3x and above, each generated frame picks its own motion among nearby candidates, keeping thin edges and repeating detail in place.

Motion is solved once per pair of real frames and shared by every frame generated between them. MAKO FG Mode sets how often: every pair (Quality), one in two (Balanced, MAKO's default), three (Performance) or four (Extra Performance). Pairs in between correct the last motion against the new frame or, in the lighter modes, sometimes move it forward unchanged. Quality builds every frame with the full edge smoothing; Balanced, Performance and Extra Performance build frames with lighter filtering, which brings Balanced back to about V1.30's cost. This saves GPU time but can add artifacts in fast changes of direction. Every generated pixel is a blend of pixels from the two real frames: there is no generative image prior, so the model cannot reproduce images from its training data.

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

Every row uses scenes rendered with Blender from the project's own scene scripts, so each result can be reproduced from the repository; no game footage or recordings are used. Timings use the model and runtime on one AMD Steam Machine (RADV NAVI33, Mesa 26.2), with V1.30 measured the same way in alternating runs; V1.31 runs with Automatic Camera View. GPU rows are the mean time per real-frame pair, including all generated frames and excluding game rendering. Fixed-input rows profile one synthetic image pair (three runs of 500 pairs after 1,000 warmups, half storage); they are diagnostic, not a game benchmark. The camera paths replay four rendered scenes at 80% Flow Scale. CPU time covers the calling thread. Timings predate the runtime's per-GPU choice of equivalent variants, which keeps every frame identical and took up to 3% off on this machine.

Image-quality scores use Quality mode unless the row names a mode. PSNR compares generated frames with rendered frames at the same times (higher is better); a large-error pixel differs by at least 32 levels in a colour channel (lower is better). V1.30 runs on the same frames and settings.

| Benchmark | Setting | Metric | Result | Notes |
| --- | --- | --- | --- | --- |
| Game-like rendered 3D scenes (12 scenes, 82 pairs) | 2x, Flow Scale 0.8 | PSNR | 29.04 dB | Shooters with aiming HUDs, sword fights, racing, strategy, platforming, weather and menus over live scenes; 29.56 dB at 4x. V1.30 28.65 dB at 2x and 29.41 dB at 4x. |
| Game scenes through a real-time rendering pipeline (13 scenes, 26 cases at 2560x1440) | 2x, Flow Scale 0.8 | PSNR | 27.92 dB | Temporal anti-aliasing, upscaling, motion blur, bloom, sharpening and grain, as in real-time games; 28.67 dB at 4x. V1.30 27.88 dB at 2x and 28.74 dB at 4x. |
| Camera orbits around a character in rendered 3D scenes (3 scenes, 75 cases) | 2x, Flow Scale 0.8 | PSNR | 30.96 dB | A staircase with railings, a grass hillside and a furnished room, turning 2 to 14 degrees per real frame while scenery crosses the character's silhouette; 31.43 dB at 4x. V1.30 30.68 dB at 2x and 31.32 dB at 4x. |
| Third-person camera turns (procedural suite, 5 scenes) | 2x, Flow Scale 1.0 | PSNR | 31.71 dB | A character at the screen centre while the world pans 16 to 80 pixels per real frame, including a fast turn past foreground objects; 32.34 dB at 4x. V1.30 31.37 dB at 2x and 32.38 dB at 4x. |
| Thin moving objects (procedural suite, 8 scenes) | 2x, Flow Scale 1.0 | PSNR | 38.64 dB | Swinging blade, counter-panning pole, wire, turning handle and fast fence, excluding the flat control; 38.68 dB at 4x. V1.30 38.66 dB and 38.69 dB. |
| Shooter reticle and weapon while the view turns (2 scenes, 64 cases) | 2x, Flow Scale 0.8 | Large-error HUD pixels | 6.57% | V1.30 6.53%. Weapon 0.30% (V1.30 0.29%); PSNR 30.23 dB (V1.30 29.55 dB). |
| Reticle over structure at several depths (68 cases) | 2x, Flow Scale 0.8 | Large-error HUD pixels | 5.08% | V1.30 4.92%. Weapon 5.23% (V1.30 4.76%); PSNR 27.03 dB (V1.30 26.45 dB). |
| Heavy first-person weapon over an open vista in fast turns (27 cases) | 2x, Flow Scale 0.8 | Large-error weapon pixels | 0.62% | V1.30 0.59%. PSNR 33.64 dB (V1.30 33.64 dB). |
| Reticle marks copied beside themselves at a game's own frame rate (three aiming suites) | 2x at 60 FPS spacing, Flow Scale 0.8 | Copied-mark pixels | 3.02% / 6.46% / 1.92% | Turning, layered and vista scenes. V1.30 4.04% / 8.15% / 1.97%. |
| Fine repeating structure: stairs, grates, roofs, escalators and driving (156 cases) | 2x, Flow Scale 0.8 | PSNR | 27.68 / 36.55 dB | Static structure from many camera angles / moving travel. V1.30 27.61 / 36.43 dB. |
| Sleepers and crossbars in fast travel (6 cases) | 2x, Flow Scale 0.8 | Large-error landmark pixels | 20.79% | Repeats that can jump to the next one. V1.30 27.66%. PSNR 39.29 dB (V1.30 38.50 dB). |
| Motion at the frame's edges (32 cases) | 2x, Flow Scale 0.8 | Large-error border pixels | 0.30% | Sleepers rushing out of the bottom edge, scrolling credits and fast third-person swings. V1.30 0.41%. HUD 0.63% (V1.30 0.38%). |
| Long motion sequences: a third-person figure through camera turns (3 sequences) | 2x and 4x, Balanced, Flow Scale 0.8 | Large-error pixels around the figure | 1.40% / 7.89% | Consecutive pairs at 60 and 30 FPS for 120 FPS output. V1.30 1.93% / 7.86%. Rest of the scene 0.64% / 1.62% (V1.30 0.82% / 1.78%). |
| Long motion sequences: lane paint while driving | 2x and 4x, Balanced, Flow Scale 0.8 | Mean absolute error on paint (0 to 255) | 4.26 / 7.55 | V1.30 4.74 / 9.38. Paint split in two 0.18% of paint pixels at 2x (V1.30 0.11%). |
| Long motion sequences at 3x, Extra Performance | 40 to 120 FPS, Flow Scale 0.8 | Large-error pixels around the figure / rest of the scene | 7.92% / 3.55% | The weakest setting: V1.30 6.50% / 2.96%. Use Balanced or Performance at 3x for fast third-person motion. |
| Complete GPU time per real-frame pair, fixed test pair | 1280x720, 2x and 4x, Quality, Flow Scale 1.0 | Mean | 0.553 ms / 0.757 ms | V1.30 0.537 ms (+3%) / 0.895 ms (-15%). |
| Complete GPU time per real-frame pair, fixed test pair | 1280x800 / 1920x1080 / 2560x1440, 2x, Quality, Flow Scale 1.0 | Mean | 0.589 ms / 0.934 ms / 1.52 ms | V1.30 0.572 ms (+3%) / 0.901 ms (+4%) / 1.48 ms (+3%). |
| Complete GPU time per real-frame pair, fixed test pair | 2560x1440, 4x, Quality, Flow Scale 1.0 | Mean | 2.38 ms | V1.30 2.71 ms (-12%). |
| Complete GPU time per real-frame pair, fixed test pair | 2560x1440, 2x, Quality / Balanced / Performance / Extra Performance, Flow Scale 0.8 | Mean | 1.32 ms / 0.929 ms / 0.847 ms / 0.670 ms | V1.30 1.24 ms (+6%) / 0.905 ms (+3%) / 0.879 ms (-4%) / 0.646 ms (+4%). |
| Complete GPU time per real-frame pair, fixed test pair | 2560x1440, 3x, Quality / Balanced / Performance / Extra Performance, Flow Scale 0.8 | Mean | 1.75 ms / 1.28 ms / 1.19 ms / 1.02 ms | V1.30 1.65 ms (+6%) / 1.29 ms (-1%) / 1.26 ms (-5%) / 1.04 ms (-2%). |
| CPU time to prepare and submit a real-frame pair | 1280x800, 2x, Quality, Flow Scale 1.0 | Median | 0.046 ms | Calling thread, including signal and MAKO FG hand-off; excludes output wait and profile readback. |
| GPU time on four rendered camera paths | 1280x720, 2x / 3x / 4x / 5x, Balanced, Flow Scale 0.8 | Mean per real-frame pair | 0.603 ms / 0.776 ms / 1.23 ms / 1.69 ms | A street drive, a facade pan and two third-person figure scenes, three runs each. V1.30 0.593 ms / 0.842 ms / 1.48 ms / 1.81 ms (+2% / -8% / -17% / -6%). |
| GPU time on the same camera paths in the other modes | 1280x720, 2x / 3x / 4x, Quality, Flow Scale 0.8 | Mean per real-frame pair | 0.799 ms / 1.03 ms / 1.39 ms | V1.30 0.867 ms / 1.12 ms / 1.71 ms (-8% / -8% / -19%). Three runs per path. |
| GPU time on the same camera paths in the other modes | 1280x720, 2x / 3x / 4x, Performance, Flow Scale 0.8 | Mean per real-frame pair | 0.557 ms / 0.722 ms / 0.926 ms | V1.30 0.563 ms / 0.809 ms / 1.47 ms (-1% / -11% / -37%). Three runs per path. |
| GPU time on the same camera paths in the other modes | 1280x720, 2x / 3x / 4x, Extra Performance, Flow Scale 0.8 | Mean per real-frame pair | 0.442 ms / 0.623 ms / 0.907 ms | V1.30 0.410 ms / 0.685 ms / 1.73 ms (+8% / -9% / -48%). Three runs per path. |
| GPU time on the same camera paths with uneven frame pacing | 1280x720, 2x / 3x / 4x, Balanced, Flow Scale 0.8 | Mean per real-frame pair | 0.740 ms / 0.808 ms / 1.25 ms | Real frames 1 or 1.5 frame intervals apart in an irregular pattern, as uncapped games deliver them; two runs per path. V1.30 0.770 ms / 0.940 ms / 1.69 ms (-4% / -14% / -26%). |
| GPU time on the same camera paths at 2560x1440 | 2x / 3x, Balanced, Flow Scale 0.8 | Mean per real-frame pair | 1.62 ms / 2.22 ms | V1.30 1.62 ms / 2.46 ms (0% / -10%). One run per path. |
| GPU time on the same camera paths at 2560x1440 | 2x / 3x, Performance, Flow Scale 0.8 | Mean per real-frame pair | 1.50 ms / 2.09 ms | V1.30 1.56 ms / 2.39 ms (-4% / -13%). One run per path. |
| GPU time on the same camera paths at 2560x1440 | 2x / 3x, Extra Performance, Flow Scale 0.8 | Mean per real-frame pair | 1.24 ms / 1.80 ms | V1.30 1.18 ms / 2.04 ms (+5% / -12%). One run per path. |
| Automatic Camera View on rendered scenes (1,354 sequences) | One probe per four real-frame pairs | Sequences that leave their view | 8 | All 8 are a first-person pistol that sways quickly with the camera, read as third person; every other sequence holds its view, and every view change ends in the right one. The rule was tuned on most of these scenes, so this is not a held-out result; the host matched the rule exactly on a replay. |
| GPU output versus independent reference implementation | Six test cases, full and half precision | Worst maximum / mean absolute RGB error | 0.29712 / 0.000269 | Full precision, on RGB in [0, 1]. In half storage 0.51417 / 0.037166. Both exceed the strict tolerance on random textures, as every release has. |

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

Spectral Edge v2: virtual motion vectors that follow the camera view, the camera's own movement, the real frame pacing and mapped controls. Automatic first- and third-person Camera View, lighter Balanced, Performance and Extra Performance modes, steadier characters, HUD and road markings, softer ghost edges, clean cuts and fades to and from black, and a motion search tuned to each GPU.

## Files and integrity

- `model/`: the model, `weights.bin`, `ops.spv`, `transport.spv`, `mixture.spv` (the weights and the GPU shaders), under the licence above.
- `runtime/x64/` and `runtime/x86/`: the prebuilt MAKO FG runtime for 64-bit and 32-bit Linux: the library `lib/libmako-fg-runtime.a` with its headers in `include/`, and for x64 `bin/mako-fg-host`, the program MAKO runs for 32-bit and 64-bit games; `runtime/RUNTIME.json` records how it was built and `runtime/THIRD_PARTY_NOTICES` holds the licences of the third-party software it contains.
- `LICENSE`: the licence terms of the model and the runtime library.
- `MANIFEST.json` lists every published file with its SHA-256 hash, the licence, the distribution category and the release-rights status.
- Runtime: MAKO builds with MAKO FG support (package protocol `mako-fg-external-v1`), SDR (8-bit or high precision) and HDR (HDR10 or scRGB) input, Flow Scale 25% to 100%, at most 8,192 pixels per axis and 8,294,400 pixels in total.

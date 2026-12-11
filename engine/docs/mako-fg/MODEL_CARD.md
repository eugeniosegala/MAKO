<p align="center"><img src="mako-fg-banner.webp" width="100%" alt="MAKO FG: video frame interpolation model" /></p>

# MAKO FG V1.32

**Model card · Version V1.32 (1.32) · Released 2026-12-11**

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

**New in V1.32: Spectral Edge v2, measurably better than V1.30.** MAKO FG never receives a game's motion vectors, so Spectral Edge v2 builds **virtual motion vectors** from the two real frames, following the camera and the real frame pacing into the frame's edges. Optional mapped controls make it react the moment the camera or character starts, stops or turns. It scores higher PSNR at 2x and 4x in four of five image suites and the same in the fifth, has lower error at 30 to 60 FPS in every sequence and mode, and needs 10 to 37% less GPU time at 4x on 1280x800. Repeating textures stop flickering and fading subtitles crossfade cleanly. At 2x and 3x it costs about the same, less in Quality and up to 5% more at 2560x1440 in the lighter modes, and the first-person weapon is slightly behind. See [Evaluation](#evaluation).

Flow Scale sets motion-analysis resolution and MAKO FG Mode how often motion is solved; MAKO defaults to Balanced at 80% Flow Scale. Reusing motion saves GPU time but can add artifacts when motion changes quickly. The model has 211 learned parameters (under 1 KB of weights).

MAKO FG is a free, non-commercial research project. Training used motion supervision from the open-source Practical-RIFE 4.25 lite model. The weights and GPU shaders carry a non-commercial licence. The project distributes a prebuilt runtime and keeps its model, runtime and training source code private.

## Intended use

Generate intermediate frames for smoother motion in non-commercial applications. MAKO FG uses Vulkan on Linux and SteamOS and Metal on Apple Silicon Macs. Applications choose the output times between each pair of real frames. MAKO offers Fixed and Adaptive frame generation on SteamOS and Linux.

### Target devices

Steam Deck and similar PC handhelds, Steam Machine and desktop GPUs, on SteamOS and Linux with a Vulkan GPU. The main use is 30 to 120 FPS (4x) on handhelds and Steam Machine; 60 to 120 FPS (2x) is a separate target with fewer artifacts. This release was measured on a Steam Machine-class AMD GPU; the other devices are design targets until they are measured.

On macOS, the Metal runtime was tested offscreen on an M3 Pro (macOS 27.2.1) against the Linux runtime on 133 generated frames; some moving images differ in pixel values. Live gameplay, frame pacing and HDR display output are untested on macOS, and the gaming results below were measured on Linux.

On macOS, the Metal runtime still runs MAKO FG V1.30; the V1.32 changes apply to Linux and SteamOS.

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

Both runtimes take two real frames and an ordered list of intermediate times. A midpoint at 0.5 gives 2× frame generation. Times of 0.25, 0.5 and 0.75 give 4×.

| Platform | Integration |
| --- | --- |
| [Linux and SteamOS](LINUX.md) | Link the C++20 Vulkan runtime library. The client shares images and a timeline semaphore through file descriptors. |
| [macOS on Apple Silicon](MACOS.md) (V1.30) | Embed the Metal service in your application. The client shares IOSurfaces and Metal events over XPC. |

## Architecture

A compact model: one small learned stage surrounded by fixed, non-learned algorithms.

- **Motion: virtual motion vectors.** A coarse-to-fine search finds how each part of the picture moved, starting at very low resolution to catch fast turns. It continues from the previous pair's motion, scaled to the real time between frames, lets the camera's own motion settle near-ties so repeating stairs, railings and road markings do not tear, carries motion smoothly into the frame's edges and starts afresh when a mapped control changes.
- **Blending.** A small learned stage blends motion-compensated pixels from the two real frames, and Spectral Edge v2 reduces ghosting around moving edges, including background colour bleeding into a character's silhouette. Repeating textures, such as roof tiles and grilles, follow the motion instead of being held in place, except in the centre of the screen, where the character usually stands. At a cut or fade to or from black, generated frames crossfade the two real frames instead.
- **HUD.** A fixed stage keeps static overlays such as text, crosshairs, health bars, subtitles and translucent reticles in place while the scenery moves behind them, and remembers them for the next pair of real frames, so a line that fades out or disappears crossfades in place.
- **Thin objects.** At 4x and above, a fixed stage places thin moving objects such as blades, poles and wires at each generated time; it can skip this search for a few stable pairs when the last one found no thin detail.

Motion is solved once per pair of real frames and shared by every frame generated between them. MAKO FG Mode sets how often: every pair (Quality, which reuses settled motion for one pair at about 40 FPS and above), one in two (Balanced, MAKO's default), three (Performance) or four (Extra Performance). Pairs in between correct the last motion against the new frame or, in Extra Performance at 2x and 3x while frames arrive evenly, move it forward unchanged. This saves GPU time but can add artifacts in fast changes of direction. Every generated pixel is a blend of pixels from the two real frames: there is no generative image prior, so the model cannot reproduce images from its training data.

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

Every result comes from scenes the project generates itself: Blender scenes, and procedurally drawn scenes over REDS video frames. No game footage is used. Each row compares V1.32 with V1.30's own released runtime and model in the same session on the same driver, with timings alternating between them. GPU times are the mean complete GPU time per real-frame pair, including every generated frame and excluding game rendering, on one AMD Steam Machine (RADV NAVI33, Mesa 26.2); the 1280x800 paths ran twice and the 2560x1440 paths once. These camera paths cost more than the fixed test images timed in cards up to V1.30, so compare GPU times only within one card. The subtitle crossfade adds 0.5 to 1.5% GPU time; it changes no frame of the rendered suites and adds under 0.1% error in 5 of the 60 long-sequence settings.

PSNR is higher for better. Mean error is the mean absolute difference in 8-bit levels, and a visibly wrong pixel is off by at least 32 levels in a colour channel; both are lower for better.

| Benchmark | Setting | Metric | Result | Notes |
| --- | --- | --- | --- | --- |
| Game-like rendered 3D scenes (12 scenes, 82 pairs) | 2x, Flow Scale 0.8 | PSNR | 29.22 dB | **+0.57 dB over V1.30** at 2x and +0.38 dB at 4x (29.79 dB). Shooters with aiming HUDs, sword fights, racing, strategy, platforming, weather and menus. Characters and halos 2% less error, first-person weapon 3% more. |
| Game scenes through a real-time rendering pipeline (13 scenes, 26 cases at 2560x1440) | 2x, Flow Scale 0.8 | PSNR | 28.08 dB | **+0.20 dB over V1.30** at 2x and +0.06 dB at 4x (28.80 dB). Temporal anti-aliasing, upscaling, motion blur, bloom, sharpening and grain. Thin objects 6% and characters 2% less error. |
| Camera orbits around a character in rendered 3D scenes (3 scenes, 75 cases) | 2x, Flow Scale 0.8 | PSNR | 31.14 dB | **+0.46 dB over V1.30** at 2x and +0.30 dB at 4x (31.62 dB). A staircase with railings, a grass hillside and a furnished room, turning 2 to 14 degrees per real frame. Thin structure 9% and body 1% less error, hair the same. |
| Third-person camera turns (procedural suite, 5 scenes) | 2x, Flow Scale 0.8 | PSNR | 31.62 dB | **+0.96 dB over V1.30** at 2x and +0.74 dB at 4x (32.48 dB). A character at the screen centre while the world pans 16 to 80 pixels per real frame. Halo around the character 1% less error, the character the same. |
| Thin moving objects (procedural suite, 8 scenes) | 2x, Flow Scale 1.0 | PSNR | 42.16 dB | The same as V1.30 at 2x and 4x (42.27 dB). Swinging blade, counter-panning pole, wire, turning handle and fast fence. |
| Aiming in rendered 3D scenes: reticle and first-person weapon (3 suites, 477 pairs) | 2x, Flow Scale 0.8 | Visibly wrong reticle pixels | 6.50% | **26% fewer** visibly wrong world pixels around the reticle than V1.30, with as many ghost copies. Reticle pixels about the same: 6.50% (V1.30 6.53%) in turns, 4.90% (4.92%) over layered structure and 1.28% (1.24%) over open vistas. First-person weapon 1 to 8% more. |
| Long motion sequences: driving, facades and three third-person figure scenes (5 sequences) | 60, 40 and 30 FPS sources to 120 Hz, every mode | Whole-frame mean error against V1.30 | Lower in 36 of 60 | Within 2% in 19 and higher in 5. Facades, walls and halos improve in almost every setting; faint lane-paint ghosting rises from 0.11% to 0.18% of paint pixels at 60 FPS in Balanced. |
| Long motion sequences at 30 FPS to 60 FPS (5 sequences) | 2x, every mode, Flow Scale 0.8 | Whole-frame mean error against V1.30 | Lower in 5 of 5 in every mode | In Balanced, **7 to 13% less error**: close figure 3.38 (V1.30 3.90), driving 4.79 (5.39) and facades 3.30 (3.56). |
| GPU time on four rendered camera paths, 1280x800 | Quality, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 0.789 ms at 2x | 3x 1.055 ms, 4x 1.442 ms. **12%, 14% and 19% less** than V1.30 at 2x, 3x and 4x. |
| GPU time on four rendered camera paths, 1280x800 | Balanced, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 0.624 ms at 2x | 3x 0.873 ms, 4x 1.421 ms. About the same as V1.30 at 2x and 3x, **10% less** at 4x. |
| GPU time on four rendered camera paths, 1280x800 | Performance, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 0.589 ms at 2x | 3x 0.845 ms, 4x 1.093 ms. The same as V1.30 at 2x and 3x, **29% less** at 4x. |
| GPU time on four rendered camera paths, 1280x800 | Extra Performance, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 0.441 ms at 2x | 3x 0.712 ms, 4x 1.095 ms. 2 to 3% more than V1.30 at 2x and 3x, **37% less** at 4x. |
| GPU time on four rendered camera paths, 2560x1440 | Quality, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 2.065 ms at 2x | 3x 2.924 ms, 4x 3.963 ms. **6%, 4% and 12% less** than V1.30 at 2x, 3x and 4x. |
| GPU time on four rendered camera paths, 2560x1440 | Balanced, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 1.681 ms at 2x | 3x 2.508 ms, 4x 3.910 ms. 2 to 4% more than V1.30 at 2x and 3x, 2% less at 4x. |
| GPU time on four rendered camera paths, 2560x1440 | Performance, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 1.584 ms at 2x | 3x 2.432 ms, 4x 3.177 ms. 3% more than V1.30 at 2x and 3x, **19% less** at 4x. |
| GPU time on four rendered camera paths, 2560x1440 | Extra Performance, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 1.223 ms at 2x | 3x 2.097 ms, 4x 3.182 ms. 5% more than V1.30 at 2x and 3x, **29% less** at 4x. |
| GPU time on the same camera paths with uneven frame pacing | 1280x800, Balanced, Flow Scale 0.8, intervals varying by one tick of the 120 Hz render | Mean complete GPU time per real-frame pair | 0.767 ms at 2x | 3x 0.919 ms, 4x 1.440 ms. **4%, 6% and 17% less** than V1.30 at 2x, 3x and 4x. |
| GPU output versus independent reference implementation | Six test cases, full and half precision | Worst maximum / mean absolute RGB error | 0.37233 / 0.000280 | Full precision, on RGB in [0, 1]. In half storage 0.56564 / 0.038919. Both exceed the strict tolerance on random textures, as every release has. |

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

Spectral Edge v2: virtual motion vectors that follow the camera, the real frame pacing and optional mapped controls into the frame's edges. Repeating textures stop flickering, characters stay steady on fast camera turns, fading subtitles crossfade cleanly, and 4x needs 10 to 37% less GPU time at 1280x800.

## Files and integrity

- `model/`: the model, `weights.bin`, `ops.spv`, `transport.spv`, `mixture.spv` (the weights and the GPU shaders), under the licence above.
- `runtime/x64/` and `runtime/x86/`: the prebuilt MAKO FG runtime for 64-bit and 32-bit Linux: the library `lib/libmako-fg-runtime.a` with its headers in `include/`, and for x64 `bin/mako-fg-host`, the program MAKO runs for 32-bit and 64-bit games; `runtime/RUNTIME.json` records how it was built and `runtime/THIRD_PARTY_NOTICES` holds the licences of the third-party software it contains.
- `LICENSE`: the licence terms of the model and the runtime library.
- `MANIFEST.json` lists every published file with its SHA-256 hash, the licence, the distribution category and the release-rights status.
- Runtime: MAKO builds with MAKO FG support (package protocol `mako-fg-external-v1`), SDR (8-bit or high precision) and HDR (HDR10 or scRGB) input, Flow Scale 25% to 100%, at most 8,192 pixels per axis and 8,294,400 pixels in total.

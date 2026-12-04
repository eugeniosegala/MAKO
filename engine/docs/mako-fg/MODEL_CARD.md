<p align="center"><img src="mako-fg-banner.webp" width="100%" alt="MAKO FG: video frame interpolation model" /></p>

# MAKO FG V1.30

**Model card · Version V1.30 (1.30) · Released 2026-11-28**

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

**New in V1.30.** **Spectral Edge** is MAKO's proprietary GPU algorithm for reducing ghosting around moving edges. It ships as a compiled shader with the runtime. In one rendered camera turn at 2x Balanced, V1.30 halved the share of a moving character's head affected by large colour errors compared with V1.24. V1.30 also improves tracking of repeating detail and reuses reliable motion for longer in Balanced and Performance. See [Evaluation](#evaluation) for quality and GPU timings.

Flow Scale sets motion-analysis resolution, and MAKO FG Mode sets how often motion is solved. MAKO defaults to Balanced at 80% Flow Scale. Reusing motion saves GPU time but can add artifacts when motion changes quickly. A separate stage preserves static HUD text and crosshairs. The model has 211 learned parameters (under 1 KB of weights). The runtime reuses GPU buffers, and working memory depends on resolution and how many frames it generates per pair.

MAKO FG is a free, non-commercial research project. Training used motion supervision from the open-source Practical-RIFE 4.25 lite model. The weights and GPU shaders carry a non-commercial licence. The project distributes a prebuilt runtime and keeps its model, runtime and training source code private.

## Intended use

Generate intermediate frames for smoother motion in non-commercial applications. MAKO FG uses Vulkan on Linux and SteamOS and Metal on Apple Silicon Macs. Applications choose the output times between each pair of real frames. MAKO offers Fixed and Adaptive frame generation on SteamOS and Linux.

### Target devices

Steam Deck and similar PC handhelds, Steam Machine and desktop GPUs, on SteamOS and Linux with a Vulkan GPU. The main use is 30 to 120 FPS (4x) on handhelds and Steam Machine; 60 to 120 FPS (2x) is a separate target with fewer artifacts. This release was measured on a Steam Machine-class AMD GPU; the other devices are design targets until they are measured.

On macOS, the Metal runtime was tested offscreen on an M3 Pro running macOS 27.2.1. The comparison covered 133 generated frames, including moving images where Metal and Vulkan produced different pixel values. Live macOS gameplay, frame pacing and physical HDR display output still need testing. The gaming results in the evaluation table were measured on Linux.

### Out of scope

Commercial use; medical or safety-critical imaging.

Generated frames are estimates and may contain artifacts. They should not be relied on as an exact visual record of an event.

## How to use

### In MAKO

1. Install [MAKO](https://github.com/eugeniosegala/MAKO) on SteamOS or Linux. MAKO packages include MAKO FG; there is nothing else to download.
2. MAKO FG is the default model. To select it, open the game's profile in MAKO Decky or the MAKO app and set the Frame Generation Model to MAKO FG.
3. Choose Fixed frame generation (for example 2x or 4x) or Adaptive frame generation; the model generates any requested times between two real frames. SDR and HDR games are both supported.
4. Restart the game. MAKO's log names the loaded release in its `fg-model selected=` line.

### Outside MAKO

Both runtimes take two real frames and an ordered list of intermediate times. A midpoint at 0.5 gives 2× frame generation. Times of 0.25, 0.5 and 0.75 give 4×.

| Platform | Integration |
| --- | --- |
| [Linux and SteamOS](LINUX.md) | Use the prebuilt host or link the C++20 Vulkan runtime. The client shares images and a timeline semaphore through file descriptors. |
| [macOS on Apple Silicon](MACOS.md) | Embed the Metal service in your application. The client shares IOSurfaces and Metal events over XPC. |

## Architecture

A compact model: one small learned stage surrounded by fixed, non-learned algorithms.

- **Motion.** A coarse-to-fine search finds how each part of the picture moved between the two real frames. It starts at very low resolution to catch fast camera turns, compares local contrast so dark scenes track well, and at each step keeps the best of a few candidate motions. While frames arrive in sequence it also continues from the previous frame pair's motion, and where the camera is moving it lets the camera's overall motion settle near-ties on detailed surfaces, which helps keep repeating patterns such as stair treads, railings, road markings and railway sleepers from tearing. It also estimates the camera's motion directly from the picture, which keeps fast turns tracked when a first-person weapon or a HUD that stays put fills much of the view, and moves scenery that follows the camera along the camera's curved path at each generated time. Scenery that only one real frame shows, near the frame edges, is taken from that frame.
- **Blending.** A small learned stage blends motion-compensated pixels from the two real frames into each generated frame. The Spectral Edge filter reduces ghosting around moving boundaries, including background colour bleeding into a character's silhouette.
- **HUD.** A fixed stage keeps screen overlays that stay put, such as HUD text, crosshairs, health bars and subtitles, in place as the scenery moves behind them, so they do not drag or double. It also holds translucent marks that stay put, such as a shooter's aiming reticle, and shows the moving world through them.
- **Thin objects.** At 4x and above, a fixed stage places thin moving objects such as blades, poles and wires at each generated time and removes their ghosts. In Balanced and Performance it can skip this search for up to two stable pairs when the last search found no thin detail, so a thin edge that appears during that interval can be missed.

Motion is computed once per solved pair of real frames and shared by every frame generated between them. MAKO FG Mode sets how many pairs solve: every pair, or normally one in two (the default in MAKO), three or four. Pairs in between correct the last motion against the new frame or, in Extra Performance while frames arrive evenly, move it forward along itself, and keep the last HUD map. This frees GPU time and can add artifacts in fast changes of direction and in newly exposed scenery; a scene cut makes the next pair solve. Every generated pixel is a blend of pixels from the two real frames: there is no generative image prior, so the model cannot reproduce images from its training data.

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

V1.30 timings use its released model and runtime on one AMD Steam Machine (RADV NAVI33, Mesa 26.2), with V1.24 measured the same way for comparison. Each setting has three runs of 500 measured pairs after 1,000 warmups, with fixed SDR inputs, half storage and FP32 arithmetic. GPU rows report mean time per real-frame pair, including all generated frames and excluding game rendering. This is diagnostic profiling with unknown intervals treated as even cadence, not a live-game benchmark. CPU time covers signalling, preparation and submission on the calling thread. V1.30 used less GPU time at 12 of 14 fixed-input settings. On four recorded first-person camera paths at 720p and 80% Flow Scale it used 4.7% more than V1.24 across Balanced and Performance at 2x through 5x (geometric mean). At 3x, Balanced took 0.929 ms on V1.30 and 0.833 ms on V1.24.

Image-quality scores use full motion estimation (Quality mode) unless the row names Balanced; separate scores for Performance and Extra Performance are not available. PSNR compares generated frames with held-out real or rendered frames at matching timestamps (higher is better). A large-error pixel differs by at least 32 levels in any 8-bit colour channel (lower is better). The four first-person camera paths were recorded again at 120 FPS and replayed in sequence for both releases. The moving-head sequence also keeps frame history. Other rendered scenes use isolated pairs. The original third-person, staircase and shooter recordings from the V1.24 card were unavailable for replay.

| Benchmark | Setting | Metric | Result | Notes |
| --- | --- | --- | --- | --- |
| Game scenes captured at high frame rate (4 clips, 240 held-out frames) | 2x, 1280x720, Flow Scale 1.0 | PSNR | 44.34 dB | First-person camera pans, fast turns and HUD; V1.24 44.01 dB on the same captures |
| Game scenes captured at high frame rate (4 clips, 360 held-out frames) | 4x, 1280x720, Flow Scale 1.0 | PSNR | 43.07 dB | Three generated frames per real frame, all scored; V1.24 42.50 dB on the same captures |
| WorldCam gameplay recordings (held-out collection, 40 targets) | Between 30 FPS frames, Flow Scale 1.0 | PSNR | 25.31 dB | Compressed 30 FPS recordings with large motion; V1.24 25.06 dB |
| Game-like rendered 3D scenes (12 scenes, 82 pairs) | 2x, Flow Scale 0.8 | PSNR | 28.68 dB | Shooters with aiming HUDs, sword fights, racing, strategy, platforming, weather and menus over live scenes; 29.43 dB at 4x. V1.24 28.55 dB at 2x and 29.09 dB at 4x |
| Game scenes through a real-time rendering pipeline (13 scenes, 26 cases at 2560x1440) | 2x, Flow Scale 0.8 | PSNR | 28.01 dB | Temporal anti-aliasing, upscaling, motion blur, bloom, sharpening and grain, as in real-time games; 29.02 dB at 4x. V1.24 27.38 dB at 2x and 28.08 dB at 4x |
| Camera orbits around a character in rendered 3D scenes (3 scenes, 75 cases) | 2x, Flow Scale 0.8 | PSNR | 30.72 dB | A staircase with railings, a grass hillside and a furnished room, turning 2 to 14 degrees per real frame while scenery crosses the character's silhouette; 31.57 dB at 4x. V1.24 30.19 dB at 2x and 30.83 dB at 4x |
| Third-person camera turns (procedural suite, 5 scenes) | 2x, Flow Scale 1.0 | PSNR | 31.37 dB | A character at the screen centre while the world pans 16 to 80 pixels per real frame, including a fast turn past foreground objects; 32.49 dB at 4x. V1.24 31.74 dB at 2x and 32.69 dB at 4x |
| Thin moving objects (procedural suite, 8 scenes) | 2x, Flow Scale 1.0 | PSNR | 38.66 dB | Swinging blade, counter-panning pole, wire, turning handle and fast fence, excluding the flat control; 38.93 dB at 4x with the thin-object stage. V1.24 38.04 dB at 2x and 38.74 dB at 4x |
| Racing circuit, start/finish straight | 2x, 3840x2160, Flow Scale 1.0 | Mean crossbar position error | 5.02 px | V1.24 20.24 px on 65 targets, measured at 960x540. On a second lap (32 targets), V1.30 averaged 5.60 px and V1.24 averaged 11.30 px. |
| Blender train ride, visible sleepers | 4x, 30 to 120 FPS, 1280x720 | Large-error pixels | 7.22% | V1.24 6.73%. All 36 generated frames are included, weighted by visible sleeper area. |
| Blender character moving across a camera turn | 2x and 4x, Balanced, Flow Scale 0.8 | Large-error head pixels | 24.42% / 40.30% | V1.24 48.54% / 54.23%. Source rates were 60 and 30 FPS, respectively, for 120 FPS output. |
| Complete GPU time per real-frame pair | 1280x720, 2x, Quality, Flow Scale 1.0 | Mean | 0.643 ms | V1.24 0.638 ms. |
| Complete GPU time per real-frame pair | 1280x720, 4x, Quality, Flow Scale 1.0 | Mean | 1.07 ms | V1.24 1.14 ms. |
| Complete GPU time per real-frame pair | 1280x800, 2x, Quality, Flow Scale 1.0 | Mean | 0.74 ms | V1.24 0.72 ms. |
| Complete GPU time per real-frame pair | 1920x1080, 2x, Quality, Flow Scale 1.0 | Mean | 1.11 ms | V1.24 1.13 ms. |
| Complete GPU time per real-frame pair | 2560x1440, 2x, Quality, Flow Scale 1.0 | Mean | 1.72 ms | V1.24 1.84 ms. |
| Complete GPU time per real-frame pair | 2560x1440, 4x, Quality, Flow Scale 1.0 | Mean | 2.77 ms | V1.24 3.25 ms. |
| Complete GPU time per real-frame pair | 2560x1440, 2x, Quality, Flow Scale 0.8 | Mean | 1.24 ms | V1.24 1.35 ms. |
| Complete GPU time per real-frame pair | 2560x1440, 2x, Balanced, Flow Scale 0.8 | Mean | 1.03 ms | V1.24 1.15 ms. |
| Complete GPU time per real-frame pair | 2560x1440, 2x, Performance, Flow Scale 0.8 | Mean | 0.88 ms | V1.24 1.08 ms. |
| Complete GPU time per real-frame pair | 2560x1440, 2x, Extra Performance, Flow Scale 0.8 | Mean | 0.65 ms | V1.24 0.79 ms. |
| Complete GPU time per real-frame pair | 2560x1440, 3x, Quality, Flow Scale 0.8 | Mean | 1.66 ms | V1.24 1.91 ms. |
| Complete GPU time per real-frame pair | 2560x1440, 3x, Balanced, Flow Scale 0.8 | Mean | 1.30 ms | V1.24 1.71 ms. |
| Complete GPU time per real-frame pair | 2560x1440, 3x, Performance, Flow Scale 0.8 | Mean | 1.28 ms | V1.24 1.63 ms. |
| Complete GPU time per real-frame pair | 2560x1440, 3x, Extra Performance, Flow Scale 0.8 | Mean | 1.05 ms | V1.24 1.34 ms. |
| CPU time to prepare and submit a real-frame pair | 1280x800, 2x, Quality, Flow Scale 1.0 | Median | 0.094 ms | Calling thread, including signal and MAKO FG hand-off; excludes output wait and profile readback. V1.24 0.080 ms |
| GPU time on four recorded first-person camera paths | 1280x720, 2x / 3x / 4x / 5x, Balanced, Flow Scale 0.8 | Mean per real-frame pair | 0.633 / 0.932 / 1.459 / 1.816 ms | In a separate paired run on the same paths, Balanced at 4x took 1.446 ms on V1.30 and 1.477 ms on V1.24. The preceding V1.30 build measured 5.8% less GPU time than V1.24 across both presets. The current matched comparison measured 4.7% more. At 3x, Balanced took 0.929 ms and 0.833 ms, respectively. |
| Live first-person scene running through MAKO | 1280x720, 4x, Balanced, Flow Scale 0.8 | Source / presented frame rate | 29.93 / 119.74 FPS | The renderer reported 1,362 generated frames presented and zero skipped across 15 measurement windows. |
| GPU output versus independent reference implementation | Six test cases, full and half precision | Worst maximum / mean absolute RGB error | 0.29909 / 0.000184 | Full precision. V1.24 measured 0.08512 / 0.000262 on RGB in [0, 1]. In half storage V1.30 measured 0.45045 / 0.037166 and V1.24 measured 0.52950 / 0.086867. Both releases exceeded the strict tolerance on random textures. |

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

V1.30 introduces Spectral Edge, MAKO's proprietary GPU algorithm for reducing ghosting around moving edges. We plan to expand Spectral Edge in upcoming releases. V1.30 also improves tracking of repeating detail and reuses reliable motion on steady sequences in Balanced and Performance.

## Files and integrity

- `model/`: the model, `weights.bin`, `ops.spv`, `transport.spv`, `mixture.spv` (the weights and the GPU shaders), under the licence above.
- `runtime/x64/` and `runtime/x86/`: the prebuilt MAKO FG runtime for 64-bit and 32-bit Linux: the library `lib/libmako-fg-runtime.a` with its headers in `include/`, and for x64 `bin/mako-fg-host`, the program MAKO runs for 32-bit and 64-bit games; `runtime/RUNTIME.json` records how it was built and `runtime/THIRD_PARTY_NOTICES` holds the licences of the third-party software it contains.
- `LICENSE`: the licence terms of the model and the runtime library.
- `MANIFEST.json` lists every published file with its SHA-256 hash, the licence, the distribution category and the release-rights status.
- `runtime/macos-arm64/MAKO-FG-macos-arm64.zip` contains the Metal helper and its sample client.
- Runtime: MAKO builds with MAKO FG support (package protocol `mako-fg-external-v1`), SDR (8-bit or high precision) and HDR (HDR10 or scRGB) input, Flow Scale 25% to 100%, at most 8,192 pixels per axis and 8,294,400 pixels in total.

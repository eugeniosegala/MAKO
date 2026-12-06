<p align="center"><img src="mako-fg-banner.webp" width="100%" alt="MAKO FG: video frame interpolation model" /></p>

# MAKO FG V1.31

**Model card · Version V1.31 (1.31) · Released 2026-12-06**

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

**New in V1.31.** MAKO FG now rebuilds first-person and third-person scenes differently, and MAKO's new default, **Automatic Camera View**, tells them apart from the picture as the camera moves. In third person it keeps a character who stays in place on screen steady while the world turns behind them. In first person it keeps reticles, weapons and layered scenery sharp in fast turns. Optional camera and movement control mapping makes MAKO FG estimate motion afresh the moment a control starts, stops or reverses. **Performance and Extra Performance are now clearly lighter**: on the same paths captured at 1440p they use 10% to 11% and 19% to 29% less GPU time than Balanced at 2x and 3x, while Quality and Balanced frames are unchanged. When the display rate is not a whole multiple of the game's frame rate, such as 60 FPS on a 90 Hz screen, MAKO FG keeps reusing motion. On four recorded first-person camera paths, V1.31 uses 7% to 23% less GPU time than V1.30 in Balanced at 720p, and 8% to 17% less in each mode with the same paths captured at 1440p; on a fixed synthetic test pair, where motion is hard to match across the whole frame, it uses more at 2x and 3x. It scores higher than V1.30 on six of eight image-quality benchmarks and within 0.03 dB on the other two. See [Evaluation](#evaluation) for quality and GPU timings.

Flow Scale sets motion-analysis resolution, and MAKO FG Mode sets how often motion is solved. MAKO defaults to Balanced at 80% Flow Scale with Automatic Camera View. Reusing motion saves GPU time but can add artifacts when motion changes quickly. A separate stage preserves static HUD text and crosshairs. The model has 211 learned parameters (under 1 KB of weights). The runtime reuses GPU buffers, and working memory depends on resolution and how many frames it generates per pair.

MAKO FG is a free, non-commercial research project. Training used motion supervision from the open-source Practical-RIFE 4.25 lite model. The weights and GPU shaders carry a non-commercial licence. The project distributes a prebuilt runtime and keeps its model, runtime and training source code private.

## Intended use

Generate intermediate frames for smoother motion in non-commercial applications. MAKO FG uses Vulkan on Linux and SteamOS and Metal on Apple Silicon Macs. Applications choose the output times between each pair of real frames. MAKO offers Fixed and Adaptive frame generation on SteamOS and Linux.

### Target devices

Steam Deck and similar PC handhelds, Steam Machine and desktop GPUs, on SteamOS and Linux with a Vulkan GPU. The main use is 30 to 120 FPS (4x) on handhelds and Steam Machine; 60 to 120 FPS (2x) is a separate target with fewer artifacts. This release was measured on a Steam Machine-class AMD GPU; the other devices are design targets until they are measured.

On macOS, the Metal runtime was tested offscreen on an M3 Pro running macOS 27.2.1. The comparison covered 133 generated frames, including moving images where Metal and Vulkan produced different pixel values. Live macOS gameplay, frame pacing and physical HDR display output still need testing. The gaming results in the evaluation table were measured on Linux.

On macOS, the Metal runtime still runs MAKO FG V1.30. The changes listed for V1.31 and the results below apply to Linux and SteamOS.

### Out of scope

Commercial use; medical or safety-critical imaging.

Generated frames are estimates and may contain artifacts. They should not be relied on as an exact visual record of an event.

## How to use

### In MAKO

1. Install [MAKO](https://github.com/eugeniosegala/MAKO) on SteamOS or Linux. MAKO packages include MAKO FG; there is nothing else to download.
2. MAKO FG is the default model. To select it, open the game's profile in MAKO Decky or the MAKO app and set the Frame Generation Model to MAKO FG.
3. Choose Fixed frame generation (for example 2x or 4x) or Adaptive frame generation; the model generates any requested times between two real frames. SDR and HDR games are both supported.
4. Camera View defaults to Automatic, which picks the first-person or third-person reconstruction from the picture. For a game played in one view only, you can set Camera View to First person or Third person in its profile. Optionally, set Camera Control (right stick, left stick or mouse) and Movement Control (left stick, right stick, WASD or arrow keys) to the controls the game uses, so MAKO FG reacts the moment the camera or character starts, stops or turns. MAKO reads them without taking them from the game.
5. Restart the game. MAKO's log names the loaded release in its `fg-model selected=` line.

### Outside MAKO

Both runtimes take two real frames and an ordered list of intermediate times. A midpoint at 0.5 gives 2× frame generation. Times of 0.25, 0.5 and 0.75 give 4×.

| Platform | Integration |
| --- | --- |
| [Linux and SteamOS](LINUX.md) | Use the prebuilt host or link the C++20 Vulkan runtime. The client shares images and a timeline semaphore through file descriptors. |
| [macOS on Apple Silicon](MACOS.md) (V1.30) | Embed the Metal service in your application. The client shares IOSurfaces and Metal events over XPC. |

## Architecture

A compact model: one small learned stage surrounded by fixed, non-learned algorithms.

- **Motion.** A coarse-to-fine search finds how each part of the picture moved between the two real frames. It starts at very low resolution to catch fast camera turns, compares local contrast so dark scenes track well, and at each step keeps the best of a few candidate motions. While frames arrive in sequence it also continues from the previous frame pair's motion, and where the camera is moving it lets the camera's overall motion settle near-ties on detailed surfaces, which helps keep repeating patterns such as stair treads, railings, road markings and railway sleepers from tearing. It also estimates the camera's motion directly from the picture, which keeps fast turns tracked when a first-person weapon or a HUD that stays put fills much of the view, and moves scenery that follows the camera along the camera's curved path at each generated time. Scenery that only one real frame shows, near the frame edges, is taken from that frame. When the player maps the controls that turn the camera and move the character, a control that starts, stops, reverses or changes speed sharply makes the next pairs estimate motion afresh instead of continuing from the previous pair.
- **Blending.** A small learned stage blends motion-compensated pixels from the two real frames into each generated frame. A fixed stage then rebuilds moving edges for the camera view: in third person it keeps scenery from bleeding into a character who stays in place on screen, and in first person it blends the moving world pixel by pixel so weapons, reticles and layered scenery stay sharp. The Spectral Edge filter reduces ghosting around moving boundaries, and a light smoothing pass evens out what remains.
- **Camera View.** A low-cost check on one frame pair in four looks for shapes that stay fixed on screen while the scene moves: a figure standing in the frame points to third person, and a weapon, hands or a dashboard at the bottom edge to first person. It starts in third person and changes view only on clear evidence. Players can also set the view per game.
- **HUD.** A fixed stage keeps screen overlays that stay put, such as HUD text, crosshairs, health bars and subtitles, in place as the scenery moves behind them, so they do not drag or double. It also holds translucent marks that stay put, such as a shooter's aiming reticle, and shows the moving world through them.
- **Several generated frames.** At 3x and above, each generated frame picks its own motion among nearby candidates for its time, which keeps thin edges, window grids and other repeating detail in place. This replaces the separate thin-object stage of earlier releases.

Motion is computed once per solved pair of real frames and shared by every frame generated between them. MAKO FG Mode sets how many pairs solve: every pair, or normally one in two (the default in MAKO), three or four. In Quality, a pair right after a solve can reuse that motion when frames arrive evenly at 45 FPS or more and recent solves agreed almost exactly. Pairs in between correct the last motion against the new frame (twice for 30 FPS games in Balanced and after a real frame that generates nothing), or move it forward along itself while frames arrive evenly: every third such pair in Performance, and every one in Extra Performance at 2x and 3x. They keep the last HUD map. Performance and Extra Performance also reuse motion at 4x and above and build each generated frame with lighter filtering; Extra Performance skips motion re-selection at 4x. This frees GPU time and can add artifacts in fast changes of direction and in newly exposed scenery; a scene cut makes the next pair solve. Every generated pixel is a blend of pixels from the two real frames: there is no generative image prior, so the model cannot reproduce images from its training data.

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

V1.31 timings use its released model and runtime on one AMD Steam Machine (RADV NAVI33, Mesa 26.2), with V1.30 measured the same way in alternating runs for comparison. V1.31 runs with Automatic Camera View, MAKO's default; V1.30 has no view detection. GPU rows report mean time per real-frame pair, including all generated frames and excluding game rendering. Fixed-input rows have three runs of 500 measured pairs after 1,000 warmups on one synthetic image pair, with half storage and FP32 arithmetic; this is diagnostic profiling with unknown intervals treated as even cadence, not a live-game benchmark. On that fixed input V1.31 used 3% to 12% more GPU time than V1.30 in Quality and Balanced at 2x and 3x and 6% and 11% less at both 4x settings; Performance used 4% less at 2x and 3% more at 3x, and Extra Performance 4% and 8% more. Against V1.31's own Balanced there, Performance used 12% and 11% less and Extra Performance 31% and 23% less. Motion costs the same there; the difference is in building each generated frame, which does more work where motion is hard to match, as it is across most of this synthetic pair. The four recorded first-person camera paths replay real 120 FPS captures in sequence at 80% Flow Scale, three runs per path at 720p; there, Balanced used 6.9%, 6.9%, 18.2% and 22.7% less GPU time than V1.30 at 2x, 3x, 4x and 5x. The same four paths captured at native 2560x1440, one run per path, used less than V1.30 in the same mode at 2x and 3x: 10% and 8% in Balanced, 17% and 15% in Performance, and 16% and 12% in Extra Performance; Performance used 11% and 10% less than Balanced there, and Extra Performance 29% and 19% less. One disturbed 3x Performance run was repeated. CPU time covers signalling, preparation and submission on the calling thread.

Image-quality scores use full motion estimation (Quality mode) unless the row names Balanced; separate scores for Performance and Extra Performance are not available. PSNR compares generated frames with held-out real or rendered frames at matching timestamps (higher is better). A large-error pixel differs by at least 32 levels in any 8-bit colour channel (lower is better). The four first-person camera paths and the moving-character sequence are replayed in sequence with frame history; other rendered scenes use isolated pairs, where Automatic Camera View keeps the third-person reconstruction. V1.30's scores come from the same inputs, adapters and settings on the same driver. The racing-circuit captures from the V1.30 card were no longer available for replay.

| Benchmark | Setting | Metric | Result | Notes |
| --- | --- | --- | --- | --- |
| Game scenes captured at high frame rate (4 clips, 240 held-out frames) | 2x, 1280x720, Flow Scale 1.0 | PSNR | 44.43 dB | First-person camera pans, fast turns and HUD; V1.30 44.34 dB on the same captures |
| Game scenes captured at high frame rate (4 clips, 360 held-out frames) | 4x, 1280x720, Flow Scale 1.0 | PSNR | 43.14 dB | Three generated frames per real frame, all scored; V1.30 43.07 dB on the same captures |
| WorldCam gameplay recordings (held-out collection, 40 targets) | Between 30 FPS frames, Flow Scale 1.0 | PSNR | 25.28 dB | Compressed 30 FPS recordings with large motion; V1.30 25.31 dB |
| Game-like rendered 3D scenes (12 scenes, 82 pairs) | 2x, Flow Scale 0.8 | PSNR | 29.09 dB | Shooters with aiming HUDs, sword fights, racing, strategy, platforming, weather and menus over live scenes; 29.72 dB at 4x. V1.30 28.68 dB at 2x and 29.43 dB at 4x. |
| Game scenes through a real-time rendering pipeline (13 scenes, 26 cases at 2560x1440) | 2x, Flow Scale 0.8 | PSNR | 28.19 dB | Temporal anti-aliasing, upscaling, motion blur, bloom, sharpening and grain, as in real-time games; 29.12 dB at 4x. V1.30 28.01 dB at 2x and 29.02 dB at 4x. |
| Camera orbits around a character in rendered 3D scenes (3 scenes, 75 cases) | 2x, Flow Scale 0.8 | PSNR | 30.96 dB | A staircase with railings, a grass hillside and a furnished room, turning 2 to 14 degrees per real frame while scenery crosses the character's silhouette; 31.74 dB at 4x. V1.30 30.72 dB at 2x and 31.57 dB at 4x. |
| Third-person camera turns (procedural suite, 5 scenes) | 2x, Flow Scale 1.0 | PSNR | 31.89 dB | A character at the screen centre while the world pans 16 to 80 pixels per real frame, including a fast turn past foreground objects; 32.66 dB at 4x. V1.30 31.37 dB at 2x and 32.49 dB at 4x. |
| Thin moving objects (procedural suite, 8 scenes) | 2x, Flow Scale 1.0 | PSNR | 38.66 dB | Swinging blade, counter-panning pole, wire, turning handle and fast fence, excluding the flat control; 38.76 dB at 4x. V1.30 38.66 dB at 2x and 38.93 dB at 4x. V1.30 used a separate thin-object stage at 4x, which V1.31 replaces. |
| Blender train ride, visible sleepers | 4x, 30 to 120 FPS, 1280x720 | Large-error pixels | 7.23% | V1.30 7.22%. All 36 generated frames are included, weighted by visible sleeper area. |
| Blender character moving across a camera turn | 2x and 4x, Balanced, Flow Scale 0.8 | Large-error head pixels | 24.42% / 38.17% | V1.30 24.42% / 40.30%. Source rates were 60 and 30 FPS, respectively, for 120 FPS output. |
| Complete GPU time per real-frame pair | 1280x720, 2x, Quality, Flow Scale 1.0 | Mean | 0.558 ms | V1.30 0.537 ms (+4%). |
| Complete GPU time per real-frame pair | 1280x720, 4x, Quality, Flow Scale 1.0 | Mean | 0.791 ms | V1.30 0.893 ms (-11%). |
| Complete GPU time per real-frame pair | 1280x800, 2x, Quality, Flow Scale 1.0 | Mean | 0.596 ms | V1.30 0.574 ms (+4%). |
| Complete GPU time per real-frame pair | 1920x1080, 2x, Quality, Flow Scale 1.0 | Mean | 0.940 ms | V1.30 0.902 ms (+4%). |
| Complete GPU time per real-frame pair | 2560x1440, 2x, Quality, Flow Scale 1.0 | Mean | 1.53 ms | V1.30 1.49 ms (+3%). |
| Complete GPU time per real-frame pair | 2560x1440, 4x, Quality, Flow Scale 1.0 | Mean | 2.52 ms | V1.30 2.69 ms (-6%). |
| Complete GPU time per real-frame pair | 2560x1440, 2x, Quality, Flow Scale 0.8 | Mean | 1.32 ms | V1.30 1.24 ms (+6%). |
| Complete GPU time per real-frame pair | 2560x1440, 2x, Balanced, Flow Scale 0.8 | Mean | 0.966 ms | V1.30 0.907 ms (+7%). |
| Complete GPU time per real-frame pair | 2560x1440, 2x, Performance, Flow Scale 0.8 | Mean | 0.850 ms | V1.30 0.882 ms (-4%). |
| Complete GPU time per real-frame pair | 2560x1440, 2x, Extra Performance, Flow Scale 0.8 | Mean | 0.671 ms | V1.30 0.647 ms (+4%). |
| Complete GPU time per real-frame pair | 2560x1440, 3x, Quality, Flow Scale 0.8 | Mean | 1.84 ms | V1.30 1.66 ms (+11%). |
| Complete GPU time per real-frame pair | 2560x1440, 3x, Balanced, Flow Scale 0.8 | Mean | 1.46 ms | V1.30 1.30 ms (+12%). |
| Complete GPU time per real-frame pair | 2560x1440, 3x, Performance, Flow Scale 0.8 | Mean | 1.30 ms | V1.30 1.27 ms (+3%). |
| Complete GPU time per real-frame pair | 2560x1440, 3x, Extra Performance, Flow Scale 0.8 | Mean | 1.12 ms | V1.30 1.04 ms (+8%). |
| CPU time to prepare and submit a real-frame pair | 1280x800, 2x, Quality, Flow Scale 1.0 | Median | 0.047 ms | Calling thread, including signal and MAKO FG hand-off; excludes output wait and profile readback. V1.30 0.047 ms |
| GPU time on four recorded first-person camera paths | 1280x720, 2x / 3x / 4x / 5x, Balanced, Flow Scale 0.8 | Mean per real-frame pair | 0.565 / 0.834 / 1.144 / 1.355 ms | V1.30 0.607 / 0.896 / 1.398 / 1.752 ms on the same paths and runs. |
| GPU time on the same camera paths, captured at 2560x1440 | 2x / 3x, Balanced, Flow Scale 0.8 | Mean per real-frame pair | 1.578 / 2.551 ms | V1.30 1.752 / 2.769 ms. One run per path. |
| GPU time on the same camera paths, captured at 2560x1440 | 2x / 3x, Performance, Flow Scale 0.8 | Mean per real-frame pair | 1.405 / 2.308 ms | V1.30 1.700 / 2.723 ms. One run per path. |
| GPU time on the same camera paths, captured at 2560x1440 | 2x / 3x, Extra Performance, Flow Scale 0.8 | Mean per real-frame pair | 1.120 / 2.080 ms | V1.30 1.335 / 2.359 ms. One run per path. |
| Live first-person scene running through MAKO | 1280x720, 4x, Balanced, Flow Scale 0.8, Automatic Camera View | Source / presented frame rate | 29.79 / 119.16 FPS | The renderer reported 1,440 generated frames presented and zero skipped across 16 measurement windows. Automatic Camera View switched to first person after 205 real-frame pairs. |
| Automatic Camera View on rendered and recorded game scenes (1,366 sequences) | One probe per four real-frame pairs | Sequences ending in the wrong view | 0 | No sequence left its view, and every sequence that changes view ended in the right one. The rule was tuned on this pack, so this is not a held-out result; the released host matched the rule exactly on a replay. |
| GPU output versus independent reference implementation | Six test cases, full and half precision | Worst maximum / mean absolute RGB error | 0.29909 / 0.000184 | Full precision, on RGB in [0, 1]. In half storage 0.45045 / 0.037166. V1.30 measured the same in both. Both releases exceeded the strict tolerance on random textures. |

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

Automatic Camera View: MAKO FG tells first-person and third-person games apart from the picture and reconstructs each accordingly. Optional camera and movement control mapping. Lighter Performance and Extra Performance modes, lower GPU cost when the display rate is not a whole multiple of the game's, steadier characters and HUD, and fewer dark blocks in fast turns.

## Files and integrity

- `model/`: the model, `weights.bin`, `ops.spv`, `transport.spv`, `mixture.spv` (the weights and the GPU shaders), under the licence above.
- `runtime/x64/` and `runtime/x86/`: the prebuilt MAKO FG runtime for 64-bit and 32-bit Linux: the library `lib/libmako-fg-runtime.a` with its headers in `include/`, and for x64 `bin/mako-fg-host`, the program MAKO runs for 32-bit and 64-bit games; `runtime/RUNTIME.json` records how it was built and `runtime/THIRD_PARTY_NOTICES` holds the licences of the third-party software it contains.
- `LICENSE`: the licence terms of the model and the runtime library.
- `MANIFEST.json` lists every published file with its SHA-256 hash, the licence, the distribution category and the release-rights status.
- Runtime: MAKO builds with MAKO FG support (package protocol `mako-fg-external-v1`), SDR (8-bit or high precision) and HDR (HDR10 or scRGB) input, Flow Scale 25% to 100%, at most 8,192 pixels per axis and 8,294,400 pixels in total.

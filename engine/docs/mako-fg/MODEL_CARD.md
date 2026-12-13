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

**MAKO FG V1.33 introduces Spectral Edge v2 and low-level GPU optimizations for Steam Deck and Linux PCs.** The model uses **synthetic motion vectors** to reduce ghosting during fast camera turns without requiring integration with the game engine. Steam Deck testers report **substantially better performance than with V1.30**.

**GPU time fell by 14% in 2× Quality and 39.1% in 4× Extra Performance** compared with V1.30, the model bundled with MAKO 5.5. On an AMD Steam Machine at 1280×800, generating all three frames at 4× in Extra Performance took 1.116 ms per pair, down from 1.833 ms. [Results by mode and test conditions](#evaluation)

**Motion estimation.** Spectral Edge v2 estimates camera and object movement from consecutive rendered frames and the time between them. This helps stabilize character outlines and repeating details such as roof tiles and road markings. Optional **Camera Control** and **Movement Control** mappings trigger a fresh motion search when the player starts, stops or changes direction.

**GPU execution.** V1.33 groups pixel calculations, reuses samples and combines shader passes to reduce repeated work at the selected resolution and precision. The GPU generates one frame per pair at 2× and shares a single motion estimate across two frames at 3× or three at 4×. MAKO defaults to Balanced at 80% Flow Scale. The model has 211 learned parameters (under 1 KB of weights).

Training used motion supervision from the open-source Practical-RIFE 4.25 lite model.

## Intended use

MAKO FG generates intermediate frames for smoother motion. You can use it with MAKO or run it independently through Vulkan on Linux and SteamOS or Metal on Apple Silicon Macs.

### Target devices

MAKO FG targets Steam Deck, other PC handhelds, Steam Machine and desktop Vulkan GPUs on SteamOS and Linux. A game holding 30 FPS can target 60 FPS at 2×, 90 FPS at 3× or 120 FPS at 4× if the GPU and display can keep up. At 60 real FPS, 2× targets 120 FPS.

The Steam Deck feedback comes from early playtests. We measured the GPU times below on an AMD Steam Machine. Actual frame rates on Steam Deck depend on the game, GPU load, display refresh rate and frame generation settings.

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

A compact model: one small learned stage surrounded by fixed, non-learned algorithms.

- **Synthetic motion vectors.** A coarse-to-fine search estimates how each region moved. It scales the previous motion estimate to the measured frame interval and uses camera motion to resolve ambiguous matches on repeating features such as stairs and railings. The search extends to the frame edges and restarts when a mapped control signals a change in motion.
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

### Frame generation GPU time

**V1.30 → V1.33** on an AMD Steam Machine (RADV NAVI33, Mesa 26.2). Each cell shows mean milliseconds per pair of real frames and the change from V1.30. Lower is better. This includes all generated frames and excludes game rendering. At 4× the GPU generates three frames per pair.

| Mode at 1280×800 | 2× | 3× | 4× |
| --- | ---: | ---: | ---: |
| Quality | 0.895 → 0.770 (−14.0%) | 1.229 → 1.090 (−11.3%) | 1.856 → 1.502 (−19.1%) |
| Balanced | 0.621 → 0.597 (−3.9%) | 0.888 → 0.815 (−8.2%) | 1.572 → 1.390 (−11.6%) |
| Performance | 0.588 → 0.560 (−4.8%) | 0.895 → 0.834 (−6.8%) | 1.592 → 1.114 (−30.0%) |
| Extra Performance | 0.430 → 0.437 (+1.7%) | 0.743 → 0.732 (−1.5%) | 1.833 → 1.116 (−39.1%) |
| Balanced · uneven input | 0.829 → 0.777 (−6.3%) | 1.034 → 0.907 (−12.3%) | 1.790 → 1.493 (−16.6%) |

**At 4× in Quality**, mean GPU time fell **19.1%**. The 95th percentile fell **20.2%**, from 2.055 to 1.639 ms. At 2× in Extra Performance, the mean rose by 0.007 ms. At **2560×1440** on two paths, 2× Balanced went from 1.679 to 1.632 ms (2.8% less).

We compared the V1.30 release and the V1.33 release candidate in separate sessions using identical source frames and timestamps for each setting. Both used 80% Flow Scale, SDR and half-precision storage. We resized 960×540 renders to each test resolution. Steady input used 60, 40 or 30 real frames per second for 2×, 3× or 4× respectively. Uneven input mixed those intervals with intervals one tick longer on a 120 Hz timeline.

At 1280×800 we used four paths for all steady 2× tests and for steady 3× and 4× Balanced. The other tests used the two paths available for both versions, a street drive and a character close-up. V1.30 had two rounds and the V1.33 runtime build had three, except for one V1.33 round at 3× and 4× outside Balanced. The 2560×1440 test had one round for V1.30 and two for V1.33. Each round included three measured passes. Percentages use unrounded times.

### Image accuracy

**Lower image error in all 20 tests at 2× from 30 to 60 FPS.** V1.33 improved on V1.30 in all five rendered sequences in each of the four modes. In Balanced, mean image error fell by 5.4% to **13.2%**. In separate 2× aiming tests, the scenery around the crosshair had **26% fewer visibly wrong pixels**.

The tests use Blender scenes and procedural scenes over REDS video frames. The image scores come from the model build used to develop V1.33. We verified that the optimized V1.33 runtime reproduced all **13,892 generated frames** pixel for pixel on five 960×540 sequences at 2×, 3× and 4× in all four modes. The comparisons below use V1.30 as the baseline.

Higher PSNR is better. Mean error is the mean absolute difference in 8-bit levels. A visibly wrong pixel differs by at least 32 levels in any colour channel. Lower values are better for both error measures.

| Benchmark | Setting | Metric | Result | Notes |
| --- | --- | --- | --- | --- |
| Game-like rendered 3D scenes (12 scenes, 82 pairs) | 2x, Flow Scale 0.8 | PSNR | 29.22 dB | **+0.57 dB over V1.30** at 2x and +0.38 dB at 4x (29.79 dB). Shooters with aiming HUDs, sword fights, racing, strategy, platforming, weather and menus. Characters and halos 2% less error, first-person weapon 3% more. |
| Game scenes through a real-time rendering pipeline (13 scenes, 26 cases at 2560x1440) | 2x, Flow Scale 0.8 | PSNR | 28.08 dB | **+0.20 dB over V1.30** at 2x and +0.06 dB at 4x (28.80 dB). Temporal anti-aliasing, upscaling, motion blur, bloom, sharpening and grain. Thin objects 6% and characters 2% less error. |
| Camera orbits around a character in rendered 3D scenes (3 scenes, 75 cases) | 2x, Flow Scale 0.8 | PSNR | 31.14 dB | **+0.45 dB over V1.30** at 2x and +0.30 dB at 4x (31.62 dB). A staircase with railings, a grass hillside and a furnished room, turning 2 to 14 degrees per real frame. Thin structure 9% and body 1% less error, hair the same. |
| Third-person camera turns (procedural suite, 5 scenes) | 2x, Flow Scale 0.8 | PSNR | 31.62 dB | **+0.96 dB over V1.30** at 2x and +0.74 dB at 4x (32.48 dB). A character at the screen centre while the world pans 16 to 80 pixels per real frame. Halo around the character 1% less error, the character the same. |
| Thin moving objects (procedural suite, 8 scenes) | 2x, Flow Scale 1.0 | PSNR | 42.16 dB | The same as V1.30 at 2x and 4x (42.27 dB). Swinging blade, counter-panning pole, wire, turning handle and fast fence. |
| Aiming in rendered 3D scenes: reticle and first-person weapon (3 suites, 477 pairs) | 2x, Flow Scale 0.8 | Visibly wrong reticle pixels | 6.50% | **26% fewer** visibly wrong world pixels around the reticle than V1.30, with as many ghost copies. Reticle pixels about the same: 6.50% (V1.30 6.53%) in turns, 4.90% (4.92%) over layered structure and 1.28% (1.24%) over open vistas. First-person weapon 1 to 8% more. |
| Long motion sequences: driving, facades and three third-person figure scenes (5 sequences) | 60, 40 and 30 FPS sources to 120 Hz, every mode | Whole-frame mean error against V1.30 | Lower in 36 of 60 | Within 2% in 19 and higher in 5. Facades, walls and halos improved in almost every setting. Faint lane marking ghosts rose from 0.11% to 0.18% of paint pixels at 60 FPS in Balanced. |
| Long motion sequences at 30 FPS to 60 FPS (5 sequences) | 2x, every mode, Flow Scale 0.8 | Whole-frame mean error against V1.30 | Lower in 5 of 5 in every mode | In Balanced, error fell from 3.90 to 3.38 in the close-up, from 5.39 to 4.79 on the drive and from 3.56 to 3.30 on the facade pan. |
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

MAKO FG V1.33 introduces Spectral Edge v2 with synthetic motion vectors and low-level GPU optimizations for Steam Deck and Linux PCs. Steam Deck testers report substantially better performance than with V1.30. On an AMD Steam Machine at 1280×800, V1.33 reduced GPU time for frame generation by 14% in 2× Quality and 39.1% in 4× Extra Performance compared with V1.30.

## Files and integrity

- `model/`: the model, `weights.bin`, `ops.spv`, `transport.spv`, `mixture.spv` (the weights and the GPU shaders), under the licence above.
- `runtime/x64/` and `runtime/x86/`: the prebuilt MAKO FG runtime for 64-bit and 32-bit Linux: the library `lib/libmako-fg-runtime.a` with its headers in `include/`, and for x64 `bin/mako-fg-host`, the program MAKO runs for 32-bit and 64-bit games; `runtime/RUNTIME.json` records how it was built and `runtime/THIRD_PARTY_NOTICES` holds the licences of the third-party software it contains.
- `LICENSE`: the licence terms of the model and the runtime library.
- `MANIFEST.json` lists every published file with its SHA-256 hash, the licence, the distribution category and the release-rights status.
- Runtime: MAKO builds with MAKO FG support (package protocol `mako-fg-external-v1`), SDR (8-bit or high precision) and HDR (HDR10 or scRGB) input, Flow Scale 25% to 100%, at most 8,192 pixels per axis and 8,294,400 pixels in total.

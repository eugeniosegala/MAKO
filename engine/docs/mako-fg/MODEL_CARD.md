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

**New in V1.32: Spectral Edge v2 on V1.30's picture.** MAKO FG never receives a game's motion vectors, so Spectral Edge v2 builds **virtual motion vectors**: it estimates how the picture moves from the two real frames, fits the camera's own movement, follows the real frame pacing and carries motion smoothly into the frame's edges. Optional mapped controls make it re-estimate motion the moment the camera or character starts, stops or turns. V1.32 runs it with V1.30's model, which holds characters steady in play. Roof tiles, balcony grilles and other repeating textures no longer flicker with texture copied unmoved from the real frames, while a third-person character's head at the centre of the screen stays steady on fast camera turns. Subtitles and HUD text that fade out, disappear or change crossfade in place, cuts and fades to and from black crossfade cleanly, and the motion search runs faster with a per-GPU choice of equivalent variants. On rendered scenes V1.32 is sharper than V1.30, and at 30 to 60 FPS its error is lower in every sequence and mode. On 1280x800 camera paths it costs within 3% of V1.30 at 2x and 3x, and at 4x 10 to 19% less in Quality and Balanced and about a third less in Performance and Extra Performance; with unevenly paced frames Balanced costs 4 to 6% less at 2x and 3x. At 2560x1440 it costs 2 to 5% more at 2x and 3x in Balanced and the lighter modes, and at 4x 1% less in Balanced and 11 to 29% less in the other modes. The subtitle crossfade, measured on its own at 1280x800, adds 0.5 to 1.5% to these costs. See [Evaluation](#evaluation).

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

Every row uses scenes made by the project's own scripts, so each result can be reproduced: Blender scenes for the game-like, real-time pipeline, character-orbit and aiming suites, and procedurally drawn scenes for the third-person turns and thin objects (over frames from the REDS video dataset), the long motion sequences and the camera paths taken from them. No game footage or recordings are used. Each row measures V1.32 and V1.30 (its own released runtime and model) in the same session on the same driver, so the two can be compared directly; timings alternate between them. V1.32's subtitle crossfade changes no frame of the rendered suites, which hold no fading screen text, leaves 55 of the 60 long-sequence settings frame for frame as they were and raises whole-frame error by less than 0.1% in the other five, the fastest pans at 30 and 40 FPS. It adds 0.5 to 1.5% to the GPU times shown, measured against the same runtime without it on two of the camera paths. Timings use one AMD Steam Machine (RADV NAVI33, Mesa 26.2) and are the mean complete GPU time per real-frame pair, including all generated frames and excluding game rendering.

Image-quality scores compare generated frames with rendered frames at the same times. PSNR is higher for better; mean error is the mean absolute difference in 8-bit levels, and a visibly wrong pixel differs by at least 32 levels in a colour channel (both lower is better).

| Benchmark | Setting | Metric | Result | Notes |
| --- | --- | --- | --- | --- |
| Game-like rendered 3D scenes (12 scenes, 82 pairs) | 2x, Flow Scale 0.8 | PSNR | 29.22 dB | Shooters with aiming HUDs, sword fights, racing, strategy, platforming, weather and menus; 29.79 dB at 4x. V1.30 28.65 dB at 2x and 29.41 dB at 4x. Characters -2%, halos -2%, first-person weapon +3% (mean error against V1.30). |
| Game scenes through a real-time rendering pipeline (13 scenes, 26 cases at 2560x1440) | 2x, Flow Scale 0.8 | PSNR | 28.08 dB | Temporal anti-aliasing, upscaling, motion blur, bloom, sharpening and grain; 28.80 dB at 4x. V1.30 27.88 dB at 2x and 28.74 dB at 4x. Thin objects -6%, characters -2%. |
| Camera orbits around a character in rendered 3D scenes (3 scenes, 75 cases) | 2x, Flow Scale 0.8 | PSNR | 31.14 dB | A staircase with railings, a grass hillside and a furnished room, turning 2 to 14 degrees per real frame; 31.62 dB at 4x. V1.30 30.68 dB at 2x and 31.32 dB at 4x. Body -1%, hair +0%, thin structure -9%. |
| Third-person camera turns (procedural suite, 5 scenes) | 2x, Flow Scale 0.8 | PSNR | 31.62 dB | A character at the screen centre while the world pans 16 to 80 pixels per real frame; 32.48 dB at 4x. V1.30 30.66 dB at 2x and 31.74 dB at 4x. Halo around the character -1%, the character itself +0%. |
| Thin moving objects (procedural suite, 8 scenes) | 2x, Flow Scale 1.0 | PSNR | 42.16 dB | Swinging blade, counter-panning pole, wire, turning handle and fast fence; 42.27 dB at 4x. V1.30 42.16 dB at 2x and 42.27 dB at 4x. |
| Aiming in rendered 3D scenes: reticle and first-person weapon (3 suites, 477 pairs) | 2x, Flow Scale 0.8 | Visibly wrong reticle pixels | 6.50% | V1.30 6.53% in turns; over layered structure 4.90% (4.92%), over open vistas 1.28% (1.24%). Around the reticle, 26% fewer world pixels are visibly wrong, with as many ghost copies as V1.30; the first-person weapon has 1 to 8% more. |
| Long motion sequences: driving, facades and three third-person figure scenes (5 sequences) | 60, 40 and 30 FPS sources to 120 Hz, every mode | Whole-frame mean error against V1.30 | Lower in 36 of 60 | Within 2% in 19, higher in 5. Facades, walls and halos are lower in almost every setting; the faint ghost of lane paint rises from 0.11% to 0.18% of paint pixels at 60 FPS in Balanced. |
| Long motion sequences at 30 FPS to 60 FPS (5 sequences) | 2x, every mode, Flow Scale 0.8 | Whole-frame mean error against V1.30 | Lower in 5 of 5 in every mode | Balanced: close figure 3.38 (V1.30 3.90), driving 4.79 (5.39), facades 3.30 (3.56). |
| GPU time on four rendered camera paths, 1280x800 | Quality, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 0.789 ms at 2x | 1.055 ms at 3x and 1.442 ms at 4x. V1.30 0.895, 1.224 and 1.776 ms (two runs per path). |
| GPU time on four rendered camera paths, 1280x800 | Balanced, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 0.624 ms at 2x | 0.873 ms at 3x and 1.421 ms at 4x. V1.30 0.621, 0.888 and 1.572 ms (two runs per path). |
| GPU time on four rendered camera paths, 1280x800 | Performance, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 0.589 ms at 2x | 0.845 ms at 3x and 1.093 ms at 4x. V1.30 0.588, 0.847 and 1.533 ms (two runs per path). |
| GPU time on four rendered camera paths, 1280x800 | Extra Performance, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 0.441 ms at 2x | 0.712 ms at 3x and 1.095 ms at 4x. V1.30 0.430, 0.695 and 1.748 ms (two runs per path). |
| GPU time on four rendered camera paths, 2560x1440 | Quality, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 2.065 ms at 2x | 2.924 ms at 3x and 3.963 ms at 4x. V1.30 2.195, 3.050 and 4.477 ms (one run per path). |
| GPU time on four rendered camera paths, 2560x1440 | Balanced, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 1.681 ms at 2x | 2.508 ms at 3x and 3.910 ms at 4x. V1.30 1.620, 2.454 and 3.969 ms (one run per path). |
| GPU time on four rendered camera paths, 2560x1440 | Performance, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 1.584 ms at 2x | 2.432 ms at 3x and 3.177 ms at 4x. V1.30 1.538, 2.372 and 3.938 ms (one run per path). |
| GPU time on four rendered camera paths, 2560x1440 | Extra Performance, Flow Scale 0.8, frames arriving evenly | Mean complete GPU time per real-frame pair | 1.223 ms at 2x | 2.097 ms at 3x and 3.182 ms at 4x. V1.30 1.166, 2.004 and 4.475 ms (one run per path). |
| GPU time on the same camera paths with uneven frame pacing | 1280x800, Balanced, Flow Scale 0.8, intervals varying by one tick of the 120 Hz render | Mean complete GPU time per real-frame pair | 0.767 ms at 2x | 0.919 ms at 3x and 1.440 ms at 4x; V1.30 0.797, 0.982 and 1.730 ms. |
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

Spectral Edge v2 on V1.30's model and picture: virtual motion vectors that follow the camera's own movement, the real frame pacing and optional mapped camera and movement controls, and continue into the frame's edges. Steadier roof tiles, grilles and other repeating textures while a third-person character's head stays steady on fast camera turns, subtitles that crossfade in place as they fade out or disappear, clean crossfades at cuts to and from black, a motion search tuned to each GPU, and Performance and Extra Performance about a third cheaper than V1.30 at 4x.

## Files and integrity

- `model/`: the model, `weights.bin`, `ops.spv`, `transport.spv`, `mixture.spv` (the weights and the GPU shaders), under the licence above.
- `runtime/x64/` and `runtime/x86/`: the prebuilt MAKO FG runtime for 64-bit and 32-bit Linux: the library `lib/libmako-fg-runtime.a` with its headers in `include/`, and for x64 `bin/mako-fg-host`, the program MAKO runs for 32-bit and 64-bit games; `runtime/RUNTIME.json` records how it was built and `runtime/THIRD_PARTY_NOTICES` holds the licences of the third-party software it contains.
- `LICENSE`: the licence terms of the model and the runtime library.
- `MANIFEST.json` lists every published file with its SHA-256 hash, the licence, the distribution category and the release-rights status.
- Runtime: MAKO builds with MAKO FG support (package protocol `mako-fg-external-v1`), SDR (8-bit or high precision) and HDR (HDR10 or scRGB) input, Flow Scale 25% to 100%, at most 8,192 pixels per axis and 8,294,400 pixels in total.

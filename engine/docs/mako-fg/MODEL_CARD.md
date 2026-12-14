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

MAKO FG V1.30 introduced **Spectral Edge** to reduce ghosting behind moving characters and vehicles. With **Spectral Edge v2**, V1.33 produced **40.8% fewer false edge pixels** than V1.30 in [tests across 55 scenes](#evaluation) using MAKO’s default **Balanced mode at 80% Flow Scale**. V1.33 also helps keep roof tiles and fences steady during jumps and turns.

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

1. Install [MAKO](https://github.com/eugeniosegala/MAKO) on SteamOS or Linux. MAKO FG is included.
2. Open the game’s profile in MAKO Decky or the MAKO app. Select **MAKO FG** as the frame generation model.
3. Start with **Balanced** and **80% Flow Scale**. Choose a fixed multiplier such as 2× or 4×, or let Adaptive adjust it during play.
4. Optionally map Camera Control and Movement Control so MAKO FG can respond to changes in direction. The game still receives those inputs.
5. Restart the game. Look for `fg-model selected=` in the MAKO log to check which version loaded.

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
- **Moving edges.** Spectral Edge v2 softens trailing outlines around characters and vehicles while preserving detail on moving surfaces.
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

### Balanced at 80% Flow Scale

**Steady 2× gameplay.** We replayed three recorded first-person camera turns on an AMD Steam Machine using MAKO’s default mode and Flow Scale. V1.30 and V1.33 received identical frames at each setting. Fixed 2× generates one frame between each pair of real frames.

**GPU time** is the average time to generate one frame. **Colour error** measures how closely its colours match the original frame on a 0–255 scale. Lower is better for both.

| Resolution | Game → output FPS | V1.30 GPU | V1.33 GPU | Time change | Colour error (V1.30 → V1.33) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 800p | 30→60 | 0.650 ms | 0.727 ms | +11.9% | 0.893 → 0.829 |
| 800p | 45→90 | 0.631 ms | 0.606 ms | −4.0% | 0.836 → 0.729 |
| 800p | 60→120 | 0.634 ms | 0.599 ms | −5.4% | 0.754 → 0.642 |
| 1440p | 30→60 | 1.817 ms | 1.876 ms | +3.2% | 0.777 → 0.749 |
| 1440p | 45→90 | 1.772 ms | 1.746 ms | −1.5% | 0.758 → 0.695 |
| 1440p | 60→120 | 1.756 ms | 1.737 ms | −1.1% | 0.710 → 0.641 |

**What changed.** V1.33 reduced average colour error by 3.6% to 14.9% across the six tests. At both resolutions, V1.33 used less GPU time at 45→90 and 60→120 FPS and more at 30→60 FPS.

**800p at 30→60 FPS varied the most.** V1.33 averaged 0.808, 0.723 and 0.651 ms across three rounds. V1.30 stayed near 0.650 ms. The table includes all three rounds. The size of this difference may vary on another run.

### Image quality in 55 scenes

At **Balanced and 80% Flow Scale**, V1.33 reduced average colour error by **8.3%** across 511 generated frames. We counted **40.8% fewer false edge pixels** just outside characters and vehicles. These can appear as a second outline. We also counted background pixels that picked up the subject’s colour. That count fell by 2.0%. The two measures capture different kinds of ghosting.

We compared each generated frame with the original 720p render. The scenes include driving, first-person views, forest paths and bright sand. Paired numbers show **V1.30 → V1.33**. Lower colour error and fewer false edges are better. Higher peak signal-to-noise ratio (PSNR) means a closer match to the original image.

| Multiplier | Frames | Colour error | PSNR (dB) | False edge pixels |
| --- | ---: | ---: | ---: | ---: |
| 2× | 146 | 4.40 → 4.01 | 26.19 → 26.86 | 8,022 → 4,692 |
| 3× | 146 | 5.46 → 4.99 | 24.75 → 25.36 | 13,516 → 8,291 |
| 4× | 219 | 6.71 → 6.19 | 23.65 → 24.17 | 23,591 → 13,722 |

**Where detail can suffer.** Average colour error rose from 3.06 to 3.15 on the player and from 3.57 to 3.71 on the heads-up display (HUD). The model retained 65.7% of the contrast at real outlines, down from 66.9%. Fine details can look softer.

### Driving stress tests at 2× to 5×

These faster drives use **Balanced at 80% Flow Scale**. The street and mountain scenes differ, so compare versions within each row. GPU time covers all frames generated per pair, from one at 2× to four at 5×.

| Drive | Multiplier | V1.30 GPU | V1.33 GPU | Time change | Colour error (V1.30 → V1.33) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 800p street | 2× | 0.685 ms | 0.664 ms | −3.1% | 2.79 → 2.74 |
| 800p street | 3× | 1.006 ms | 0.958 ms | −4.8% | 3.31 → 3.11 |
| 800p street | 4× | 1.753 ms | 1.621 ms | −7.5% | 4.07 → 3.64 |
| 800p street | 5× | 2.091 ms | 1.951 ms | −6.7% | 4.94 → 4.37 |
| 1440p mountain | 2× | 2.077 ms | 2.086 ms | +0.4% | 7.34 → 5.98 |
| 1440p mountain | 3× | 3.405 ms | 3.519 ms | +3.4% | 9.21 → 7.90 |
| 1440p mountain | 4× | 5.371 ms | 5.437 ms | +1.2% | 10.69 → 9.21 |
| 1440p mountain | 5× | 6.702 ms | 6.771 ms | +1.0% | 12.14 → 10.65 |

**Slower frames.** On the mountain drive at 4× and 5×, V1.33 took about 1% longer on average. For the slowest 5% of pairs, the threshold fell from 6.007 to 5.519 ms at 4× and from 7.426 to 6.897 ms at 5×. At 3×, it rose from 4.122 to 4.191 ms.

### GPU time in other modes

The numbers show **V1.30 → V1.33** in milliseconds per real-frame pair. Flow Scale stays at 80%.

| Mode | 800p street, 2× | 800p street, 3× | 800p street, 4× | 1440p mountain, 3× |
| --- | ---: | ---: | ---: | ---: |
| Quality | 0.999 → 0.882 | 1.313 → 1.236 | 2.006 → 1.627 | 4.013 → 4.169 |
| Performance | 0.656 → 0.632 | 0.970 → 0.944 | 1.757 → 1.243 | 3.320 → 3.330 |
| Extra Performance | 0.497 → 0.504 | 0.822 → 0.815 | 2.016 → 1.270 | 2.967 → 3.090 |

**Full-scale stress test.** In 3× Quality at 100% Flow Scale, the same mountain drive took 4.416 → 4.596 ms at 1440p and 9.288 → 9.656 ms when upscaled to 4K. We forced 100% for this test. At 4K, MAKO normally reduces an 80% setting to about 53% to limit GPU cost.

### How we tested

**Steady 2×.** Each row gives equal weight to three one-second gameplay clips. The camera turns at 30° per second in mostly dimly lit areas. Two clips include the game’s on-screen interface. We captured the same routes without frame generation at 2560×1440 and resized those frames to 1280×800 for the smaller test.

We used 120 FPS recordings for the 30 and 60 FPS inputs and separate 90 FPS recordings for 45 FPS. We compared each generated frame with the original at the exact midpoint, scoring 810 frames per version. Adaptive requests the same number of frames while it holds 2×. These fixed 2× tests do not measure Adaptive’s frame pacing or transitions.

**Driving tests.** We used rendered sequences at 120 FPS. We supplied 60, 40, 30 and 24 FPS as inputs for 2×, 3×, 4× and 5× respectively, holding back the intervening frames for scoring. We resized the street drive from 960×540 to 1280×800 and rendered the mountain drive at 2560×1440. We scored 652 generated frames per version across the two drives.

**GPU measurements.** The original V1.30 card used still images for its main GPU table. We retested both versions on the same moving clips under Linux with an AMD Steam Machine (RADV NAVI33), automatic GPU clocks, 8-bit SDR and half-precision storage. We alternated the order of the versions across three rounds, each with two warm-up passes and three timed passes. We calculated percentage changes before rounding. Small differences can vary between runs. The timings exclude game rendering and display. The FPS figures describe the replay schedule. Steam Deck and live game performance can differ.

Colour error is the mean absolute difference across the red, green and blue channels. We count a false edge where the generated image has a brightness gradient of at least 20 levels per pixel and the original varies by at most six levels in the surrounding 3×3 pixels. The 55-scene comparison covers 2× to 4×. We tested 5× on the two drives.

### Repeating details and numerical checks

The roof tests show V1.30 → V1.33. The final row compares V1.33 with an independent implementation.

| Benchmark | Setting | Metric | Result | Notes |
| --- | --- | --- | --- | --- |
| Roof jump | 3× Quality, 720p, 100% Flow Scale | Change in brightness error at the same roof points | 6.84 → 4.90 | The error fluctuated 28.4% less. We measured the root mean square of the changes. |
| Sudden reversal | 3× Quality, 720p, 100% Flow Scale | Share of large brightness error changes | 0.397% → 0.520% | More tracked points changed by at least 24 levels. A fast reversal can still cause flicker. |
| V1.33 numerical check | Six tests per precision | Largest peak / mean RGB error on a 0–1 scale | Full precision 0.37233 / 0.000280. Half storage 0.56564 / 0.038919. | Both exceeded the strict tolerances against the independent implementation. This check measures agreement between implementations. |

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

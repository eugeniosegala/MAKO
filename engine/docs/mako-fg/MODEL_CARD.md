<p align="center"><img src="mako-fg-banner.webp" width="100%" alt="MAKO FG: video frame interpolation model" /></p>

# MAKO FG V1.34

**Model card · Version V1.34 (1.34)**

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

MAKO FG is a fast, memory-efficient, open-weight frame-generation (video frame interpolation) model for games. It uses the GPU to generate frames between consecutive real frames in [**MAKO**](https://github.com/eugeniosegala/MAKO), the free, open-source graphics layer for frame generation, scaling and shaders. **At 3×, two generated frames share one motion estimate**, so 30 FPS can become 90 FPS or 40 FPS can become 120 FPS when the game, GPU and display can keep up. MAKO FG also supports 2×, 4× and other schedules, including Adaptive frame generation.

Flow Scale sets the resolution used to analyse motion. MAKO FG Mode controls how often the model estimates motion from scratch. MAKO defaults to Balanced at 80% Flow Scale. Reusing motion saves GPU time but can add artifacts when motion changes quickly. A separate stage preserves static HUD text and crosshairs.

The model has 211 learned parameters (under 1 KB of weights). The runtime reuses GPU buffers, and working memory depends on resolution and how many frames it generates per pair.

MAKO FG is a free, non-commercial research project. Training used motion supervision from the open-source Practical-RIFE 4.25 lite model. The weights and GPU shaders are available for non-commercial research and education. The project distributes a prebuilt runtime and keeps its model, runtime and training source code private.

### What's new in V1.34

- **Fewer edge streaks in fast turns.** When the camera turns quickly, fewer dark horizontal streaks appear along the sides of the screen, most noticeably in dark scenes.
- **Fewer bright patches** around moving characters at low frame rates in SDR games.
- **Faster 2× Quality turns at low frame rates.** In SDR games running at about 20 to 38 FPS, such as 30 to 60 FPS, 2× Quality can now save GPU time during steady turns with a mapped camera stick. When you release the stick or reverse direction, MAKO FG estimates motion from scratch.
- **Steadier stops in Extra Performance.** In SDR games at 2× and 3×, Extra Performance checks for sudden stops after fast camera pans to reduce background wobble, even without mapped controls.

These changes apply on SteamOS and Linux.

## Intended use

MAKO FG generates intermediate frames for smoother motion. You can use it with MAKO or run it independently through Vulkan on Linux and SteamOS or Metal on Apple Silicon Macs.

### Target devices

MAKO FG targets Steam Deck, other PC handhelds, Steam Machine and desktop Vulkan GPUs on SteamOS and Linux. A game holding 30 FPS can target 60 FPS at 2×, 90 FPS at 3× or 120 FPS at 4× if the GPU and display can keep up. At 60 real FPS, 2× targets 120 FPS.

The GPU timings below come from an AMD Steam Machine. Actual frame rates on Steam Deck depend on the game, GPU load, display refresh rate and frame generation settings.

On macOS, the Metal runtime was tested offscreen on an M3 Pro (macOS 27.2.1) against the Linux runtime on 133 generated frames; some moving images differ in pixel values. Live gameplay, frame pacing and HDR display output are untested on macOS, and the gaming results below were measured on Linux.

On macOS, the Metal runtime still runs MAKO FG V1.30; the V1.34 changes apply to Linux and SteamOS.

### Out of scope

Commercial use; medical or safety-critical imaging.

Generated frames are estimates and may contain artifacts. They should not be relied on as an exact visual record of an event.

## How to use

### In MAKO

1. Install [MAKO](https://github.com/eugeniosegala/MAKO) on SteamOS or Linux. MAKO FG is included.
2. Open the game’s profile in MAKO Decky or the MAKO app. Select **MAKO FG** as the frame generation model.
3. Start with **Balanced** and **80% Flow Scale**. Choose **Fixed** for a multiplier such as 2× or 4×, **Adaptive** to adjust it during play, or **Partitioned** to choose the real FPS and have MAKO fill in the rest up to the display or Steam limit.
4. Optionally map Camera Control and Movement Control so MAKO FG can respond to changes in direction. The game still receives those inputs.
5. Try **Motion Boost** if turns feel uneven, especially when the game runs below 45 real FPS. Use the slider to choose **Off** (default), **Medium**, **Strong** or **Extreme**. Change it during play without mapping a control. Higher settings soften more moving detail. It does not raise the source frame rate or reduce input latency.
6. If you changed the model, restart the game. Look for `fg-model selected=` in the MAKO log to check which version loaded.

### Outside MAKO

You can run MAKO FG on Linux and SteamOS by launching `mako-fg-host` as a separate process. This lets your app request intermediate frames without linking the MAKO FG library.

1. **Start the host.** Have your app launch `runtime/x64/bin/mako-fg-host` from the [MAKO FG release](https://huggingface.co/eugeniosegala/MAKO-FG). Pass the path to the `model/` directory as its first argument and one end of a Unix `SOCK_SEQPACKET` socket pair as file descriptor 3.
2. **Share the images.** Send `Hello` to check the [protocol version](https://github.com/eugeniosegala/MAKO/blob/main/engine/mako-backend/src/mako_fg_protocol.hpp). Use `Open` to pass file descriptors for one end of a second socket pair, two Vulkan input images, a timeline semaphore and the output images.
3. **Request intermediate frames.** Alternate between the two input images. After writing each real frame, signal the semaphore and send `Schedule` over the second socket. Starting with the second frame, include the times you want between the two frames. Wait for the host to signal that each output is ready before displaying it.

On hosts with Motion Boost support, set `Schedule`’s `width` field on each batch to 0 (Off), 1 (Medium), 2 (Strong) or 3 (Extreme). In `Open`, this field still means image width. The second Schedule reply word echoes the accepted level. Earlier protocol 3 hosts ignore the setting and return zero.

For a working example, see how [MAKO Renderer](https://github.com/eugeniosegala/MAKO/blob/main/engine/mako-backend/src/mako_fg.cpp) starts the host and requests frames. The Renderer keeps its GPL licence and MAKO FG keeps its own. Check that your app’s licence allows this arrangement.

- **Model.** Credit “MAKO FG by Eugenio Segala”, link to [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/) and say whether you changed the model.
- **Prebuilt runtime.** Show “MAKO FG” where users select the model or enable frame generation. Ship the runtime unmodified and free of charge with MAKO FG’s [`LICENSE`](LICENSE) and third-party notices.

Both runtimes take two real frames and an ordered list of intermediate times. A midpoint at 0.5 gives 2× frame generation. Times of 0.25, 0.5 and 0.75 give 4×.

With a helper that supports **Motion Boost**, choose Off (default), Medium, Strong or Extreme per batch. It can make turns look smoother, especially when the game runs below 45 real FPS. Higher levels soften more moving detail. Motion Boost is independent of MAKO’s Camera Control and Movement Control. The Metal helper does not accept mapped controls. Earlier macOS builds lack Motion Boost. The measurements below do not cover this option.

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

### GPU timing

We measured average GPU time per generated frame on an **AMD Steam Machine** at a fixed **2×** with **80% Flow Scale**.

<table width="100%">
  <thead>
    <tr>
      <th width="500">Resolution</th>
      <th width="900">Mode</th>
      <th width="1300" align="right">V1.33 (ms/<wbr />frame)</th>
      <th width="1300" align="right">V1.34 (ms/<wbr />frame)</th>
    </tr>
  </thead>
  <tbody>
    <tr><td>800p</td><td>Quality</td><td align="right">0.760</td><td align="right">0.773</td></tr>
    <tr><td>800p</td><td>Balanced</td><td align="right">0.630</td><td align="right">0.624</td></tr>
    <tr><td>800p</td><td>Performance</td><td align="right">0.586</td><td align="right">0.597</td></tr>
    <tr><td>800p</td><td>Extra Performance</td><td align="right">0.475</td><td align="right">0.483</td></tr>
    <tr><td>1440p</td><td>Quality</td><td align="right">2.083</td><td align="right">2.149</td></tr>
    <tr><td>1440p</td><td>Balanced</td><td align="right">1.771</td><td align="right">1.825</td></tr>
    <tr><td>1440p</td><td>Performance</td><td align="right">1.702</td><td align="right">1.757</td></tr>
    <tr><td>1440p</td><td>Extra Performance</td><td align="right">1.429</td><td align="right">1.443</td></tr>
  </tbody>
</table>

### Quality

<table width="100%">
  <thead>
    <tr>
      <th width="1600">Image quality (720p, Balanced, 80% Flow Scale)</th>
      <th width="800" align="right">V1.33</th>
      <th width="800" align="right">V1.34</th>
      <th width="800" align="right">Change</th>
    </tr>
  </thead>
  <tbody>
    <tr><td>Ghost outline pixels (2×)</td><td align="right">4,692</td><td align="right">4,880</td><td align="right">+4.0%</td></tr>
    <tr><td>Whole-frame RGB MAE (2×)</td><td align="right">4.005</td><td align="right">4.004</td><td align="right">-0.0%</td></tr>
    <tr><td>Ghost outline pixels (3×)</td><td align="right">8,291</td><td align="right">8,352</td><td align="right">+0.7%</td></tr>
    <tr><td>Whole-frame RGB MAE (3×)</td><td align="right">4.993</td><td align="right">4.988</td><td align="right">-0.1%</td></tr>
    <tr><td>Ghost outline pixels (4×)</td><td align="right">13,722</td><td align="right">13,989</td><td align="right">+1.9%</td></tr>
    <tr><td>Whole-frame RGB MAE (4×)</td><td align="right">6.189</td><td align="right">6.190</td><td align="right">+0.0%</td></tr>
    <tr><td>Ghost outline pixels (all)</td><td align="right">26,705</td><td align="right">27,221</td><td align="right">+1.9%</td></tr>
    <tr><td>Whole-frame RGB MAE (all)</td><td align="right">5.224</td><td align="right">5.222</td><td align="right">-0.0%</td></tr>
    <tr><td>Player RGB MAE (all)</td><td align="right">3.151</td><td align="right">3.143</td><td align="right">-0.3%</td></tr>
    <tr><td>HUD RGB MAE (all)</td><td align="right">3.713</td><td align="right">3.716</td><td align="right">+0.1%</td></tr>
  </tbody>
</table>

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

MAKO FG learned from X4K1000FPS, the 4K, 1000 FPS video dataset created by Hyeonjun Sim, Jihyong Oh and Munchurl Kim at KAIST (Korea Advanced Institute of Science and Technology) for their paper XVFI: eXtreme Video Frame Interpolation, an oral presentation at ICCV. MAKO FG also learned from REDS, created by Seungjun Nah and colleagues for the NTIRE challenge, and the motion it trained with was distilled from Practical-RIFE by Zhewei Huang and colleagues. These acknowledgements do not mean that the authors or their institutions endorse MAKO FG.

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

MAKO FG V1.34 leaves fewer dark streaks at the screen edges during fast camera turns and helps reduce bright patches around moving characters at low frame rates. In SDR games on SteamOS and Linux, 2× Quality can save GPU time during steady turns at low frame rates with a mapped camera stick. Extra Performance helps reduce wobble after sudden camera stops at 2× and 3×.

## Files and integrity

- `model/`: the model, `weights.bin`, `ops.spv`, `transport.spv`, `mixture.spv` (the weights and the GPU shaders), under the licence above.
- `runtime/x64/` and `runtime/x86/`: the prebuilt MAKO FG runtime for 64-bit and 32-bit Linux: the library `lib/libmako-fg-runtime.a` with its headers in `include/`, and for x64 `bin/mako-fg-host`, the program MAKO runs for 32-bit and 64-bit games; `runtime/RUNTIME.json` records how it was built and `runtime/THIRD_PARTY_NOTICES` holds the licences of the third-party software it contains.
- `LICENSE`: the licence terms of the model and the runtime library.
- `MANIFEST.json` lists every published file with its SHA-256 hash, the licence, the distribution category and the release-rights status.
- Runtime: MAKO builds with MAKO FG support (package protocol `mako-fg-external-v1`), SDR (8-bit or high precision) and HDR (HDR10 or scRGB) input, Flow Scale 25% to 100%, at most 8,192 pixels per axis and 8,294,400 pixels in total.

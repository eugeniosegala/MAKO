# MAKO third-party notices

This document supplements [LICENSE.md](LICENSE.md). It identifies third-party material distributed with MAKO and proprietary software that MAKO can use but does not distribute. Each third-party copyright, license, and trademark remains with its owner.

## Lossless Scaling is not distributed by MAKO

MAKO is an independent open-source project. MAKO source archives, MAKO Renderer packages, MAKO Decky packages, Flatpak extensions, and the MAKO website do not contain or distribute Lossless Scaling, `Lossless.dll`, or extracted LS1 or LSFG model and shader payloads.

MAKO FG, the default frame generation model, and the open MAKO Scaler, the default scaling method, work without Lossless Scaling. A user who opts into the Lossless Scaling frame generation model (LSFG) or LS1 scaling must independently obtain a lawful copy of Lossless Scaling and select or permit discovery of its locally installed `Lossless.dll`. The user is responsible for complying with the terms and law applicable to that copy. MAKO grants no license or other rights in Lossless Scaling or its proprietary resources.

MAKO Renderer reads the user-supplied local DLL at runtime for LSFG or LS1. It may translate shaders for Vulkan or, in experimental builds, convert eligible LSFG shader arithmetic from FP32 to FP16. Extracted and transformed shaders stay in process memory. To speed up later launches, MAKO and the GPU driver may cache compiled pipelines on the user's machine. That data is specific to the user's GPU and driver, and MAKO does not upload or package it. MAKO does not install, upload, package, or alter the DLL, or save extracted shaders as standalone files.

Lossless Scaling, LS1, and LSFG are used descriptively and remain the property of their respective owner. MAKO is not affiliated with or endorsed by Lossless Scaling.

## MAKO FG program and model

MAKO FG, the default frame generation model, runs in a separate program. Packages carry its `mako-fg-host` program and model files in `mako-fg/` beside the 64-bit Renderer library. The Renderer starts the program and exchanges frames and socket messages with it; it links no MAKO FG code. MAKO Renderer remains GPL-3.0-or-later. Distribution of MAKO FG under separate terms relies on the programs being independent works; process separation alone does not settle that question, as the [GNU licensing FAQ](https://www.gnu.org/licenses/gpl-faq.en.html#MereAggregation) explains.

The release identifies the model files as Creative Commons Attribution-NonCommercial 4.0 International (CC BY-NC 4.0). Its `LICENSE` also passes on X4K1000FPS's "non-commercial research and educational use only" condition. That additional condition is narrower than ordinary non-commercial use; the complete release terms, rather than the CC identifier alone, describe the stated permission. The program is published in binary form under its own non-commercial terms and contains ncnn and glslang. The release's `LICENSE` and `THIRD_PARTY_NOTICES`, with the full ncnn and glslang licences, are installed with every Renderer package under `share/doc/mako-render/mako-fg/`. The [model card](engine/docs/mako-fg/MODEL_CARD.md) describes the model, its training data and its terms.

## Incorporated Renderer and Decky source

The complete notices for the original Decky LSFG-VK plugin, the GPL-3.0-or-later lsfg-vk version 2 Renderer lineage, toml++, Bjoern Hoehrmann's UTF-8 decoder, and Steam Deck Homebrew components are reproduced in [LICENSE.md](LICENSE.md).

### lsfg-vk Renderer provenance

MAKO Renderer descends directly from PancakeTAS's GPL-3.0-or-later lsfg-vk version 2 tree at upstream commit [`8b0da2661c6f3473a7fccc8ba643880050e71642`](https://github.com/PancakeTAS/lsfg-vk/commit/8b0da2661c6f3473a7fccc8ba643880050e71642). MAKO's experimental predecessor carried that baseline to `v2.0.0-dev28-experimental.25` at [`276030d4925c40038a61ecd66bd49ce777faec8c`](https://github.com/eugeniosegala/lsfg-vk-experimental/commit/276030d4925c40038a61ecd66bd49ce777faec8c), and that Renderer lineage entered this monorepo in [`8ed1cdbe7f5496fade8ad01d85ac3d671957fcac`](https://github.com/eugeniosegala/MAKO/commit/8ed1cdbe7f5496fade8ad01d85ac3d671957fcac).

Copyright in the incorporated portions remains with the respective lsfg-vk copyright holders. The incorporated source files identify themselves as `GPL-3.0-or-later`, and MAKO remains distributed under that license. The MIT License used for lsfg-vk version 1 does not describe MAKO Renderer's version 2 lineage.

## SMAA for Cross12

Cross12 + SMAA uses the reference SMAA algorithm and lookup textures from [iryoku/smaa at commit `71c806a838bdd7d517df19192a20f0c61b3ca29d`](https://github.com/iryoku/smaa/tree/71c806a838bdd7d517df19192a20f0c61b3ca29d), under the following terms:

> Copyright (C) 2013 Jorge Jimenez (jorge@iryoku.com)
> Copyright (C) 2013 Jose I. Echevarria (joseignacioechevarria@gmail.com)
> Copyright (C) 2013 Belen Masia (bmasia@unizar.es)
> Copyright (C) 2013 Fernando Navarro (fernandn@microsoft.com)
> Copyright (C) 2013 Diego Gutierrez (diegog@unizar.es)
>
> Permission is hereby granted, free of charge, to any person obtaining a copy this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software. As clarification, there is no requirement that the copyright notice and permission be included in binary distributions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## Gamescope surface protocol

[`engine/gamescope-compatibility.json`](engine/gamescope-compatibility.json) owns the protocol revision/hash and compatibility review record; [ongoing maintenance](MAINTENANCE.md) describes how to update it alongside this notice.

MAKO Renderer's optional scaling surface adapter declares the association, swapchain feedback, HDR and version-one/version-two presentation timing requests and events from Valve's [Gamescope swapchain protocol at commit `2b5cf191d1047d6895516a834de8a72ac1c342f3`](https://github.com/ValveSoftware/gamescope/blob/2b5cf191d1047d6895516a834de8a72ac1c342f3/protocol/gamescope-swapchain.xml). This protocol material carries the following MIT notice:

Copyright © 2023 Joshua Ashton for Valve Software

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice (including the next paragraph) shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## Experimental LSFG FP16 optimizer

The optional native FP16 experiment statically links official [SPIRV-Tools at commit `33e02568181e3312f49a3cf33df470bf96ef293a`](https://github.com/KhronosGroup/SPIRV-Tools/tree/33e02568181e3312f49a3cf33df470bf96ef293a), copyright © 2015–2025 The Khronos Group Inc. and its contributors, under the Apache License 2.0. Its generated tables use [SPIRV-Headers at commit `2a611a970fdbc41ac2e3e328802aed9985352dca`](https://github.com/KhronosGroup/SPIRV-Headers/tree/2a611a970fdbc41ac2e3e328802aed9985352dca), under the Khronos permissive terms recorded in that repository. The experimental CMake install includes their complete license files under `share/doc/mako-render/spirv-tools/` and `share/doc/mako-render/spirv-headers/`. The checksum-pinned source preparation is owned by `engine/scripts/prepare-lsfg-fp16-tools.sh`; ordinary builds do not include this optimizer. Neither this dependency nor conversion redistributes Lossless Scaling resources.

## Bundled vkBasalt Vulkan layer

MAKO Renderer native archives and Flatpak extensions include 64-bit and 32-bit vkBasalt libraries from [MAKO's maintained fork](https://github.com/eugeniosegala/vkBasalt), based on [upstream vkBasalt](https://github.com/DadSchoorse/vkBasalt). [`engine/vkbasalt-release.json`](engine/vkbasalt-release.json) records the current release tag, source and upstream commits, immutable asset URL, and checksum used by packaging.

vkBasalt is copyright © 2019–2022 Georg Lehmann and is distributed under the zlib License. Its bundled ReShade shader headers are copyright © 2014 Patrick Mours and distributed under the BSD 3-Clause License. MAKO packages the complete notices as `share/doc/mako-render/vkbasalt/LICENSE` and `share/doc/mako-render/vkbasalt/RESHade-LICENSE.md`, plus exact source provenance and the MAKO pin. Those files remain part of every archive and runtime extension containing vkBasalt.

## Bundled vkBasalt shader presets

MAKO Renderer and MAKO Decky include `Vibrance.fx`, `Curves.fx`, `Technicolor.fx`, `Sepia.fx`, `Monochrome.fx`, `Vignette.fx`, `FakeHDR.fx`, `Technicolor2.fx`, `DPX.fx`, `FilmGrain.fx`, `Cartoon.fx`, `Nostalgia.fx`, and `ChromaticAberration.fx` derived from [CeeJayDK/SweetFX commit `407c11562950195c1b45461fbb59f4bd6bbe7ba4`](https://github.com/CeeJayDK/SweetFX/commit/407c11562950195c1b45461fbb59f4bd6bbe7ba4) and distributed under that repository's MIT License. Upstream author credits remain in the source files. MAKO replaces the shaders' `ReShadeUI.fxh` UI macros with equivalent explicit annotations. Defaults and algorithms are otherwise unchanged except for the bounded FakeHDR sampling optimization documented in [shader provenance](plugin/py_modules/mako_plugin/vkbasalt_shaders/SOURCE.md).

`Colourfulness.fx` is copied from [crosire/reshade-shaders commit `4fee10cdac28f0a6d4fa5ddd778faf0016ab7b91`](https://github.com/crosire/reshade-shaders/commit/4fee10cdac28f0a6d4fa5ddd778faf0016ab7b91). It is copyright © 2016–2018 bacondither and is redistributed under the permissive BSD-style terms preserved in its header and in `LICENSE-Colourfulness`. MAKO changes only the optional `ReShadeUI.fxh` UI annotation macro. `BleachBypass.fx` and `Noir.fx` are original MAKO GPL-3.0-or-later shaders.

MAKO also includes `ReShade.fxh` from [crosire/reshade-shaders `slim` commit `6db142b4b1a05c764222e5b0bd9a644b7ccfe1dc`](https://github.com/crosire/reshade-shaders/commit/6db142b4b1a05c764222e5b0bd9a644b7ccfe1dc), which declares [CC0-1.0](https://creativecommons.org/publicdomain/zero/1.0/legalcode). MAKO's Clarity and Levels Plus are original GPL-3.0-or-later effects with comparable purposes to third-party effects, not redistributed copies. Exact provenance and complete SweetFX and Colourfulness license texts are kept with the canonical sources under `plugin/py_modules/mako_plugin/vkbasalt_shaders/` and installed with MAKO Renderer under `share/mako-render/vkbasalt-shaders/`.

## SMAA anti-aliasing

MAKO Scaler's optional anti-aliasing is a compute port of [SMAA at commit `71c806a838bdd7d517df19192a20f0c61b3ca29d`](https://github.com/iryoku/smaa/tree/71c806a838bdd7d517df19192a20f0c61b3ca29d) in [`engine/mako-render/src/shaders/smaa.comp`](engine/mako-render/src/shaders/smaa.comp). Its lookup tables in [`engine/mako-render/src/shaders/smaa_lookup_tables.hpp`](engine/mako-render/src/shaders/smaa_lookup_tables.hpp) are generated from that commit's `Textures/AreaTex.h` and `Textures/SearchTex.h` by [`engine/scripts/generate-smaa-lookup-tables.py`](engine/scripts/generate-smaa-lookup-tables.py), which keeps only the band SMAA 1x reads. Both files keep the upstream notice. The port's design takes nothing from iMMERSE or other SMAA variants. SMAA is distributed under the following terms:

> Copyright (C) 2013 Jorge Jimenez (jorge@iryoku.com)
>
> Copyright (C) 2013 Jose I. Echevarria (joseignacioechevarria@gmail.com)
>
> Copyright (C) 2013 Belen Masia (bmasia@unizar.es)
>
> Copyright (C) 2013 Fernando Navarro (fernandn@microsoft.com)
>
> Copyright (C) 2013 Diego Gutierrez (diegog@unizar.es)
>
> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software. As clarification, there is no requirement that the copyright notice and permission be included in binary distributions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## MAKO Overlay glyphs

MAKO Renderer embeds anti-aliased bitmap glyphs for the opt-in MAKO Overlay in [`engine/mako-render/src/overlay_font.hpp`](engine/mako-render/src/overlay_font.hpp). [`engine/scripts/generate-overlay-font.py`](engine/scripts/generate-overlay-font.py) rasterizes them from DejaVu Sans Mono at fixed pixel sizes and records the source font's SHA-256 in the generated header. DejaVu changes are in the public domain; the glyphs derive from Bitstream Vera, which is distributed under the following terms. The rasterized derivative is not named Bitstream or Vera, is not sold by itself, and no font file is distributed.

> Copyright (c) 2003 by Bitstream, Inc. All Rights Reserved. Bitstream Vera is a trademark of Bitstream, Inc.
>
> Permission is hereby granted, free of charge, to any person obtaining a copy of the fonts accompanying this license ("Fonts") and associated documentation files (the "Font Software"), to reproduce and distribute the Font Software, including without limitation the rights to use, copy, merge, publish, distribute, and/or sell copies of the Font Software, and to permit persons to whom the Font Software is furnished to do so, subject to the following conditions:
>
> The above copyright and trademark notices and this permission notice shall be included in all copies of one or more of the Font Software typefaces.
>
> The Font Software may be modified, altered, or added to, and in particular the designs of glyphs or characters in the Fonts may be modified and additional glyphs or characters may be added to the Fonts, only if the fonts are renamed to names not containing either the words "Bitstream" or the word "Vera".
>
> This License becomes null and void to the extent applicable to Fonts or Font Software that has been modified and is distributed under the "Bitstream Vera" names.
>
> The Font Software may be sold as part of a larger software package but no copy of one or more of the Font Software typefaces may be sold by itself.
>
> THE FONT SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO ANY WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF COPYRIGHT, PATENT, TRADEMARK, OR OTHER RIGHT. IN NO EVENT SHALL BITSTREAM OR THE GNOME FOUNDATION BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, INCLUDING ANY GENERAL, SPECIAL, INDIRECT, INCIDENTAL, OR CONSEQUENTIAL DAMAGES, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF THE USE OR INABILITY TO USE THE FONT SOFTWARE OR FROM OTHER DEALINGS IN THE FONT SOFTWARE.
>
> Except as contained in this notice, the names of Gnome, the Gnome Foundation, and Bitstream Inc., shall not be used in advertising or otherwise to promote the sale, use or other dealings in this Font Software without prior written authorization from the Gnome Foundation or Bitstream Inc., respectively. For further information, contact: fonts at gnome dot org.

## MAKO Decky frontend

MAKO Decky's compiled frontend includes the following third-party code and icon data. Declared dependencies are in `plugin/package.json`, and exact resolutions are in `plugin/pnpm-lock.yaml`. MAKO Decky packages include the upstream license files under `third_party_licenses/` and a frontend source map with the bundled dependency source content.

- **@decky/api**, Steam Deck Homebrew, GNU Lesser General Public License version 2.1. Source: <https://github.com/SteamDeckHomebrew/decky-frontend-lib>.
- **React Icons**, copyright 2018 kamijin_fanta, MIT License. Source: <https://github.com/react-icons/react-icons>.
- **tslib**, copyright Microsoft Corporation, 0BSD License. Source: <https://github.com/microsoft/tslib>.

React Icons retains the licenses of its source icon projects. MAKO Decky uses these packs:

- **Game Icons:** “Shark fin” by Delapouite, <https://game-icons.net/1x1/delapouite/shark-fin.html>, licensed under [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). MAKO uses the icon through React Icons and does not intentionally modify the artwork.
- **Font Awesome Free icons:** copyright Fonticons, Inc., licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Source and license information: <https://fontawesome.com/license/free>.
- **Feather icons:** copyright Cole Bemis, licensed under the MIT License. Source: <https://github.com/feathericons/feather>.
- **Remix Icon:** copyright Remix Design, licensed under the Apache License 2.0. Source: <https://github.com/Remix-Design/RemixIcon>.
- **Material Design icons:** copyright Google LLC, licensed under the Apache License 2.0. Source: <https://github.com/google/material-design-icons>.

The upstream React Icons license file shipped in MAKO Decky identifies these icon-pack licenses and their license locations.

## MAKO website

The deployed website includes notices for its shipped frontend dependencies in `third-party-notices.txt`. These include React, React DOM, Scheduler, React Server DOM Webpack, Next.js, Vinext, and Tailwind CSS under their respective MIT licenses. Build-only tools are not part of the deployed website unless their code is emitted into the production artifact.

GitHub, Discord, and Hugging Face names and glyphs on the website identify links to the corresponding services. They are trademarks of their respective owners and do not imply sponsorship or endorsement.

## Project artwork

MAKO's project artwork and the provenance limits recorded for it are documented in [ASSET_PROVENANCE.md](ASSET_PROVENANCE.md). Third-party brand assets are not relicensed by MAKO.

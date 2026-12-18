# Linux graphics stack and MAKO

Follow a Proton game from Steam’s launch options to the display. The [Renderer code map](RENDERER-ARCHITECTURE.md) identifies the source files at each MAKO boundary, and [WSI isolation](WSI-ISOLATION.md) explains how MAKO presents frames to Gamescope.

## The stack, from the outside in

This example follows a Proton game using Wine's X11 driver in Game Mode on AMD. The boxes show how launch and graphics components fit together. From the game (13), follow Direct3D calls out through the translation layer, Vulkan loader, and RADV.

```text
+- 1  SteamOS: the Linux operating system ---------------------------------------------------------+
| Linux kernel: amdgpu runs GPU work (DRM) and drives the screen (KMS).                            |
| SteamOS also ships Mesa's drivers, the Vulkan loader, Xwayland, Gamescope and KDE Plasma.        |
|                                                                                                  |
| +- 2  Game Mode session: Gamescope, a Wayland compositor --------------------------------------+ |
| | Owns the screen: combines windows and sets refresh, VRR, HDR and focus.                      | |
| | In Desktop Mode, KDE Plasma's KWin compositor takes this place.                              | |
| |                                                                                              | |
| | +- 3  Xwayland: the X11 server Gamescope runs ---------------------------------------------+ | |
| | | Steam and Proton games draw into X11 windows here.                                       | | |
| | |                                                                                          | | |
| | | +- 4  Steam client --------------------------------------------------------------------+ | | |
| | | | Library and Game Mode interface. Starts each game from its launch options.           | | | |
| | | | MAKO Decky adds its panel to Steam's Quick Access Menu through Decky Loader.         | | | |
| | | |                                                                                      | | | |
| | | | +- 5  MAKO launcher: mako-run %command% -------------------------------------------+ | | | |
| | | | | Sets the environment that loads MAKO's Vulkan layer, then runs Steam's command.  | | | | |
| | | | |                                                                                  | | | | |
| | | | | +- 6  Steam Linux Runtime: the container Proton runs in -----------------------+ | | | | |
| | | | | | Gives the game a stable set of Linux libraries.                              | | | | | |
| | | | | |                                                                              | | | | | |
| | | | | | +- 7  Proton: Valve's Windows compatibility tool, built on Wine -----------+ | | | | | |
| | | | | | | Wine provides the Windows APIs; the game's window becomes an X11 window. | | | | | | |
| | | | | | |                                                                          | | | | | | |
| | | | | | | +- 8  Game process: one running program -------------------------------+ | | | | | | |
| | | | | | | | Shells 9 to 12 are libraries between the game's code and the kernel. | | | | | | | |
| | | | | | | |                                                                      | | | | | | | |
| | | | | | | | +- 9  Mesa RADV: AMD's Vulkan driver ------------------------------+ | | | | | | | |
| | | | | | | | | Sends GPU work to the kernel and finished frames to Gamescope.   | | | | | | | | |
| | | | | | | | |                                                                  | | | | | | | | |
| | | | | | | | | +- 10 MAKO Renderer layer -------------------------------------+ | | | | | | | | |
| | | | | | | | | | Scaling, Frame Generation and pacing.                        | | | | | | | | | |
| | | | | | | | | | MAKO FG runs in a separate helper process, mako-fg-host.     | | | | | | | | | |
| | | | | | | | | |                                                              | | | | | | | | | |
| | | | | | | | | | +- 11 Vulkan loader: libvulkan.so.1 -----------------------+ | | | | | | | | | |
| | | | | | | | | | | Chains layers in front of the driver.                    | | | | | | | | | | |
| | | | | | | | | | |                                                          | | | | | | | | | | |
| | | | | | | | | | | +- 12 DXVK or VKD3D-Proton ----------------------------+ | | | | | | | | | | |
| | | | | | | | | | | | Proton's Direct3D-to-Vulkan translators.             | | | | | | | | | | | |
| | | | | | | | | | | |                                                      | | | | | | | | | | | |
| | | | | | | | | | | | +- 13 THE GAME ------------------------------------+ | | | | | | | | | | | |
| | | | | | | | | | | | | Draws each frame with Direct3D.                  | | | | | | | | | | | | |
| | | | | | | | | | | | +--------------------------------------------------+ | | | | | | | | | | | |
| | | | | | | | | | | +------------------------------------------------------+ | | | | | | | | | | |
| | | | | | | | | | +----------------------------------------------------------+ | | | | | | | | | |
| | | | | | | | | +--------------------------------------------------------------+ | | | | | | | | |
| | | | | | | | +------------------------------------------------------------------+ | | | | | | | |
| | | | | | | +----------------------------------------------------------------------+ | | | | | | |
| | | | | | +--------------------------------------------------------------------------+ | | | | | |
| | | | | +------------------------------------------------------------------------------+ | | | | |
| | | | +----------------------------------------------------------------------------------+ | | | |
| | | +--------------------------------------------------------------------------------------+ | | |
| | +------------------------------------------------------------------------------------------+ | |
| +----------------------------------------------------------------------------------------------+ |
+--------------------------------------------------------------------------------------------------+
```

MAKO appears in three shells, and its helper programs are listed under [MAKO's own pieces](#makos-own-pieces):

- **Shell 4:** MAKO Decky, the panel where you choose settings. It writes the profiles and the `mako-run` launcher.
- **Shell 5:** `mako-run`, the launcher that puts MAKO into the game.
- **Shell 10:** MAKO Renderer, the Vulkan layer that does the work while the game runs.

Shell 5 matters because a profile alone does not activate MAKO. The Vulkan loader decides which layers join when the game first starts Vulkan, so `mako-run` sets the environment before anything inside it runs: MAKO's private layer directory, `ENABLE_MAKO=1`, and switches that keep Gamescope's own Vulkan layer and other frame-generation layers out. [Default managed launch](WSI-ISOLATION.md#default-managed-launch) lists the exact variables. The resulting order is: `mako-run` first, then Steam's launch wrapper, the Steam Linux Runtime container, Proton, and the game.

## How a frame gets out

The launch path ends at the running game. The presentation path below follows its Vulkan calls, GPU work and completed images to the display.

```text
 13  THE GAME
       |  draws a frame with Direct3D
       v
 12  DXVK or VKD3D-Proton
       |  the same frame as Vulkan commands
       v
 11  Vulkan loader
       |  the finished frame, when the game presents it
       |  (drawing commands skip MAKO and go straight to 9)
       v
 10  MAKO Renderer layer
       |  can enlarge the frame and add generated frames, then paces each one
       v
  9  Mesa RADV driver --- GPU work ---> 1  Linux kernel (DRM) ---> GPU
       |
       |  finished frames: generated ones first, then the real one
       v
  3  Xwayland, or with Scaling or HDR, MAKO's private Wayland connection straight to 2
       |
       v
  2  Gamescope composites or directly presents frames for scanout
       |
       v
  1  Linux kernel (KMS) ---> screen
```

This sequence shows ordered Frame Generation with scaling before generation and MAKO-owned presentation timestamps. On other paths, queue order or the application's own timing governs presentation. Above the [pre-generation scaling threshold](SCALING.md#pipeline-placement), MAKO scales each delivered frame after generation. Generated frames are presented before the new real frame in this sequence.

```mermaid
sequenceDiagram
    autonumber
    participant Game as Game, DXVK or VKD3D-Proton
    participant Layer as MAKO Renderer layer
    participant FG as FG backend<br/>mako-fg-host or LSFG
    participant GPU as RADV and GPU
    participant Comp as Gamescope
    participant Screen as Display
    Game->>GPU: Draw frame N, bypassing MAKO
    Game->>Layer: vkQueuePresentKHR for frame N
    opt Scaling enabled
        Layer->>GPU: Enlarge frame N to the output size
    end
    Layer->>FG: Generate frames between N-1 and N
    FG->>GPU: Run the model on shared GPU images
    loop Each generated frame
        Layer->>Comp: Present a generated frame with its own target time
    end
    Layer->>Comp: Present real frame N
    Note over Layer,Comp: Presents travel through the driver,<br/>via Xwayland or MAKO's private Gamescope connection
    Comp->>Screen: Select a frame for scanout
    Comp-->>Layer: Refresh, VRR, focus, and timing feedback
    Layer-->>Game: Return, after pacing to any frame cap
```

The [Frame Generation mode](CONFIGURATION.md#frame-generation) determines how many frames MAKO requests. Fixed uses the selected multiplier, subject to the display budget. Adaptive varies generation toward a target FPS up to a maximum multiplier. [Partitioned](ADAPTIVE-VALIDATION.md#real-frame-limits-and-partitioned) caps real FPS and fills the available output rate up to the saved multiplier. A lower Steam frame limit can leave no room for generated frames.

[Spatial scaling](SCALING.md) explains how MAKO chooses the output size. The [lifecycle guide](LIFECYCLE.md) follows a swapchain from creation to retirement.

## Variations

The drawing shows a Proton game in Game Mode. Other cases swap or remove shells:

- **Desktop Mode:** KDE Plasma uses KWin in shell 2. A Plasma Wayland session uses Xwayland for X11 clients; a Plasma X11 session uses an X server directly. MAKO still works as a Vulkan layer, but without Gamescope it has no private Wayland connection, HDR, live refresh and VRR feedback, or Steam focus feedback. For X11 games, MAKO reads the display's refresh rate through RandR when the swapchain is created. MAKO Decky's panel exists only in Game Mode; the Qt app from the standalone Renderer archive edits the same profiles.
- **Native Linux game:** shells 7 and 12 disappear, and shell 6 appears only when Steam runs the game in a runtime container. The game calls Vulkan itself, or uses OpenGL, which MAKO reaches only through its optional Zink setting. A native Wayland game skips Xwayland in shell 3.
- **Standalone Renderer:** `mako-launch` replaces `mako-run` in shell 5, and the Qt app takes MAKO Decky's place as the settings tool.
- **Heroic and Lutris:** the launcher takes Steam's place in shell 4, and `mako-run` becomes its per-game wrapper or command prefix in shell 5. See [launcher setup](../../plugin/docs/LAUNCHERS.md).
- **Flatpak apps such as Heroic, Lutris, or emulators:** a Flatpak sandbox wraps the app and its games with its own runtime libraries, so the game cannot see the host's copy of MAKO. The matching MAKO Flatpak extension supplies the layer inside the sandbox. In Decky, **Flatpak Setup** prepares the app. Heroic and Lutris use per-game wrappers, while emulator preparation applies app-wide. See [launcher setup](../../plugin/docs/LAUNCHERS.md), or the [Flatpak guide](FLATPAK-GUIDE.md) for standalone use.
- **Optional layers:** vkBasalt for Shaders, MangoHud, and the Gamescope WSI option add Vulkan layers next to shell 10. A layer between MAKO and the driver sees every output frame, generated ones included; a layer between the game and MAKO sees only real frames. That is why Shaders sit below MAKO and why MangoHud's position decides what its counter reports. [WSI isolation](WSI-ISOLATION.md#full-wsi-admission-and-layer-order) owns the order, and [MangoHud frame counting](LAYER-CHAINING.md#mangohud-frame-counting) explains the MangoHud choice.

## Who is who

Rows follow the drawing from the outside in.

| Shell | Component | What it is | Where MAKO meets it |
| --- | --- | --- | --- |
| 1 | **Linux** | The kernel: processes, memory, files, and device drivers. "Linux" often also names the whole operating system built around it. | MAKO is ordinary user-space software and needs no kernel module. |
| 1 | **SteamOS** | Valve's Arch-based Linux distribution for Steam Deck and Steam Machine. Its read-only system image provides the kernel, Mesa, the Vulkan loader, Xwayland, Gamescope, KDE Plasma, and Steam's bootstrap. | MAKO leaves the system image untouched: the Renderer installs per user under `~/.local`, and MAKO Decky under Decky's `~/homebrew/plugins/Mako`. |
| 1 | **amdgpu DRM and KMS** | The kernel's AMD GPU driver. DRM manages GPU memory and runs submitted work; KMS (kernel mode setting) programs display modes, VRR, and scanout. | Only indirectly. MAKO's GPU work uses the same driver as the game, and only the compositor drives KMS. |
| 2 | **Wayland** | The modern window-system protocol. The compositor is the display server, and programs hand it finished images. | MAKO's private Gamescope connection uses Wayland for Scaling and HDR. |
| 2 | **Gamescope** | Valve's Wayland compositor for Game Mode. It runs Xwayland for Steam and games, combines windows with the GPU, sends a single fullscreen game straight to the screen when it can, and owns refresh, VRR, HDR output, and focus. It can also run nested as a window on a desktop. | MAKO reads its refresh, VRR, focus, and HDR state and uses its `gamescope_swapchain` protocol through the private connection. MAKO never installs or pins Gamescope. |
| 2 | **KDE Plasma and KWin** | SteamOS Desktop Mode. KWin is Plasma's compositor; in a Wayland session, Xwayland serves X11 programs. | MAKO works here as an ordinary Vulkan layer, without Gamescope's feedback or the private connection. |
| 3 | **X11** | A Linux window-system protocol. An X server owns the windows, and clients draw into them. | MAKO sees X11 Vulkan surfaces when Proton uses Wine's X11 driver. It also reads Gamescope's state from X11 root-window properties. |
| 3 | **Xwayland** | An X11 server that runs as a client of a Wayland compositor, so X11 programs keep working under Wayland. | Proton windows using Wine’s X11 driver reach Gamescope or a Wayland desktop compositor through Xwayland. |
| 4 | **Steam client** | Valve's launcher. In Game Mode its interface runs inside Gamescope. It starts each game from the command in its launch options. | The [MAKO Decky launch option](../../plugin/README.md#install-and-use) runs `mako-run` before Steam’s game command. |
| 4 | **Decky Loader** | A plugin loader that adds panels to Steam's Game Mode Quick Access Menu. A plugin can also run a Python backend. | Hosts MAKO Decky and its Python backend. |
| 6 | **Steam Linux Runtime** | Modern Proton releases use Steam's `pressure-vessel` container runtimes for a stable set of Linux libraries. A game's Vulkan loader can come from that runtime. See [Valve's Steam Runtime guide](https://github.com/ValveSoftware/steam-runtime#readme). | The launcher environment passes into the container. Older runtime loaders treat implicit layers differently. See [default managed launch](WSI-ISOLATION.md#default-managed-launch). |
| 7 | **Proton** | Valve's compatibility tool for Windows games uses Wine with DXVK and VKD3D-Proton. | In this example MAKO sees Vulkan calls from a Wine game with an X11 window. The launchers apply a workaround for affected Proton 8 and 9 games. See [Wine offscreen windows](WSI-ISOLATION.md#wine-offscreen-windows). |
| 7 | **Wine** | A reimplementation of the Windows API on Linux. Its X11 driver creates real X11 windows, and its Vulkan support turns a Windows Vulkan surface into an X11 one. | Wine's window handling decides whether generated frames can be presented directly. |
| 9 | **Mesa and RADV** | Open-source user-space graphics drivers, loaded as libraries into each program. **RADV** implements Vulkan for AMD GPUs, **radeonsi** implements OpenGL, and **Zink** implements OpenGL on top of Vulkan. | RADV is the driver below MAKO. The optional **Zink** setting routes OpenGL games through Vulkan so MAKO can see them. |
| 9–12 | **Vulkan** | The low-level GPU API for drawing and compute. Its window-system integration (WSI), such as `VkSwapchainKHR` and `vkQueuePresentKHR`, hands finished images to X11 or Wayland. | MAKO works at that WSI boundary: swapchain creation and every present. |
| 10 | **Vulkan layer** | A library between the game and the driver that can intercept selected Vulkan calls. | MAKO Renderer is one. MAKO admits only a controlled set of others; see [isolation results](WSI-ISOLATION.md#isolation-results). |
| Beside 10 | **Gamescope WSI layer** | `VK_LAYER_FROG_gamescope_wsi`, Gamescope's own Vulkan layer, which converts a game's X11 window into a Gamescope Wayland surface. It is not the compositor in shell 2. | Kept out by default; admitted only by the per-profile **Gamescope WSI** option. See [compositor and Vulkan layer](WSI-ISOLATION.md#compositor-and-vulkan-layer). |
| Beside 10 | **vkBasalt and MangoHud** | Third-party Vulkan layers for post-processing shaders and a performance overlay. | MAKO bundles vkBasalt for **Shaders**; MangoHud is optional host software. See [optional graphics integrations](LAYER-CHAINING.md). |
| 11 | **Vulkan loader** | `libvulkan.so.1` finds drivers and layers through JSON manifests and chains them. See the [Vulkan Loader layer interface](https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderLayerInterface.md). | MAKO's launchers direct layer discovery to a private manifest directory. Implicit activation uses `ENABLE_MAKO=1` with the appropriate manifest. |
| 12 | **DXVK and VKD3D-Proton** | Translators from Direct3D 8–11 (DXVK) and Direct3D 12 (VKD3D-Proton) to Vulkan, shipped with Proton. | They are the Vulkan program MAKO sees. MAKO's HDR option sets `DXVK_HDR=1`; see [HDR pipeline](HDR-PIPELINE.md). |
| — | **Flatpak** | Sandboxed applications with their own runtime, such as `org.freedesktop.Platform`. Host Vulkan layers are invisible inside the sandbox. | Wraps a Flatpak app and its games. MAKO ships a matching runtime extension, and MAKO Decky's **Flatpak Setup** prepares each app; see the [Flatpak guide](FLATPAK-GUIDE.md). |
| — | **Lossless Scaling** | A Windows application whose `Lossless.dll` contains the LSFG frame generation and LS1 scaling models. | Optional. Shell 10 reads resources from a user-supplied copy at runtime; MAKO FG and MAKO Scaler do not need it. |

## MAKO's own pieces

| Component | Where it runs | What it does |
| --- | --- | --- |
| MAKO Decky | Shell 4: a React panel inside Steam's Game Mode interface and a Python backend in Decky Loader | Installs and updates the Renderer, edits profiles, generates `mako-run`, prepares Flatpak apps, and shows **Live Status**. See the [backend](../../plugin/docs/BACKEND-ARCHITECTURE.md) and [frontend](../../plugin/docs/FRONTEND-ARCHITECTURE.md) code maps. |
| `mako-run` and `mako-launch` | Shell 5, before Steam's launch wrapper and container | Set the layer environment and forward the game command and its arguments. |
| MAKO Renderer layer | Shell 10, inside each game process, with 64-bit and 32-bit builds | Scaling, Frame Generation, pacing, recovery, and the optional HDR path. It re-reads `~/.config/mako-render/conf.toml` while running, so live settings apply. It also writes the runtime status records that **Live Status** reads. |
| `mako-fg-host` | A separate 64-bit helper process the Renderer starts, using the game's GPU driver | Runs the MAKO FG model on GPU images shared with the game, taking requests over a local socket; see [MAKO FG](MAKO-FG.md#configuration-and-runtime-ownership). |
| LSFG and LS1 backends | Shell 10, inside the game process | Optional Lossless Scaling models built from a user-supplied `Lossless.dll`; see [Spatial scaling](SCALING.md). |
| `mako-ui` and `mako-cli` | Desktop app and command line | Standalone configuration, validation, benchmarks, and quality tools. |
| `mako-vrr-lease` | A detached helper in a transient systemd user service | Holds reversible Gamescope settings for one game: its VRR choice and Zink composition. See [Zink launch compatibility](WSI-ISOLATION.md#zink-launch-compatibility). |
| Flatpak runtime extension | Inside prepared Flatpak sandboxes | Supplies the same Renderer and MAKO FG program to Flatpak games, launchers, and emulators. |

## Common points of confusion

- **Gamescope runs throughout Game Mode.** The **Gamescope WSI** setting controls only the optional Vulkan layer in the game process.
- **WineD3D can take an OpenGL path.** For a game using WineD3D's OpenGL renderer, MAKO needs Zink to receive Vulkan calls.

## Where to read next

| Question | Guide |
| --- | --- |
| Which Renderer code owns a behavior? | [Renderer code map](RENDERER-ARCHITECTURE.md) |
| How does MAKO share presentation with Gamescope? | [WSI isolation](WSI-ISOLATION.md) |
| What happens from launch to shutdown? | [Lifecycle](LIFECYCLE.md) |
| How do Fixed and Adaptive choose generated frames? | [Adaptive validation](ADAPTIVE-VALIDATION.md) |
| How does spatial scaling choose sizes? | [Spatial scaling](SCALING.md) |
| How does HDR pass through Gamescope? | [HDR pipeline](HDR-PIPELINE.md) |
| Which other layers can join, and in what order? | [Optional graphics integrations](LAYER-CHAINING.md) |
| How do Flatpak apps get the layer? | [Flatpak guide](FLATPAK-GUIDE.md) |
| How does MAKO FG run outside the game? | [MAKO FG](MAKO-FG.md) |

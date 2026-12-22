# Native renderer

An optional second renderer for Windows. The normal one emulates the Xbox 360 GPU (Xenos). The native one reads the
title's draw calls before they become Xenos commands and draws them with Direct3D 12 through
[Plume](https://github.com/renderbag/plume).

It is experimental and off by default twice: the build leaves it out unless `R3HD_NATIVE_RENDERER=1` is set, and a build
that contains it still starts with the emulated renderer until the player chooses **PC Settings > Renderer > Native
(experimental)**.

## Why

Emulating the GPU costs CPU time in every frame: the title writes commands for hardware that is not there, and the
runtime parses and translates them. Measured in one scene (about 160 draws, 1280x720, no frame rate limit, both runs
without the `M2Enter` call at every function entry):

| | FPS | 1% low | CPU per frame |
|---|---|---|---|
| Native | 823 | 539 | 2.07 ms |
| Emulated | 611 | 400 | 4.01 ms |

One PC, one scene: take it as an indication, not as a general result.

## How a frame is drawn

1. **Hooks** (`src/guest_hooks.cpp`). The title fills its D3D device structure and calls one of a few draw functions.
   Whole-function hooks read the state from that structure. Vertices and indices are read at Present, because the title
   still writes to its buffers after it has called Draw.
2. **Shaders.** The title ships the HLSL source of its shaders in `psm/`. `port_game_shaders.py` converts them to shader
   model 6 during the build. At run time a shader object is recognized by its microcode. A shader that was not converted
   is replaced by a simple substitute and reported in the log.
3. **Renderer** (`src/renderer.cpp`). One thread draws the frame in the order of the title: shadow map, scene, SMAA in
   place of the title's MLAA, HUD, red correction, gamma curve. Ambient occlusion, if it is on, comes between the opaque
   and the blended part of the scene.
4. **Application** (`src/app_bridge.cpp`). A null GPU backend consumes the remaining commands of the title. The overlays
   of the runtime (PC Settings, console, notifications) are recorded on the UI thread and drawn on top.

The translated game code is not changed, so its pinned digest stays the same.

## Shader compilation

| Step | When | What |
|---|---|---|
| Conversion | build | `port_game_shaders.py` turns the title's HLSL into shader model 6 |
| DXC | build | HLSL to DXIL, embedded in `r3hd.exe` |
| Driver | before the first frame | one pipeline per combination of shaders, blending and depth state |

The driver compiles a pipeline for the graphics card, which took 30-60 ms each and up to 270 ms for a group. At their first
draw that is a visible stutter. So the renderer creates its pipelines at startup, and the title waits for it at its first
Present, before the first movie:

- `kSeenPipelines` in `src/pipelines.h`: combinations the title has used in the levels played so far,
- `cache/native_renderer_pipelines.txt`: what this player has used in addition,
- only at the first start with a driver version, to fill the cache of the driver, and released again:
  - `kLikelyPipelines`: combinations that the names of the shaders suggest,
  - each of these pairs of shaders with every blend mode that the title's code sets (`kBlendModes`),
  - every vertex shader with every pixel shader.

Compiling at the loading screen of a level would need the materials of the level. The title has so few shaders and states
that all of them can be compiled once instead.

A combination that is in none of them is still compiled at its first draw and then added to the player's list. When a longer
play session has added lines there, they belong into `kSeenPipelines`.

## Settings that change while the game runs

PC Settings (F4) applies *Rendering resolution*, *V-Sync* and *Ambient Occlusion* at once when this renderer draws, and
saves them as before. With the emulated renderer they still wait for the next start.

- `LiveSettings` and `SetLiveSetting` in `src/app_bridge.cpp` name these settings and hold their current values. The panel
  (`tools/m2_host/r3hd_pc_settings.h`) gets them as two callbacks and does not know the renderer.
- *Auto* follows the size of the window (`AutoResScale`), also when the player switches between window and fullscreen.
- V-Sync stays fixed with Frame Generation, which needs it for an even pace.
- *Frame Rate Limit* and *Frame Generation* choose at the start how the title's clock runs, and *Renderer* chooses the GPU
  backend, so they apply at the next start.

## Ambient occlusion

An addition, not part of the title, so it is off in all presets: **PC Settings > Ambient Occlusion**. The player chooses
between two methods, *Real-time* and *Baked*. The settings `plume_ao` (0 = off, 1-3 = real-time medium, high, ultra,
4 = baked) and `plume_ao_strength` (percent) of the runtime are in its
own overlay (`play.ps1 -DevOverlay`).

### Real-time

It uses XeGTAO by Intel (`third_party/xegtao`).

- **Input.** XeGTAO needs the depth and the projection. The title only gives the product of world, view and projection
  matrix, but for objects without scale the projection can be taken out of it (`SceneCamera`). The camera that most draws
  share is used. Without one (2D screens, movies) the effect is left out.
- **Normals** are made from the depth, because the title does not write any.
- **Place.** It is multiplied onto the scene after the last opaque draw. Glow, particles, soft fog layers and the HUD come
  later and stay as they are. Distance fog is part of the opaque draws, so the occlusion fades out with it.
- **No history.** XeGTAO is made for a renderer with temporal anti-aliasing, which averages its noise over several frames.
  Here the noise is the same in every frame, and its own denoiser left visible grain that crawled over the walls when the
  camera moved. So `R3Blur` in `r3_gtao.hlsl` replaces that denoiser: four passes of 16 pixels, weighted by the distance to
  the plane through the pixel. In a test on six captured frames, shifted by a few pixels, 30 % of the shaded pixels changed
  by more than 3 of 255 before, and 5 % now.
- **Radius.** 2.5 units of the title; Rayman is about 2 high.
- **Cost.** High at 2560x1440 takes 1.33 ms per frame on the test PC (GPU 0.87 -> 2.20 ms, 892 -> 393 FPS without a limit,
  189 draws). One PC, one scene. At 144 Hz a frame has 6.9 ms. With the denoiser of XeGTAO it was 0.96 ms.

### Baked

For graphics cards that have no time for the real-time effect. The shadows of a level are calculated once and only read
while playing.

1. `level_geometry.cpp` reads the static geometry from the level file of the player, as `tools/r3hd_level_scene.py` does.
2. `occlusion_bake.cpp` sends 128 rays from points on its surfaces, 0.45 units apart, on half of the processor's threads
   with the lowest priority. The first visit of a level takes some seconds; until then the picture is without shadows.
3. The result is a sparse grid in world coordinates (`occlusion_bake.h` describes it), 16 to 70 MB per level. It is kept in
   `cache/native_renderer_ao` and is made again when the level file or the method changes. **Private data, never share it.**
4. `r3_baked_ao.hlsl` takes the position in the world from the scene depth and reads the grid, in one pass.

Why a grid and not a light map: the title's meshes have no second set of texture coordinates, and its triangles are too
large for values per vertex (in typical scenes half of the area is in triangles with edges above 11 units). A grid needs no
change to the meshes or to the title's shaders.

- **Camera.** The pass needs view * projection in world coordinates. A static vertex buffer starts with the same bytes as
  its element in the level file (`MeshKey`), so the renderer knows which object a draw is and where it stands.
- **Moving objects.** Some objects of the level file move (doors, lifts). When a draw is not at the place in the file, the
  object is noted and the level is baked again without it. The list is saved with the result, so this happens once.
- **Cost.** 0.18 ms per frame at 2560x1440 on the test PC (GPU 0.90 -> 1.08 ms, 870 -> 749 FPS without a limit, 189 draws);
  real-time High in the same place 1.32 ms (391 FPS). Baking took 1 s for Intro_17 and 5.5 s for the map menu on 8 threads.
- **Strength.** Reach (2.5 units), falloff (even) and exponent (1.8) are fitted to the real-time effect on three captures
  of Intro_17: average darkening 6.2 % (real-time 5.7 %), contrast around edges 104 %. With the reach and falloff of
  XeGTAO the shadows were wide and pale, with 80 % of the contrast. Single places still differ: the real-time
  effect does not see what is outside the screen or behind something, the baked one does not see fine detail (0.5 units).
- **Limits.** Characters and moving objects have no shadow on the level, but the level darkens them. Fences and leaves
  (alpha test) neither cast nor count. Changes to the geometry by mods are not seen.

The light in the levels is baked into vertex colors and textures, and dark corners are often painted in already. The
occlusion comes on top of that.

## Decisions

| Decision | Reason |
|---|---|
| Hooks on whole functions, no `[[midasm_hook]]` | the translated code stays the same with and without the renderer |
| Raw vertices to the GPU, formats read in the shader | no conversion on the CPU; one path for all vertex declarations |
| Static arena for vertex buffers | level geometry is uploaded once and then only compared by hash |
| SMAA instead of the title's MLAA | successor by the same authors, made for current GPUs |
| Positions in double precision (`R3MulMVP`) | far from the world origin, overlays flickered against the geometry below them |
| Textures decoded on worker threads | the game thread only copies the bytes; a level load decodes many at once |
| Textures compared by a fingerprint | the title loads new textures over old ones at the same address |
| XeGTAO for ambient occlusion | works from depth alone, open source, and its compute passes fit Plume; the older ASSAO by Intel is its predecessor |
| Frame generation as pixel shader passes | same algorithm as `tools/g6p184_framegen_shaders_src.py`; it needs only what Plume offers |
| Substitute shaders and a log line for everything unknown | a missing part is visible in the log instead of only on the screen |

Some corrections of the emulated renderer are applied in its GPU backend or presenter, so the native one has its own
version of them: 16:10 for 2D elements, and the HD+ options *Correct HD Lighting Colors*, *Correct Charge Trail Colors* and *Separate
texture coordinates for two-layer effects*. The other HD+ options work in the title's code or at file reads.

## Building

`R3HD_GAME_DIR` is the extracted game (see [BUILDING.md](../BUILDING.md)).

```bat
set R3HD_GAME_DIR=C:\R3HD\data\content
python tools\native_renderer\build.py
```

`tools\build_milestone8.bat` builds it too, with `set R3HD_NATIVE_RENDERER=1`. It needs shader inputs and an FXC version
that are not in the public repository. `build.py` reads its steps from that file and replaces the four affected SDK
patches; its docstring lists them. The only known effect: the emulated renderer of such a build has no 1.5x scale.

| Command | When |
|---|---|
| `build.py` | first build, or after an update of the repository |
| `build.py quick` | after a change in `tools/native_renderer` or `tools/m2_host` |
| `build.py sdk` | after a change in `tools/native_renderer/sdk` or `sdk_patch.py` |

To start it, follow step 4 of BUILDING.md and add `-Renderer native` to `play.ps1`.

## Files

| Path | Contents |
|---|---|
| `src/`, `shaders/` | the renderer; no code of the title |
| `port_game_shaders.py` | converts the title's shaders into the ignored build folder |
| `sdk/`, `sdk_patch.py` | null GPU backend and vblank on request for the SDK |
| `fetch.py`, `plume_d3d12.patch` | pinned dependencies in `external/` and our change to Plume |
| `third_party/xegtao` | XeGTAO, unchanged |
| `src/level_geometry.*`, `src/occlusion_bake.*` | baked ambient occlusion: no Direct3D or runtime headers, so they can be tested alone |
| `prepare.py`, `native_renderer.cmake` | add the renderer to the generated project, or remove it |
| `build.py` | build without the private inputs |

**Never share** `private/work/rex/generated/native_renderer`, `cache/native_renderer_ao`, captures or `r3hd.exe`: they contain data or code of the
game.

## Debugging

| Variable | Effect |
|---|---|
| `R3HD_NATIVE_DEBUG=1` | performance log every 5 s; F9 captures a frame to `r3capture/`; Ctrl + letter switches parts: `A` SMAA, `C` shadows, `F` the title's texture filtering, `G` gamma, `K` frame generation, `L` short queue, `O` ambient occlusion, `B` baked or real-time, `R` resolution, `S` soft particles, `V` V-Sync |
| `R3HD_NATIVE_D3D12_DEBUG=1` | Direct3D 12 validation layer and DRED |

`native_renderer.log` in the session folder has the messages of the renderer, `runtime.log` those of the hooks (prefix
`R3PLUME`). Lines with `missed` name draws that could not be reproduced. To see whether a problem belongs to the native
renderer, choose the emulated one in PC Settings and compare.

## Known limits

- Windows and Direct3D 12 only.
- HD texture mods do not show.
- Real-time ambient occlusion only sees what is on the screen: it changes at the edges of the picture and behind objects in front.
- Tested on one PC (NVIDIA) and not yet through the whole game.
- 14 of the title's 93 shaders are not converted with the others. The MLAA and copy passes are replaced, and
  `shadowmap.psh` and `redcorrection.psh` are converted as passes of the renderer. The remaining ones (`basic.psh`,
  `shadowblendscene.psh`, `shadowblur.psh`) have not appeared in the levels played so far.
- Above 120 FPS with Frame Generation, PC Settings shows V-Sync as off. The native renderer uses it anyway, because it
  needs it for an even pace.

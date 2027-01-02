# Native renderer

An optional second renderer for Windows and Linux. The normal one emulates the Xbox 360 GPU (Xenos). The native one reads
the title's draw calls before they become Xenos commands and draws them through
[Plume](https://github.com/renderbag/plume), with Direct3D 12 on Windows and Vulkan on Linux.

It is experimental and off by default twice: the build leaves it out unless it is asked for (see [Building](#building)), and a build
that contains it still starts with the emulated renderer until the player chooses **PC Settings > Graphics > Renderer > Native
(experimental)**.

How it came to be, why it uses these tools, what went wrong and what is planned, without technical terms:
[NATIVE_RENDERER_STORY.md](NATIVE_RENDERER_STORY.md).

## Why

Emulating the GPU costs CPU time in every frame: the title writes commands for hardware that is not there, and the
runtime parses and translates them. Measured in one scene (about 160 draws, 1280x720, no frame rate limit, both runs
without the `M2Enter` call at every function entry):

| | FPS | 1% low | CPU per frame |
|---|---|---|---|
| Native | 823 | 539 | 2.07 ms |
| Emulated | 611 | 400 | 4.01 ms |

One PC (GeForce RTX 5070 Laptop), one scene, measured on 22 December 2026: take it as an indication, not as a general
result. The renderer has become faster since then. Newer measurements, also on an integrated Radeon 780M and against the PC
version of 2003, are in the [story](NATIVE_RENDERER_STORY.md#performance).

## System requirements

**These are estimates based on theoretical performance.** Nobody has tried hardware this old yet. Minimum means 720p at
60 FPS without ambient occlusion and texture mods, recommended 1440p at 60 FPS with baked ambient occlusion and texture mods.

| | Minimum | Recommended |
|---|---|---|
| System | Windows 10 version 2004, 64-bit; on Linux as in the [README](../../README.md#requirements) | Windows 11 or a current Linux |
| Processor | x86-64-v2 (SSE4.2), 2 cores with 4 threads; on Windows also ARM64 | 4 cores, AVX2 |
| Graphics card | GeForce GTX 650, Radeon HD 7750 | GeForce GTX 950, Radeon RX 460, Iris Xe (96 EU) |
| Its interface on Windows | Direct3D 12 with feature level 11_0 and Shader Model 6.0 | the same |
| Its interface on Linux | Vulkan 1.2 with `VK_KHR_push_descriptor` | the same |
| Memory of the graphics card (VRAM) | 1 GB | 2 GB or more|
| RAM, with a dedicated graphics card | 6 GB | 8 GB or more|
| RAM, with an integrated graphics card | 8 GB | 16 GB  or more|

**What the code asks for:** the interfaces (feature level 12_0 is not needed), the instructions of the processor and the
version of Windows (Plume uses `ID3D12Device8`). The number of cores is a guess.

**If something is missing**, a message names the graphics card and what it lacks, and the game starts with the emulated
renderer (`WhyUnusable`). The card is opened before the title starts, because the emulated GPU can only be left out then.
With `R3HD_NATIVE_TEST_OLD_CARD=1` every card counts as too old, to see the message.

**Memory.** Windows takes about 3.5 GB after its start. The game took up to about 650 MB of RAM with a dedicated graphics
card, and up to about 1,050 MB with an integrated graphics card, which keeps its pictures there too. The use of VRAM was 370
to 550 MB, with a texture mod up to 710 MB, at 1920x1200 to 2560x1600. In a session of 44 minutes through several levels on
a Radeon RX 9070 XT (Linux, 2560x1440, no texture mod) it was 510 to 890 MB. Baked ambient occlusion adds up to about 100 MB
per level on the disk, and 225 MB in `ship_map`, by far the largest one found so far.

**Graphics cards.** A Radeon 780M was measured in `intro_20` with baked ambient occlusion. The slowest five seconds took
0.76 ms per million pixels, both at 1920x1200 and at 2560x1440. The other cards follow from the specifications in the
[TechPowerUp GPU Database](https://www.techpowerup.com/gpu-specs/): of the three ratios (FP32, pixel rate, texture rate) the worst
one counts. At 60 FPS a frame has 16.7 ms.

| Card | FP32 | Pixel rate | Texture rate | 720p | 1080p | 1440p |
|---|---|---|---|---|---|---|
| Radeon 780M | 8,294 GFLOPS | 86.4 GP/s | 129.6 GT/s | 0.7 ms | 1.6 ms | 2.8 ms (2.7 measured) |
| HD Graphics 530 | 365 GFLOPS | 2.9 GP/s | 22.8 GT/s | 21 ms | 48 ms | 85 ms |
| GeForce GTX 650 | 813 GFLOPS | 8.5 GP/s | 33.9 GT/s | 7.2 ms | 16 ms | 29 ms |
| Radeon HD 7750 | 819 GFLOPS | 12.8 GP/s | 25.6 GT/s | 7.1 ms | 16 ms | 29 ms |
| Iris Xe (96 EU) | 1,690 GFLOPS | 26.4 GP/s | 52.8 GT/s | 3.5 ms | 7.8 ms | 14 ms |
| GeForce GTX 950 | 1,825 GFLOPS | 38.0 GP/s | 57.0 GT/s | 3.2 ms | 7.2 ms | 13 ms |
| Radeon RX 460 | 2,150 GFLOPS | 19.2 GP/s | 67.2 GT/s | 3.2 ms | 7.1 ms | 13 ms |

Theory is a rough guide. For a GeForce RTX 5070 Laptop the same calculation gives 3.6 ms at 1440p, but 0.47 ms were measured. It
says nothing about drivers, and old ones can lack something that the specification promises. HD Graphics 530 should start the
game, but would miss 60 FPS at 720p in heavy places. Real-time ambient occlusion costs much more than the baked one and is not
part of these numbers. Much smoke close to the camera costs more than anything in `intro_20`: on the Radeon RX 9070 XT it took
1.7 ms at 1440p in `wood_11`, and usual places took 0.25 to 0.45 ms. This has not been measured on a slow card yet.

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

The files of the translated game code are not changed, so their pinned digest stays the same.

### Copies of the picture

The title copies the whole picture up to five times per frame. Most of these copies were for its MLAA, which SMAA replaces, so
nobody reads them, and on an integrated Radeon 780M they took 41 % of the time of the card in 1440p. Now a copy is only made at
once if something later in the frame reads it (`ResolveLater`). Otherwise the picture stays in its target until the next frame
begins. If that frame does not make a new copy first, the old one is made then (`MakeLateResolves`): the title may stop drawing
and go on using the last picture, for example behind a menu. So no copy is lost.

Soft particles (`C_NOOV_SOFT.psh`) read the depth itself while it is bound as read-only. The depth is copied only if the title
changes it between its own copy and the last of these particles. The marks under characters and objects (`A.psh`), which it draws
in between, write only the stencil, so they do not count (`ChangesDepth`). SMAA and the red correction write to a second texture, which then becomes
the scene (`SwapPicture`), instead of copying the result back.

The title's last copy is the picture after its MLAA but before the HUD. It is not made either: if the next frame needs it,
SMAA runs once more on the scene before SMAA, which is still in the other texture. Without anti-aliasing no such texture
exists, because the HUD is drawn over the only picture. The copy is left out all the same. If the next frame turns out to need it,
the renderer draws the last frame once more before it, this time with its copies (`NeedsLastFrame`, `copyNow`). That happens
when a menu opens. For the next 600 frames that copy is made at once again. To keep only the pixels under the HUD was tried
first, but on a Radeon 780M it took 0.27 ms per frame, more than the copy of the whole picture with 0.22 ms.

Two more copies were needed because the title reads them at once: the **mirrors** of `flash_20`, `flash_30` and `menu_30` (the
mirrored level is drawn first, then copied, and the copy is drawn back over the whole picture) and the **glow of the heat** in `knaar_70`.
Nothing is drawn into the scene between the copy and its use, so the draw can read the scene itself (`ReadDirectly`). The glow goes to a small
target beside the scene. A mirror replaces every pixel (`Batch::wholePicture`), so it is drawn into the other texture, which then
becomes the scene. If a later frame asks for the copy, for example because a menu opens, this frame is drawn once more with its copies, as
above. With MSAA the picture has to be averaged anyway, so nothing changes there. On a Radeon 780M such a copy took 0.10 to 0.12 ms of 0.8 ms
in 1280x800. `R3HD_NATIVE_TEST_SWITCH=direct` compares both ways. In a frozen game 19 places, 10 of them with a mirror or the glow, had no different pixel.

### SMAA

The edge pass writes the depth of a separate 16-bit target where it finds an edge, and the depth test then keeps the weight
pass, the most expensive one, away from all other pixels. The result is the same. Threshold (0.1) and brightness formula of the
edges are those of the title's MLAA, before the gamma curve, so weak edges in dark places stay as they are on the console.
**Anti-aliasing** in PC Settings > Graphics turns it off.

### MSAA

**PC Settings > Graphics > Multisampling (MSAA)** (`msaa`, `plume_msaa`: off, 2x, 4x, 8x; off by default) draws the scene with several
samples per pixel. The title draws forward: every draw writes its final color into one target, so MSAA fits in without changes
to the shaders.

- **Which part of the frame.** Everything from the clear to the place of the title's MLAA goes to a color and a depth target
  with several samples (`Multisampled` in `renderer.cpp`). `SwapMsaa()` puts their framebuffers in the place of the usual
  ones, so the code that draws does not change. There the color is averaged into the usual scene. SMAA, the HUD, movies,
  loading screens and the off-screen targets (glow) have one sample.
- **Passes that read the scene.** Shadows, ambient occlusion, soft particles and the title's own copies need one value per
  pixel. `ResolveColor` and `ResolveDepth` make them, but only if something was drawn since the last time. The depth is the
  one of the first sample (`r3_depth_resolve.hlsl`): an average would be a depth where nothing is.
- **Passes that change the scene** (shadows, ambient occlusion) draw into the targets with several samples, with one value for
  all samples of a pixel. The stencil test that keeps them off the characters works for each sample.
- **Fewer copies.** The resolved depth does not change while the scene is drawn, so soft particles need no copy of it
  (`depthKept`). Without SMAA the target with several samples keeps the picture until the next frame, so the title's copy of
  it is only made if something reads it (`InMsaaTarget`). A copy that is needed at once, for example for a mirror, is averaged
  straight into its texture (`CopyScene`).
- **Pipelines** belong to a number of samples. They are a kind of their own (`KindOf`), and the list of known pipelines is
  prepared for the chosen number at the start, or at once when the player changes it.
- **SMAA stays useful.** MSAA only sees the edges of triangles. SMAA also smooths the edges inside textures (leaves, fences).
- **Time** (28 December 2026, one place in `intro_20`, time of the graphics card for a whole frame):
  on the Radeon 780M in 1920x1200 1.52 ms without any smoothing, 1.82 ms with SMAA, and with MSAA alone 2.15 ms (2x), 3.25 ms
  (4x) and 5.42 ms (8x). 2x together with SMAA takes 2.71 ms. On the GeForce RTX 5070 Laptop in 720p 4x adds 0.09 ms.
- **Memory:** 4x needs about 95 MB at 1080p, 170 MB at 1440p and 380 MB at 4K.
- A graphics card that cannot do the chosen number gets the next lower one. `Ctrl+M` (with `R3HD_NATIVE_DEBUG=1`) goes through
  the numbers while the game runs, and the performance log has the time of the resolves as *MSAA resolve*.

### Character shadows and Resolution Scale

The title darkens the whole picture with its shadow map. Shadows are only possible in the boxes of the four slices of the
view depth and behind them in the direction of the light. The renderer calculates the rectangle around them from the title's
matrices (`FindShadowArea`) and draws only there, and pixels without a shadow are not blended.

**Soft particles** (`C_NOOV_SOFT.psh`) become weaker where they touch the level. That needs the depth, but it can only make a pixel
weaker. So a pixel that is empty without it is left out before the depth is read. In an explosion in `sea_10` these were about nine of
ten pixels. 15 places in `sea_10` and `swamp_60` had no different pixel.

Resolution Scale takes the depth along only if a later draw tests it (`NeedsDepth`). The HUD of the title does not, and
without the depth the scaling to 2560x1600 takes 0.28 ms instead of 0.64 ms on a Radeon 780M.

### Final pass

`r3_present.hlsl` brings the scene to the window: it scales the picture and applies the gamma curve of the title. The Xbox 360 does
that in its display output, so the title draws everything brighter than it should look.

The curve is a texture of 256x1 pixels with 8 bits per channel, like the window, so the result is the same as with the exact
values. `UpdateGamma` writes it at the beginning of a frame when the title has changed the curve. Until 1 January 2027 it was a table
in a constant buffer. Every pixel read it three times, with its own color as the index, and some graphics chips are slow at that.
On a laptop with an Adreno X1-45 the final pass took 2.3 ms in 2560x1600 at every Resolution Scale, and a copy of a picture of
that size 0.53 ms. What the texture brings there has not been measured yet. On a Radeon 780M (0.21 ms in 1920x1200) the memory is the
limit, so little was expected there. Compared in `moor_00`, `knaar_70` and `sk8_00` with a software driver: no pixel differs.

### Two frames in work

The renderer records a frame while the graphics card still draws the previous one. With only one frame in work the card had
nothing to do during the recording. Measured on the test PC in 2560x1440 with real-time ambient occlusion on High, without
a limit and with the clock of the card locked at about 1,455 MHz (`nvidia-smi -lgc`):

| | FPS | card busy | power of the card | latency |
|---|---|---|---|---|
| one frame in work | 297 | 85 % | 41 W | 10.1 ms |
| two frames, three pictures in the swap chain | 353 | 99 % | 47 W | 8.5 ms |

- Everything that the processor writes for a frame exists twice (`FrameResources`): command lists, constants, indices,
  overlay data. Dynamic vertices have two places of 8 MB behind the static arena of 32 MB (`Frame::dynamicBase`), in
  one buffer; every Vulkan driver has to support storage buffers of up to 128 MB.
- These buffers and the one for texture uploads were made smaller on 31 December (192 MB before, 80 MB now). On a Radeon 780M,
  which has 512 MB of its own, the picture stopped for 19 to 57 ms about every 5 seconds as soon as Direct3D 12 reported about
  480 MB in use, in two sessions and not below. With the smaller buffers it reports 310 MB
  instead of 481, and the stops are gone (7 minutes, 228 textures; before, they began at about 180). Why it happens is not
  proven; the guess is that Windows moves memory when it does not fit.
- Textures of the title live as long as their level. Half a minute after the level has changed, `FreeOldTextures`
  (guest_hooks.cpp) frees what was not drawn since then. Before, all of them stayed: 657 textures with 137 MB after nine levels.
  Within a level nothing is freed, because decoding a texture again takes time. The log says how many were freed and kept.
- Render targets and textures exist once, because the card draws the frames one after another. What a frame replaces is kept
  until the card has finished it. A change of the resolution waits for both frames (`WaitIdle`), and so does a write to a
  part of the static arena that was in use before.
- The renderer waits for a free place before it takes a frame of the game, not after, so that the frame is not older than
  necessary.
- With V-Sync the screen sets the pace, and with frame generation the intermediate frame, so there the renderer still
  waits for the card after each frame. A frame rate limit below what the card can do also leaves nothing to gain.
  The exception is V-Sync on a slow card, see below.
- Without V-Sync the swap chain has three pictures. With two, the card had to wait about 0.3 ms per frame until the screen
  had let go of the older one, and most of the gain was lost. With V-Sync there are two, because a third one would make the queue longer
  (`BufferCount`, `GpuBackend::SetBufferCount`).
- When the card is the slowest part, a frame has to wait for the one before it. So the game may start its next frame only
  when the renderer has taken the last one, as with V-Sync (`g_gpuBound`, `SubmitFrame`). Otherwise that frame would be
  ready too early and get old in the queue.

**V-Sync on a slow card.** One frame in work takes the time of the processor plus that of the card. If that is longer than
one refresh of the screen, the renderer misses refreshes although the card alone may be fast enough. Then it uses two
frames in work with V-Sync too (`VsyncLoad`, `g_behind`):

- It decides twice per second. Two frames start after about a second with frames that come too late, and end when the work of both has
  taken less than 70 % of a refresh for three seconds. The native renderer log has a line for each change.
- `R3HD_NATIVE_TEST_SLOW_CPU=5` makes the recording 5 ms longer and changes between one and two frames every 15 s, to
  measure this on a PC with a fast processor.
- A frame of the game that is taken early would only wait in the queue with old controller input. So the renderer takes it
  when there is just enough time left to record it before the card is free (`BeginFrame`).
- The picture of the window is asked for just before the final pass. Vulkan waits there until the screen has released one,
  and before the recording that wait came on top of every frame.

Measured on 28 December 2026 on the Radeon 780M with V-Sync on a 165 Hz screen, 3840x2400 with MSAA 2x and SMAA, and with
`R3HD_NATIVE_TEST_SLOW_CPU=5`. The renderer changed between the two every 15 s, three times in the same place:

| | FPS | latency | card busy | time of the card |
|---|---|---|---|---|
| one frame in work | 55 | 36.4 ms | 69 % | 12.6 ms |
| two frames in work | 104 | 26.9 ms | 98 % | 9.4 ms |

Part of it is the clock: a card that has to wait again and again runs slower (the shadow map, which has the same size
always, took three times as long). At the same clock it would be about 68 against 104 FPS.

`Ctrl+T` (with `R3HD_NATIVE_DEBUG=1`) switches between one and two frames while the game runs. The performance log then
shows the time of the card from its own time stamps and how much of the time it was busy.

## Shader compilation

| Step | When | What |
|---|---|---|
| Conversion | build | `port_game_shaders.py` turns the title's HLSL into shader model 6 |
| DXC | build | HLSL to DXIL, embedded in `r3hd.exe` (Windows), or to SPIR-V for the shader pack (Linux) |
| Driver | before the first frame | one pipeline per combination of shaders, blending and depth state |

**Without the alpha test.** The converted pixel shaders end with a `clip` for the title's alpha test. With it in the shader a
graphics card writes the depth late and leaves out fewer hidden pixels, also when nothing is thrown away. In three levels
only 2 or 3 opaque draws per frame used the test and 26 to 130 did not. So every pixel shader exists a second time without it
(`game_ps/r3ps_<name>_solid.hlsl`), for opaque draws that write depth and have the test off (`Batch::alphaTest`, `kSolid`).
The picture is the same: 13 frames in two levels, each drawn both ways, had no different pixel. On the Radeon 780M in 1920x1200
the scene takes 0.70 instead of 0.84 ms with MSAA 2x and 0.54 instead of 0.61 ms without MSAA.

**Pixels that nobody would see.** The title blends many pixels that change nothing. Smoke and fire are squares with a picture
that is empty around the edge: in a cloud of smoke in `intro_15` up to 61 squares lay on one pixel, and about half of all
blended pixels had an alpha of 0. Light is added, and black light adds nothing: the heart in `sk8_00` has 18 layers over up to a
half of the picture, and 50 to 75 % of the blended pixels of these frames were black. In the measurements of 31 December this was
the most expensive place, 1.2 ms for the scene on a Radeon 780M in 720p instead of 0.2 to 0.5 ms.

A pixel that changes the target by less than half a step of its 8 bits is thrown away before the blending (`EmptyThreshold`,
`R3Visible`). The shaders had a `clip` for the alpha test anyway, and these draws write no depth, so the early depth test stays.
Added black pixels do change the alpha of the target. One blend mode of the title reads that, and a picture that the title has
drawn itself can be used as a texture. After such a draw only pixels without alpha are left out for the next 600 frames
(`AlphaReads`). The picture is the same: no different pixel in five levels (light, smoke, snow, a waterfall) with a stopped
game. On a Radeon 780M the scene of `wood_11` did not become measurably faster: the shaders of these pixels still run, only their
blending is left out. A graphics chip with slow memory, as in the Nintendo Switch, may see it differently; not measured.

**Cheaper texture reads.** The pixel shaders asked the graphics card for the size of a texture before every read, and that
question goes through the same unit as the read itself. Now the size and the number of mip levels stand in the constants of the
draw (`r3Size`, `Renderer::Set`), written when it is known which textures are really bound (mods, depth of soft particles).
Reads with derivatives given by the shader (`SampleGrad`) are slow on many chips, so `R3Tex` uses them only where it has to: a
texture without hard pixels gets the ordinary read, as in the title, and where no axis of the pixel is longer than a texel, level 0
is read directly. With a stopped game in 1280x720 there was no different pixel in five of six levels. In `moor_00` 147,000 pixels of
the sky differ, nearly all by 1 of 255 and at most by 8, because the software driver of the test (lavapipe) filters a little
differently when it finds the derivatives itself. Not measured on a graphics card yet.

**Scene depth with 24 bits on chips by Nvidia, with Vulkan.** The scene needs depth and stencil. With 32 bits of depth such a chip
keeps both in 8 bytes per pixel, with 24 bits in 4, and every test and every write moves them. By calculation, without the
compression that the chip does itself, an opaque pixel then moves 12 instead of 20 bytes and a blended one 12 instead of 16. It is
made for the Nintendo Switch, where the memory is the slowest part, and not measured there yet. The Xbox 360 has 24 bits too. With a
stopped game 0 to 7 pixels of 1280x720 differ in five levels. Plume did not know the format (`plume_depth24.patch`, and the same in
`plume_ports.patch` for the Switch). `VulkanBackend::ChooseSceneDepth` decides, and the log says `scene_depth=24` or `32`. Direct3D
12 keeps 32 bits.

**ZCULL on the Nintendo Switch.** The chip can compare whole blocks of pixels with the depth and leave out hidden ones before it
reads the depth of each pixel. NVK, the driver there, uses this only if nothing can be copied into the depth target or if the pass
begins with a clear. Plume allowed copies into every texture and always loads the depth, so it was never used. The renderer copies
into no depth target, so on the Switch these no longer allow it (`plume_ports.patch`). Checked with the sources of the driver that
the port uses (`d4a00ea`, Mesa 26.2.3), built for Linux with its stand-in for the chip (GM20B, `NOUVEAU_CHIPSET=12b`), which takes
the commands and draws nothing: in `fact_50` 0 of 130,000 passes with depth used ZCULL before and all of 126,000 after. A third of
them only reads the depth (`LOAD_OP_NONE`); there the driver begins with an empty ZCULL and little can be left out. No validation
error with the same change on Linux, with SMAA, MSAA 4x and both kinds of ambient occlusion. How much faster it is, and that the
picture is right, still has to be seen on a console. `R3HD_NATIVE_ZCULL=off` in `settings.txt` is the way back.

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

### Shader pack

The title's shaders are part of the game. A Windows build is for the person who builds it and has them built in. The Linux
package is for other people, so its program contains none of them. Before a start with the native renderer the launcher
calls `make_shader_pack.py`: it converts the shaders of the player's own game, compiles them with DXC, which is part of the
package, and writes `cache/native_renderer_shaders.bin`. That takes a few seconds, and happens again only when the shaders
or the converter have changed. If it fails, the game starts with the emulated renderer. `src/title_shaders.cpp` reads the
pack, or the built-in shaders.

The pack names the *recipe* it was made with: the converter and the headers in `shaders/`. `src/shader_pack.h` accepts only
the recipe of its own program. After a change of `port_game_shaders.py`, `make_shader_pack.py` or a `.hlsli` file, run
`make_shader_pack.py --recipe` and enter the result in the places that `tools/g6p338_shader_pack_regression.py` compares:
`src/shader_pack.h`, `ShaderPack.java` of the Android app and `config/native_renderer/shader_pack.json`, there also with
size and hash of the new pack.

## Vulkan

`src/gpu_backend.h` has the few things that Plume does not cover: device features, memory use, the driver version for the
pipeline cache, and debugging. `gpu_d3d12.cpp` and `gpu_vulkan.cpp` implement it, `platform_windows.cpp` and
`platform_linux.cpp` do the same for windows, files, threads and time.

- **Root descriptors** (a buffer address per draw) are push descriptors, so the driver needs `VK_KHR_push_descriptor`. In
  the shaders their registers are in `space1`, which becomes their own descriptor set (`shaders/r3_gpu.hlsli`).
- **Exact positions.** The title's passes over the same triangles only meet when the vertex positions are identical. The
  shaders calculate them with pairs of `float`, because many graphics cards have no doubles (Direct3D used `double` at first).
- **Window.** The runtime creates it with SDL. `app_bridge.cpp` takes the X11 or Wayland handles from SDL, because the
  swap chain needs them.
- Windows can run Vulkan too, for tests: `R3HD_NATIVE_API=vulkan`. It needs a shader pack, for example

```bat
python tools\native_renderer\make_shader_pack.py C:\R3HD\data\content C:\R3HD\cache\native_renderer_shaders.bin --dxc PATH\dxc.exe
```

Tested with Mesa's software driver (X11 and Wayland, validation layers without errors): two captured frames differ from the
Direct3D 12 picture by 0.9 and 1.7 of 255 on average. With a graphics card tested on one PC: Radeon RX 9070 XT, Fedora 45,
Mesa 26.3.2.

## Faster translated code

`guest_code/` makes the title's code itself faster. `fast_guest_code.h` removes three costs of the translated code, with both renderers:

- **`M2Enter`**, a call at the start of each of the 45,858 functions. It keeps the name of the current function for crash
  reports and took 8% (native) to 14% (emulated) of the title's thread.
- **`__savegprlr_N` and `__restgprlr_N`**: the helpers that save and restore registers are called 24,527 times in the code.
  They become part of the calling function.
- **Accesses through the stack pointer** do not ask whether the address is above 0xE0000000. Only Windows needs that question,
  and the stacks of the guest are far below.

The generated files are not changed: `m2_trace.h` includes the header at the end of their precompiled header. What the
code calculates stays the same; all 36 helpers were compared with the generated ones on random registers and memory.

### Drawing functions

In the translated code each register of the console is a field in memory, because a called function could read or change any of
them. The calling convention of the console says which ones really matter, and `rexglue` can use that, but only for the
whole title. This title breaks the convention in some places, so `guest_code/drawing_code.py` takes single functions: it lets
`rexglue` write the code a second time and replaces 3,361 drawing functions that follow the convention
(`guest_code/drawing_functions.txt`). They took about a quarter of the title's thread. Physics, collisions and all
other logic keep their form.

- Both forms were compared on random registers and memory, with the calls replaced by a stub that destroys all scratch
  registers: 2,693 functions that differ in their text gave identical results. Ten did not and are left out.
- The changed copies are in `private/work/rex/generated/drawing`; `functions.txt` there lists the functions. They are translated
  game code and must not be shared.
- The title reads some of its stack without having written it. The new form does not save registers there, so older values
  stayed in these places, and the page for the name typed a letter in every frame. `drawing_code.py` therefore writes zeros
  where the old form saves registers.
- To compare, or to look for an error: `set R3HD_DRAWING_CODE=0` and build again.

### Crash reports

Without `M2Enter`, crash reports lack the function and the registers of the guest. They still have the module and the
offset, which `tools/m11_symbolize.py` turns into the function. `-DR3HD_FAST_GUEST_CODE=OFF` brings the calls back.
`tools/build_milestone8.bat` without the native renderer builds the code as before.

## Settings that change while the game runs

PC Settings changes nearly everything while the game runs (`tools/m2_host/r3hd_live_session.h`). With this renderer
*Rendering resolution*, *Resolution Scale*, *Anti-aliasing*, *Texture Filtering* and the three rows of the ambient occlusion are among them; only
*Renderer* itself waits for the next start. The session
does not know the renderer, it gets three functions of `src/app_bridge.cpp` as hooks:

- `LiveSettings` and `SetLiveSetting`: the settings this renderer changes itself, and their values. With the emulated
  renderer nothing registers them, so they wait for the next start.
- `ApplyPresentation`: a new choice of V-Sync, *Frame Rate Limit* or *Frame Generation*. The runtime has no presenter that
  could take it, so this function moves the epoch that the title's frame pacing and the vblank thread follow.
- The three HD+ corrections that this renderer draws itself read the live table between two frames (`FixesOnPresent`).
- **Resolution Scale** (`resolution_percent`, 50 to 200 %) multiplies the size that *Rendering resolution* gives, in both
  directions: above 100 % the scene is supersampled, below it is cheaper to draw. Only the scene is scaled. At the place of the
  title's MLAA it is finished and the HUD follows, so there `ToHudTargets` scales it into a second set of targets in the
  unscaled size (`r3_scale_scene.hlsl`: the average of all covered pixels above 100 %, the bilinear filter of the graphics
  card below), and
  the HUD is drawn on top. Movies and loading screens are drawn there from the start. At 100 % the second set does not
  exist. The emulated renderer scales whole EDRAM tiles and cannot do steps like this, so the row belongs to this
  renderer.
- **Anti-aliasing** (`antialiasing`, on by default) turns SMAA off. The title always smooths its edges, so on is the original.
- **Multisampling (MSAA)** (`msaa`, off by default) adds samples before SMAA (see [MSAA](#msaa)). It is one row for both
  renderers. Its value `on` means 4x, because version 2.0.0 of the port has only that choice and its settings files keep
  their meaning. The emulated renderer uses 4x for 2x and 8x too (`tools/r3hd_msaa.h`). `multisampling`, the row that this
  renderer had before, is read as `msaa` (`load_settings_file` in `tools/r3hd_settings.py`).
- Rows that one renderer alone understands name it in `requires` and are locked with the other one. *Texture Filtering* and
  smooth edges exist twice for that reason: `texture_filter` and `edge_smoothing` belong to the profile (Vanilla or HD+)
  and correct the emulated picture, `texture_filtering` and `antialiasing` are free choices for this renderer. With this
  renderer the port does not change the title's filters and its MLAA shaders (`NativePicture` in `m2_trace.cpp`): the MLAA
  is recognized by its shaders as shipped.
- On Android and the Nintendo Switch nobody passes those rows on. There `Configure` takes them from the profile
  (`R3HD_TEXTURE_FILTER`, `R3HD_EDGE_SMOOTHING`).
- *Auto* follows the size of the window (`AutoResScale`), also when the player switches between window and fullscreen.
- V-Sync stays on with Frame Generation, which needs it for an even pace.

## Texture filtering

The title reads most textures of its levels without filtering, so they have hard pixels close up and flicker in the distance.
This renderer keeps the hard pixels close up, only smooths their edges (`R3Tex` in `r3_common.hlsli`), and uses trilinear and
16x anisotropic filtering in the distance. The HUD always gets the filtering of the title. **PC Settings > Graphics > Texture
Filtering** (`texture_filtering`, `plume_game_filtering`) set to *Original* brings back the filtering of the title everywhere.
`plume_anisotropy` changes the 16x.

## Graphics presets

**PC Settings > Graphics > Graphics Preset** sets several rows at once (`Looks` in `tools/m2_host/r3hd_settings_page.h`):

| | Original | Enhanced |
|---|---|---|
| Profile | Vanilla | HD+ (all corrections) |
| Texture Filtering | Original | 16x Anisotropic |
| Ambient Occlusion | Off | Baked, strength Normal |
| Anti-aliasing (SMAA) | On | On |

*Enhanced* is the default of the native renderer. A new installation with the Vanilla profile starts with *Original*
(`ORIGINAL_PICTURE` in `tools/r3hd_settings.py`).

The preset is not stored. The row compares the others with this table and shows *Custom* when neither fits. Resolution, frame rate, MSAA, HUD Position and Skip Cutscenes are up to the player and
stay as they are. The Settings app does not have this row, only the ones it sets.

## Ambient occlusion

An addition, not part of the title. *Baked* is on by default as a part of the preset *Enhanced*: **PC Settings > Graphics > Ambient Occlusion**. The player chooses
between two methods, *Real-time* and *Baked*. The settings `plume_ao` (0 = off, 1 and 2 = real-time medium and high,
3 = baked), `plume_ao_strength` (percent) and `plume_ao_characters` of the runtime are in its own overlay
(`play.ps1 -DevOverlay`). The music levels (`sk8_00`, `sk8_10`, `sk8_20`) get none: they are glowing tunnels in the dark.

### Real-time

It uses XeGTAO by Intel (`third_party/xegtao`).

- **Input.** XeGTAO needs the depth and the projection. The title only gives the product of world, view and projection
  matrix, but for objects without scale the projection can be taken out of it (`SceneCamera`). The camera that most draws
  share is used. Without one (2D screens, movies) the effect is left out.
- **Normals** are made from the depth, because the title does not write any.
- **Place.** It is multiplied onto the scene after the last opaque draw. Glow, particles, soft fog layers and the HUD come
  later and stay as they are. Distance fog is part of the opaque draws, so the occlusion fades out with it.
- **Reflecting floors** do not count (`Batch::glass`, `R3ViewDepth`), as in the baked method. The title draws them as a
  transparent rectangle that writes depth. Taken for solid ground, it darkened every edge that touches it, also a glowing one.
  The depth of a flat surface is linear on the screen, so three numbers are enough to find its pixels. They count as empty.
- **No history.** XeGTAO is made for a renderer with temporal anti-aliasing (TAA), which averages its noise over several frames.
  This renderer has none on purpose ([why](NATIVE_RENDERER_STORY.md#ambient-occlusion)).
  Here the noise is the same in every frame, and its own denoiser left visible grain that crawled over the walls when the
  camera moved. So `R3Blur` in `r3_gtao.hlsl` replaces that denoiser: four passes of 16 pixels, weighted by the distance to
  the plane through the pixel. In a test on six captured frames, shifted by a few pixels, 30 % of the shaded pixels changed
  by more than 3 of 255 before, and 5 % now.
- **Levels.** Medium and high. The ultra level of XeGTAO takes three times the samples of high, but after the blur players
  saw no difference, so it is left out. A stored `ultra` becomes `off` (`lenient_stored`).
- **Strength.** *AO Strength*: *Strong* is the result as calculated, *Normal* 55 % of its exponent. The title has its light
  painted into the levels already, and the full strength on top of it was too much for some.
- **Characters.** *AO on Characters*, off by default. The radius is larger than Rayman, so the effect darkened all of him
  instead of his folds, and it takes the gaps between his hands, feet and body for creases. The title marks its characters
  in the stencil for its own shadow pass; the occlusion is multiplied onto the scene only where that mark is missing.
  The characters stay in the depth it is calculated from, so they still darken the floor below them.
- **Radius.** 2.5 units of the title; Rayman is about 2 high.
- **Cost.** High at 2560x1440 takes 1.33 ms per frame on the test PC (GPU 0.87 -> 2.20 ms, 892 -> 393 FPS without a limit,
  189 draws). One PC, one scene. At 144 Hz a frame has 6.9 ms. With the denoiser of XeGTAO it was 0.96 ms. This and the cost of
  the baked method were measured before two frames were in work and before the copies were removed. The
  effect itself has not changed since, but the frame rates are higher now.

### Baked

For graphics cards that have no time for the real-time effect. The shadows of a level are calculated once and only read
while playing.

1. `level_geometry.cpp` reads the static geometry from the level file of the player, as `tools/r3hd_level_scene.py` does.
2. `occlusion_bake.cpp` puts points on its surfaces, 0.45 units apart, and 128 rays go out from each of them.
   `occlusion_tracer.cpp` lets the graphics card trace the rays (`r3_bake_rays.hlsl`), because they are about 95 % of the
   work. The processor does the rest on half of its threads with the lowest priority, and the rays too if the card cannot.
3. The result is a sparse grid in world coordinates (`occlusion_bake.h` describes it), 8 to 100 MB per level. It is kept in
   `cache/native_renderer_ao` and is made again when the level file or the method changes. **Private data, never share it.**
   Until it is there, the picture is without shadows. The grid is counted from the middle of the level (`BakedAo::origin`) and
   has room for 7168 x 7168 x 3584 units, because `ship_map` does not fit when it is counted from the origin of the world.
4. `r3_baked_ao.hlsl` takes the position in the world from the scene depth and reads the grid, in one pass. The grid is asked first
   whether anything near the pixel casts a shadow. Only then it reads four more depths for the normal, and the grid itself. Pixels
   that would not change are not blended. With a software driver the pass took half of the time in the open level `mount_50` and 6 %
   less in `intro_20`; the picture is the same in every pixel. Not measured on a graphics card yet.

Why a grid and not a light map: the title's meshes have no second set of texture coordinates, and its triangles are too
large for values per vertex (in typical scenes half of the area is in triangles with edges above 11 units). A grid needs no
change to the meshes or to the title's shaders.

- **Rays on the graphics card.** They run on a compute queue of their own, from the thread that bakes, so they go on while the
  title loads and shows no frames. A submission is made as large as the card can finish in about 4 ms, so the picture is not
  held up. When a level is baked again while it is on the screen, the card rests twice as long after each one. The tree of
  bounding volumes is stored in the order of a walk through it, with the place to go on after a miss, so the shader needs no
  stack. Both versions give the same grid: compared for Intro_10 (2.6 million points), the average difference is 0.001 of
  255, and 0.003 % of the values differ by more than 8. These are points at edges and inside of other objects.
- **Camera.** The pass needs view * projection in world coordinates. A static vertex buffer starts with the same bytes as
  its element in the level file (`MeshKey`), so the renderer knows which object a draw is and where it stands.
  Near water and mirrors the title draws the level first as a reflection, with a mirrored camera, and then clears the depth.
  Only draws after the last clear are used for the camera and for the search for moving objects.
- **Moving objects.** Some objects of the level file move (doors, lifts). When a draw is more than one unit away from its place
  in the file (`kMoved`), the object is marked as moving, and the level is baked again in the background without its shadow. Its
  own surfaces still get a value, as if it were in its place: otherwise it would show the values of what it covers there.
  Smaller movements do not count. The planks of the bridge in Intro_15 give way under Rayman and come back. They used to be
  marked, one after another, and took the almost black values of the beams below them (0.2 instead of 0.95).
- **Breakable objects.** The level file holds every state of a breakable object (whole, damaged, remains) as an object of its
  own in the same place, and the title shows one. `FindBreakable` finds them: the same matrix, boxes that overlap by at least
  half, and not larger than 16 units. The limit matters: in tower_40 or lept_15 large parts of a building share one origin,
  and all of them are visible. Breakable objects cast nothing and their own surfaces stay bright.
- **Cost.** 0.18 ms per frame at 2560x1440 on the test PC (GPU 0.90 -> 1.08 ms, 870 -> 749 FPS without a limit, 189 draws);
  real-time High in the same place 1.32 ms (391 FPS). Baking the map menu took 0.72 s on the
  RTX 5070 and 5.9 s on the Radeon 780M, which was drawing about 1,000 frames per second at the same time. The processor alone
  needed 5.5 s (8 threads).
- **Strength.** Reach (2.5 units), falloff (even) and exponent (1.8) are fitted to the real-time effect on three captures
  of Intro_17: average darkening 6.2 % (real-time 5.7 %), contrast around edges 104 %. With the reach and falloff of
  XeGTAO the shadows were wide and pale, with 80 % of the contrast. Single places still differ: the real-time
  effect does not see what is outside the screen or behind something, the baked one does not see fine detail (0.5 units).
  This is *AO Strength* Normal. *Strong* multiplies the exponent by 1.8 (100 / 55), the same step as for the real-time effect.
  It is used when the picture is drawn, so nothing is baked again. In two places of Intro_15 the average darkening went from
  7.2 to 11.0 % and from 3.4 to 5.4 % (real-time High: 7.4 to 13.0 % and 2.3 to 3.9 %).
- **Limits.** Characters and moving objects have no shadow on the level, but the level darkens them. Fences and leaves
  (alpha test) neither cast nor count. Changes to the geometry by mods are not seen.

The light in the levels is baked into vertex colors and textures, and dark corners are often painted in already. The
occlusion comes on top of that.

## Textures

The title's textures are DXT1 or DXT5 with few exceptions. The renderer keeps them compressed on the graphics card (BC1, BC3):
level 0 goes there as the title stores it, with the bytes in PC order. That is 1/8 or 1/4 of the memory of RGBA8, and as much
less to read for every pixel, which counts most on integrated graphics.

- The mipmaps are still made here from level 0 (`BuildMips`) and not taken from the title: this keeps the area of leaves and
  grates in the distance. `src/block_compression.*` compresses them, with an error of 5.0 of 255 (root mean square over the
  mipmaps of 393 textures of the menus and first levels; the encoder for PNG files of mods has 6.0). It takes 0.6 ms per texture on average on one
  core of the test machine (Xeon, 2.3 GHz); decoding and making the mipmaps takes 0.9 ms.
- RGBA8 stays for movies, other formats, sides that are not whole blocks, another order of the channels, and DXT1 with
  transparent texels (none of these 393 textures has any).

In Intro_10 87 textures took 113 MB before and take 40 MB now. The picture did not change visibly. On a Radeon 780M
(1280x800, baked occlusion) a walk through Intro_15 took about 0.35 ms of the graphics card for the scene instead of 0.6 ms, and near
the reflecting water 0.7 ms instead of 1.1 ms. These are two walks along the same way, not the same frames.

## Texture mods

Mods for Settings > Mods work without changes. Those that replace a texture in its original size change the bytes that the
title reads from its files, so no renderer has to know about them. Those with larger pictures (`hires`) need the help of
the renderer (`src/texture_replacement.*`).

**Shared with the emulated renderer.** `r3hd_mods.py` writes the list of the pictures, and `play.ps1` / `r3hd_play.py` name it
in `R3HD_TEXTURE_REPLACE`. The code that reads this list and the PNG and DDS files is `tools/g6p202_texture_replace.h`,
the same for both renderers.

**Recognizing a texture.** The list names a texture by format, size and a hash (XXH64) of its bytes. The hash is calculated
only when a texture is new or has changed, and only if its format and size are in the list. It covers
level 0 up to the last block of the last row, as the Xenos texture cache does. The mod tool used to hash the padding behind it as
well, so textures with a side below 128 were never replaced in the emulated renderer.

**Loading.** Up to four threads read the pictures, make the mipmaps and compress PNG files to BC1 or BC3. A PNG gets its
mipmaps the same way as the title's textures, so leaves and grates do not become thinner with distance. DDS files are used as
they are. The renderer thread only records the copy, at most about 32 MB per frame. Until then the title's texture is drawn.

**Memory.** The list has a budget (1024 MB). When it is full, pictures go that were not drawn for 15 s, the longest unused
first. What still does not fit keeps its original texture, and so does a texture whose file is missing or was changed.
`native_renderer.log` names every picture (`texture mods:`).

**Checked** on Linux with Mesa's software driver: a test mod with 391 textures of the menu and Intro_10 in 4x size and a
grid drawn on them. All 90 DXT textures that appeared were recognized, down to 64x64. Also checked: a budget of 64 MB, a
missing file, a file of another size and a damaged list. A picture of 2048x2048 took about 0.16 s on one core of the test
machine (Xeon, 2.3 GHz). On Windows (Direct3D 12, RTX 5070, whole game, together with a translation mod) 90 pictures were loaded
in the first level, about 0.09 s each, without a failure.

**Fonts.** A larger picture of a font replaces the whole font, also the letters that a translation mod has drawn into it. An HD
pack for a translated game needs a font picture with these letters, or none.

## Corrections of the title

The renderer draws what the title asks for, also where that is a mistake that would be hard to correct. Small things with a
clear cause are corrected. This is always on, also in the Vanilla profile, and the emulated renderer does not have it.

- **Falling snow** (`ParticleShader` in `guest_hooks.cpp`). Four functions of the title for particles (0x821D3DB8, 0x821D4098,
  0x821D4808, 0x821D4AA8) set no vertex shader and no vertex declaration, so they use those of the draw before, and which one
  that is depends on the camera. After a character this is `skinning.hlsl`, which takes the coordinates of the next flakes for
  bone numbers and weights. The result in mount_50 were dark streaks and triangles across the picture. After a copy of the
  picture it is `copy.vsh`, and after other objects their texture offset (c10) is left, so the snow flickered while the camera
  turned. The draws of these functions, known by their return address, now always get `1t_d.vsh`, the declaration that the
  sibling function 0x821D3A50 sets, and no offset.
- **Frames of the health bars** (`health_bar.h`). The title builds a frame from pieces of one 512x512 texture. The rails of the
  piece with the wooden board are 1.4 texels too high (boss: 0.55 too low), which made a step in both rails. The quads are
  changed so that this piece ends behind its rivets, at the height of the others, and the filling reaches the round end.
  The bright line of the rails is only 2.6 texels thick, and the filling covers a part of the upper one. So the rails
  are made 1.5 times as thick in the texture before it goes to the graphics card. Pictures of mods stay as they are.
- **Numbers of bones** are kept within the 32 that exist (`port_game_shaders.py`). No wrong number has been seen, but a wrong one
  would read beyond the constants.

Not a mistake: the health of Rayman can be above the length of its bar, for example 78 of 70. The bar then stays full until the
part above is used up.

## HUD on displays that are not 16:9

An addition, off in all presets: **PC Settings > Graphics > HUD Position** (`hud_position`, `R3HD_HUD_POSITION`): *Original*
or *Screen Edges*. The port supports 16:9 and 16:10, so today it matters for 16:10.

With 16:10 the 2D elements are scaled around the center by 0.9 in height (`r3Misc.z`), which keeps their proportions. Together
they fill a centered 16:9 area, so the score and the health bars are 5 % of the height away from their usual distance to the
edge. With *Screen Edges* they get this part back (`r3Misc.y`), at the top or at the bottom.

Which draws belong to the HUD is known from the functions of the title that make them (`HudElement` in `guest_hooks.cpp`):
0x821A0128 for the score and the Combo Meter, 0x821E4F10 for the health of Rayman, and 0x821E5C20 for that of a boss. The HUD
Toggle of the port uses the same functions. The bar of a boss goes to the half in which its first vertex
is. Menus, subtitles, the lock-on indicator and points that appear in the scene keep their place. The setting applies at once.

## Skipping scenes

An addition, off in all presets: **PC Settings > Graphics > Skip Cutscenes** (`cutscene_skip`, `R3HD_CUTSCENE_SKIP`). It is for
the scenes that the title plays with its own engine. Pre-rendered movies are not affected.

**What the player sees.** One second after a scene begins, a small sign appears for three seconds: the controller button,
the Backspace key and two arrows. It comes back when any button is pressed. Holding B (circle) for 0.8 s fills a ring
around the button. Then the picture is dark, with only the arrows, until the scene is over. Scenes often follow each other:
whoever still holds the button after a skipped scene skips the next one too. A button that was pressed in the game before
the scene counts one second after its start. The sign is drawn in the final
pass (`r3_present.hlsl`), without a texture and without a text that would need a translation.

**How it works** (`src/scene_skip.*`). The scene is not cut out. Every scene leaves something behind: a door that is open, a
character in another place, a variable of a script. So the title runs through all of it, without waiting:

- Every pass of its main loop simulates one step (`Native120FastForward`), and its clock is moved on by 1/60 s, however
  little time the step took (`BeforePresent`).
- Only one picture in 33 ms goes to the renderer, without draws. For the others the title's own Present is left out, because
  it would wait for the display.
- The sound runs with it, because scenes wait for the end of a voice. For every step the mixer of the title makes the 1/60 s
  of sound that belongs to it (hook on `sub_824C2A70`, `Sound`), and the title goes on when it is done. The output is muted,
  and these samples never reach it. The voice of the last seconds is heard to its end after the scene.
- B is hidden from the title during a scene, because it is held for something else.

The word at `0x82876194` tells when a scene is on (1). Black bars that are closing (-1) belong to the game again.

**Limits.** If a scene does not end within 30 s, the picture comes back and it goes on normally. The hint also appears in
scenes that are only a little longer than a second. Works only with the native renderer.

**Checked** on Linux without a graphics card, with a limit of 60 FPS and without a limit: the first scenes of the game
(Intro_10 and Intro_15, 70 s each). The rest of a scene (about 64 s) took 4 to 7 s, and 15 s with a processor that was busy
with other work. In Intro_15 all 17 voices came in the same order as when the scene was watched, at most 0.7 s away from
their time. Without the sound the second voice never ended there: the scene hung, with its camera, when the player could
already move. Other scenes have not been compared yet.

## Decisions

| Decision | Reason |
|---|---|
| Hooks on whole functions, no `[[midasm_hook]]` | the translated code stays the same with and without the renderer |
| Raw vertices to the GPU, formats read in the shader | no conversion on the CPU; one path for all vertex declarations |
| Static arena for vertex buffers | level geometry is uploaded once and then only compared by hash |
| Plume as the graphics layer | one renderer for Direct3D 12 and Vulkan, open source; Eternal Sonata: Reprise already used it with ReXGlue |
| SMAA instead of the title's MLAA | better successor by the same author, made for newer GPUs, open source |
| Exact positions from pairs of floats (`R3MulMVP`) | far from the world origin, overlays flickered against the geometry below them |
| Textures decoded on worker threads | the game thread only copies the bytes; a level load decodes many at once |
| Textures compared by a fingerprint of 8 places, and as a whole once after a choice in PC Settings | the title loads new textures over old ones at the same address; the button pictures of the font can change while the game runs |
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

### Programs for newer processors

The title's code uses fused multiply-adds everywhere. A program for every 64-bit processor has to call a library function for
each; with AVX2 it is one instruction. So `build.py` compiles `r3hd.exe` three times: the normal one, and one each for
AVX2 (`x86-64-v3`) and AVX-512 (`x86-64-v4`) in the folders `avx2` and `avx512` beside it. `play.ps1` starts the best one
that the processor can run and writes its name to `session.json` and `support_report.txt` (`cpu_build`). The Linux package has the
same three programs.

- The program is called `r3hd.exe` in all three folders, because the Settings app, the installer and other tools look
  for that process. Each folder has its own copy of the libraries.
- All programs calculate the same: the compiler may not make fused multiply-adds of its own (`-ffp-contract=off`).
- `R3HD_CPU=standard`, `avx2` or `avx512` before the start chooses one, to compare them.
- `R3HD_CPU_BUILDS=none` before `build.py` builds only the normal one, which saves time during development.
- A per-application graphics setting of Windows belongs to one path, so it has to be made for the program that is used.
- The tools for the installer and the portable ZIP do not pack the two folders yet.

### Windows on ARM64

For PCs with a Snapdragon X or another ARM64 processor, built on an x64 PC after a complete `build.py`:

```bat
python tools\native_renderer\build_arm64.py
```

It needs the component "MSVC v143 - VS 2022 C++ ARM64/ARM64EC build tools (Latest)" of the Visual Studio Installer. The
result is `private/work/rex/out/build/win-arm64-release/package`. `build_arm64.py quick` compiles only `r3hd.exe`. An
ARM64 PC can run the x64 programs too, because Windows translates them, but that costs speed.

What is different on ARM64 (`tools/native_renderer/arm64`):

- **Memory barriers.** The title has barrier instructions wherever one thread hands data to another. rexglue leaves them
  out, because x64 processors keep the order of memory writes by themselves. ARM64 processors do not, so
  `guest_arm64.py` puts the 335 barriers back, in copies of the generated files.
- **Shorter instructions.** rexglue writes vector code for x64, and the library SIMDe imitates it on ARM64. For byte
  swaps, `vperm` and conversions to integers ARM64 has shorter ways (`guest_arm64.h`), which are used in 10,733 places.
  The idea comes from the ARM64 recompiler of RPCS3, the code does not. The results are the same, bit for bit:
  `guest_arm64.py test` compares them. Functions with many vectors get up to 15% shorter, the whole code hardly at all.
- **Crash handler.** The SDK reads the registers of x64 in its handler of access violations, which it needs for the
  title's hardware registers. `exception_handler_win.patch` adds those of ARM64.
- **Same results.** The compiler may not make fused multiply-adds of its own, as in the programs for newer processors.
- **Shaders without `double`.** The graphics unit of the Snapdragon X has no double precision. The exact positions
  (`R3MulMVP`) use pairs of `float` on all graphics cards.
- Programs that run during the build (`plume_file_to_c`, `rexglue`) are taken from the x64 build.

### Linux

For a package that others can use, in a clone on Ubuntu 24.04 (also WSL 2):

```sh
python3 tools/native_renderer/build_linux.py --project /mnt/c/PATH/private/work/rex --out ~/package --build 4
```

Give every package that somebody gets a new number. It is in the file name (`Rayman3HD-Linux-build04.tar.gz`), in
the title of the settings window, in the terminal and in `support_report.txt`.

`--project` is the generated project of a finished Windows build. The docstring of the script lists the packages it needs
and its steps. Pass on both files that it writes: the package and the LGPL source archive.

| Command | When |
|---|---|
| `build.py` | first build, or after an update of the repository. When the update changed the SDK patches, `external/rexglue-sdk` is put back to its pinned state and patched again (`sdk_state.py`); `quick` then stops and says so |
| `build.py quick` | after a change in `tools/native_renderer` or `tools/m2_host` |
| `build.py quick avx2` | to try a change: compiles only the program for AVX2 processors |
| `build.py sdk` | after a change in `tools/native_renderer/sdk` or `sdk_patch.py` |

To start it, follow step 4 of BUILDING.md and add `-Renderer native` to `play.ps1`.

## Files

| Path | Contents |
|---|---|
| `src/`, `shaders/` | the renderer; no code of the title |
| `src/gpu_*`, `src/platform*` | what differs between Direct3D 12 and Vulkan, and between Windows and Linux |
| `make_shader_pack.py`, `src/title_shaders.*` | the title's shaders as a file made on the player's computer |
| `port_game_shaders.py` | converts the title's shaders into the ignored build folder |
| `sdk/`, `sdk_patch.py` | null GPU backend and vblank on request for the SDK |
| `fetch.py`, `plume_d3d12.patch`, `plume_vulkan.patch`, `plume_depth24.patch` | pinned dependencies in `external/` and our changes to Plume |
| `third_party/xegtao`, `third_party/dxc` | XeGTAO, unchanged; licence of the DXC binaries in the Linux package |
| `src/shadow_area.h` | the part of the screen where character shadows can be |
| `src/ambient_occlusion.h`, `src/baked_occlusion.*`, `src/frame_generation.h` | the passes of these effects |
| `src/level_geometry.*`, `src/occlusion_bake.*` | baked ambient occlusion: no Direct3D or runtime headers, so they can be tested alone |
| `src/occlusion_tracer.*` | its rays on the graphics card |
| `src/block_compression.*` | compresses mipmaps to BC1 and BC3 |
| `src/texture_replacement.*` | larger textures of mods, see [Texture mods](#texture-mods) |
| `src/health_bar.h` | the frames of the health bars, see [Corrections of the title](#corrections-of-the-title) |
| `src/scene_skip.*` | skipping scenes, see [Skipping scenes](#skipping-scenes) |
| `guest_code/` | header for the translated code, see [Faster translated code](#faster-translated-code) |
| `prepare.py`, `native_renderer.cmake` | add the renderer to the generated project, or remove it |
| `build.py` | Windows build without the private inputs |
| `build_linux.py` | Linux build and package |
| `build_arm64.py`, `arm64/` | build for Windows on ARM64 |

**Never share** `private/work/rex/generated/native_renderer`, `private/work/rex/generated/drawing`, `private/work/rex/generated/arm64`, `private/work/rex_abi`, `cache/native_renderer_ao`, `cache/native_renderer_shaders.bin`,
captures or an `r3hd.exe` with the native renderer: they contain data or shaders of the game.

## Debugging

| Variable | Effect |
|---|---|
| `R3HD_NATIVE_DEBUG=1` | performance log every 5 s, with the time of the graphics card for every part of a frame (with the emulated renderer only the frame rate); F9 captures a frame to `r3capture/`; Ctrl + letter switches parts: `A` SMAA, `M` MSAA, `C` shadows, `F` the title's texture filtering, `G` gamma, `K` frame generation, `L` short queue, `O` ambient occlusion, `B` baked or real-time, `P` larger textures of mods, `R` resolution, `S` soft particles, `T` two frames in work, `V` V-Sync |
| `R3HD_NATIVE_API=vulkan` | Vulkan on Windows |
| `R3HD_NATIVE_ZCULL=off` | Nintendo Switch only: without ZCULL, to compare |
| `R3HD_NATIVE_DEPTH=24` or `32` | bits of the scene depth with Vulkan. Without it 24 on chips by Nvidia, 32 on all others |
| `R3HD_NATIVE_GPU=NAME` | another graphics card: a part of its name is enough, for example `780M`. The log lists all of them |
| `R3HD_CPU=NAME` | another program for the processor: `standard`, `avx2` or `avx512` |
| `R3HD_NATIVE_SHADERS=FILE` | another shader pack |
| `R3HD_NATIVE_BAKE_CPU=1` | the processor traces the rays of the baked ambient occlusion. Delete `cache/native_renderer_ao` first, otherwise the saved result is used |
| `R3HD_NATIVE_BUFFERS=N` | always 2 or 3 pictures in the swap chain, for comparisons |
| `R3HD_NATIVE_TEST_SWITCH=solid` | to measure one optimization in one place: it is off for 15 s, on for 15 s and so on, and the performance log says which. `solid`: pixel shaders without the alpha test, `color`: with MSAA, copies of the scene straight into their texture, `hud`: without anti-aliasing, no copy of the picture without the HUD, `empty`: pixels of smoke and light that change nothing are not blended |
| `R3HD_NATIVE_BENCH=30` | without V-Sync: shows only 30 frames per second, but draws as many as the graphics card can. For drivers that let the screen limit the frame rate. Minimized, it shows how fast the title runs without any drawing |
| `R3HD_NATIVE_TEXTURES=rgba` | decompresses all textures, as before; to compare speed and picture |
| `R3HD_NATIVE_D3D12_DEBUG=1` | Direct3D 12 validation layer and DRED |

The launchers set `R3HD_RENDERER`, `R3HD_NATIVE_VSYNC`, `R3HD_NATIVE_SCALE`, `R3HD_NATIVE_SCALE_PERCENT`, `R3HD_NATIVE_AA`, `R3HD_NATIVE_MSAA`, `R3HD_NATIVE_FILTERING`,
`R3HD_NATIVE_AO`, `R3HD_NATIVE_AO_STRENGTH` and `R3HD_NATIVE_AO_CHARACTERS` from the settings of the player. Change those in PC
Settings, not by hand.

`native_renderer.log` in the session folder has the messages of the renderer, `runtime.log` those of the hooks (prefix
`R3PLUME`). Lines with `missed` name draws that could not be reproduced. To see whether a problem belongs to the native
renderer, choose the emulated one in PC Settings and compare.

## Known limits

- On Linux tested with one graphics card (Radeon RX 9070 XT) and Mesa's software driver.
- Larger textures of mods appear a moment after the level: until a picture is ready, the title's own texture is drawn.
- Real-time ambient occlusion only sees what is on the screen: it changes at the edges of the picture and behind objects in front.
- On Windows on ARM64 tested with one laptop (Snapdragon X1-26-100, Adreno X1-45) and only in the first level. In one place of
  `intro_20`: 120 FPS with the preset Enhanced and 193 FPS with Original in 2560x1600, 298 FPS with Original in 720p. The
  driver ties the frame rate on the screen to its 60 Hz, also without V-Sync, so this was measured with `R3HD_NATIVE_BENCH=30`.
  Baked ambient occlusion takes 3 ms of a frame there. The emulated renderer had a black screen on this laptop until
  `tools/r3hd_adreno_patch.py`: the driver reads the 512 MB of the console's memory wrongly through the kind of view it used.
- On Windows tested on one PC with two graphics cards (GeForce RTX 5070 Laptop, Radeon 780M) and not yet through the whole game.
  The whole story has been played once, on Linux. The nine bonus games (`ballmap`, `commando`, `crush`, `raz_map`, `sentinel`,
  `ship_map`, `snipe_00`, `ten_map`, `toudi_00`) were only started and played for about half a minute each, with a software driver.
- 14 of the title's 93 shaders are not converted with the others. The MLAA and copy passes are replaced, and
  `shadowmap.psh` and `redcorrection.psh` are converted as passes of the renderer. The remaining ones (`basic.psh`,
  `shadowblendscene.psh`, `shadowblur.psh`) are loaded by the title and never used. Nothing reads the places where it keeps
  `basic.psh`, and the only function that sets the other two (0x821F7620, a blur of the shadows) is called from nowhere.
- Above 120 FPS with Frame Generation, PC Settings shows V-Sync as off. The native renderer uses it anyway, because it
  needs it for an even pace.

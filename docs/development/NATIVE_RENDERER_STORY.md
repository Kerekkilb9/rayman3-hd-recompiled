# The story of the native renderer

Why it exists, where the ideas came from, what went wrong on the way, what made it fast, and where it should go. How it works
and how to build it is in [NATIVE_RENDERER.md](NATIVE_RENDERER.md).

State: 25 December 2026, based on port 1.8.0. Still called experimental.

## The goal

**Rayman 3 HD should look like it does on the console and cost as little as a game made for the PC.**

Two steps:

1. **Be faster than emulating the console's graphics chip.** Reached: six to nine times as fast on an integrated graphics
   card, see [Performance](#performance).
2. **Cost about twice as much as the PC version of 2003, not more.** To match it is not the aim. It was compiled for PC
   processors, while this game is translated code of a console with another processor and another byte order, and the HD
   version has better textures and more effects. Reached closely enough: the work of the graphics card went from 5.5 times
   that of the PC version to 2.9 times, and to 2.4 times without anti-aliasing ([measurement](#performance)). A third of the
   2.4 is not the game, but fitting the picture to the screen. Without that part it is about 1.6 times.

## Why it exists

The port runs the translated code of the game, but the game still talks to the graphics chip of the Xbox 360. The normal
renderer emulates that chip: the game writes commands for hardware that is not there, and the runtime reads and translates
them again. This works well and is the stable choice, but it costs time in every frame, and more at a higher resolution.

A native renderer listens one level higher, where the game still says "draw this mesh with this material". There is nothing to
emulate, and the picture is under control: resolution, anti-aliasing and new effects can change while the game runs.

It also began as an experiment, to find out whether it can be done at all.

The picture is meant to be the same:

![The same place with the emulated and the native renderer](native_renderer/emulated_and_native.jpg)

## Where the ideas came from

| Project | What it gave |
|---|---|
| [Plume](https://github.com/renderbag/plume) | the graphics layer over Direct3D 12 and Vulkan that this renderer draws with |
| Eternal Sonata: Reprise | the example that a recompiled Xbox 360 game can get a renderer on Plume |
| Unleashed Recompiled | compile shaders before they are needed; use the calling convention of the console to make translated code faster |
| [Rayman 3 HD Recompiled](https://github.com/MysteriousAeon/rayman3-hd-recompiled) by MysteriousAeon | the port that all of this lives in, its high frame rates, frame generation, 16:10 and HD+ corrections |
| SMAA, XeGTAO | anti-aliasing by the authors of the game's own MLAA; ambient occlusion by Intel |

The game helped as well: it ships the HLSL source of its shaders.

## How it grew

| When | Step |
|---|---|
| 20 December | A separate recompilation of the game, made for experiments. First a captured frame, then a second window with the level as lines, then filled triangles, textures, and the game's own shaders with animated characters |
| 21 December | Shadows, movies, SMAA, mipmaps, soft particles. The emulated chip is switched off and Plume draws into the game window. Search for everything that was missing, then the first benchmarks |
| 22 December | Moved into MysteriousAeon's port, the hardest way of several. 16:10, high frame rates, frame generation, choice of the renderer in the settings. Own fork. Shaders compiled at the start, ambient occlusion, settings that change while the game runs, first Linux build with Vulkan in the night |
| 23 December | First test on a real Linux PC (Fedora, Radeon RX 9070 XT). Programs for AVX2 and AVX-512, faster translated code, merge with port 1.8.0 |
| 24 December | Resolution scale from 50 to 200 %, choices for the ambient occlusion. Two frames in work. First tests on an integrated Radeon 780M and against the PC version of 2003, then no copies of the picture that nobody reads |
| 25 December | Cheaper anti-aliasing, shadows and resolution scale, anti-aliasing in the settings. The goal for the graphics card is reached |

![Six pictures: a frame as lines, filled triangles, first textures, animated characters, the game window, the port on Linux](native_renderer/timeline.jpg)

It went this fast because it stands on other people's work, and because the code is written with AI assistance (Claude). The
direction, the decisions and the tests in the game are made by people.

## Rules

They come from decisions made on the way:

- **Mistakes of the game stay.** Black steam in one level, a ring with a gap around the timer of a power-up: when the
  original does the same, it is not corrected. Footage of an Xbox Series S and the emulated renderer are the reference.
- **Improvements are options and off by default.**
- **The game logic is not a place for risky tricks.** Only functions that draw are rewritten in a faster form.
- **Small gains count.** Not everybody has a fast processor, and a few percent several times add up.
- **Nothing of the game is shared.** Shaders, translated code and baked data are made on the player's or builder's computer.
- **Unknown things must be visible.** What cannot be drawn gets a line in the log and a simple substitute.

## Problems on the way

### The picture

| What we saw | What it was |
|---|---|
| Characters stood in one stiff pose | The game's vertex shaders animate them. Calculating positions on the processor was the wrong way; the shaders had to run on the graphics card |
| Objects in rainbow colors, now and then after a change of level | The game creates new vertex layouts at the address of old ones. Our cache went by the address only |
| Sometimes a wrong sky | The same with textures: new contents at an old address. They are now compared by a fingerprint |
| Crash in the graphics driver | The 1024 places for samplers were used up, because sets of them were never released |
| Rings on the water missing | Empty depth decoded to 1.0000001 instead of 1, and the game's shader threw the particle away |
| The game was visible twice, small in a corner | Glow is drawn into a smaller target, and we drew it into the scene |
| A room with a mirror full of purple shapes | The game draws the reflection first and then clears the depth. We did not see the clearing |
| Boards of the slide levels with black pieces | Two causes. Positions were not exact enough far from the center of the world. And the textures are only 16x16: the console packs such small ones together with their smaller copies, and we read from the wrong place |
| Makuku's head stretched above 60 FPS | A bug of the port: blending two poses lost a part of the matrix. Fixed in the port too |
| Objects at the top and bottom disappear in 16:10 | Another one of the port: the wider picture was not known to the code that skips invisible objects. Fixed in the port too |

![Before and after: boards of a slide level, Makuku above 60 FPS, ambient occlusion on Rayman](native_renderer/problems.jpg)

### Behaviour

- **Half a second of standstill when a cage breaks.** Our own mistake. The game waited for a sign from the graphics chip,
  and we had stopped sending the chip its work. After 500 ms the game gave up waiting.
- **Snowballs that broke in a strange way.** They appeared after more than 43,000 functions had been changed to a faster form. It
  happened rarely, and neither tests nor switching half of the functions back and forth found the cause. So the change was
  taken back for everything except functions that draw. It has not happened since.
- **"New game" pressed OK 60 times per second.** The game ignores that no key was pressed and reads what an earlier function
  left in memory. Our faster functions left something else there. The original port is not affected.
- **Water that jumps without a frame rate limit.** The longest wrong track. It was seen on a Radeon with Linux, so we
  suspected the driver, rounding in the shaders and texture filtering. The rounding did need a correction, but the water
  still jumped. The real cause: the waves move one step with every second *drawing* of the water, 30 steps per second at 60 FPS and 1,000 at 2,000 FPS.
- **A faster game instead of more frames.** In the first version the engine had no separate clock for its logic, so
  without a limit everything moved faster. The high frame rate mode of the port solves that.

### Stutter

- Pipelines compiled at their first use cost up to 270 ms. The game has few enough shaders to compile all combinations once:
  4,282 of them take 0.2 s on the test PC at the first start and are cached by the driver.
- 16 textures of a level took 54 ms, now 29 ms: decoding moved to several threads, large textures are split between them.
- One stutter in a mountain level is in the original too. It stays.

### Ambient occlusion

XeGTAO is made for games that average several frames. This one does not, so grain crawled over the walls: 30 % of the shaded
pixels changed when the picture moved by a few pixels, 5 % with a blur of our own. Then it made Rayman dirty, because the
effect reaches farther than he is tall. The characters are now left out unless the player wants it. And because a game from
2003 should run on slow hardware, there is a second method that calculates the shadows of a level once.

### Things that were tried and dropped

| Idea | Why not |
|---|---|
| Put the frame together on a second thread | The game starts its next frame at once and had to wait for nearly all of it |
| Correct the ring around the timer | A mistake of the game |
| The faster form for the whole game logic | The snowballs |
| Frame generation as the normal mode | It works, but real frames are better, and there is room for them. It is still an option |
| One graphics API for both systems | Little to win: 255 of about 8,800 lines are specific to one of them |
| The Ultra level of the ambient occlusion | Three times the samples of High, no visible difference |
| A small map of where characters cast shadows, to skip samples | The shadows already cover only a small area around the characters |
| The title's texture filtering as an option for slow cards | 4 % of a frame in 1440p on a Radeon 780M, and blurred textures for it |

## Performance

All numbers come from one laptop (Ryzen 7 260, GeForce RTX 5070 Laptop) unless noted. Its processor and its graphics
card share one power budget: when one of them works harder, the other gets fewer watts and a lower clock. So the same place
can differ by a few percent, unless the clock of the card is locked. Compare only numbers inside one table:
the measured places, the resolution and the way of measuring differ between them.

**Against emulation.** Separate recompilation, one place, about 159 draws:

| | Native | Emulated | |
|---|---|---|---|
| 1280x720, first version | 568 FPS | 534 FPS | +6 % |
| 2560x1440, first version | 583 FPS | 242 FPS | +141 % |
| 1280x720, after the first optimizations | 859 FPS | 565 FPS | +52 % |

In the port, 1280x720, about 161 draws, both without the diagnostic call in every function:

| | Native | Emulated | |
|---|---|---|---|
| Average | 823 FPS | 611 FPS | +35 % |
| Slowest 1 % | 539 FPS | 400 FPS | +35 % |
| Processor time per frame | 2.07 ms | 4.01 ms | half |

On the integrated Radeon 780M of the same laptop the difference is largest. Port, one place in Intro_17, about 136 draws,
1920x1200 screen, ambient occlusion off:

| Rendering resolution | Native | Emulated | |
|---|---|---|---|
| 720p | 877 FPS | 143 FPS | 6.1 times |
| 1440p | 374 FPS | 40 FPS | 9.4 times |

In the first test of this card the native renderer had 474 and 156 FPS (3.3 and 3.9 times). The picture was compared then,
and it was the same in both. So on such a card 1440p with 60 FPS is only possible with the native renderer here. On a fast card the processor hides most
of this. The two do not do exactly the same work: the native renderer draws the full 16:10 picture and smooths edges in its own
way, the emulated one runs the title's smoothing.

**Against the PC version of 2003.** Radeon 780M, the beginning of a new game, both at 72 FPS (the PC version does not go
higher on its own) and with nearly the same number of pixels, ambient occlusion off:

| | Pixels | Load of the graphics card | Compared |
|---|---|---|---|
| PC version | 1024x768 | 6.1 % | 1 |
| Native renderer, 24 December | 1126x704 | 33.3 % | 5.5 times |
| Native renderer, 25 December | 1126x704 | 17.5 % | 2.9 times |
| the same with Anti-aliasing off | 1126x704 | 14.9 % | 2.4 times |

As far as we know the PC version does not smooth edges, so the last line is the fair one. The card ran at its lowest clock,
800 MHz, with the PC version. For the native renderer the clock was not noted, but the shadow map pass, whose size never
changes, took 3.4 times as long as at full clock, which also means about 800 MHz.

Time of the card per frame in that last line, 1.87 ms together:

| Part | Time |
|---|---|
| scene | 0.92 ms |
| final pass: gamma curve and fitting the picture to the screen of 1920x1200 | 0.45 ms |
| resolution scale of 88 % | 0.18 ms |
| character shadows | 0.14 ms |
| shadow map | 0.13 ms |
| HUD | 0.05 ms |

The final pass and the resolution scale are a third of it. The PC version probably does not pay for them, because in full
screen the display hardware enlarges its picture. Without them the native renderer needs about 1.6 times the work.

The processor is hard to compare. All threads of the native renderer together need 0.35 to 0.40 of a core, before 0.49. The
PC version needs 0.98, but it seems to wait for the next frame in a loop, which fills a core without doing anything.

**What the steps brought**

| Step | Effect |
|---|---|
| Do not wait for the chip that is not there; remember the state of the gamepad | +17.5 % |
| Better limit for that waiting; remember lookups within a frame | +5 % |
| Do not write commands for the old chip | most of the way from 709 to 859 FPS |
| Vertices of the levels uploaded once, then only compared | not measured alone |
| Without the diagnostic call, register helpers built in, simpler access to the stack | +13 % in the fork |
| Registers as local variables in 3,361 drawing functions | +6 % |
| Programs for AVX2 and AVX-512 | +0.8 % and +2.1 % |
| Waiting threads sleep (Linux) | 99.9 % to 1.7 % of a core while waiting |
| Two frames in work, three pictures in the swap chain | +19 % when the graphics card is the slowest part, and 16 % less latency |

In the fork, in the high frame rate mode, this place went from about 1,310 to about 1,580-1,650 FPS. The Radeon RX 9070 XT with
Linux draws another place at about 1,490-1,550 FPS in 2560x1440.

**On an integrated graphics card.** Radeon 780M in the same laptop, on its own 1920x1200 screen, Intro_17, no limit:

| Rendering resolution | Ambient occlusion | FPS | GPU time |
|---|---|---|---|
| 720p (1280x800) | off | 470 | 2.0 ms |
| 720p | baked | 437 | 2.2 ms |
| 720p | real-time, High | 294 | 3.3 ms |
| 1080p (1920x1200) | off | 254 | 3.8 ms |
| 1440p (2560x1600) | off | 155 | 6.3 ms |

These numbers are from before the renderer stopped copying pictures that nobody reads. Afterwards, in one place of Intro_17
with 136 draws, ambient occlusion off:

| GPU time | 720p | 1440p |
|---|---|---|
| before | 1.98 ms | 6.25 ms |
| only the copies that something reads | 1.33 ms | 3.53 ms |
| soft particles read the depth itself | 1.22 ms | 3.15 ms |
| no copies, SMAA with a mask | 1.04 ms (880 FPS) | 2.63 ms (361 FPS) |
| the same with Anti-aliasing off | 0.91 ms (990 FPS) | 2.10 ms (445 FPS) |
| shadows only where they can fall, Anti-aliasing on | 1.04 ms (877 FPS) | 2.53 ms (374 FPS) |

Resolution Scale at 70 % brought little in 1440p, because the scaling itself took 0.64 ms: 2.26 ms and 415 FPS. Without the
depth, which the HUD never uses, it takes 0.28 ms: 1.84 ms and 505 FPS.

Fewer calculations alone changed little in 1440p: one filtered read instead of four in the final pass brought nothing, and the
smaller shadow pass only 0.04 ms. Less data to read and write helped every time. So the memory, which this card shares with
the processor, is probably the limit there.

Two frames in work give 9 % there (232 to 254 FPS in 1080p). The baked occlusion costs 0.2 ms and the real-time one 1.3 ms:
on such a card this is the difference it was made for.

**Where the time goes now.** Most of a frame is the game's own code. With effects like real-time ambient occlusion the
graphics card is the slowest part, and it is busy for 99 % of the time. Before, with one frame in work, it was 85 %: the card
waited while the next frame was recorded.

## What is still missing

- Nobody has played the whole game with it. Three rare shaders of the game have never been seen in use.
- HD texture mods do not show. It is the only thing the emulated renderer can do and this one cannot.
- It has run on three graphics cards: GeForce RTX 5070 Laptop, Radeon RX 9070 XT (Linux) and the integrated Radeon 780M. None
  of them is old.

## Plans

In this order for now, and nothing here is a promise.

**To lose the word "experimental"**
1. Play the whole game, and look at everything that seems wrong.
2. Older hardware, and heavier levels on the integrated Radeon 780M.
3. HD texture mods.

**Speed**

4. Let the display hardware enlarge the picture, as with the PC version, when the game runs below the resolution of the screen.
   Only worth it if Windows really leaves that to the display hardware.
5. Let the compiler optimize with a profile of the running game.
6. Better upscaling below 100 % resolution scale.

**The picture, always as an option**

7. Sharper character shadows. The game uses 1024x1024.
8. Stronger anti-aliasing. The present one finds the same edges as the console, so dark places keep their steps.
9. Baked ambient occlusion calculated by the graphics card, behind the loading screen. Today the processor needs about 1 to
    7 seconds at the first visit of a level, and the shadows appear only after that. While a level loads, the card has almost
    nothing to do, so the work would not cost frames, and the level would start with its shadows. It also makes a finer
    grid possible, which keeps smaller details. The version for the processor stays as a fallback.
10. Ultrawide screens. The hardest one, because the game skips everything outside a 16:9 picture.

## Given back

Problems of the port that turned up here go back to its author as small, separate changes:

- stretched characters above 60 FPS and 16:10: part of port 1.8.0,
- waiting threads on Linux: pull request #23,
- start with Python 3.15 on Linux: pull request #24,
- water above 60 FPS: to be confirmed with the emulated renderer first.

The pictures show Rayman 3 HD, a game by Ubisoft. They are screenshots; no files of the game are part of this repository.

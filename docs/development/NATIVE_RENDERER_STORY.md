# The story of the native renderer

This document tells why the native renderer exists, why it uses the tools it uses, what went wrong on the way, what made
it fast, and what is planned. You do not need to be a programmer to read it. How the renderer works inside and how to
build it is in [NATIVE_RENDERER.md](NATIVE_RENDERER.md).

State: 31 December 2026, based on version 2.0.0 of the port. The renderer is still called experimental.

## Words used here

| Word | Meaning |
|---|---|
| Port | *Rayman 3 HD Recompiled*: the Xbox 360 version of the game, translated so that it runs as a normal PC program |
| Recompilation | translating the finished program of the game from the processor of the console to the processor of a PC, ahead of time. The original source code is not needed |
| [ReXGlue](https://github.com/rexglue/rexglue-sdk) | the toolkit that does this translation and gives the game the system functions it expects from an Xbox 360 |
| Renderer | the part of a program that draws the picture |
| Emulated renderer | the normal renderer of the port. It imitates the graphics chip of the Xbox 360 |
| Native renderer | the subject of this document. It draws directly with the graphics card of the PC, without imitating the chip |
| Shader | a small program that runs on the graphics card, for example to calculate the color of a surface |
| Draw | one order to the graphics card: "draw this object". A frame of this game has roughly 130 to 230 of them |
| Frame time | how long one frame takes, in milliseconds (ms). Lower is better. 60 frames per second (FPS) leave 16.7 ms for each |
| Depth | how far away every pixel of the picture is. The card needs it to know what is in front |
| HUD | what lies on top of the picture: score, energy, texts |
| Anti-aliasing | smoothing the steps on slanted edges |
| Ambient occlusion | soft shadows where surfaces meet, for example in corners. The game itself does not have this effect |

## The goal

**Rayman 3 HD should look like it does on the console and cost as little as a game made for the PC.**

Two steps:

1. **Be faster than emulating the console's graphics chip.** Reached: 8.5 to 12.5 times as fast on an integrated graphics
   card, see [Performance](#performance).
2. **Cost about twice as much as the PC version of 2003, not more.** To match it is not the aim. It was compiled for PC
   processors. This game was compiled for a console with a different kind of processor and then translated, which always
   costs something, and the HD version has better textures and more effects.

   Reached closely enough. At the first measurement the graphics card had 5.5 times as much work as with the PC version.
   Now it has 2.9 times as much, or 2.4 times with anti-aliasing turned off. About a third of those 2.4 is not spent on
   the game, but on enlarging the finished picture to the size of the screen. Without that part it is about 1.6 times. The
   numbers are in [Performance](#performance). They are from 25 December. The renderer has become faster since then, so it
   should be about twice as much now, but this has not been measured again.

A third goal came on 28 December: **60 FPS on the first Nintendo Switch**, in the hand, with 1280x720 pixels. See
[On the Nintendo Switch and Android](#on-the-nintendo-switch-and-android).

## Why it exists

The port runs the translated program of the game, but the game still believes that it talks to the graphics chip of the
Xbox 360. It writes orders for a chip that is not there. The emulated renderer reads these orders and translates them for
the graphics card of the PC. This works well and is the stable choice, but the translation costs time in every frame.

The native renderer listens one step earlier, at the moment when the game says "draw this object with this material". It
passes this on to the graphics card directly, so nothing has to be written for the old chip and translated back. It also
has full control over the picture: resolution, anti-aliasing and new effects can change while the game runs.

It also began as an experiment, to find out whether it can be done at all.

Both renderers are meant to show the same picture:

![The same place with the emulated and the native renderer](native_renderer/emulated_and_native.jpg)

## Why these tools

The renderer stands on the work of other people. This is what was chosen, and why.

### Plume: talking to the graphics card

[Plume](https://github.com/renderbag/plume) is a library that lets one renderer work with several graphics interfaces:
Direct3D 12 on Windows and Vulkan on Linux. Without it, most of the renderer would have to be written twice.

The idea came from *Eternal Sonata: Reprise*, a PC version of another Xbox 360 game made in the same way. It is built with ReXGlue, like this
port, and it draws with Plume. That was a good sign that the two work together. Plume is also open source, so it could be
adapted where something was missing.

### SMAA: smooth edges

The Xbox 360 version smooths its edges with a method called MLAA. The native renderer uses its successor, SMAA, instead:

- it comes from the same author, Jorge Jimenez, and his colleagues, so it continues the same idea,
- it gives better results, for example on slanted lines,
- it was made for newer graphics cards than the one in the console,
- it is open source.

It looks for edges in the same way as the method of the game, with the same sensitivity, so the character of the picture
stays.

There is also **MSAA**, a choice for faster graphics cards. SMAA looks at the finished picture and guesses where the edges
are. MSAA really draws every edge with 2, 4 or 8 points per pixel, so thin parts stay steady while the picture moves. It costs
more time and memory and does not see edges inside textures, so both can work together. The game draws every object with its
final color at once ("forward"), which is why MSAA fits in without changes to its shaders.

### XeGTAO: ambient occlusion

[XeGTAO](https://github.com/GameTechDev/XeGTAO) by Intel is open source and fits this renderer. Many methods want
information that a game from 2003 does not give, for example the direction that every surface faces. XeGTAO can work with
the depth of the picture alone, and the depth is always there. It also has several quality levels.

It did not fit perfectly, and that is why it can be slower here than in other games: this renderer has to do more smoothing
of its own. The reason is under [Ambient occlusion](#ambient-occlusion).

### Unleashed Recompiled: how to make translated code faster

*Unleashed Recompiled*, a PC version of the Xbox 360 game Sonic Unleashed made by fans, is the gold standard for such translated games. It made sense
to learn from it. Two of its ideas are used here:

- **Prepare shaders before they are needed.** Otherwise the game stops for a moment whenever something appears for the
  first time.
- **Keep values where the processor reaches them fastest.** The translated game stores every value of the console's
  processor in memory, because any other function might want to read it. That is safe but slow. The makers of the console
  laid down rules about which values one function may expect from another; programmers call them the ABI. Where the game
  follows these rules, most values can stay inside the processor, and the code becomes faster.

### RPCS3: how to make translated code shorter on ARM

*RPCS3* is an emulator of the PlayStation 3, whose processor is a close relative of the one in the Xbox 360, and it also runs
on computers with ARM processors. Our translated code imitated instructions of ordinary PC processors there, which can take
21 steps for something that ARM does in 6. RPCS3 showed which ones are worth replacing. The code here is written anew, because
the license of RPCS3 does not fit this project, and it gives exactly the same results.

### The port itself

[Rayman 3 HD Recompiled](https://github.com/MysteriousAeon/rayman3-hd-recompiled) by MysteriousAeon is the home of all of
this. High frame rates, frame generation, the 16:10 picture and the corrections called HD+ come from there.

The game helped as well: it contains the readable source text of its shaders, not only the finished ones.

## How it grew

| When | Step |
|---|---|
| 20 December | A separate translation of the game, made only for experiments. First the contents of one frame were recorded. Then a second window showed the level as lines, then as filled triangles, then with textures, and at last with the game's own shaders and moving characters |
| 21 December | Shadows, movies, smooth edges, soft smoke and other particles. The imitated graphics chip was switched off, and the native renderer drew into the window of the game. Then a search for everything that was still missing, and the first speed tests |
| 22 December | The renderer moved into MysteriousAeon's port. This was the hardest of the possible ways, but the only one with everything the port already offers: 16:10, high frame rates, frame generation, settings. Shaders are prepared at the start, ambient occlusion was added, and settings can change while the game runs. First version for Linux in the night |
| 23 December | First test on a real Linux PC (Fedora, Radeon RX 9070 XT). Versions of the program for newer processors (AVX2 and AVX-512), faster translated code, and all changes of port 1.8.0 taken over |
| 24 December | The 3D picture can be drawn at 50 to 200 % of the chosen resolution, and there are more choices for ambient occlusion. The next frame is prepared while the card still draws the last one. First tests on a graphics chip without its own memory (Radeon 780M) and against the PC version of 2003. After them the renderer stopped making copies of the picture that nobody uses |
| 25 December | Cheaper anti-aliasing, shadows and scaling, and a switch for anti-aliasing in the settings. The goal for the graphics card is reached |
| 26 December | Scenes of the game can be skipped. The game cannot do that by itself, so it now runs through them very fast behind a dark picture. First version for Windows on ARM64, tested on a laptop with a Snapdragon processor |
| 27 December | A look for mistakes in a snow level (`mount_50`): the snow, the snowmen and the health bars were corrected. A new option moves the score and the health bars to the edges of a 16:10 screen |
| 28 December | The black screen of the emulated renderer on the ARM laptop was solved (see [below](#problems-on-the-way)). MSAA was added as a second, more exact way to smooth edges. Slow graphics cards no longer wait for the processor when V-Sync is on. The last copies of the picture went away, and the graphics card can leave out hidden parts earlier: without anti-aliasing a frame takes a third less time on the Radeon 780M than at the beginning of the day. MysteriousAeon decided to use this renderer as the normal one on the Nintendo Switch and Android |
| 30 December | Version 2.0.0 of the port appeared, with this renderer on Android and the Nintendo Switch. Everything new in it was taken over here: the wide view for ultrawide screens also works with this renderer, and both renderers share one row for MSAA. A friend finished the whole game with this renderer on a Radeon RX 9070 XT with Linux: 11 hours in 7 sessions without a crash, with a list of 24 remarks |
| 31 December | The first of these remarks was solved: falling snow that flickered while the camera turned (see [below](#problems-on-the-way)). Then a search for work that the Nintendo Switch does not have to do: pixels of smoke and light that change nothing are not blended any more, a texture is read in a cheaper way, and the depth takes half the memory. The picture stays the same. On the Radeon 780M the first of the three brought nothing that can be measured; what they bring on the Switch is not known yet |

![Six pictures: a frame as lines, filled triangles, first textures, animated characters, the game window, the port on Linux](native_renderer/timeline.jpg)

It went this fast because it stands on other people's work, and because the code is written with AI assistance (Claude).
The direction, the decisions and the tests in the game are made by people.

## Rules

These rules come from decisions made on the way:

- **Mistakes in the rendering of the game stay, small things may be corrected.** The first are hard to correct. In one level the steam is black, and the ring around the timer of a power-up has a gap.
  The original does the same, so it is not corrected. To check this, the picture is compared with the emulated renderer
  and with recordings of the game on an Xbox Series S. Small things with a clear cause
  are corrected: the dark streaks in falling snow, and the uneven frame of the health bars.
- **Improvements are options.** The renderer starts with the preset *Enhanced*: sharper textures in the distance, soft shadows
  in the corners, and the corrections of the port. The preset *Original* gives the picture of the game as it was. Everything
  else is off until the player wants it.
- **No risky tricks in the game logic.** Physics, collisions and enemies run in the safe, slower form of the translated
  code. Only functions that draw got the faster one.
- **Small gains count.** Not everybody has a fast PC, and a few percent several times add up.
- **Nothing of the game is shared.** Shaders, translated code and baked data are made on the player's or builder's
  computer.
- **Nothing may go missing silently.** If the renderer meets something it does not know, it writes that into its log file
  and draws a simple replacement.

## Problems on the way

### The picture

| What we saw | What it was |
|---|---|
| Characters stood in one stiff pose | The movement of the characters is calculated by the game's shaders. We had calculated the positions on the processor, without that movement. The shaders had to run on the graphics card, as in the game |
| Objects in rainbow colors, now and then after a change of level | The game reuses memory: after a change of level, a new description of an object can lie where an old one was. We had remembered the old one by its place only |
| Sometimes a wrong sky | The same with pictures: a new texture in the place of an old one. Textures are now compared by their contents |
| The game crashed in the graphics driver | The card has 1,024 places for certain settings of textures (samplers). We took new ones and never gave the old ones back, until all were used up |
| Rings on the water were missing | Where nothing had been drawn, the depth came out as 1.0000001 instead of 1. A shader of the game took that for "behind everything" and left the ring out |
| Whole pieces of the ground and of rocks were missing, and the sky showed through the holes | It depended on luck. Before an object is drawn, we read a short description of how its points are stored. We always read 256 bytes, although the description is shorter. This one lay so close to the end of the game's memory that a part of the 256 bytes was already outside. So the reading failed and the object was left out. Now we read only the description itself. The log file had named the missing object, so the cause was found within minutes |
| The baked shadows disappeared near a pond | The game draws the level twice there, first upside down for the reflection. We took the position of the camera from the first draw, so from the mirror image. The shadows were looked up in wrong places. And 70 objects did not seem to be where they belong, so they were taken for moving ones and got no shadows any more |
| The real-time shadows darkened a glowing edge along a reflecting floor | The floor is a transparent plate with the reflection below it. The shadows took it for solid ground, so the edge where the light comes from became a dark corner. The baked shadows never counted transparent things; the real-time ones now leave such a floor out as well |
| Planks of a bridge had large black spots | The planks give way a little when Rayman walks over them. For the renderer that meant "this object moves, so it gets no baked shadows of its own". But then the planks showed the shadows of the beams below them, where it is almost black. Now such small movements do not count. And an object that really moves, such as a door, keeps the values of its own surface |
| Snowmen were almost black, and a black spot stayed on the ground after Rayman had destroyed one | The level file contains a snowman several times in the same place: whole, damaged, and as a heap of remains. The game shows one of them. The baked shadows were calculated with all of them at once, so the snowman stood inside of his own remains. Things that Rayman can break are now left out |
| Baked shadows were missing in levels far away from the middle of the world | The shadows are stored in small boxes, numbered from the point 0, 0, 0 of the world. There were 1,024 numbers in each direction, and some levels lie partly or completely outside of them. A log of a player showed it: "0 bricks" in a music level. Now the numbers start in the middle of each level. The music levels do not need shadows, so they are left out on purpose now, but `ship_map` gets all of its shadows |
| In a level with falling snow, dark lines and triangles flew across the picture | A mistake of the game itself. The part that draws the snowflakes does not say which shader it needs, so it gets the one that was used last. If a character was drawn before, this is the shader that bends arms and legs, and it pulled the snowflakes apart. The game has a second, very similar part that does it right, so the snowflakes now get the shader from there |
| The snow became weak or bright again while the camera turned | The same mistake of the game, in cases that the first correction had left out. The snowflakes also took the shader of a copy of the whole picture, or the moving texture of another object. Which object comes before them depends on where the camera looks. They now always get their own shader. The log of a friend who played the whole game showed it: it names every draw without a known shader |
| The frame of the health bar had a step | Also in the original game. The frame is put together from pieces of one picture: the wooden board with a short piece of the two rails, a long middle, and the round end. In the picture the rails next to the board are about one and a half pixels too high. Now the first piece ends right behind its rivets and is moved to the height of the others. The red filling also reaches the round end now. The bar of the bosses had the same mistake in the other direction. The rails were also so thin that the upper one almost disappeared, because the red filling covers a part of it. They are now half as thick again |
| The game was visible twice, once small in a corner | The game draws its glow effect into a separate, smaller picture. We drew it into the main one |
| A room with a mirror was full of purple shapes | The game first draws the reflection, then deletes the depth and draws the room. We had missed the deletion, so parts of the room counted as hidden |
| Boards in the levels where Rayman slides had black pieces | Two causes. Positions were not exact enough far away from the center of the level. And the textures of the boards are tiny, 16x16 pixels: the console stores such small textures in a special way, and we read from the wrong place |
| Makuku's head was stretched above 60 FPS | A mistake of the port, not of the renderer: when it calculated a pose between two others, a part of the position was lost. Corrected in the port too |
| The ring around the target and the $ sign above enemies flickered above 60 FPS | Also a mistake of the port. The game thinks 60 times per second, and in the frames between it should only draw. But over a reflecting floor it draws these signs twice, first for the reflection, and there it also removed the old ones. A sign lives for one step only, so it was gone until the next step: in a test it was visible in 14 of 60 pictures, now in all 60 |
| Rayman jumped up for a moment when he stopped playing around while waiting | A mistake of the port, only above 60 FPS. For the frames in between it takes the middle of two poses of the skeleton. But when such an animation begins or ends, the game rebuilds the skeleton: 21 of 26 bones hang on another bone than before. The middle of two different skeletons is no pose at all, and for a sixtieth of a second Rayman stood almost his own height too high. At such a change the port now shows the new pose at once |
| The emulated renderer had a black screen on the ARM laptop, while the native one worked | A mistake of the graphics driver of the Snapdragon processor. The emulated renderer keeps the whole memory of the console, 512 MB, in one block on the graphics card. The driver gave back only zeros from it, so the card got no shapes to draw, and it reported no error. More than 30 runs with other settings changed nothing. A small test program without the game then found the cause: read in another way, the same block gives the right numbers. On these cards the port now reads it that way |
| Hoodlums with rifles changed their clothes for a moment, all at the same time | A mistake of the game itself, also seen on an Xbox Series S. There are two kinds with different clothes, but they share one body. Before the game handles a hoodlum, it chooses the right picture for him. It does not draw him at once, though: he is put into a list, and the list is drawn later. The chosen picture is kept in a place that belongs to the body, so the next hoodlum replaces it, and in the end all of them wear the clothes of the last one. Now each place in the list remembers its own picture. This is an option of HD+ and works with both renderers |
| Objects at the top and bottom disappeared in 16:10 | Also a mistake of the port: the game leaves out objects that are not visible, and that code did not know that the picture had become higher. Corrected in the port too |

![Before and after: boards of a slide level, Makuku above 60 FPS, ambient occlusion on Rayman](native_renderer/problems.jpg)

![Before and after: falling snow, a snowman with baked shadows, the frame of the health bar](native_renderer/corrections.jpg)

### Behaviour

- **The game stood still for half a second when a cage broke.** Our own mistake. At this moment the game waits for a sign
  from the graphics chip that its work is done. We no longer sent any work to the chip, so the sign never came, and the
  game gave up after half a second.
- **Snowballs broke in a strange way.** This appeared after more than 43,000 functions of the game had been changed to a
  faster form. It happened rarely, and no test found the function that caused it. So the change was taken back for
  everything except functions that draw. It has not happened since.
- **A graphics card that was too old only gave a dark window.** The message about it told the player to choose the other
  renderer in the settings. But without a picture nobody could open them. Now the card is checked before the game starts. If
  it cannot do what is needed, a message says so and the game starts with the emulated renderer by itself.
- **"New game" pressed OK 60 times per second.** On the page for the name, the game ignores that no key was pressed and
  reads a value that another function happened to leave in memory. Our faster functions left a different value there. The
  original port is not affected.
- **The water jumped when the frame rate had no limit.** This took the longest to understand. It was seen on a Radeon with
  Linux, so we suspected the driver, rounding errors and the textures. The real cause is in the game: the waves move on by
  one step with every second drawing of the water, no matter how much time has passed. That is 30 steps per second at 60
  FPS, but 1,000 at 2,000 FPS.
- **The picture stopped for a moment every five seconds.** Only on the Radeon 780M, a graphics chip inside the processor, and
  only after a few levels. First we suspected our own log, which writes something every five seconds as well, but the times did
  not fit. The memory did: in two sessions the stops began when the game used about 480 MB, and this chip has 512 MB of its own.
  The renderer had reserved 192 MB just in case and needed a small part of it. Now it reserves 80 MB, and the stops are gone.
  Textures of earlier levels are freed now as well; before, they stayed until the end of the game.
  Most likely Windows had been moving the data that no longer fitted, but we have not proven that.
- **The whole game ran faster instead of smoother.** In the first version every additional frame also moved the game on.
  The high frame rate mode of the port separates the two, so the renderer uses that now.

- **A graphics card that stopped answering, in someone else's game.** A player of the original port reported that his Radeon hung
  in the level `mount_50`. The author found a shader that reads beyond the end of its data. We looked for the same mistake
  here: the shaders of the characters took the number of a bone from the model without checking it. In 7.6 million points of
  the first level no number was wrong, but nothing would have stopped one. Now they stay within the 32 bones that exist.
- **Mods with larger textures did not show.** For a long time this was the only thing that the emulated renderer could do and
  this one could not. A mod describes a texture of the game by its size and a checksum. The native renderer now calculates
  the same checksum and draws the picture of the mod instead. The code that reads the pictures already existed in the port,
  so the same mods work with both.
- **After a skipped scene the camera stood still.** Murfy waits for the end of each sentence before he says the next one. We
  ran the game through the scene 45 times faster, but the sound still played at its normal speed. So he got stuck at his
  second sentence, while the rest of the scene went on without him. Now the sound is calculated just as fast, only nobody
  hears it.

- **After the change to version 2.0.0 the Linux package refused its own shaders.** The file with the converted shaders now
  says how it was made, and the program checks that. One of the four files that this description covers was missing in the
  package, so the two never agreed and the game went back to the emulated renderer. Now the package takes all of them.
- **The tips kept the old buttons.** The button pictures can be changed between Xbox and PlayStation while the game runs. The menu
  showed the new ones, but "To jump, press ..." did not. The port had written the new pictures into the memory of the game, and
  the renderer did not see it. To save time it only looks at 8 places of a picture to find out whether it has changed. The
  buttons in a text are a small part of the picture with all letters, and no such place was in them. Now every picture is
  compared as a whole once after a setting was changed.

### Stutter

- The graphics driver has to prepare every combination of shaders and settings before its first use. When this happened in
  the middle of the game, it stopped for up to 270 ms. The game has few enough combinations to prepare all 4,282 of them
  at the start. On the test PC this takes 0.2 s, once, because the driver keeps the results.
- When a level loads, 16 textures together took 54 ms, now 29 ms: several processor cores share the work.
- One stutter in a mountain level is in the original too. It stays.

### Ambient occlusion

**Why it can be slower than usual.** To be fast, XeGTAO looks at only a few points around every pixel. The result is grainy.
It smooths a part of that itself and leaves the rest to a method called TAA (temporal anti-aliasing), which Intel assumed a
modern game would have. TAA mixes every frame with the ones before it, so the grain averages out over time.

This renderer has no TAA, and that is a deliberate choice. Mixing in older frames can make a moving picture blurry and
leave trails behind moving things. There is also a second reason, which is not the fault of TAA itself: it is often used to
hide weak decisions elsewhere. Effects are calculated too roughly, because TAA will cover it up, and without TAA the game
then looks broken. Here every frame is drawn on its own and has to look right on its own.

Without TAA the rest of the grain stayed visible and crawled over the walls: 30 % of the shaded pixels changed when the
picture moved by a few pixels. So the smoothing of XeGTAO was replaced by a stronger one of our own, with four steps. It
brought this down to 5 %, but it costs time. On the RTX 5070 in 2560x1440 the whole effect takes 1.33 ms per frame, with the
smoothing of XeGTAO it was 0.96 ms. About 0.4 ms is the price for a calm picture without TAA.

Then the effect made Rayman look dirty, because it reaches farther than he is tall and darkened all of him. Characters are
now left out, unless the player turns that on.

And because a game from 2003 should run on slow hardware, there is a second, much cheaper method called "baked": it
calculates the shadows of a level once and then only looks them up. It cannot include characters and moving objects.
At first the processor did this calculation alone. It sends millions of test rays through the level and took 1 to 7 seconds at
the first visit, and the shadows appeared only after that. Now the graphics card traces the rays, already while the level
loads. The result is saved, so later visits do not calculate anything.

### Things that were tried and dropped

| Idea | Why not |
|---|---|
| Let a second processor core put the frame together | The game starts its next frame at once, so it had to wait for nearly all of that work anyway |
| Close the gap in the ring around the timer | It is a mistake of the game, and those stay |
| The faster form of the code for the whole game | The snowballs |
| Frame generation (calculated frames between the real ones) as the normal mode | It works, but real frames are better, and the renderer is fast enough to draw them. It is still an option |
| The same graphics interface on Windows and Linux | Little to win: only 255 of about 8,800 lines are written for one of the two systems |
| The "Ultra" quality of the ambient occlusion | Three times the work of "High", but no visible difference |
| A small map of where characters cast shadows, to skip work elsewhere | Their shadows can only fall into a small area around them anyway, so there was nearly nothing to skip |
| Not switching the processor between its two ways to handle extremely small numbers, as in RPCS3 | It happens about 450 times per frame in the first level and takes a thousandth of a millisecond in all. The results could change |
| Keep only the part of the picture that the HUD will cover, instead of a copy of the whole picture | Only 2 % of the picture, but it took longer than the copy: 0.27 instead of 0.22 ms on a Radeon 780M. Now there is no copy at all. If the game asks for the picture, because a menu opens, the last frame is drawn once more |
| Blurrier textures, as on the console, as an option for slow cards | Saves only 4 % of a frame in 1440p on a Radeon 780M |

## Performance

All numbers come from one laptop (processor Ryzen 7 260, graphics cards GeForce RTX 5070 Laptop and Radeon 780M) unless
another PC is named. How to read them:

- **Compare only numbers inside one table.** The place in the game, the resolution and the way of measuring differ between
  the tables.
- **A few percent can be chance.** The processor and the graphics card of a laptop share one supply of power. When one
  works harder, the other gets less and becomes slower.
- **Two parts work on every frame.** The processor decides what has to be drawn, the graphics card draws it. The slower
  one sets the frame rate.
- 720p, 1080p and 1440p are the resolutions of the 3D picture. On a 16:10 screen they are 1280x800, 1920x1200 and
  2560x1600.

### Against the emulated renderer

With the RTX 5070. The first table is from the separate translation in which the renderer began, in a place with about 159
draws:

| | Native | Emulated | |
|---|---|---|---|
| 1280x720, first version | 568 FPS | 534 FPS | +6 % |
| 2560x1440, first version | 583 FPS | 242 FPS | +141 % |
| 1280x720, after the first optimizations | 859 FPS | 565 FPS | +52 % |

In the port, 1280x720, about 161 draws. A call that only helps to find errors was removed from every function for both
renderers:

| | Native | Emulated | |
|---|---|---|---|
| Average | 823 FPS | 611 FPS | +35 % |
| Slowest 1 % | 539 FPS | 400 FPS | +35 % |
| Processor time per frame | 2.07 ms | 4.01 ms | half |

The difference is largest on the Radeon 780M. This is an integrated graphics chip: it sits inside the processor and has no
memory of its own. One place in the first level, about 136 draws, screen with 1920x1200 pixels, ambient occlusion off:

| Rendering resolution | Native, 25 December | Native, 29 December | Emulated | |
|---|---|---|---|---|
| 720p | 877 FPS | 1,210 FPS | 143 FPS | 8.5 times |
| 1440p | 374 FPS | 496 FPS | 40 FPS | 12.5 times |

The emulated renderer was measured again on 29 December and had the same numbers as before.

So on such a chip 1440p with 60 FPS is only possible with the native renderer here. On a fast card most of the difference
is hidden, because there the processor sets the frame rate.

In the first test of the 780M the native renderer had 474 and 156 FPS (3.3 and 3.9 times). The picture was compared then,
and it was the same in both. The two do not do exactly the same work: the native renderer draws the full 16:10 picture and
smooths edges with SMAA, the emulated one runs the MLAA of the game.

### Against the PC version of 2003

Radeon 780M, the beginning of a new game, ambient occlusion off. Both ran at 72 FPS, because the PC version does not go
higher on its own, and with nearly the same number of pixels. So the load of the graphics card can be compared directly:

| | Pixels | Load of the graphics card | Compared |
|---|---|---|---|
| PC version | 1024x768 | 6.1 % | 1 |
| Native renderer, 24 December | 1126x704 | 33.3 % | 5.5 times |
| Native renderer, 25 December | 1126x704 | 17.5 % | 2.9 times |
| the same with Anti-aliasing off | 1126x704 | 14.9 % | 2.4 times |

As far as we know the PC version does not smooth edges, so the last line is the fair one.

Such a comparison is only right if the card ran at the same speed both times, because it slows down when there is little
to do. With the PC version it ran at its lowest clock, 800 MHz. With the native renderer the clock was not noted, but it
can be estimated: the shadow map has the same size at every resolution, and it took 3.4 times as long as at full speed.
That also means about 800 MHz.

Where the time of the card goes in that last line, 1.87 ms per frame together:

| Part | Time |
|---|---|
| Scene: the level, the characters and the objects | 0.92 ms |
| Final pass: brightness curve of the game, and enlarging the picture to the screen of 1920x1200 | 0.45 ms |
| Resolution Scale: from 88 % to 100 % of the resolution, set only to match the number of pixels | 0.18 ms |
| Character shadows: darkening the picture where they fall | 0.14 ms |
| Shadow map: drawing the characters as seen from the light | 0.13 ms |
| HUD | 0.05 ms |

The final pass and the Resolution Scale are a third of it. The PC version probably does not pay for that: in full screen,
the screen output of the PC enlarges its picture. Without these two parts the native renderer needs about 1.6 times the
work.

The processor is hard to compare. The port with the native renderer needs 0.35 to 0.40 of one core, before 0.49. The PC
version needs 0.98, but it seems to ask again and again whether it is time for the next frame. That fills a core without
doing anything useful.

### What the steps brought

| Step | Effect |
|---|---|
| Do not wait for the imitated graphics chip, and do not ask for the state of the gamepad more often than necessary | +17.5 % |
| Wait even less, and remember the results of searches within a frame | +5 % |
| Write no more orders for the old graphics chip | most of the way from 709 to 859 FPS |
| Send the shapes of a level to the graphics card once, and later only check whether they have changed | not measured alone |
| Remove the call for finding errors, and simplify small helper functions of the translated code | +13 % in the port |
| Keep values inside the processor in 3,361 functions that draw (the idea from Unleashed Recompiled) | +6 % |
| Special versions of the program for newer processors: AVX2 and AVX-512 | +0.8 % and +2.1 % |
| Let waiting parts of the program sleep (Linux) | 99.9 % to 1.7 % of a core while waiting |
| Prepare the next frame while the card still draws the last one | +19 % when the graphics card is the slowest part, and 16 % less delay |

Together, in the high frame rate mode of the port, one place went from about 1,310 to about 1,580-1,650 FPS. A Radeon RX
9070 XT with Linux draws another place at about 1,490-1,550 FPS in 2560x1440.

### On the integrated Radeon 780M

First test, on the 1920x1200 screen of the laptop, in the first level, without a limit for the frame rate:

| Rendering resolution | Ambient occlusion | FPS | Time of the graphics card |
|---|---|---|---|
| 720p (1280x800) | off | 470 | 2.0 ms |
| 720p | baked | 437 | 2.2 ms |
| 720p | real-time, High | 294 | 3.3 ms |
| 1080p (1920x1200) | off | 254 | 3.8 ms |
| 1440p (2560x1600) | off | 155 | 6.3 ms |

Here the graphics card is always the slowest part, so this is where the renderer was made cheaper. The largest waste were
copies. The game copies the whole picture several times per frame, because the console had to: its graphics chip draws
into a small separate memory. On a PC most of these copies are not needed. One place with 136 draws, ambient occlusion
off, time of the graphics card per frame:

| State of the renderer | 720p | 1440p |
|---|---|---|
| First test | 1.98 ms | 6.25 ms |
| Only copies that something really uses | 1.33 ms | 3.53 ms |
| Smoke and other soft particles use the depth directly, without a copy | 1.22 ms | 3.15 ms |
| No copies at all, and SMAA does its most expensive step only on edges | 1.04 ms (880 FPS) | 2.63 ms (361 FPS) |
| The same with anti-aliasing turned off | 0.91 ms (990 FPS) | 2.10 ms (445 FPS) |
| Character shadows only where they can fall, anti-aliasing on | 1.04 ms (877 FPS) | 2.53 ms (374 FPS) |

**Resolution Scale** draws the 3D picture smaller and enlarges it afterwards. At 70 % it saved little in 1440p, because
the enlarging alone took 0.64 ms (2.26 ms per frame, 415 FPS). It also enlarged the depth, for the HUD, which never uses
it. Without that it takes 0.28 ms (1.84 ms per frame, 505 FPS).

**Textures stay compressed.** The textures of the game are stored in a compressed form that every graphics card can read. The
renderer used to unpack them, which made them four to eight times as large. Now it hands them over as they are. In the first
levels they take 40 MB instead of 113 MB. The 3D picture took about 40 % less time of the graphics card on two walks along the
same way (0.35 instead of 0.6 ms, near the water 0.7 instead of 1.1 ms). For so small a change this was the greatest step on
this chip.

**28 December: the last copies.** Measured at one place of the first level in 1920x1200 with baked ambient occlusion. The
steps were measured one after the other over the day, so small differences between the lines can be chance:

| State of the renderer | No anti-aliasing | MSAA 2x and SMAA |
|---|---|---|
| Before | 1.73 ms (537 FPS) | 2.95 ms (324 FPS) |
| No copy of the depth, and MSAA prepares the depth only once | 1.52 ms (645 FPS) | 2.71 ms (364 FPS) |
| No test for transparent pixels where the game does not use it | 1.45 ms (675 FPS) | 2.45 ms (403 FPS) |
| No copy of the picture for the menu | 1.18 ms (831 FPS) | does not apply |

The second step is the most surprising one. Every shader ended with the question "is this pixel transparent enough to be
left out?", as in the game. Only two or three objects per frame need it. But as long as the question is there, the graphics
card cannot be sure early what is hidden behind what. For all other objects there is now a second version of each shader
without the question. The picture is exactly the same.

**V-Sync on a slow card.** With V-Sync the renderer used to wait for the card after every frame, because the screen sets the
pace anyway. But a card that is too slow for the screen loses time that way: it waits for the processor, and then the
processor for the card. Now the next frame is prepared meanwhile in this case too. In a test with an artificially slow
processor the Radeon 780M went from 55 to 104 FPS, and the delay from 36 to 27 ms. A part of this is special to such chips: they slow
down when they have to wait again and again.

**What limits this chip.** Fewer calculations alone changed little in 1440p. Reading one point of the picture instead of
four in the final pass brought nothing, and the smaller area for the shadows only 0.04 ms. Reading and writing less data
helped every time. So the limit is probably the memory, which this chip has to share with the processor.

**Other effects.** To prepare the next frame while the last one is drawn gives 9 % on this chip (232 to 254 FPS in 1080p).
Baked ambient occlusion costs 0.2 ms, the real-time one 1.3 ms. The baked one was made for exactly such hardware.

### On the Nintendo Switch and Android

MysteriousAeon is bringing the port to these devices, and the numbers here are his. The renderer in them is the one from
27 December, without the steps of the 28th:

| Device | Emulated renderer | Native renderer |
|---|---|---|
| First Nintendo Switch in the hand, normal clock | below 30 FPS, even with 640x360 pixels | about 45 FPS with 1280x720 |
| The same in the dock, normal clock | not named | 60 FPS |
| Galaxy S23 | not named | close to 60 FPS |

On both, the menus were very slow with the emulated renderer, and are not any more. So he wants to use the native renderer as the normal one there
in version 2.0.0 of the port, with the emulated one as a reserve. On Windows and Linux the emulated renderer stays the normal one for now.

What limits the Switch is the graphics chip together with its memory: with a higher clock for these two alone it came close to 60 FPS.
That is where the steps of 28 December help. How much they bring there has not been measured yet.

On 2 January it turned out that one ability of this chip was never used: it can leave out whole blocks of hidden pixels at once. The
library Plume described the depth picture in a way that made the driver switch this off. That is corrected, for the Switch only. I
have no Switch, so I built its driver on a computer, with a stand-in for the chip that accepts all commands but draws nothing. It
shows that the ability is now used in every pass. How much it brings has to be measured on a console.

### Where the time goes now

On a fast card most of a frame is the game's own code on the processor. With expensive effects, like real-time ambient
occlusion, the graphics card is the slowest part. It is then busy for 99 % of the time. Before it was 85 %, because it had
to wait while the next frame was prepared.

## What is still missing

- One person has played the whole game with the native renderer, with a version of 26 December. Some effects flickered at up
  to 200 FPS: the picture behind "Game Over", light, smoke and fire. It is not known yet which of this the game does itself.
- The bonus games were only tried for a short time with the native renderer.
- We have run it on four graphics cards: GeForce RTX 5070 Laptop, Radeon RX 9070 XT (Linux), Radeon 780M and the Adreno of
  a laptop with a Snapdragon processor. None of them is old. The oldest one so far is that of the Nintendo Switch.
- The steps of 28 December have only been tried in a few places of the game, and on a real graphics card only with Windows.

## Plans

In this order for now, and nothing here is a promise.

**To lose the word "experimental"**
1. Play the whole game, and look at everything that seems wrong.
2. Older hardware, and heavier levels on the integrated Radeon 780M.

**Speed**

- For the Nintendo Switch: measure there what the steps of 28 and 31 December bring. If it is not enough, smoke and water in half
  of the resolution, or a lower resolution for a moment in heavy places, both as options.
- Baked ambient occlusion and the shadows of the characters in one step instead of two.

3. Let the screen output of the PC enlarge the picture, as with the PC version, when the game runs below the resolution of
   the screen. This only helps if Windows really does it there and not on the graphics card.
4. Record which parts of the program run most often, and let the compiler use that to make them faster.
5. A better method than simple averaging for enlarging the picture when Resolution Scale is below 100 %.

**The picture, always as an option**

6. Sharper character shadows. The game draws them into a picture of 1024x1024 pixels.
7. Stronger anti-aliasing. The present one finds the same edges as the console, so in dark places steps remain.
8. Finer baked ambient occlusion, which keeps smaller details. The graphics card can probably calculate it in time, but the
   saved results would become much larger.

## Given back

Some problems that turned up here belong to the port and not to the renderer. Corrections for them go back to its author
as small, separate changes:

- stretched characters above 60 FPS, and missing objects in 16:10: part of port 1.8.0,
- waiting parts of the program that kept a processor core busy on Linux: pull request #23,
- a start error with Python 3.15 on Linux: pull request #24,
- small textures that no HD mod could replace, and a list of mods that took very long: pull request #27,
- the black screen of the emulated renderer on graphics chips by Qualcomm: pull request #32,
- this renderer itself, for the Nintendo Switch and Android: part of version 2.0.0,
- wrong poses for a moment above 60 FPS when an animation changes the skeleton: pull request #29,
- flickering signs and a flickering ring around the target above 60 FPS: pull request #30,
- jumping water above 60 FPS: first it has to be confirmed with the emulated renderer.

The pictures show Rayman 3 HD, a game by Ubisoft. They are screenshots; no files of the game are part of this repository.

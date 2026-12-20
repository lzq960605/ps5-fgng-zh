# LSFG 4 (a graph pack)

This build line (`ps5-fg-ng-1.0.0-lsfg4.elf`, branch `lsfg4`) can make its added frames with Lossless Scaling's
frame generation, LSFG 4.0, in MOTION's place. Everything else is FGNG 1.0.0 as it is.

FGNG carries nothing of Lossless Scaling. You make a file, the **pack**, on a PC from your own copy of Lossless
Scaling (Steam), and put it on the console. Without that file this build does what FGNG 1.0.0 does.

State: the pack's result is, byte for byte, the PC reference's at 3840 x 2160. It has run on base PS5 and PS5 Pro
consoles: a PS5 Pro ran it for 77 minutes in one game start with no stop (below).

## Make the pack

You need:

- A Windows PC with Lossless Scaling from Steam, updated to the version with LSFG 4.0 (December 2026:
  `Lossless.dll` file version 3.3.0.0, sha256 `91bf76c28891de37b93ebf34c21b4f195da518a0a6f69e9f5dd642e04bb0d540`).
  Another version's frame generation shaders are others: the kit makes no pack from them.
- WSL 2 with Ubuntu on that PC (in PowerShell as administrator: `wsl --install`, then restart). Any 64-bit
  Intel/AMD Linux works too (see "Without WSL").
- FTP to your PS5.
- The game's output at 4K (3840 x 2160): the pack is for that size only.

Steps:

1. Download the pack kit `fgng-lsfg4-kit-2.tar.xz` from the release. Open "Ubuntu" (WSL) and unpack it into your
   Linux home folder:

       tar xf "/mnt/c/Users/<your Windows user>/Downloads/fgng-lsfg4-kit-2.tar.xz" -C ~

2. Make the pack:

       bash ~/fgng-lsfg4-kit/make-pack.sh

   It finds `Lossless.dll` in Steam's usual folders. If it does not, give the path (Steam: right-click Lossless
   Scaling > Manage > Browse local files):

       bash ~/fgng-lsfg4-kit/make-pack.sh "/mnt/d/SteamLibrary/steamapps/common/Lossless Scaling/Lossless.dll"

   It takes less than a minute and ends with `done: .../lsfg4.ngp` and `it is byte for byte the pack that was
   checked`. If it says anything else, no usable pack was made.

3. Put the pack on the console as `/data/ps5-fg-ng/lsfg4.ngp` (the folder of FGNG's `settings.txt` and
   `status.txt`), for example from the same Ubuntu window:

       curl -T ~/fgng-lsfg4-kit/lsfg4.ngp "ftp://<PS5 address>:2121/data/ps5-fg-ng/lsfg4.ngp"

   or copy it to Windows first (`cp ~/fgng-lsfg4-kit/lsfg4.ngp "/mnt/c/Users/<your Windows user>/Desktop/"`) and
   use your FTP program.

4. Close the game if it runs, send `ps5-fg-ng-1.0.0-lsfg4.elf` as you send any payload, start the game. The file
   must be there before the game starts: it is looked for once, when FGNG starts in the game.

5. In the game: Settings > FGNG Settings > Generator = MOTION. With the pack in place LSFG 4 makes the added frames
   wherever MOTION would. Generator = FSR3 is FSR3 as always, so the Generator row switches between the two while
   the game runs.

Flow scale (Lossless Scaling's own: lower is cheaper and less exact), one pack at a time:

    bash ~/fgng-lsfg4-kit/make-pack.sh --flow 50     the default: about 62 MiB of the game's free memory
    bash ~/fgng-lsfg4-kit/make-pack.sh --flow 33     lighter: about 34 MiB
    bash ~/fgng-lsfg4-kit/make-pack.sh --flow 25     lightest: about 26 MiB

Each run replaces `lsfg4.ngp` in the kit's folder; put the new file on the console and start the game again.

Without WSL: one step needs Windows (its shader disassembler). On the Windows PC, in the kit's folder:

    powershell -NoProfile -ExecutionPolicy Bypass -File step1.ps1 -Dll "C:\...\Lossless Scaling\Lossless.dll" -Out work

Then copy the kit's folder with its new folder `work` to the Linux PC and run `bash make-pack.sh` there.

Back to normal: Generator = FSR3 while playing, or delete `/data/ps5-fg-ng/lsfg4.ngp` and start the game again. If
the game does not start with the pack in place, delete the file by FTP before you start the game.

Do not share `Lossless.dll`, the pack or the kit's folder `work`: they are parts of Lossless Scaling.

What the kit holds: `make-pack.sh` and `step1.ps1` (the steps), `tools/dxbc2glsl.py` (turns a D3D shader
disassembly into GLSL) and `tools/ngpack.py` (writes the pack), `bin/ngsc` (FGNG's shader compiler for the PS5's
GPU, `tools/ngsc.c`, built on opengnm-psbc and Mesa), `bin/glslang` and `bin/spirv-opt` (Khronos' tools, unchanged
Ubuntu 26.04 packages) with the run-time libraries they were built with, `data/` (which shader goes where: FGNG's own
description of the pass graph, and check sums) and `licenses/`.

## What status.txt says

`/data/ps5-fg-ng/status.txt` has one line for it:

    lsfg4=state 3 (on, in MOTION's place) why 0 (-) detail 0 file_at_start 1 pack 3840x2160 file 434172 ...

| state | meaning |
| --- | --- |
| 0 | not looked at yet (it is looked at once the game is in the world with Generator = MOTION) |
| 1 | resting: Generator is FSR3 |
| 2 | waiting to start |
| 3 | on: its passes run |
| 4 | its memory was refused: MOTION runs |
| 5 | it cannot run here: MOTION runs |
| 6 | clearing its memory (a few frames at a start) |

| why | meaning |
| --- | --- |
| 1 | no `/data/ps5-fg-ng/lsfg4.ngp` when the game started |
| 2 | no room for it in FGNG's GPU memory (the larger block was refused) |
| 3 | the file is too large |
| 4 | the file could not be read |
| 5 | the file is damaged or not a pack (`detail`: the check's number) |
| 6 | the pack is for another frame size (`detail`: its width and height) |
| 7 | the pack does not fit FGNG's memory for it |
| 8 | the game's command buffer had no room for its passes, 8 frames in a row (`detail`: the words free in the last of them; `room`, `need`, `no_room`, `grown`, `chunk` below); the pack starts again by itself |
| 9 | too little free memory beside what the game keeps (`detail`: MiB asked) |
| 10, 11 | the memory was refused |
| 12 | the memory lies where the pack's shaders cannot reach |

The rest of the line: `pack` the frame size the file is for, `file` and `fixed` its bytes in FGNG's GPU memory,
`memory` the bytes of the game's free memory it took, `passes` its GPU passes a frame, `generated` the frames of the
game it added frames to, `first` the frames it only filled its history in (a start, a pause, a scene it did not
see), `restarts`, `words` the command words of its last frame, `starts`.

The command buffer's part: `need` the free words a frame asks of the game's command buffer (the passes to the word,
a word for every four passes, and 1536 for the rest of the frame), `room` the words free at the last frame and
`room_low` the fewest of any frame, `no_room` the frames that went without the pack for it, `grown` the frames in
which the game was asked for a fresh chunk of the buffer, `chunk` the free words of the last such chunk, `retries`
the times the pack started again by itself after why 8.

Where the pack cannot run, MOTION runs as without the file, from the same frame or the next.

## What it costs

- Memory: FGNG's GPU block is 4 MiB with the file in place (2 MiB without), and the pack takes its work memory from
  the game's free memory, as FSR3 does: about 62 MiB at flow scale 50 %, 34 MiB at 33 %, 26 MiB at 25 %.
- GPU time: 332 passes a frame of the game at flow scale 50 % (300 at 33 %), and one more for each added frame.
  What the pack alone takes is not measured (no start with MOTION on the same console and scene). What was seen with
  it: a PS5 Pro at PSSR 35 % held the game at 34 to 38 FPS (GPU 23 to 30 ms a frame of the game); a base PS5 had the
  GPU busy 40.9 ms a frame at Launch Render Size 2560 x 1440 and 30.3 ms at 1920 x 1080. The game waits for the GPU
  there, so its own frame rate is what the pack and the render size leave: in 40 to 120 a game at 36 FPS shows 108.
- The frame size is fixed in the pack: the kit makes packs for 3840 x 2160.

## What it does not have

LSFG 4 sees the game's finished frames and nothing else, as it does on a PC. FGNG's own helpers for MOTION and FSR3
do not reach it: no UI masks (the HUD and the minimap are part of the picture it moves), no scene cut handling (the
frame across a cut is a blend), no use of the game's motion vectors or depth.

There is no Lossless Scaling upscaling (LS1) in this build: the game's own upscaler (PSSR on a PS5 Pro, or the
game's TAA) makes the frame the pack works on.

## Seen on consoles

- The game's command buffer: the first try-out asked more free words at the game's flip than the game often had
  left (16,690 to 30,280, another number each frame), and stopped. Since then the passes are counted to the word
  (22,072 words a frame for the 50 % pack with two added frames, 23,692 asked with the rest of the frame), and where
  the chunk has less left the game is asked for a fresh chunk with its own function. A base PS5 (50 %, 40 to 120,
  four starts) and a PS5 Pro (77 minutes, 144,312 frames of the game) ran with `no_room 0` and `retries 0`.
- A PS5 Pro (50 %, 40 to 120, PSSR 35 %, HDR off, a screen with VRR): `state 3` for the whole start, the game at
  34 FPS for the first minutes and 38 after, 21 frames of the game over 37.5 ms in 40 minutes (20 of them in the
  first 5), 256 W. With the frames paced for the screen with VRR, the screen ran at 105 to 110 Hz with the game at
  36 FPS, evenly.
- A base PS5 (50 %, 40 to 120, a screen with VRR): smooth at Launch Render Size 1920 x 1080 and 2240 x 1260, not
  at 2560 x 1440 (24 to 26 FPS of the game there); a slight wobble of the heads of people on the street while the
  camera turns fast.
- A PS5 Pro with HDR on (50 %, 30 to 60): 8,084 frames with no stop, stutter now and then, menus broken up.

## Not known yet

- What the pack alone takes of the GPU, and the lighter packs (33 % and 25 %) at 2560 x 1440.
- The heads of people on the street in fast camera turns: seen by one tester, not looked into.
- The picture with HDR output (the pack's shaders are the SDR ones; two reports with HDR on named nothing wrong).
- The picture in menus and on the map: the pack has no UI masks and no scene cut handling (above).

## The parts

| part | what |
| --- | --- |
| `common/ng_pack.h` | the pack's file format |
| `tools/ngpack.py` | writes a pack from a text and a folder of `.ngs` shader files |
| `gpu/ng_graph.c` | checks a pack and runs it (pure: `tests/host/graph_test.c`) |
| `core/pack.c` | the generator: the file, its memory, the game's frames, the command buffer |
| `tests/host/pack_test.h` | the generator against the stand-in game and GPU, with a made-up pack |

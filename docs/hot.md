# Hot builds

A hot build is a debug build that takes changes to its code while it runs. The goal is a window
that stays open while you, or an AI, write the game into it. "Make a square" puts a square on the
screen, and "make it shoot on click" makes it shoot, without the window ever being built again,
fast enough to feel immediate. That holds for a 40k-line game and a 400k-line one alike.

This page describes what exists, how it works, what comes next and the ideas kept for later.

## What exists

`snailc run --hot` (Windows) builds a hot build, starts it, and keeps it running while its code
changes, as [tooling.md](tooling.md) shows from the outside. The parts:
- **A hot build** is a debug build in a folder of its own whose functions can be replaced while it
  runs. `snailc build --hot` makes one without running it.
- **`hot_point()`**, a built-in, is where replacements come in. lib/game's `Window.frame` and
  lib/engine's `App.frame` call it once a frame, so a game written with either takes them between
  frames. In any other build it does nothing.
- **The session** (`driver/hot_session.snail`) watches every file the build read. On a save it
  compiles the program again in a fresh `snailc` (`driver/hot_patch.snail`) and compares each
  function's C with what the program runs (`driver/hot_index.snail`). The functions that changed
  become one object file, which the program loads at its next hot point. The new declarations and
  data they need go in with them: new functions, types, globals and strings, and the library
  functions used for the first time (`driver/hot_decls.snail`). A change to what the running
  program already has, such as a struct's fields or a function's parameters, builds the program
  again and starts it over.
- **`main` goes on where it was** (`emit/hot_main.snail`). A lib/game program is `main`: its
  locals, then `while win.frame()`. In a hot build those locals live outside `main`'s stack frame,
  and when a patch replaces `main` its loop returns at its head and the new `main` is entered at
  the same loop. The locals it finds keep their values, and new ones run their declarations. Code
  before the loop does not run again, and neither does a `var`'s changed declaration, so its value
  stays. A `let` written differently is a new local and runs again. The session notes what waits
  for a restart.

That makes the loop work from an empty window: "make a square", then "make it shoot on click".
Each change, such as a new struct and a list of shots in `main`, a new function, or a first call
to `win.circle`, is running in the window about 90 ms after the save, and the window never closes.
On the survivors example, a saved change to one function takes 77 to 139 ms. That time is mostly
the second `snailc` and clang starting, plus waiting for the next frame.

## How it works

- **Room for a jump.** Every function of a hot build starts with a 2-byte nop that 14 bytes of nops
  precede (`-fpatchable-function-entry=16,14`). A patch writes an absolute jump to the new copy
  into the 14 bytes, which no thread runs, then swaps the 2-byte nop for a short jump back to them
  in one write. A thread sees either the old function or the new one, never half of either.
- **One heap.** The C runtime is a DLL (`-fms-runtime-lib=dll`), so a patch and the program share
  one heap and one set of files.
- **Names.** The link writes a map of every name beside the executable, statics included.
- **Patches are object files.** The runtime (`runtime/snail_hot.c`, built as `sn_hot.c`) loads
  them itself: no link step, and no import library. It places the code near the program's image,
  so 32-bit offsets reach the program's functions and globals. It resolves names from the map,
  earlier patches and the loaded DLLs, applies the relocations and registers the unwind data.
- **Every copy follows.** Every older copy of a function, the program's and earlier patches', jumps
  to the newest. A pointer kept to an old copy, or a lambda stored in a list, reaches the new code
  too.
- **All at once.** The program's other threads are suspended while the jumps are written, so no
  thread runs half a patch. `NtGetNextThread` lists the process's threads in microseconds; a
  Toolhelp snapshot lists the whole machine's 11k threads and took 67 ms.
- **Nothing is unloaded.** A thread still inside an old function finishes it safely, and its next
  call goes to the new copy.
- **Globals stay where they are.** A global a patch defines that the program or an earlier patch
  has already is bound to that one, so a value is never split between two copies.
- **What changed, by name.** The header and data file are compared one top-level C declaration at
  a time, each named by what it declares: a struct's fields, a function's parameters and a
  global's type are recognized as changes, and anything new as an addition.

Measured on Slime Slash (431k lines, 3,019 files):
- One function compiles against the build's 22 MB precompiled header in 38 ms.
- Loading and applying a patch takes under 1 ms.
- Before this, a one-line edit took 1.63 s to a new executable, then a restart and the way back to
  where you were.

## What can go wrong, and what is guaranteed

Hot reload crashes come from new code meeting data in an old layout, or from GPU objects freed
while a frame in flight still uses them. Here:
- **No half-written code.** The jump is in place before the one 2-byte write that enables it, and
  other threads are suspended meanwhile.
- **No layout mismatch.** snailc compiles the whole program, so it knows every struct layout,
  signature, global type and closure layout before and after a change. A change that live data or
  a running frame could see is not patched; the program restarts instead.
- **No GPU object freed while in use.** Code patches touch no GPU objects. The engine's shader
  reload already works between frames: it waits for the GPU and swaps each pipeline in place.

What cannot be guaranteed is meaning: new code meeting state the old code made. Code that already
ran, such as setup, does not run again, so a patch to it shows only after a restart. The session
says so.

## Next

1. **Commands for an AI.** `snailc hot wait` blocks until the last edit is in and gives "patched
   `Game.frame` in 84 ms" or the errors with their lines. `snailc hot do "wait 1" "shot name"` drives
   the engine's remote (lib/engine/platform/remote) and gives its replies and screenshot paths. A
   starter for "open a hot window of an empty scene" comes with them.
2. **Fields added to structs without a restart.** Values of a changed struct in `main`'s locals,
   globals and lists are moved to the new layout field by field. Anything it cannot account for
   for certain means a restart instead of a guess.
3. **Large programs at the speed of small ones.** A compile server stays running with the program
   checked. On a change it parses the changed files again, and when only function bodies changed
   it checks and emits just those. It records which functions folded which constant, one-line
   function, inline expansion or field default, so a tweak reaches exactly its users. After each
   fast patch a fresh full compile runs behind it. That compile patches anything the fast path
   missed, a second later, and becomes the next server. The estimate is about 90 ms from save to
   screen at any size.
4. **Checkpoints.** A key or a command saves the whole state of the running game, and restoring it
   later runs the newest code: the same moment, new code. In a hot build, memory from `sn_alloc`
   comes from one reserved range, globals live in one section, and `main`'s locals are fixed, so a
   checkpoint is a copy of those and every pointer stays valid. In loop mode, after each patch the
   checkpoint comes back and the engine replays the input recorded since it.
5. **A crash shield.** A panic in patched code pauses the game instead of ending the session. Fix
   the code, and it goes on.
6. **Linux**, with ELF objects, `mprotect` and inotify.

## Later

- **An object picker that knows the code.** A key freezes the frame; pointing at something
  highlights it, and a click selects it. In a hot build each draw carries the source position of
  the Snail code that issued it, so the selection reads like "chair: props/chair.snail:42
  (draw_chair), mesh built at chair.snail:17, material wood". Copying it gives a reference to paste
  into a chat, and `snailc hot inspect <ref>` gives an AI the whole record: source lines, values
  and transform. `snailc hot frame` lists what is on screen, with its rectangle and source, so "the
  chair at the bottom left" can be found without a picture.
- **A profiler inside the game.** A key opens a panel drawn by the engine's UI over the game,
  showing:
  - the frame's timeline;
  - CPU time per function, sampled by the hot runtime from the main thread and named from the map;
  - the GPU's time per pass, from the engine's GPU timer.
  Clicking a function opens its source. `snailc hot profile` gives the same as text.
- **Watches and breakpoints as patches.** Since snailc writes the code, "show me `player.pos` at
  `game.snail:42`" can be a patch: the function is compiled again with a probe at that line, its
  values go to the overlay and the terminal, and a second patch takes the probe out. A source file
  is never edited for it. A breakpoint is a probe that holds the frame and lists the locals, and a
  step moves the probe to the next line. An AI can look inside the running game the same way.

# Hot builds

A hot build is a debug build that takes changes to its code while it runs. The goal is a window
that stays open while you, or an AI, write the game into it. "Make a square" puts a square on the
screen, and "make it shoot on click" makes it shoot, without the window ever being built again,
fast enough to feel immediate. That holds for a 40k-line game and a 400k-line one alike, and for
every kind of change a game goes through as it grows: new functions, new fields, new parameters,
new enum members, new constants, and the crashes in between.

This page describes what exists, how it works, what comes next and the ideas kept for later.

## What exists

`snailc run --hot` (Windows and Linux) builds a hot build, starts it, and keeps it running while its
code changes, as [tooling.md](tooling.md) shows from the outside. The parts:
- **A hot build** is a debug build in a folder of its own whose functions can be replaced while it
  runs. `snailc build --hot` makes one without running it.
- **`hot_point()`**, a built-in, is where replacements come in. lib/game's `Window.frame` and
  lib/engine's `App.frame` call it once a frame, so a game written with either takes them between
  frames. In any other build it does nothing. **`hot_changes()`** counts the changes taken so far
  (patches, resets, checkpoints brought back), so work only a code change can change waits until
  the count moves.
- **The session** (`driver/hot_session.snail`) watches every file the build read, and every file
  that a compile of a change reads, such as a new file that a new `use` names, from the moment that
  compile read it. A file no longer used stays watched, and a save of it changes nothing. A save
  wakes it at once through the system's notice of a change in the files' folders (base's
  `FolderWatch`: change notifications on Windows, inotify on Linux); it also looks at the files'
  times every 20 ms, which covers a folder the notices do not. On a save
  it has the change compiled and compares each function's C with what the program runs
  (`driver/hot_patch.snail`, `driver/hot_index.snail`). The functions that changed become one
  object file, which the program loads at its next hot point. The new declarations and data they
  need go in with them: new functions, types, globals and strings, and the library functions used
  for the first time (`driver/hot_decls.snail`). A global computed as the program starts that a
  change adds is computed when the change arrives.
- **A compile server** (`driver/hot_serve.snail`) is a `snailc` that compiled the program and
  waits with it checked and written. A change to function bodies alone, the most common edit, it
  takes the fast way (`driver/hot_fast.snail`): it parses the saved file again, swaps the changed
  bodies into the program it holds, and checks and writes just those functions, so a change
  compiles at the same speed in a program of any size. Any other change, such as a new field,
  function or parameter, a fresh server compiles in full, and then waits for the next change.
  After a fast patch the server waits on, and a checker, another `snailc`, compiles the whole
  program in the background and patches whatever the fast way missed. A change saved while it
  runs goes to the server at once and ends the checker, which checked older code; the checker that
  follows that change checks both.
- **Names that say what they name** (`emit/hot_names.snail`). In a hot build each C name of a type,
  function, global or constant ends in a hash of what it is: a struct's fields, a function's
  signature, a global's type, a constant's value. A changed struct or signature is then a new name
  beside the old one, never a redefinition, so the patch adds it and the code that uses it moves to
  it. The old copy of a function keeps its own callers' arguments.
- **Values move to a new layout** (`emit/hot_types.snail`, `runtime/snail_hot_move.c`). A change
  to a struct's fields or an enum's members waits for the end of a frame, between two calls of
  `main`, when no Snail code runs. Then every value of the struct moves to the new layout, matched
  field by field by name, in the globals and `main`'s variables that hold it and in the lists,
  arrays, structs and objects they reach. Pointers into what moved, `&shot.pos` included, point to
  the new places.
- **`main` goes on where it was** (`emit/hot_main.snail`). A lib/game program is `main`: its
  locals, then `while win.frame()`. In a hot build those locals live outside `main`'s stack frame,
  and when a patch replaces `main` its loop returns at its head and the new `main` is entered at
  the same loop. The locals it finds keep their values, and new ones run their declarations. Code
  before the loop does not run again, and neither does a `var`'s changed declaration, so its value
  stays. A `let` written differently in Snail is a new local and runs again. The session notes
  what waits for a reset, including a function whose code changed that the code before the loop
  called, itself or through others: what it made there stays until a reset. The build notes those
  functions in its index with a hash of their C without its #line directives, so lines moving
  alone bring no note.
- **Crashes pause** (`runtime/snail_hot.c`). A panic, an access violation, a division by zero or
  a stack overflow in `main`'s code goes back to the C main instead of ending the program, which
  waits there with its window and its state, its messages still handled. The session prints
  `Paused` and what happened, such as "an access violation reading address 0x0 in update". The next
  change that comes in lets it go on at the loop it was in. New code that keeps the game from its
  next frame for three seconds, as a loop that never ends does, is paused the same way by a
  watchdog, which watches the first seconds after each change.
- **A reset in the same window.** `snailc hot reset` starts the program over in the same process:
  every global and `main` variable goes back to its starting value, as the newest code gives it,
  and `main` runs from the top. lib/game keeps its window, game/scene3d its scenes (handed back in
  the order the program asks for them), and lib/engine its window, GPU device and sound output, so
  the game draws again at once. A global or a struct marked `@keep` is left as it is. A change
  whose values cannot move for certain comes in with a reset too.
- **Commands for an agent** (`driver/hot_command.snail`). `snailc hot wait` waits until the session
  has taken every change saved so far and prints what it said about the last one, with the
  compile's errors and a crash that followed within a few frames, and what came after it, such as a
  reset; it exits 1 after an error or a crash, or when the session has ended. `snailc hot shot`
  saves a picture of the next frame and prints its path, so an agent can look at what its change
  did. `snailc hot status` prints a line on the session first, `Session  mygame: running as process
  4242, watching 31 files` (or paused after a crash, compiling a change, or ended with the
  program's exit code), then what `hot wait` prints. `snailc hot reset` and `snailc hot resume` do
  what they say. They talk to the session through files in its folder (`driver/hot_files.snail`).
  Each save is numbered, and `hot wait` names it with its files first (`Change  save 7:
  models.snail`), so an agent that saved several times knows which save it hears of.
- **Values by name** (`runtime/snail_hot_get.c`). `snailc hot get score pos.x drops.len drops[0]`
  prints values of the running program: the runtime finds each global or local of `main` by its
  Snail name in the build's table of roots, follows the path through fields, list items and
  pointers by the types the build describes for moving values, and writes it as Snail prints it,
  floats included (the build's data file lends the runtime `print`'s float writer), at the
  program's next hot point or while it is paused. A pointer that dangles prints as one rather than
  ending the program. A path reads fields, not methods: a name that is not a field is answered
  with the struct's fields.
- **A frame that takes long.** While `main` has not come back to a hot point for a second, as a
  first frame that loads a game's big models in a debug build may, the watchdog writes the
  frame, how long it has run and where `main` is to the session's `busy.txt`; on Windows it holds
  the thread still and unwinds its stack for the functions it is in. A message sent meanwhile,
  `shot` and `get` included, waits for the frame to end, up to a minute, and the session prints
  `Busy  frame 1 has run 4.2 s, in Scene3D_sculpted > make_sculpted > ...` instead of giving up;
  `snailc hot status` shows the same.
- **Messages to the program.** `snailc hot send <message>` reaches the program's own code, which
  takes it with the built-in `hot_message()` at its next hot point and answers with `hot_reply()`.
  lib/game's `Window.frame` and lib/engine's `App.frame` take `shot <file.png>`, which is how
  `snailc hot shot` works. Both play input too: `press Space` presses a key for one frame, `hold
  Right 30` holds one for 30 frames (`hold Right 0.5s` for half a second, as many frames as that
  takes at the frame time when it starts), and `click 400 300` clicks there, so an agent can play what it
  built. Keys sent quickly one after another play in turn, each coming up before the next goes
  down, so ten quick `press F2` are ten presses. lib/game's window plays the whole mouse, in drawing coordinates, with the left button
  unless `Right` or `Middle` ends the message: `mouse 400 300` moves the pointer, `down` and `up`
  press and release a button where it is, `click 400 300` moves there and presses and releases a
  frame apart, so the game sees a click, `drag 100 600 500 300 20` holds the button while the
  pointer moves over 20 frames, and `wheel -2` turns the wheel. Its steps play one a frame, in the
  order they came, and a pointer that a message placed stays until the player moves or clicks the
  real mouse, so a shot after it shows what the pointer is over. lib/engine runs any other message
  as a command of its remote: `pause`, `step 1`, `speed 0.5`, and `get` and `set` of a knob, a
  value the game named to tune while it runs. lib/game's window keeps a message it does not know,
  such as a level to load, in `win.message` for one frame, for the game to answer with
  `hot_reply` and clear, as game/workshop does for a model's sheet, report and notes
  ([sculpt.md](sculpt.md)). One the game leaves there gets the window's error at the next frame,
  so a game starts taking messages of its own with the change that reads them, without a reset.
- **Resources through a reset.** A function marked `@on_reset` runs first in a reset, to close what
  the old state opened, such as a file, a database or a thread, before the program starts over.
- **Checkpoints** (`runtime/snail_hot_save.c`). `snailc hot save [name]` saves the program's whole
  state at the end of a frame, and `snailc hot restore [name]` puts it back, for the newest code to
  go on from: the same moment, new code. A struct that changed since comes back in its new layout.
  `snailc hot loop` saves one and starts every change after it at it, and `snailc hot loop <name>`
  does the same at one saved before; `snailc hot loop off` ends that. In a lib/engine game the
  loop then plays the input since the checkpoint again, so the change is seen in the same moments
  of play. What `@keep` marks stays as it is, as in a reset, so the window and the GPU device
  stay. A checkpoint lasts as long as the program's process.

That makes the loop work from an empty window: "make a square", then "make it shoot on click",
then "give the shots a lifetime". Each change, such as a new struct and a list of shots in `main`,
a new field on it, a new function, or a first call to `win.circle`, is running in the window about
90 ms after the save, and the window never closes. The size of the program hardly matters for a
change to a function's body:

| A change to one function's body | Full compile | The fast way |
|---|---|---|
| Shape TD, a lib/engine game of 28k lines: from save to running | about 200 ms | about 70 ms |
| Slime Slash, 431k lines in 3,019 files: the compile alone | 1,200 ms | 104 ms |

The fast way's time is mostly clang compiling the patch against the program's precompiled
header, 45 to 60 ms. A new field on Shape TD's `Game` struct, which 825 functions use, takes
800 ms, with the game's state moved to the new layout. A checkpoint of Shape TD, 349 blocks and
113 MB, saves in 23 ms and comes back in 9 ms.

The only changes that start a new process are those the program cannot take: a crash outside
`main`'s frame loop, or a patch the runtime cannot load, such as one that needs a C library the
program did not link.

## How it works

- **Room for a jump.** Every function of a hot build starts with a 2-byte nop that 14 bytes of nops
  precede (`-fpatchable-function-entry=16,14`). A patch writes an absolute jump to the new copy
  into the 14 bytes, which no thread runs, then swaps the 2-byte nop for a short jump back to them
  in one write. A thread sees either the old function or the new one, never half of either.
- **One heap.** On Windows the C runtime is a DLL (`-fms-runtime-lib=dll`), so a patch and the
  program share one heap and one set of files, as they always do on Linux.
- **Names.** On Windows the link writes a map of every name beside the executable, statics
  included; on Linux the runtime reads the executable's own symbol table, from `/proc/self/exe`.
- **Patches are object files**, COFF on Windows (`runtime/snail_hot_coff.c`) and ELF on Linux
  (`runtime/snail_hot_elf.c`). The runtime (`runtime/snail_hot.c`, built as `sn_hot.c` with the
  platform's view of the system, `runtime/snail_hot_os.h`) loads them itself: no link step, and no
  import library. It places the code near the program's image, so 32-bit offsets reach the
  program's functions and globals. It resolves names from the program's own, earlier patches and
  the loaded libraries, giving a library's function a jump within reach and a global reached
  through the offset table a slot of its own, applies the relocations, and on Windows registers
  the unwind data.
- **Every copy follows.** Every older copy of a function, the program's and earlier patches', jumps
  to the newest. A pointer kept to an old copy, or a lambda stored in a list, reaches the new code
  too.
- **All at once.** On Windows the program's other threads are suspended while the jumps are
  written, so no thread runs half a patch. `NtGetNextThread` lists the process's threads in
  microseconds; a Toolhelp snapshot lists the whole machine's 11k threads and took 67 ms. On Linux
  the other threads go on meanwhile: each function changes in one write, but another thread may
  see a patch's functions change one after another.
- **Nothing is unloaded.** A thread still inside an old function finishes it safely, and its next
  call goes to the new copy.
- **Globals stay where they are.** A global a patch defines that the program or an earlier patch
  has already is bound to that one, so a value is never split between two copies.
- **What changed, by name.** The header and data file are compared one top-level C declaration at
  a time, each named by what it declares. Since a name holds a hash of what it names, almost every
  change is an addition: only a change to the C headers the program includes is not.
- **A description of the data.** A hot build lists its roots, every global and every local of
  `main`, with their addresses and types, and describes each type they reach: its size and kind,
  its fields with their names, offsets and types, an enum's members, and a struct's field defaults.
  A patch lists the roots it adds. A new root whose name before its version is an old root's takes
  the old one's value: fields by name, numbers converted, an enum's value by member, new fields at
  their defaults.
- **Where each object begins.** In a hot build `sn_alloc`, which `new`, `alloc` and lists use,
  tells the runtime the address and size of every block. A list of a changed struct gets new items;
  an object reached through a pointer moves with its whole block; then every pointer the program's
  data holds into what moved is pointed at the new place, through the types that did not change as
  well. Old memory is never freed.
- **Certain or not at all.** The move is worked out in new memory first. Anything it cannot account
  for, such as a pointer to a changed struct into memory no block holds, a union holding a changed
  type, or an enum member that is gone while a value holds it, refuses the move with the reason
  before anything changes. A function value whose parameters changed, as a field of type
  `fn(*Enemy)` has when `Enemy` changes, names its function's thunk; it moves to the patch's thunk
  of the same name. The session then puts the change in without moving values and resets
  the program.
- **Back to the C main.** The C main of a hot build calls `main` after a `setjmp`. A crash on the
  main thread, in the program's or a patch's code while `main` runs, goes back to the `setjmp`:
  on Windows a vectored exception handler points the thread at it with the registers it saved, and
  a panic does the same with `RtlRestoreContext`; on Linux the signal's handler, on a stack of its
  own so a stack overflow is taken too, leaves for it with `longjmp`, as a panic does. Nothing is
  unwound, as C has nothing to run on the way out. The C main then reports the crash and waits,
  handling the window's events, until a patch, a reset or a request to go on arrives. A crash on
  another thread, or in a library's code, ends the program as before, and the session starts it
  again. The watchdog, a thread of the runtime, counts hot points; when none came for three
  seconds within the first 600 after a patch and the main thread is in the program's own code, it
  points the thread at the `setjmp` the same way: on Windows by suspending it and setting its
  registers, on Linux with SIGUSR2.
- **Starting values for a reset.** The runtime copies each root's starting value as the program
  starts and as each patch adds roots, and takes a global's new starting value from the patch that
  gives it one. A reset copies those back, except into what `@keep` marks, and runs the newest
  patch's `sn_hot_reinit`, which computes the starting values computed as the program starts. A
  `main` variable declared without a value takes its type's defaults and keeps its `@keep` parts
  without running its declaration again, which is how `var app: App` keeps its GPU device.
- **New C headers.** When the C headers the program includes change, the patch compiles against a
  new precompiled header made from the whole new shared header, and so do the patches after it.
  Every program name in it holds a hash of what it names, so what it shares with the running
  program is the same.
- **Bodies only, by their tokens.** The server lexes the saved file as it was and as it is, and
  sets aside each function's body: from the end of its header to the end of its indented block.
  When every token outside the bodies is the same, only bodies changed. Each function whose body
  changed or moved takes the body and position of the file parsed again, its checked state is
  cleared, and the bodies are checked as a full compile checks them. Its C is written again, the
  shared header and data are split again, and the patch is made from them as a full compile's is.
- **What the fast way leaves to a full compile.** A generic function, or one written out where it
  is called (one taking a `seq`), whose copies are their own; one returning a function value; one
  a call ran at compile time, whose result is in its callers' C; a body that uses a generic type or
  function with types the program did not use before, since a full compile names those before it
  versions the program's types; a method that changed whether it changes its struct, which
  decides errors in its callers; and a function that changed whether it returns interpolated
  text, which decides what the blocks that call it release. The checker records which functions
  a call ran at compile time.
- **Errors stay fast.** An error in a change, in its syntax or its checks, is reported as a full
  compile reports it. The server then puts back the bodies the program runs, parsed anew from the
  file as it was, and goes on, so the fix comes in the fast way too.
- **Checked after.** The checker that follows a fast patch compiles the whole program and
  compares it with what the running program has, as for any change. What the fast way missed comes
  in as a patch a moment later, and the session says so; the server, whose program lacks it, then
  gives way to a fresh one. A checker's result counts only if no change came after it began.
- **The compiler, directly.** The clang driver works out its compiler's command line, `clang -cc1`
  and some 300 arguments, each time it runs, which on Windows means finding Visual Studio. The
  session's first patch asks the driver for it (`clang -###`) and keeps it with its file names left
  open, and every patch after runs the compiler itself (`driver/hot_clang.snail`). A patch has no
  debug information, which the runtime's loader would leave out: writing it took more than half of
  the compiler's time.
- **Pipes.** The session talks with its server through the server's standard input and output
  (`start_piped` in lib/base's `stream`), and the server's errors come through the same pipe.
- **Checkpoints in place.** A save, at the moment between two calls of `main`, copies every root,
  with whether each `main` local has a value yet and the loop `main` is at, and every block
  `sn_alloc` gave out. The checkpoint then holds those blocks: one the program frees is free for
  the program, but `sn_free` keeps its memory. So a restore copies everything back to the same
  addresses, and every pointer, whether a type says it is one or not, points where it did. A root
  that a patch retired since, because its type changed, comes back in its old storage and then
  moves to the root that took its place, as in a patch. The roots and the parts marked `@keep`
  stay as they are, and so do the blocks they reach through their types, since what reaches them
  is not put back. What the program allocated after the save is left, never freed.
- **Replay.** After a save or a restore, the runtime gives the program a message before its next
  frame: `checkpoint saved <name>`, `checkpoint restored <name>`, or, for a loop's restore,
  `checkpoint replay <name>`. lib/engine's `App` records the input of every frame from a save or a
  restore on, with the steps its clock ran, in a `HotTake` marked `@keep`, which the checkpoint
  coming back leaves as it is. On a replay it plays that recording from its start, as its recorder
  plays a run bit for bit, and goes on recording live input after it, up to five minutes.

Measured on Slime Slash (431k lines, 3,019 files):
- A full compile of a one-line change takes 1.2 s: parsing 225 ms, checking 175 ms, writing the C
  460 ms, and clang 90 ms.
- The fast way takes 104 ms: the saved file 8 ms, checking and writing its changed function under
  1 ms, splitting the shared header and data again 24 ms, comparing them 9 ms, and clang 60 ms.
- Loading and applying a patch takes under 1 ms.
- On Linux (WSL), a change to one function of a small program is running 18 to 32 ms after the
  save, the fast way, and a patch that moves a struct's values to a new layout 50 ms.
- Before hot builds, a one-line edit took 1.63 s to a new executable, then a restart and the way
  back to where you were.

## What can go wrong, and what is guaranteed

Hot reload crashes come from new code meeting data in an old layout, or from GPU objects freed
while a frame in flight still uses them. Here:
- **No half-written code.** The jump is in place before the one 2-byte write that enables it, and
  other threads are suspended meanwhile.
- **No layout mismatch.** snailc compiles the whole program, so it knows every struct layout,
  signature, global type and closure layout before and after a change. Code written for a layout
  only meets data in that layout: a changed type is a new C type, the data moves to it between
  frames, and a move that is not certain is not made.
- **No GPU object freed while in use.** Code patches touch no GPU objects. The engine's shader
  reload already works between frames: it waits for the GPU and swaps each pipeline in place.

A checkpoint puts back only what the program's own memory holds. Other threads go on as they
were and see the state change under them, and what the program opened or released since the save,
such as a file or a texture the GPU holds, is not put back.

What cannot be guaranteed is meaning: new code meeting state the old code made. Code that already
ran, such as setup, does not run again, so a change to it shows after a reset. The session says
so. A reset leaves open what the old state opened, such as a file or a database, and other threads
the program started go on running, unless a function marked `@on_reset` closes them or a `@keep`
global keeps them for the program starting over.

## Next

1. **A starter** that opens a hot window of an empty scene for an agent to build into.

## Later

- **The fast way for more changes.** A changed constant, one-line function or field default could
  reach exactly the functions that folded it, and a generic function's instances could be checked
  again from its new tokens, instead of compiling the whole program. A smaller precompiled header
  for patches, holding only what a patch can name, would take most of clang's time away.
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

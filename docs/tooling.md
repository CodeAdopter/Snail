# Tooling

`snailc` compiles Snail to C and builds the C with clang. This document covers its commands,
project files, libraries and build configurations.

## Commands

| Command | Purpose |
|---|---|
| `snailc setup [--no-path] [--no-editor] [--no-skills]` | Ready this `snailc` where it was unpacked: add its folder to the user `PATH` (on Linux, print the line to add), report the clang it builds with and the libraries that came with it, install the VS Code extension that came with it, and install its guides for AI agents as Claude Code skills in `~/.claude/skills` when Claude Code is present. Exits 1 when no clang is found. |
| `snailc guide [language \| game \| hot \| sculpt]` | Print a guide to writing Snail, written for AI agents: the language and the traps that cost compile cycles, games with `lib/game`, changing a running program, or 3D models with `lib/sculpt`. The guides are the files of `skills/`, embedded in `snailc`, so they match it. |
| `snailc docs [--path] [name]` | List the reference docs that came with this `snailc` (`share/snail/docs` in an install, `docs/` in the source tree), print one by name (`snailc docs game`), or print where it is with `--path`. A project has no docs folder of its own, so the guides and the files `snailc init` writes name a doc this way. |
| `snailc init [--game] [folder]` | Start a project in `folder` (default: the current folder, created if missing): a `snail.toml`, a `main.snail` that prints a greeting, a `.gitignore` for `build/`, and an `AGENTS.md` that points AI agents to `snailc guide`, `snailc docs`, `snailc api`, `snailc test` and `snailc fuzz` (a game's also to the game and hot mode guides). With `--game`, the project mounts `lib/game` and opens a window with a square the arrow keys move (see [game.md](game.md)). Refuses a folder that already holds a `snail.toml` or `main.snail`. |
| `snailc init --web \| --api \| --service \| --net [folder]` | Start a program that runs until it is stopped, on `lib/web`, `lib/app` and `lib/net` (see [web.md](web.md)), with an `app.toml` of its settings: `--web` a web app with pages in `public/` and a JSON route, `--api` a JSON API, `--service` a program that works in the background, `--net` a TCP server. |
| `snailc init --example [name] [folder]` | Copy an example game that came with `snailc`, such as `survivors`, into `folder` (default: a new folder named after it), ready to run and change. Without a name, list them. An installed `snailc` keeps them in `share/snail/examples`; one built in the Snail repository uses `examples/games`. |
| `snailc build [options] [target]` | Build an executable. A debug build unless `-c release`. |
| `snailc run [options] [target] [args...]` | Build, then run the program with `args`. The executable stays in the build cache, so `run` leaves none beside the program: `snailc build` writes one. The `args` are no part of the build, so a run with other arguments builds nothing again. |
| `snailc serve [options] [target] [args...]` | Release build, then run `<exe> serve [args...]` from the executable's folder. |
| `snailc check [target] [--fix]` | Check the program, including clang's view of the generated C, without building. `--fix` applies the fixes errors carry (see [Diagnostics and reports](#diagnostics-and-reports)). |
| `snailc test [options] [target] [title]` | Build the program's `test` blocks and run each in a process of its own (see [Tests](#tests)). |
| `snailc fuzz [target] [title] [--seconds n] [--max-len n] [--dict file] [--verbose]` | Run a `fuzz` block under libFuzzer with the address and undefined checks until it crashes (see [Fuzzing](#fuzzing)). |
| `snailc crash <report>` | Show a saved crash report's stack at its Snail lines (see [Crash reports](#crash-reports)). |
| `snailc hot wait \| get \| shot \| send \| reset \| resume \| save \| restore \| loop \| status [target]` | Talk to a running `snailc run --hot` session: wait for the last save and see what came of it, read the program's values by name, look at or play its window, start the program over in its window, let it go on after a crash, or save its state and put it back (see [Changing a running program](#changing-a-running-program)). |
| `snailc emit [target] [-o out.c]` | Write the generated C. |
| `snailc size [target] [options]` | Report machine-code size by function, compile-time copy, inlined call and line. |
| `snailc uses [target \| library]` | Report `use` lines each file should add or remove. |
| `snailc servers [stop] [text]` | List the compile servers that builds left running on this machine, each with its process id, its state and its program; `stop` ends them, or with `text` only those whose program's path holds it (see [Build configurations](#build-configurations)). |
| `snailc names <library> [programs...]` | Report global names declared more than once. |
| `snailc api <library> [name]` | Every public declaration of a library with its signature and comment; a name narrows it to the files and declarations that hold it, and a file shown for its name starts with the comment at its top. |
| `snailc bind <header.h> --prefix P_ [-I dir] [-o out.snail]` | Generate extern declarations for a C library. |
| `snailc version` | Print the compiler's version and platform. |
| `snailc help [command]` | Print every command, the settings of `snail.toml` and the build configurations, or one command's usage and the options it takes. |

`--help` or `-h` after any command prints that command's usage, as `snailc help <command>` does,
and exits 0 without running it.

The *target* is a `.snail` file, or a folder holding a `snail.toml`. Without a target, `snailc`
uses the `snail.toml` in the current folder or the nearest folder above it. For `run`, options
for `snailc` come before the program's own arguments; `--` ends them. So `--help` after a `run` or
`serve` target is the program's argument.

A `.snail` file inside the folder of the nearest project's main file is one of that project's
files: it is built with the project's `libs`, `include`, `libpath`, `link`, `copy` and `dxc`, and
its `use` paths resolve from the main file's folder, as they do when the main file reaches it. So
`snailc run main.snail` in a game's folder finds `use game`, and `snailc analyze gw/works.snail`
finds `use gw/state`. A file elsewhere, such as an example beside a project, is built by itself.

## Project files

A program's `snail.toml` sits beside its sources. It is TOML, read by `lib/base/toml`: text goes in
quotes, a key is given once, and paths are relative to the file, written with `/` (a `\` in quotes
starts an escape, as in TOML).

```toml
main = "src/main.snail"          # required: the main file
version = "1.2.0"                # optional; the program reads it with version()
output = "build/app.exe"         # where `build` writes the executable (build/app on Linux)
opt = 2                          # clang optimization level for release builds
march = "native"                 # target CPU for release builds
universal = false                # see Universal builds
whole = false                    # release builds compile the C as one file (see Release builds)
pgo = "bench 1"                  # train a profile-guided build with these arguments
pgo_input = ["bench", "quit"]    # and/or with these lines on stdin
tune = false                     # see docs/language.md, Tune builds
debug_info = false               # keep a PDB in Snail lines and unwind tables
libs = ["../engine"]             # libraries (see below)
include = ["vendor/include"]     # folders for headers named by `extern include`
libpath = ["vendor/lib"]         # folders for C libraries
link = ["SDL3"]                  # C libraries to link
copy = ["vendor/lib/SDL3.dll"]   # files copied next to the executable
dxc = "vendor/dxc/dxc.exe"       # the HLSL compiler for shader()
gpu_arch = "sm_75,sm_80"         # the NVIDIA architectures @kernel code is built for (see gpu.md)
```

On Linux, programs have no extension, so an `output` ending in `.exe` names the same path without
it; one `snail.toml` then builds `build/app.exe` on Windows and `build/app` on Linux. A program
that copies files next to itself also looks there for shared libraries on Linux (its run path is
`$ORIGIN`), as Windows looks beside an executable for its DLLs, so `copy = ["libSDL3.so.0"]` works
like copying `SDL3.dll`.

### Platform sections

Settings that differ between Windows and Linux go at the end of the file, in a `[windows]` or
`[linux]` section. A section's settings apply on its platform only, up to the next section or the
end of the file. Its lists add to the lists given above the sections; its other values replace
theirs. Both sections are parsed on every platform, so an error in either is reported on both.

```toml
main = "main.snail"
link = ["SDL3"]

[windows]
include = ["C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v12.8/include"]
libpath = ["C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v12.8/lib/x64"]
link = ["cuda", "advapi32"]      # SDL3, cuda and advapi32 on Windows

[linux]
include = ["/usr/local/cuda/include"]
link = ["cuda"]                  # SDL3 and cuda on Linux
```

A `library.toml` may use the same sections for the settings it supports.

## Libraries

A library is a folder of Snail files shared by several programs. `libs` mounts libraries, and a
library is known by its folder's name: with `libs = ["../../engine"]`, `use engine/gpu/device`
reads `../../engine/gpu/device.snail`, and `use engine` alone reads `engine/engine.snail` when the
library has such a file, which can use the files most programs need. `--lib <folder>` mounts a
library from the command line.

The libraries that come with Snail, `base`, `math`, `game`, `engine`, `sdl3` and `cuda`, are
mounted by name: `libs = ["cuda"]`, or `--lib cuda`. `use math`, `use game`, `use engine` and
`use sdl3` read all of each (`engine`, the parts most games use). A name without a path separator
means the folder of that name beside the `snail.toml` (or, for `--lib`, in the current folder)
when there is one, and otherwise the library of that name that came with `snailc`. An installed `snailc` keeps them in `lib/snail` beside its
`bin` folder (`%LOCALAPPDATA%\Programs\Snail\lib\snail` on Windows, `~/.local/lib/snail` on
Linux); a `snailc` built inside the Snail repository uses the repository's `lib` folder.

A library is only used once it is mounted: without `libs = ["game"]`, `use game` reads `game.snail`
beside the file like any other use line. When that file does not exist and `game` is a library
that came with `snailc`, the error says how to mount it, and the language server offers the quick
fix that adds it to `libs`:

```text
main.snail:1:5: error: cannot find '...\game.snail'; 'game' is a library that comes with snailc: mount it with libs = ["game"] in snail.toml (or --lib game for a lone file)
```

A library's `library.toml`, in its root folder, may set `libs`, `include`, `libpath`, `link`, `dxc`
and `copy`. These apply to every program using the library, so a program only names the library.
A library may mount other libraries in turn.

## Build configurations

| | Debug (`-c debug`, default for `build` and `run`) | Release (`-c release`, default for `serve`) |
|---|---|---|
| Optimizer | off | clang `-O2` by default (`opt`) |
| Bounds checks | every index, reporting the Snail line | none |
| C output | split over many files, compiled in parallel and cached | one file, cached as a whole |
| Output folder | `build/debug/` (`snailc run` builds in the build cache instead) | `build/` |

A debug build compiles only the C files whose inputs changed, and when nothing changed it starts
the program immediately. In a 466,000-line program, a clean debug build takes about 3.5 s, a rebuild
after editing one function about 1.5 s, and a no-change start about 0.15 s. A release build that
finds nothing changed is not rebuilt either. Compiled objects also go into a cache that all your
builds share (`<local data>/snailc/objects`, at most 2 GB and two weeks), named after what they were
compiled from, so a build after its folder was deleted, or back on a version of a file it built
before, takes them from there: a 35,000-line game's clean debug build took 0.3 s so instead of
0.54.

A debug build that compiled the whole program leaves a compile server behind for its command line,
the arguments that `run` passes on to the program apart: a snailc that keeps the program checked
and written in memory. The next `snailc build` or
`snailc run` after a change to function bodies alone asks it, and it compiles only those functions
again, the way a hot session takes such a change: a 35,000-line game's edit build took 172 ms this
way instead of 260. Any other change, such as a new field, a changed signature or snail.toml, the
build compiles itself. After each build a fresh server compiles the program from its files and
builds it, which puts right anything the fast way could have missed. A server waits in the
temporary folder and keeps its files in the build folder (`server-<key>`). That folder is not the
`build/` beside the program, which holds only the executable: it is in the build cache,
`%LOCALAPPDATA%\snailc\builds\<name>-<config>-<hash>` on Windows and under `$XDG_CACHE_HOME` or
`~/.cache` on Linux. A server ends after 10 minutes without a build, a second or two after the
program's main file is deleted, as it is with its folder, or when its folder in the build cache is
deleted. Deleting `build/` ends no server. A release build compiled split has servers
too (a release edit of the same game: 560 -> 490 ms); one small enough to be built as one file has
none. A build that must replace the snailc a server runs from, as a build of the compiler does, ends
the server first. `snailc servers` lists the servers running on this machine and
`snailc servers stop` ends them, which loses nothing: the next build compiles the program itself
and starts another. `SNAILC_BUILD_SERVER=0` turns
servers off; hot builds have their session's server instead.

Options that only a release build supports (`--pgo`, `--universal`, `--opt`, `--whole`,
`--symbols`) select a release build.

A release build splits its C as a debug build does and compiles each file on its own core as
ThinLTO bitcode; lld then optimizes the program at the link, on every core, inlining across files,
and keeps what it made of each file in a cache that all your builds share (`<local
data>/snailc/lto-cache`, at most 4 GB), so after an edit it remakes only what changed, and a build
of code it built before, after its build folder was deleted or in another copy, skips that. `@inline`
functions are defined in the shared header, so every file inlines them. A clean release build of a
35,000-line game takes about 1.9 s this way, against 13.6 s as one file on one core. ThinLTO
optimizes each file with what it imports rather than the program as a whole, and Snail Chess
searched about 3% slower built so. So a program with less than a megabyte of function C, which
builds as one file in a few seconds anyway, is built as one file: Snail Chess in 2.3 s. A quick
build for `snailc run -c release` stays split. `--whole` (or `whole = true`) compiles a larger
program's C as one file too, as profile-guided, universal, tune and checked builds always do, and
so do builds with `--keep-c`, `--symbols` or `--debug-info`.

### Build options

`build`, `run` and `serve` report each step on standard error, with how long it took, so the
lines never mix with the program's own output; on a terminal the step names are colored:

```
   Checking  mygame: 23 files                                    7 ms
  Compiling  debug: 1 of 2 parts, linked                       194 ms
    Running  mygame
```

A build that finds nothing changed reports `Fresh` and starts the program at once. `-q` (or
`--quiet`) turns the lines off.

These override `snail.toml`.

| Option | Effect |
|---|---|
| `-c debug\|release` | The configuration. |
| `-o file.exe` | The executable's path (default: `build/` beside the main file, `build/debug/` for debug). |
| `--opt 2\|3` | Clang optimization level. The default is 2, which measured 4-5% faster than 3 on branch-heavy benchmarks; 3 can be faster on tight loops. |
| `--march cpu` | Target CPU (default `native`). |
| `--pgo "args"` | Profile-guided build: an instrumented build runs with `args` as training, then the program is rebuilt using the profile. |
| `--no-pgo` | Skip the profile-guided step `snail.toml` asks for. |
| `--universal` | One executable holding a copy per CPU generation (see below). |
| `--whole` | Compile a release build's C as one file: whole-program optimization, a few percent faster code, built on one core. |
| `--tune` | A tune build. |
| `--keep-c` | Keep the generated C next to the executable. |
| `--debug` | A debug build with debug information (a PDB on Windows, DWARF on Linux). The C carries `#line` directives, so debuggers and bounds-check panics (`panic: index 4 out of range 0..4 at grid.snail:141`) report Snail lines. |
| `--symbols` | An optimized build with debug information and the C kept, for profiling. |
| `--debug-info` | An optimized build with debug information in Snail lines and unwind tables, so debuggers and crash reports can walk the stack, inlined calls included. Code matches the plain build except that unwind tables can pad a few calls and reorder blocks, so leave it off when measuring speed. On Windows it links with `/OPT:REF` but not identical-code folding, so each function keeps its own name. |
| `--cc clang` | The clang to use (default: `PATH`, then, on Windows, `C:\Program Files\LLVM\bin`). |
| `--lib folder` | Mount a library. |
| `--dxc dxc.exe` | The HLSL compiler for `shader()`. |
| `--gpu-arch sm_NN,...` | The NVIDIA architectures `@kernel` code is compiled for (default `sm_75,sm_80`, see [gpu.md](gpu.md)). |
| `--hot` | A hot build (Windows and Linux): a debug build whose functions can be replaced while it runs. With `run`, the program takes each change saved while it runs (see below). |
| `--check list` | Build in clang's sanitizers, which stop the program at the first bug they find and name its Snail line (see [Checks](#checks)). `list` is `address`, `undefined`, `thread` or `none`, comma-separated, and for `snailc test` also `leaks`, its own check for lost memory. `snailc test` uses `address,undefined,leaks` unless told otherwise. |
| `-q`, `--quiet` | No step lines on standard error; errors are still reported. |

### Checks

`--check` builds the program with clang's sanitizers. They cost speed and memory, so they are for
finding bugs, in tests and debugging runs, never for a build to ship:

| Check | Finds | Cost |
|---|---|---|
| `address` | Reads and writes of freed memory, and past the end of an `alloc` block, a list's storage or a C buffer | About 2x slower, 2-3x the memory |
| `undefined` | Signed integer overflow (which wraps around in a build without this check, where the generated C is built with `-fwrapv`), an implicit integer conversion that changes the value (which keeps the low bits without this check; `as` says they are meant), null pointer use, out-of-range shifts, misaligned access | Small |
| `thread` | Data races between threads: memory one thread writes while another reads or writes it, with no atomic or lock between (Linux only) | 5-15x slower |
| `leaks` | Memory a test allocated, never freed and can no longer reach (`snailc test` only; see [Leaks](#leaks)) | About 0.3 microseconds for each block allocated |

The first problem stops the program with a report on standard error that names the Snail file,
line and column, followed by the calls that led there:

```
==43016==ERROR: AddressSanitizer: heap-use-after-free on address 0x1251c26a0484
READ of size 4 at 0x1251c26a0484 thread T0
    #0 0x7ff75cce2c05 in sn_user_main C:\game\freed.snail:6
```

An integer that does not fit the type it is given to is reported with both values:

```
main.snail:7:18: runtime error: implicit conversion from type 'i64' (aka 'long long') of value 3000000000 (64-bit, signed) to type 'i32' (aka 'int') changed the value to -1294967296 (32-bit, signed)
```

Give the value a type it fits, or write `as` where the low bits are what is wanted (`big as int`).

- Checks work in debug and release builds. A release build's report also names inlined code by its
  Snail line: snailc points ASan at `llvm-symbolizer` for the programs it runs.
- On Windows the `undefined` checks link only within the `address` checks' runtime, so
  `--check undefined` turns on both. The runtime's DLL is copied beside the executable.
- `address` and `thread` cannot be combined. A checked build skips the profile-guided round and the
  universal build `snail.toml` asks for, and cannot be a hot or tune build.
- On Linux the address checks do not report memory that is still allocated when the program ends,
  since arenas live until then by design; `ASAN_OPTIONS=detect_leaks=1` asks for that report.
  `snailc test` has a check of its own for lost memory, on every platform (see [Leaks](#leaks)).

### Changing a running program

`snailc run --hot` starts the program and keeps it running while you change its code. Each time a
file it was built from is saved, or a new file a change started to `use`, the session compiles the
change in the background. The
functions whose code changed go into the running program at its next frame, with the new
functions, types and globals they use. Nothing else changes: its window, its state and where you
were in it all stay. A change to function bodies alone compiles in about 0.1 s however large the
program is; any other change compiles the whole program again, about a second for 400k lines.

```
        Hot  mygame: save a change to its code and the running program takes it
    Patched  main (main.snail:6)                                92 ms
    Patched  twice (main.snail:6), main (main.snail:9)          92 ms
main.snail:23:9: error: operator '+' cannot combine int and str
      Error  the program goes on with its last good code
    Patched  Shot.move (shots.snail:12), fire (shots.snail:20)    96 ms
       Kept  shots; Shot: new life
       Note  speed keeps its value; its new declaration applies at the next reset (snailc hot reset)
panic: index 3 out of range 0..3 at shots.snail:14
     Paused  a panic; save a fix, or run snailc hot resume or snailc hot reset
    Patched  Shot.move (shots.snail:12)                         93 ms
    Resumed  the program goes on with the new code
```

- **Where changes come in.** A program takes changes where it calls `hot_point()`. lib/game's
  `Window.frame` and lib/engine's `App.frame` call it once a frame, so a game written with either
  needs nothing more.
- **`main` too.** A game whose loop is in `main`, as `snailc init --game` writes it, takes a change
  to `main` at once and goes on at the same loop. Its variables keep their values, and a new one
  starts at its declaration. A `let` whose value is written differently is made again, while a
  `var` keeps its value; the session says so.
- **New fields, parameters and members.** A struct's fields, an enum's members, a function's
  parameters and any constant can change: at the end of the frame the program's values move to
  the new layout, field by field, in globals, `main`'s variables, lists and objects made with
  `new`, and the `Kept` line names what moved.
- **Errors.** A change that does not compile is reported, and the program goes on running its last
  good code.
- **Crashes.** A panic or crash in the program's frame loop pauses it with its window and state;
  the next change that comes in lets it go on.
- **Code that runs once.** Code that already ran, such as setup before a game's loop or a global's
  starting value, is not run again; the session says so, and a reset runs it.

From another terminal, as an AI agent works, `snailc hot` talks to the session of the program
named as for `run`, or of the current project:

| Command | Purpose |
|---|---|
| `snailc hot wait` | Wait until the session has taken every change saved so far, then print what it said about the last one, with the compile's errors or a crash that followed. Its first line names the save, `Change  save 7: models.snail`, so after several quick saves it is clear which one was taken. Exits 1 after an error or a crash. |
| `snailc hot reset` | Start the program over in the same process and window: every global and `main` variable back at its starting value, except what `@keep` marks. lib/game's window and lib/engine's window, GPU device and sound stay open. |
| `snailc hot resume` | Let a program paused after a crash go on with the code it has. |
| `snailc hot save [name]` | Save the program's whole state as a checkpoint, `1` unless named, at the end of its frame. |
| `snailc hot restore [name]` | Put a checkpoint back, for the newest code to go on from; a struct that changed since comes back in its new layout. What `@keep` marks stays as it is. |
| `snailc hot loop [name \| off]` | Start every change at a checkpoint: one saved now, or the one named, put back now. A lib/engine game then plays the input since the checkpoint again. `off` ends it. |
| `snailc hot status` | Print whether the session's program runs, is paused after a crash or has ended, its process id and the files watched, then the session's lines about the last save and since, and `Busy` with the frame, how long it has run and the functions it is in, while a frame takes a second or more. |
| `snailc hot get <name>...` | Print values of the running program by name, between frames: a global or a local of `main`, and a path into it, such as `score`, `pos.x`, `drops.len` or `drops[0].pos`, one `name = value` line each. A struct prints with its fields, a list with its first items. A path reads fields, not methods. |
| `snailc hot shot [file.png]` | Save a picture of the program's next frame and print its path; a program with lib/game's or lib/engine's frame loop answers it. Without a file, the picture goes in the session's folder. |
| `snailc hot send <message>` | Send the program a message, which its code takes with `hot_message()` and answers with `hot_reply()`, and print the answer. A frame that takes long, as a first frame that builds a game's models in a debug build does, is waited for up to a minute, and the session says it is `Busy` and where; `shot` and `get` wait the same way. |

How it works, and what comes next, is in [hot.md](hot.md).

### Universal builds

`--universal` builds one executable that holds seven copies of the program, each compiled for a
different CPU generation, and selects the best one at startup:

| Variant | Target |
|---|---|
| `v4icl` | AVX-512 with VNNI, VBMI/VBMI2 and BITALG (Ice Lake and later, Zen 4 and later) |
| `v4vnni` | AVX-512 with VNNI |
| `v4` | AVX-512 |
| `v3vnni` | AVX2, BMI2 and AVX-VNNI |
| `v3` | AVX2 and BMI2 |
| `v3m` | AVX2 without BMI2, for CPUs whose PEXT and PDEP are microcoded and slow (AMD before Zen 3) |
| `v2` | SSE4.2 and POPCNT |

`cpu_variant()` tells the program which copy is running. Setting `SNAIL_CPU` to a variant name
forces it; a variant the CPU cannot run is refused with a message. Files from `embed` are stored
once, not once per copy.

## Tests

`snailc test` builds the `test` blocks of the program's own files into one executable and runs
each test in a process of its own, as many at once as the machine has cores. Each test starts
from fresh globals, after the program's `init` blocks, and a failed `assert`, a `panic` or a crash
ends only that test. Passing tests print nothing; a failed one shows its file, line and title,
everything it printed, and how it ended:

```
    Testing  game: 42 tests
     FAIL  src\score.snail:19: a combo doubles the points
           combo: 3
           panic: src/score.snail:22:11: assertion failed
     Failed  game: 41 passed, 1 failed                          130 ms
```

The command exits 0 when every test passed and 1 otherwise.

A test that ran for a second or longer is named with its time, the slowest first and up to five
of them, so a slow test is found without running the tests one by one. The time is the test's
own, measured in its process, so a busy machine that is slow to start processes names none:

```
       Slow  src\world.snail:88: a million tiles load and save      27.90 s
     Tested  game: 42 passed                                  28.41 s
```

- The program's own files are those its main file reaches through `use` lines, apart from
  libraries. A library's tests check the library, so they run only when the target is its folder:
  `snailc test lib/base`.
- A *title* after the target runs only the tests whose titles contain it, ignoring case:
  `snailc test combo`.
- Tests build as a debug build by default, with bounds checks naming Snail lines; `-c release`
  runs them optimized.
- Tests run with `--check address,undefined,leaks` by default, so every test is also a check for
  memory errors, undefined behavior (see [Checks](#checks)) and lost memory (see [Leaks](#leaks));
  `--check none` runs them unchecked and about twice as fast. A test build is always a plain
  build: `snail.toml`'s `pgo`, `universal` and `tune` do not apply to it.
- A test program's executable can also be run directly, under a debugger: with test numbers as its
  arguments it runs those tests, and with none it runs every test in order. It is kept in the
  program's build folder (see [Build configurations](#build-configurations)).

### Leaks

A test that passes still fails if it ends with memory it lost: blocks it allocated, with `alloc`
or as the storage of a list, that are still allocated and that the program can no longer reach.
The report names the line that allocated each group of blocks and the calls that led there, and
the groups that lost the most bytes come first:

```
     FAIL  src\words.snail:39: a sentence splits into its words
           leak: 128 bytes in 1 block, allocated and never freed
               at src\words.snail:19 in words_of
               from src\words.snail:40 in test "a sentence splits into its words"
           free what a test allocates before it ends (defer list.free(), defer free(p)), or keep it in a global; --check address,undefined runs the tests without this check
```

So a test frees what it makes, usually with a `defer` on the line after: `defer words.free()` for
a list, `defer free(p)` for a block, the type's own function (`free_all()` by convention) for a
struct that owns memory. A leak the program itself has, in a function that forgets a temporary or
overwrites a list without freeing it, shows up the same way in every test that calls it, at the
line in the program. A list's storage is reported at the `push` that last grew it, which may be
deep in a function that returns the list; the lines after it lead back to the test that kept it.
A chain of more than eight calls shows the ones nearest the allocation and the outermost.

- Memory is reached if a global holds a pointer to it or into it, or if memory that is reached
  does. So what the program keeps on purpose, in a global list, a cache or a table, is no leak,
  and neither is a list that only a slice in a global still refers to.
- Memory from `alloc_large` is never reported, and what it holds counts as reached: arenas are
  made of it and live until the program ends, as `take` and the text helpers of `base/mem` do.
- What the program allocated before the tests, in its `init` blocks and global initializers, is
  the program's and not a test's.
- The check does not read stacks, since the test has returned. Memory that only a thread still
  running refers to counts as lost: a test stops and joins the threads it starts.
- It sees the memory the Snail runtime hands out. Memory a C library allocates is not checked, and
  a Snail block that only a C library's memory points to counts as lost.
- `--check address,undefined` leaves the check out, and `--check leaks` runs it alone, without
  clang's sanitizers. The check costs about 0.3 microseconds for each block allocated, for
  recording the calls that asked for it.

## Fuzzing

A `fuzz "title"` block is given bytes as `data: []u8` and must survive any of them. `snailc fuzz`
builds the one block whose title holds the title given (any, when the target has one) with
libFuzzer and `--check address,undefined`, optimized as a release build is, and runs it on inputs
libFuzzer makes up and changes, keeping those that reach new code, until an input crashes it,
`--seconds n` pass or Ctrl+C:

```
    Fuzzing  json reads any text for 60 s; stop it with Ctrl+C
    Fuzzing  4,194,304 runs, 512 inputs kept                    16.02 s
     Fuzzed  json reads any text: 14,302,117 runs, no crash, 538 inputs kept   60.04 s
```

A crash shows what the program wrote before it and where the input went:

```
    Fuzzing  json reads any text; stop it with Ctrl+C
           panic: base/tests/json.snail:181:47: written JSON did not read back: expected a number
    Crashed  after 76,773 runs: the input is saved as lib\base\tests\fuzz\json-json-reads-any-text\crash-71ead2bf...; snailc test replays it
```

- A crash is a crash, a `panic`, a failed `assert` or a memory or undefined-behavior bug the checks
  find. The input is saved as `crash-<hash>` in the block's own folder, `fuzz/<file>-<title>` next
  to the file, the title in lowercase with `-` for anything but letters and digits.
- `snailc test` runs every fuzz block on the empty input and on each file of that folder, so a
  crash once found fails the tests until it is fixed, and stays fixed: keep the `crash-` files as
  the regression tests they are. Inputs of your own, such as a real request or save file, go in
  the folder too and seed the fuzzing.
- The inputs libFuzzer keeps for reaching new code go to the build cache, not the source tree:
  the next run goes on from them, `snailc test` does not replay them, and fuzzing makes them again
  if the cache is cleared. `--verbose` names the folder.
- A line of progress comes at most every ten seconds, when libFuzzer next reports, with the inputs
  tried so far and how many it keeps. After a crash come the last lines the program and the
  checks wrote, without the stack in the generated C: `snailc test` replays the input in a debug
  build and names the Snail lines. `--verbose` shows libFuzzer's own log instead, a line for every
  input kept, with its stacks and the dictionary it recommends.
- `--max-len n` keeps inputs to `n` bytes (by itself libFuzzer goes up to 4096, or its longest
  seed), for a block whose time grows with the input. `--dict file` gives libFuzzer words to put
  into inputs, which the fuzzing of a parser needs to get past its keywords: one `"word"` or
  `name="word"` a line, `\xNN` for other bytes and `#` before a comment.
- A good block checks what must hold for any input, not only that nothing crashes: what a reader
  reads, its writer writes as text that reads back.
- Works on Windows and Linux with the clang snailc uses, which ships libFuzzer.

## Crash reports

A Snail program that crashes (an access violation or segmentation fault, a stack overflow, an
integer division by zero, an illegal instruction) prints what happened and its stack, as offsets in
each module, to standard error. It also saves the same report beside its executable, as
`crash-<date>-<time>-<process>.txt` (the time in UTC), with a minidump of the same name on Windows,
then ends with the exit code the crash would have given it. The program holds no symbols, so the
report costs nothing until a crash.

`snailc run`, `snailc serve` and `snailc test` place the frames at their Snail lines at once, with
`llvm-symbolizer` (which comes with clang) and the build's debug information:

```
crash: access violation reading address 0x0 (exception 0xC0000005)
    0x1d14 C:\game\build\debug\game.exe
    ...
report: C:\game\build\debug\crash-20261130-130631-4242.txt
    Crashed  at enemy.snail:5 in hurt
             from enemy.snail:9 in update
             from game.snail:18 in main
```

`snailc crash <report>` does the same for a saved report, such as one a player sends, from the
executable and debug information the report names, which must be those of the build that crashed.

On Windows a debug build is linked without its PDB, which saves half of each link, unless it keeps
debug information (`debug_info`), has checks or runs `--hot`. The first report that needs Snail
lines links the same objects again with the PDB, into the build folder, following the recipe
`name.pdblink` beside the executable. So a debug build's report can be placed while that build is
still the latest one of its folder.

Debug builds keep line tables for this. A release build keeps them with `--debug-info` (or
`debug_info = true` in `snail.toml`); without it a report shows only offsets. A hot build handles
crashes itself (see [hot.md](hot.md)), and so do the sanitizers of `--check`.

A program that mounts `lib/base` can say in its reports what it was doing. `base/sys`'s
`crash_place` is read as it is when the crash comes, so keeping it up to date costs only the
stores, and the report names it under the headline:

```snail
crash_place = CrashPlace("loading", path, "", 0)    # what, the file, the function, the line
```

```
crash: access violation reading address 0x0 (exception 0xC0000005)
while loading levels\cave.txt
```

`set_crash_folder(folder, keep: 10)` puts the program's reports, and their minidumps, in a folder
of its own instead of beside the executable, and deletes the oldest there so that only the newest
`keep` remain. `snailc run` then cannot find the report by itself; `snailc crash <report>` places
it.

`snailc` does both for its own crashes. Its report names the phase and the place it was working
on (`while checking C:\game\main.snail:243 in main`, or emitting a function, or parsing a file),
and goes to `%LOCALAPPDATA%\snailc\crashes` (`~/.cache/snailc/crashes` on Linux), which keeps the
newest 10, rather than to the `bin` folder it is installed in. A report there is worth sending with
the program that crashed it.

A program may name one function to run its last words, such as saving the game:

```snail
@on_panic
fn save_before_exit()
    write_text("autosave.dat", game.encode())
```

It runs once, after the message or the crash report, on the thread that panicked or crashed, and
the program then ends as it would have. A panic or crash inside it, or in another thread while it
runs, ends the program at once. It runs for a panic, a failed `assert`, a bounds check and a crash,
in debug and release builds, but not in a hot build, which pauses instead, nor in `snailc test`.

## Diagnostics and reports

A compile error is one line in the form editors and terminals link to the source, then the line
it is on, with carets under the name or number at the column:

```
C:\chess\src\fen.snail:16:23: error: unknown name 'postition_str'; did you mean 'position_str'?
    |
 16 |     let index_start = postition_str.len
    |                       ^^^^^^^^^^^^^
   = fix: write 'position_str' for 'postition_str' at 16:23 (snailc check --fix)
```

An error that says exactly what to write carries that edit as its fix, shown after its line: `var`
for the `let` of a local that is changed, `ref` before a loop's item that is changed or an
argument passed by reference, `let _ = ` before a call whose `T?` is dropped, the name meant for a
misspelled one (a local, function, global, constant or type within one edit, two for names longer
than five letters), a use path without its quotes, and the habits of other languages: braces left
out, `fn` for `def`, `func`, `function`, `fun` or `void`, and `->` for `returns`. `snailc check
--fix` applies the first error's fix, says so (`Fixed  main.snail: write 'var' for 'let' at 12:5`)
and checks again, until the program checks or an error has no fix; the editor offers each as a
quick fix. Every brace of a file is reported at once.

Errors inside function bodies are reported together, one per function that fails, followed by
their count (`3 errors`); an error in lexing, parsing or a declaration stops the compile at that
error, since what follows depends on it. The first line of each error never changes form, so
editors and tools can read it: VS Code's terminal opens the file at the line and column when the
path is clicked, and the extension lists the error in the Problems panel (see Editor support). On
a terminal the error, the gutter and the carets are colored; output to a pipe or file is plain. `NO_COLOR` set to any value turns colors off
([no-color.org](https://no-color.org)); `SNAIL_COLOR=1` forces them on and `SNAIL_COLOR=0` off.

- `snailc check` reports errors at Snail lines, including errors clang finds in the generated C.
  It also notes large locals that are zeroed on every call inside recursion, and warns about each
  function or method of the program's own files that nothing calls or takes as a value
  (`warning: 'update_streaks' is never called`); a library's functions are left out.
- `snailc size` compiles the program's C to an object file and charges every byte of machine code
  to the Snail function, compile-time copy, inlined call and source line it came from. `--top n`
  sets the rows per table, `--all` shows every row, and `--opt s` measures size-optimized code. To
  measure a change, run with `--save before.txt`, then later with `--diff before.txt`.
- `snailc uses` lists the `use` lines each file should add or remove, judged by what it refers to.
  `snailc uses <library>` checks every file in a library. Both exit 1 when a line should change.
- `snailc names <library> [programs...]` reports every global name declared twice across a
  library, and across the files of each program using it. A program's own name that hides the
  library's is listed too, and is no clash. Enum members may share names with each other and with
  types, and `private` declarations are seen only in their own file, so they never clash.
- `snailc bind` is described in [c-interop.md](c-interop.md).

## Editor support

`editor/vscode` is the VS Code extension. A release archive and `tools/install` place it in
`share/snail/vscode` beside the `bin` folder, and `snailc setup` installs it from there (see the
README). Reload the VS Code window after installing. It has syntax highlighting, a Run button and
the language server described below, or check on save where the server is turned off.
`editor/vscode/examples/highlighting.snail` is a runnable program that contains every kind of
token the highlighting colors.

The Run button is the Snail spiral in the editor title bar. It shows in every tab of a workspace
that holds a `snail.toml`, and on `.snail` files anywhere. A click saves the edited `.snail` and
`.toml` files and runs `snailc run` in a terminal panel:

| Active tab | What runs |
|---|---|
| A file with a `snail.toml` at or above its folder | That project, the nearest `snail.toml`, as `snailc` finds it |
| A `.snail` file with no `snail.toml` above it | That file by itself |
| Anything else (a preview, a chat panel) | The project run last; else the workspace's `snail.toml`; else a choice of them |

Alt+click runs the release build (`-c release --no-pgo`). A new run stops the project's previous
one first, so a program waiting for input doesn't pile up. The terminal takes the keyboard, so a
program reading stdin (a UCI engine) can be typed to. **Snail: Run Snail Project** in the command
palette does the same.

The extension finds `snailc` by itself: the one on `PATH`, else the one `snailc setup` installed
the extension with (recorded beside it, so it works before a changed `PATH` reaches VS Code), else
`tools/install`'s default location. The `snail.compilerPath` setting names another: `snailc`
itself, the folder holding it, or the folder a release was unpacked into. When no `snailc` can be
found, the warning offers **Snail: Locate snailc...**, which takes any of those from a file dialog,
checks that it runs and saves it as the setting.

Code of several lines pasted into a `.snail` file is re-indented to where it lands, since Snail
reads blocks from indentation: tabs become four spaces (Snail allows no tabs in indentation), the
indentation the lines share is removed, and the first line goes at the cursor's depth with the
others nested under it as they were. The cursor's depth is its column when only white space is
before it, and the depth of the code around it otherwise. A copy from a `.snail` file remembers
how deep its first line was; a first line copied from the middle of its line is placed by the lines
after it. A whole line copied without a selection is pasted above the cursor's line as VS Code
does, and VS Code's paste widget offers the plain text instead. `snail.formatOnPaste` turns it off.
It needs a VS Code with the paste edit API; an older one pastes as it always has.

### Language server

`snailc lsp` is a language server: it speaks the Language Server Protocol on stdin and stdout, so
any editor with an LSP client can use it, and the VS Code extension starts it itself (the
`snail.languageServer` setting). It reports, as code is typed and before it is saved:

- **Errors**, at the name or number they name, as `snailc check` reports them without clang's pass:
  one for each function body that fails, or the one syntax or declaration error that stops the
  program.
- **Warnings** at each function or method of the program's own files that nothing calls, as
  `snailc check` gives them.
- **Hints** for code that wastes time or space: a struct whose fields leave padding that another
  order of the same fields would not ("Loose is 24 bytes, 8 of them padding between fields; listed
  from the largest alignment to the smallest, its fields take 16"), and a parameter larger than a
  cache line (64 bytes) that is copied on every call, which `ref` would pass by address.
- **Quick fixes** for an unknown name or type that a library declares, from the libraries that
  came with snailc and those `snail.toml` mounts: the `use` line that brings in its file, after
  the file's other `use` lines, and the library added to `libs` in `snail.toml` when it is not
  there yet (`use math/vec2` for `Vec2`). For `use game` in a project that does not mount `game`,
  the library added to `libs`. VS Code shows them on the error's light bulb (Ctrl+.).
- **Hover**: the declaration of the name under the cursor, its comment, and for types, fields and
  structs their size, alignment and offset. A field, enum member, global or constant with no
  comment above it shows the comment at the end of its line (`dt: f32  # seconds since the
  previous frame`).
- **Go to definition**, **highlights** of every use in the file of the name under the cursor,
  the **outline** (structs with their fields and methods, enums with their members) and **inlay
  hints** that show each struct's size after its name. A built-in function leads to its row in
  [builtins.md](builtins.md) or [gpu.md](gpu.md), whose signature and notes hover, completion and
  parameter hints show; an installed `snailc` keeps the documentation in `share/snail/docs`.
- **References**: every use of the name under the cursor, in the program's files and the files
  open in the editor, found by an analysis of their own that indexes all of them; library files
  are left out.
- **Workspace symbols** (Ctrl+T in VS Code): the functions, methods, types, fields, globals and
  constants of the same files whose names hold the text typed, ignoring case.
- **Completion**: after a dot, the fields and methods of the value's type (or the members and
  static functions of a type named before it); elsewhere, the locals in scope, the fields and
  methods of the method's struct, every function, type, global, constant and built-in, the
  keywords `true`, `false` and `null`, and `undefined` as the whole value of a `var` with a type
  (whose hover says what it does). Each item shows its type or signature, a struct its fields,
  and the declaration's comment. In VS Code, choosing a function inserts it with a placeholder for
  each argument, named as its parameter, which Tab moves between.
- **Parameter hints** while a call is typed: the called function's signature, its comment, and
  the parameter the cursor is at, which moves on at each comma; inside a nested call, that call's.
- For both, the server analyzes the document with one name replaced by a marker the checker
  recognizes: for completion the name at the cursor, for parameter hints the called function,
  with the rest of the call left out. A function body with an error before that point offers
  nothing. The marker's line is finished in that copy, since it is still being typed: brackets it
  leaves open are closed, and a block header with no body yet (`while win.` at the end of a block
  or of the file, `match win.` without arms) gets a placeholder body.

After each change the server runs `snailc analyze` in a child process, with the editor's unsaved
text on its stdin, so every analysis starts with fresh memory and the server's own memory stays
flat however long it runs. A project is the nearest `snail.toml` above the file; an open file its
program does not use yet is analyzed by itself, with its project's libraries as a lone target
gets them. A file below a `library.toml` that comes first belongs to that library: it is analyzed
with the library mounted, through the library's file of its own name (`game/game.snail`) when it
has one. A change that does not check updates the errors but keeps the last index.

Hover and go to definition read the index on a document it was made from. On one changed since,
which does not check yet, and on a name the index has nothing on, they look the name up as
completion does, with the name at the cursor replaced by the marker: so `win.dt` in a
`while win.dt > 0.0` that has no body yet, or in a function while another one has an error, shows
`dt`'s type and comment and leads to its line in `lib/game`. Where that finds nothing, as when the
file does not parse, the last index answers for a name whose text is where it was then. A caret
just after a name counts as on it.

Saving a file analyzes the project of every open document again, since each analysis reads the
project's other files from disk. So does a change to a `snail.toml` or `library.toml`, saved or
made on disk, which the editor reports with `workspace/didChangeWatchedFiles` (the VS Code
extension watches those in the workspace and reports every one that is saved); each open file's
project is found again first, since a new or deleted `snail.toml` changes it. Adding
`libs = ["game"]` to `snail.toml` thus clears the errors of `use game` in the open files without
reopening them. An editor that takes dynamic registrations is asked to watch `snail.toml`,
`library.toml` and the `.snail` files, and a reported change to a `.snail` file that is not open
analyzes the projects again too.

`snailc analyze [target]` prints that analysis as tab-separated lines, for tools; its format is
described at the top of `compiler/src/tools/analyze.snail`.

### Check on save

Check on save runs `snailc check` for a project whenever one of its `.snail` files or its
`snail.toml` is saved, and once when the first of them is opened, while the language server is
off or cannot start. Its errors and notes appear in the Problems panel and as underlines on the
name each one names; clicking a problem opens the file at it. A check sees the files as saved, covers the files `main` reaches through `use` lines (a
file the program does not use yet is not checked), and replaces a check still running for the
same project. `snail.checkOnSave` turns it off.

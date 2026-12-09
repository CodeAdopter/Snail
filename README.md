<div align="center">
  <img src="assets/logo.svg" alt="Snail logo" width="128">
  <h1>Snail</h1>
  <p>Code that reads like the algorithm, compiled to C</p>
  <p>
    <a href="https://github.com/CodeAdopter/Snail/releases/latest"><img src="https://img.shields.io/github/v/release/CodeAdopter/Snail?label=release&color=1c6f52" alt="Latest release"></a>
    <a href="https://github.com/CodeAdopter/Snail/releases"><img src="https://img.shields.io/github/downloads/CodeAdopter/Snail/total?label=downloads&color=1c6f52" alt="Downloads"></a>
    <a href="https://github.com/CodeAdopter/Snail/issues"><img src="https://img.shields.io/github/issues/CodeAdopter/Snail?label=issues&color=1c6f52" alt="Open issues"></a>
    <a href="https://github.com/CodeAdopter/Snail/commits/main"><img src="https://img.shields.io/github/last-commit/CodeAdopter/Snail?label=last%20commit&color=1c6f52" alt="Last commit"></a>
    <a href="LICENSE"><img src="https://img.shields.io/github/license/CodeAdopter/Snail?label=license&color=1c6f52" alt="License"></a>
  </p>
  <p>
    <a href="#install">Install</a> ·
    <a href="#hot-mode">Hot mode</a> ·
    <a href="docs/language.md">Language</a> ·
    <a href="examples/README.md">Examples</a> ·
    <a href="#documentation">Docs</a>
  </p>
  <sub>Alpha 0.1 · Windows and Linux on x86-64 · <a href="LICENSE">MPL 2.0</a></sub>
  <br>
  <sub>
    Snail projects:
    <b>Snail</b> ·
    <a href="https://github.com/CodeAdopter/Snail-Chess">Snail Chess</a> ·
    <a href="https://github.com/CodeAdopter/Snail-Chess-Gui">Snail Chess GUI</a> ·
    <a href="https://github.com/CodeAdopter/Snail-Ganglia">Ganglia</a> ·
    <a href="https://github.com/CodeAdopter/Snail-Db">Snail Db</a> ·
    <a href="https://github.com/CodeAdopter/Snoogle">Snoogle</a>
  </sub>
</div>

---

Snail is a compiled systems language with a small, indentation-based syntax. `snailc` turns a whole
program into C and builds it with clang, so a Snail program is an ordinary native executable: no
garbage collector, no virtual machine, and C close to what you would write by hand.

<p align="center">
  <img src="assets/pipeline.svg" width="760" alt="A .snail file goes through snailc to C, and through clang to a native executable">
</p>

> **Status: alpha (0.1).** Usable and well tested, but syntax and libraries may still change
> between releases. The compiler runs on and targets **Windows and Linux on x86-64**.

## Quick start

1. Install [LLVM](https://llvm.org) 19 or later: `winget install LLVM.LLVM` on Windows, or the
   packages from [apt.llvm.org](https://apt.llvm.org) on Linux.
2. Download `snailc` from the [releases page](https://github.com/CodeAdopter/Snail/releases),
   extract it, and run `bin/snailc setup` once. Then open a new terminal.
3. Start a project and run it:

```
snailc init hello          # hello/snail.toml and hello/main.snail
cd hello
snailc run
```

Or skip the project and run one file:

```snail
# hello.snail
fn main()
    print("hello, world")
```

```
snailc run hello.snail                 # a debug build, then run
snailc build -c release hello.snail    # an optimized executable
```

## Hot mode

`snailc run --hot` keeps a program running while you change its code. Each time you save, the
functions that changed go into the running program at its next frame. Its window, its state and
where you were in it all stay.

<p align="center">
  <img src="assets/hot.svg" width="558" alt="A saved change reaches the running game about 0.1 s later, and the game keeps running">
</p>

```
snailc init --game mygame
cd mygame
snailc run --hot           # a window opens: edit main.snail and save
```

The session says what each save did:

```
        Hot  mygame: save a change to its code and the running program takes it
    Patched  Shot.move (shots.snail:12), fire (shots.snail:20)    96 ms
       Kept  shots; Shot: new life
panic: index 3 out of range 0..3 at shots.snail:14
     Paused  a panic; save a fix, or run snailc hot resume or snailc hot reset
    Patched  Shot.move (shots.snail:12)                         93 ms
    Resumed  the program goes on with the new code
```

- **Fast at any size.** A change to function bodies compiles in about 0.1 s however large the
  program is: 104 ms in a game of 431k lines.
- **More than function bodies.** A struct's fields, an enum's members, a function's parameters and
  constants can change too. The program's values move to the new layout, field by field.
- **Mistakes keep the window.** A change that does not compile is reported, and the program goes
  on with its last good code. A panic pauses the program with its window and state, and the next
  save lets it go on.
- **Checkpoints.** `snailc hot save` keeps the program's whole state, and `snailc hot restore`
  puts it back for the newest code to go on from.
- **Made for AI agents.** From another terminal, `snailc hot wait` says what came of the last
  save, `hot shot` saves a picture of the next frame, `hot get` reads values by name, and
  `hot send` presses keys and clicks.

Hot mode runs on Windows and Linux. [docs/tooling.md](docs/tooling.md#changing-a-running-program)
lists its commands, and [docs/hot.md](docs/hot.md) describes how it works.

## What you can build

<div align="center">
<table>
  <tr>
    <td align="center" valign="top" width="33%">
      <a href="docs/language.md"><img src="assets/icon-cli.svg" width="64" alt=""></a><br>
      <b><a href="docs/language.md">Command-line programs</a></b><br>
      <code>snailc init</code>
    </td>
    <td align="center" valign="top" width="33%">
      <a href="docs/game.md"><img src="assets/icon-game.svg" width="64" alt=""></a><br>
      <b><a href="docs/game.md">2D games</a></b><br>
      <code>snailc init --game</code>
    </td>
    <td align="center" valign="top" width="33%">
      <a href="docs/engine.md"><img src="assets/icon-3d.svg" width="64" alt=""></a><br>
      <b><a href="docs/engine.md">3D games and rich UI</a></b><br>
      <code>libs = ["engine"]</code><br>
      <sub>Windows for now</sub>
    </td>
  </tr>
  <tr>
    <td align="center" valign="top" width="33%">
      <a href="docs/web.md"><img src="assets/icon-web.svg" width="64" alt=""></a><br>
      <b><a href="docs/web.md">Web apps, APIs and services</a></b><br>
      <code>snailc init --web</code><br>
      <sub>or <code>--api</code>, <code>--service</code></sub>
    </td>
    <td align="center" valign="top" width="33%">
      <a href="docs/gpu.md"><img src="assets/icon-gpu.svg" width="64" alt=""></a><br>
      <b><a href="docs/gpu.md">Kernels for NVIDIA GPUs</a></b><br>
      <code>@kernel</code> and <code>libs = ["cuda"]</code>
    </td>
    <td align="center" valign="top" width="33%">
      <a href="docs/c-interop.md"><img src="assets/icon-c.svg" width="64" alt=""></a><br>
      <b><a href="docs/c-interop.md">Programs that call C libraries</a></b><br>
      <code>snailc bind</code>
    </td>
  </tr>
</table>
</div>

`snailc init --example survivors` copies a whole example game to play and change.

## Why Snail

- **Code that reads like the algorithm.** Methods without arguments read like fields, sets of bits
  iterate as their items, and `defer` and `with` blocks clean up.
- **Compile-time specialization.** A function can take compile-time parameters. The compiler emits
  one copy per value used, with the branches on those values already resolved.
- **Zero-cost abstractions.** Methods, operator functions, distinct types and packed bit fields
  compile to the C a careful programmer would write by hand.
- **Low-level control.** Pointers, unions, explicit alignment, SIMD vectors, atomics, threads,
  large pages, and profile-guided and multi-CPU ("universal") builds.
- **GPU kernels.** Functions marked `@kernel` run on NVIDIA GPUs. They compile to PTX with the rest
  of the program, with no CUDA toolkit.
- **Fast iteration.** Debug builds are incremental and parallel, with bounds checks that report
  Snail lines, and [hot mode](#hot-mode) changes a running program each time you save.

## A taste

```snail
enum Axis: u8
    Horizontal
    Vertical

# A cell of an 8x8 grid, numbered row by row.
@ordinal
type Cell = u8
    fn row() -> int
        return self >> 3

    fn column() -> int
        return self & 7

# One bit per cell; set bits are visited as Cells.
@bits(Cell)
type CellSet = u64

# Compiled once per axis: `along` is a constant in each copy.
fn shift[along: Axis](cells: CellSet) -> CellSet
    return along == Horizontal ? cells << 1 : cells << 8

fn main()
    let corner: CellSet = 0b11
    for cell in shift[Vertical](corner)
        write("({cell.row}, {cell.column}) ")    # (1, 0) (1, 1)
    print("")
```

None of this exists at run time. `shift` is emitted once per axis, `CellSet` is a `u64`, the loop
is a count-trailing-zeros loop, and `row` and `column` are a shift and a mask. The
[language reference](docs/language.md) covers the rest, and [examples/](examples/README.md) has
small applications to start from: a game window, a web app, a JSON API and a whole game.

## Install

**Requirements:**

- Windows 10 or 11, or Linux (tested on Ubuntu 24.04), on x86-64.
- clang 19 or later from [LLVM](https://llvm.org) (tested with 23.1). Linux distributions may ship
  an older clang (Ubuntu 24.04 has 18), so use the packages from [apt.llvm.org](https://apt.llvm.org).
- The C runtime headers: the Windows SDK (from Visual Studio or its Build Tools), or `libc6-dev` on
  Linux.
- Optional, Windows only: DXC, the HLSL compiler, for programs that use `shader()`. The Windows SDK
  includes one.

**From a release:** extract the archive for your system from the
[releases page](https://github.com/CodeAdopter/Snail/releases) into a folder of its own, and run:

```
snailc-<version>-x86_64-windows\bin\snailc setup    # Linux: snailc-<version>-x86_64-linux/bin/snailc setup
```

`setup` adds `bin` to your user `PATH` (on Linux it prints the line to add) and checks that clang
is recent enough. It also installs the VS Code extension and the Claude Code skills if those tools
are present. `--no-path`, `--no-editor` and `--no-skills` skip those steps.

The archive holds the libraries in `lib/snail`: `base`, `math`, `game`, `engine`, `sdl3`, `cuda`,
`web`, `app` and `net`. A program mounts the ones it uses by name in its `snail.toml`, as in
`libs = ["math"]`. `sdl3` bundles [SDL 3](lib/sdl3/README.md) for Windows and Linux, so windows,
input, audio and the GPU need nothing else installed.

**From source:** Snail is written in Snail, so building it needs a `snailc` to start from, such as
a release. In a clone of this repository, run:

```
snailc run tools/install
```

This builds `snailc` with the one on your `PATH`, builds it again with the result, checks that both
builds generate identical C, and installs the second one in the layout of a release:
`%LOCALAPPDATA%\Programs\Snail` on Windows, `~/.local` on Linux. Options go after `--`:
`--seed <snailc>`, `--prefix <folder>`, `--no-path` and `--no-editor`.

## Projects

A project keeps its settings in a `snail.toml` next to its sources:

```toml
main = "src/main.snail"
output = "build/app.exe"
libs = ["math"]
```

Inside the project folder, `snailc run`, `snailc build -c release` and `snailc check` need no other
arguments. On Linux the output has no `.exe`, and settings that differ between platforms go in
`[windows]` and `[linux]` sections. [docs/tooling.md](docs/tooling.md) lists every command and
option.

## With an AI agent

`snailc guide` prints a guide to Snail written for AI agents: one program with most of the syntax,
then the traps where a guess fails. `snailc guide game` covers games, `snailc guide hot`
changing a running game, and `snailc guide sculpt` 3D models from code. `snailc setup` installs the same guides as Claude Code skills, and
`snailc init` puts an `AGENTS.md` in each new project that points other agents to them. The guides
are embedded in `snailc`, so they always match the compiler you have.

## Documentation

| Document | Contents |
|---|---|
| [docs/language.md](docs/language.md) | The language reference |
| [docs/builtins.md](docs/builtins.md) | Every built-in function: arguments, results, folding and GPU use |
| [docs/queries.md](docs/queries.md) | `base/seq`: LINQ-style queries over arrays, lists and generators, compiled to plain loops |
| [examples/](examples/README.md) | Applications to start from: a game window, a web app, a JSON API and a game |
| [docs/tooling.md](docs/tooling.md) | `snailc` commands, project files, libraries and build options |
| [docs/hot.md](docs/hot.md) | `snailc run --hot`: changing a program's code while it runs |
| [docs/c-interop.md](docs/c-interop.md) | Calling C libraries and generating bindings |
| [docs/shaders.md](docs/shaders.md) | Embedded files, HLSL shaders and shared layouts |
| [docs/gpu.md](docs/gpu.md) | Kernels in Snail for NVIDIA GPUs, and the GPU's math |
| [docs/game.md](docs/game.md) | `lib/game`: a window, input, shapes, text, images and sound |
| [docs/math.md](docs/math.md) | `lib/math`: vectors, matrices, colors, random numbers, noise, springs, collision, rays |
| [docs/sculpt.md](docs/sculpt.md) | `lib/sculpt`: 3D models from code as triangle meshes made in milliseconds, with anchors, cuts, checks, review pictures, levels of detail for games and a live workshop window |
| [docs/web.md](docs/web.md) | `lib/web`, `lib/app` and `lib/net`: web apps, JSON APIs, services and TCP servers |
| [docs/engine.md](docs/engine.md) | `lib/engine`: a GPU renderer, a UI canvas, a mixer and music (Windows for now) |
| [docs/compiler.md](docs/compiler.md) | Compiler internals: stages, data structures and the generated C |
| [docs/dependencies.md](docs/dependencies.md) | External requirements and the remaining non-Snail files |
| [docs/known-issues.md](docs/known-issues.md) | Known issues in this release |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Repository layout, verification and code style |

## Repository layout

| Path | Contents |
|---|---|
| `compiler/` | The compiler, written in Snail |
| `runtime/` | The C prelude embedded into every generated program |
| `lib/` | The libraries that come with Snail, which a program mounts by name |
| `tools/` | Snail programs that build, test and profile Snail itself |
| `tests/` | Regression tests |
| `examples/` | Example applications to start from |
| `skills/` | Guides for AI agents, which `snailc guide` prints and `snailc setup` installs as skills |
| `editor/vscode/` | The VS Code extension: syntax highlighting, a Run button and a language server client |
| `docs/` | Documentation |

## Developing Snail

```
snailc build -c release          # build compiler/build/snailc(.exe) from source, at the repository root
snailc run tools/test            # run the regression tests against it
```

`snailc` builds itself. A fresh clone is built with the latest release, so the compiler's own
source uses a new language feature only once a release supports it. [CONTRIBUTING.md](CONTRIBUTING.md)
describes the checks each kind of change needs.

## Roadmap

- macOS support, and ARM64 targets
- `shader()` on Linux (DXC and SDL GPU's SPIR-V path)
- Universal builds spanning architectures (Windows ARM64X)
- Compile-time evaluation of `init` blocks, so tables ship prebuilt in the executable
- Stable interfaces for the libraries that come with Snail

## License

Copyright (c) 2026 Angelo Wolff. Open source under the [Mozilla Public License 2.0](LICENSE).

- Usable in any project, including closed-source and commercial programs.
- Changes to Snail's own files (the compiler, runtime, libraries and tools) must stay available
  under the MPL 2.0 when shipped.
- In addition to the MPL 2.0, the copyright holder grants this permission: the runtime code that
  `snailc` copies from `runtime/` into a program it compiles may be distributed as part of that
  program under any terms. Libraries from `lib/` that a program uses remain under the MPL 2.0.

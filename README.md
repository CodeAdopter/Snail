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
    <a href="https://github.com/CodeAdopter/Snail-Db">Snail Db</a>
  </sub>
</div>

---

Snail is a compiled, general-purpose systems programming language. Its syntax is small and
indentation-based, and its compiler, `snailc`, translates a whole program into C and builds it with
clang. Programs are ordinary native executables with no garbage collector, virtual machine or
runtime system beyond a small C prelude, and the generated C is close to what one would write by
hand.

```
*.snail  ──snailc──►  C  ──clang──►  native executable
```

Snail is designed so that code reads like the algorithm it implements while keeping control over
memory layout and the generated code:

- **Compile-time specialization.** A function can take compile-time parameters; the compiler
  emits one copy per value used, with branches on those values already resolved.
- **Zero-cost abstractions.** Methods, operator functions, distinct types, packed bit fields and
  `defer`/`with` blocks compile to the same C a careful programmer would write by hand.
- **Low-level control.** Pointers, unions, explicit alignment, SIMD vector types, atomics, threads,
  large pages, profile-guided and multi-CPU ("universal") builds.
- **GPU kernels.** Functions marked `@kernel` run on NVIDIA GPUs, compiled to PTX with the rest of
  the program and launched through `lib/cuda`, with no CUDA toolkit.
- **Direct C interop.** C libraries are called through their own headers, and `snailc bind`
  generates the declarations.
- **Fast iteration.** Debug builds are incremental and parallel, with bounds checks that report
  Snail source lines.

> **Status: alpha (0.1).** The language and tools are usable and well tested, but syntax and
> libraries may still change between releases. The compiler runs on and targets **Windows and
> Linux on x86-64**.

## Example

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

- `[along: Axis]` is a compile-time parameter: `shift` is emitted twice, and each copy contains
  only its own branch.
- `@bits(Cell)` makes `CellSet` a set whose bits are `Cell`s, so the loop variable is a `Cell`
  with its methods. Methods without arguments read like fields.
- None of this exists at run time: `CellSet` is a `u64`, the loop is a count-trailing-zeros loop,
  and `row` and `column` are a shift and a mask.

See [docs/language.md](docs/language.md) for the full language, and [examples/](examples/README.md)
for 47 runnable programs that teach it step by step, from FizzBuzz to a regex engine.

## Getting started

### Requirements

- Windows 10 or 11, or Linux (tested on Ubuntu 24.04), on x86-64
- [LLVM](https://llvm.org) 19 or later with clang (tested with 23.1). The generated C uses
  `#embed` and other recent clang features. On Windows, for example `winget install LLVM.LLVM`; on
  Linux, the packages from [apt.llvm.org](https://apt.llvm.org), since distributions may ship an
  older clang (Ubuntu 24.04 has 18).
- The C runtime headers: on Windows the Windows SDK (installed with Visual Studio or the Visual
  Studio Build Tools); on Linux the C library's development headers (`libc6-dev`).
- Optional, Windows only: DXC, the HLSL compiler, for programs that use `shader()`. The Windows
  SDK includes one.

### Install

Download the archive for Windows or Linux from the
[releases page](https://github.com/CodeAdopter/Snail/releases), extract it into a folder of its
own, and run its `snailc` once with `setup`:

```
snailc-<version>-x86_64-windows\bin\snailc setup      # on Linux: snailc-<version>-x86_64-linux/bin/snailc setup
```

`setup` adds the `bin` folder to your user `PATH` (on Linux it prints the line to add to your
shell's startup file), checks that clang is installed and recent enough, installs the VS Code
extension when VS Code is present, and installs Snail's guides for AI agents as Claude Code skills
when Claude Code is present. Open a new terminal afterward. `--no-path`, `--no-editor` and
`--no-skills` skip those steps. Without the `PATH` step, `snailc` runs from its full path just the same. Beside
`bin/snailc`, the archive holds the libraries that come with Snail in `lib/snail` (`base`, `math`, `game`,
`engine`, `sdl3` and `cuda`), which a program mounts by name: `libs = ["math"]` in its `snail.toml`. `sdl3` is
[SDL 3](lib/sdl3/README.md), with the SDL library itself for Windows and Linux: windows, input,
audio, 2D rendering and the GPU API, with nothing else to install.

### Building from source

Snail is written in Snail, so building it needs a `snailc` to start from, such as a release. From
a clone of this repository:

```
snailc run tools/install
```

This builds `snailc` from its source with the `snailc` on your `PATH`, builds it again with the
result, checks that both builds generate identical C, and installs the second build in the layout
of a release: the libraries of `lib/` in `lib/snail` and the VS Code extension in
`share/snail/vscode` beside its `bin` folder. On Windows it goes to
`%LOCALAPPDATA%\Programs\Snail\bin`; on Linux to `~/.local/bin`. It then runs the installed
`snailc setup`, which adds that folder to your `PATH` (or prints the line to add) and installs the
VS Code extension (syntax highlighting, a Run button and the `snailc lsp` language server) when VS
Code is present. Other editors can use `snailc lsp` through their own LSP client.

Options go after `--`, as in `snailc run tools/install -- --prefix <folder>`: `--seed <snailc>`
builds with another compiler, `--prefix <folder>` installs elsewhere, and `--no-path` and
`--no-editor` skip the `PATH` and VS Code steps.

### Hello, world

```snail
# hello.snail
fn main()
    print("hello, world")
```

```
snailc run hello.snail             # debug build, then run
snailc build -c release hello.snail
```

### Projects

`snailc init` starts one:

```
snailc init hello                  # hello/snail.toml and hello/main.snail
cd hello
snailc run
```

`snailc init --game mygame` starts a game instead: a window with a square the arrow keys move,
ready to grow into a game with [lib/game](docs/game.md). `snailc init --example survivors` copies
a whole example game to play and change.

A project keeps its settings in a `snail.toml` next to its sources:

```toml
main = "src/main.snail"
output = "build/app.exe"
version = "1.0.0"
```

Inside the project folder, `snailc run`, `snailc build -c release` and `snailc check` need no
other arguments. On Linux the output has no `.exe` (here `build/app`), and settings that differ
between platforms go in `[windows]` and `[linux]` sections. See [docs/tooling.md](docs/tooling.md)
for commands, options, libraries and build configurations.

### With an AI agent

`snailc guide` prints a guide to writing Snail made for AI agents: one program with most of the
syntax, then the traps where a guess fails. `snailc guide game` covers games and `snailc guide hot`
changing a running game. `snailc setup` installs the same guides as Claude Code skills, and
`snailc init` puts an `AGENTS.md` in each new project that points other agents to them. They are
embedded in `snailc`, so they always match the compiler you have.

## Documentation

| Document | Contents |
|---|---|
| [docs/language.md](docs/language.md) | The language reference |
| [docs/builtins.md](docs/builtins.md) | Every built-in function: arguments, results, folding and GPU use |
| [docs/queries.md](docs/queries.md) | `base/seq`: LINQ-style queries over arrays, lists and generators, compiled to plain loops |
| [examples/](examples/README.md) | Example programs for learning Snail, from easy to hard |
| [docs/tooling.md](docs/tooling.md) | `snailc` commands, project files, libraries, build options |
| [docs/hot.md](docs/hot.md) | `snailc run --hot`: changing a program's code while it runs, how it works and what comes next |
| [docs/c-interop.md](docs/c-interop.md) | Calling C libraries and generating bindings |
| [docs/shaders.md](docs/shaders.md) | Embedded files, HLSL shaders and shared layouts |
| [docs/gpu.md](docs/gpu.md) | Kernels in Snail for NVIDIA GPUs, and the GPU's math |
| [docs/game.md](docs/game.md) | `lib/game`: a window, input, shapes, text, images and sound, from a moving square to a small game |
| [docs/math.md](docs/math.md) | `lib/math`: vectors, matrices, colors, random numbers, noise, springs, collision, rays |
| [docs/web.md](docs/web.md) | `lib/web`, `lib/app` and `lib/net`: web apps, JSON APIs, background services and TCP servers, with their settings, logging and hosting |
| [docs/engine.md](docs/engine.md) | `lib/engine`: a GPU renderer, a UI canvas, a mixer and music, for 3D games (Windows for now) |
| [docs/compiler.md](docs/compiler.md) | Compiler internals: stages, data structures and the generated C |
| [docs/dependencies.md](docs/dependencies.md) | External requirements and the remaining non-Snail files |
| [docs/known-issues.md](docs/known-issues.md) | Known issues in this release |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Repository layout, verification and code style |

## Repository layout

| Path | Contents |
|---|---|
| `compiler/` | The compiler, written in Snail |
| `runtime/` | The C prelude embedded into every generated program |
| `lib/` | Libraries: `base` (shared by the compiler and tools), and the optional `cuda` library for NVIDIA GPUs |
| `tools/` | Snail programs that build, test and profile Snail itself |
| `tests/` | Regression tests |
| `examples/` | Example programs, from easy to hard |
| `skills/` | Guides for AI agents, which `snailc guide` prints and `snailc setup` installs as skills |
| `editor/vscode/` | The VS Code extension: syntax highlighting, a Run button and a language server client |
| `docs/` | Documentation |

## Developing Snail

```
snailc build -c release          # build compiler/build/snailc(.exe) from source (at the repository root)
snailc run tools/test            # run the regression tests against it
```

`snailc` is written in Snail and builds itself. A fresh clone is built with the latest release, so
the compiler's own source uses a new language feature only once a release supports it.

See [CONTRIBUTING.md](CONTRIBUTING.md) for the verification each kind of change needs.

## Roadmap

- macOS support, and ARM64 targets
- `shader()` on Linux (DXC and SDL GPU's SPIR-V path)
- Universal builds spanning architectures (Windows ARM64X)
- Compile-time evaluation of `init` blocks, so tables ship prebuilt in the executable
- A language server for editors (go to definition, errors as you type)
- A standard library with stable interfaces

## License

Copyright (c) 2026 Angelo Wolff. Open source under the [Mozilla Public License 2.0](LICENSE).

- Usable in any project, including closed-source and commercial programs.
- Changes to Snail's own files (the compiler, runtime, libraries and tools) must stay available
  under the MPL 2.0 when shipped.
- In addition to the MPL 2.0, the copyright holder grants this permission: the runtime code that
  `snailc` copies from `runtime/` into a program it compiles may be distributed as part of that
  program under any terms. Libraries from `lib/` that a program uses remain under the MPL 2.0.

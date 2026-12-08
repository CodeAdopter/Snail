# Dependencies and non-Snail components

Snail is written in Snail: the compiler, its support library, the test runner, the installer and
the profiler. This document lists what Snail still relies on outside itself, and why each
remaining non-Snail file exists.

## External requirements

| Requirement | Needed for | Why it cannot be avoided |
|---|---|---|
| Windows 10 or 11, or Linux, on x86-64 | everything | The compiler's system interface (`lib/base/c/sys.h`) has a Win32 and a POSIX side, and generated programs target x86-64. macOS and ARM64 are on the roadmap. |
| clang 19 or later (LLVM) | building any program, including `snailc` | Snail compiles to C; clang turns that C into machine code. The generated C uses `#embed`, `__builtin_ctzg` and clang vector extensions. `lld` (shipped with LLVM) links debug builds, and `llvm-objdump`/`llvm-symbolizer` serve `snailc size` and `tools/profile`. |
| Windows SDK (Windows) or the C library's headers (Linux) | building any program | Provides the C runtime headers (`stdio.h`, `stdlib.h`, ...) and libraries that generated programs include and link against. On Windows they come with Visual Studio or the Visual Studio Build Tools; on Linux with glibc's development package (`libc6-dev`). |
| DXC | only programs that call `shader()` (Windows only) | Compiles HLSL. The Windows SDK includes a copy; `dxc =`, `--dxc` or `SNAIL_DXC` select another. `lib/engine` ships its own (below). |
| NVIDIA driver | only running programs that use `lib/cuda` | `lib/cuda` loads the CUDA driver library (`nvcuda.dll`, `libcuda.so.1`) at run time to run GPU code. Building needs no CUDA toolkit; without a driver the program finds no GPU. |

No other runtime, package manager or scripting language is needed to build, test or install
Snail.

## Non-Snail files in the repository

### `runtime/snail.h`

The C prelude embedded into every generated program, and the base the generated C is written
against: type aliases, statement-expression macros, clang builtins, and the C library and Win32
calls that Snail's built-in functions lower to. Its platform and CPU-feature decisions (`_WIN32`,
`__BMI2__`) must be made when clang compiles the generated file, because a universal build compiles
the same C once per CPU variant. If the prelude were written in Snail, every built-in would depend
on a prelude compiled with the built-ins it implements.

### `runtime/snail_gpu.h`

The prelude for GPU code, used in place of `snail.h` when the emitter writes C for `@kernel`
functions and clang compiles it for the NVPTX target. The GPU has no C library, so this file
defines what `snail.h` gets from it, chiefly the math functions (see `docs/gpu.md`).

### `runtime/snail_half.h`

The `f16` and `bf16` types and their conversions, added after `snail.h` or `snail_gpu.h` when a
program uses either type. The conversions use integer arithmetic so that the CPU and the GPU
round identically.

### `runtime/snail_sort.h`

`sort()` for lists, slices and arrays, added after `snail.h` only when a program sorts. Like the
list operations, it is a macro generic over the item type, so clang sees each comparison where it
is used.

### `runtime/snail_temp.h`

The per-thread scratch memory that interpolated strings used as values are formatted into, added
after `snail.h` only when a program makes one. A block that makes such text records the scratch
position when it starts and restores it at every exit, and a `return` whose value makes it does
so around the value; the first 4 KB are a thread-local array,
and text beyond it goes into blocks from `malloc` that restoring frees.

### `runtime/snail_leaks.c`

The leak check of `snailc test`. A test build compiles the runtime with `SN_LEAKS`, so `snail.h`
tells this file of every block it hands out and takes back, with the calls that asked for it.
When a test ends, the file reads the program's globals and every block they lead to for pointers,
and reports the blocks the test allocated that nothing points to. It is a C file of its own,
compiled once into the shared object cache and added to the link, because its state must exist
once while the runtime header is in every object of a split build. It reads the Windows PE header
or the ELF program headers for the globals, and the stack with `RtlCaptureStackBackTrace` or
`backtrace`.

### `runtime/snail_lists.h`

The operations of the built-in list type `[..]T`. They are generic over the element type, and the
emitter maps list built-ins directly onto these macros. GNU statement expressions with
`__typeof__` give one definition for every element type and evaluate each argument exactly once,
so the compiler emits no per-type list code.

### `runtime/snail_simd.h`

SIMD helpers such as `dot4` and `compress_store`. Each selects its instruction sequence (VNNI,
AVX-512, AVX2, SSSE3 or a portable fallback) from clang's target-feature macros at C compile time,
the only point at which the target is known in a universal build, and uses `immintrin.h`
intrinsics that Snail does not expose directly.

### `lib/base/c/sys.h`, `sys_windows.h` and `sys_posix.h`

The system interface of the support library: files, folders, processes, threads, environment
variables and the console. `sys.h` holds the shared part and includes `sys_windows.h` (Win32, with
UTF-8 to UTF-16 conversion) or `sys_posix.h` (Linux); both define the same functions with the same
behavior, and `snc_os()` tells the Snail code which one it runs on. Three parts cannot be
expressed in Snail today: `snc_save`/`snc_restore`, a minimal setjmp/longjmp in inline assembly
(one per calling convention) that the compiler's error recovery uses without SEH unwinding; the
SHA-256 block function, which needs a per-function `__attribute__((target("sha")))`; and the
sampling profiler (Windows only), which walks a raw x86-64 `CONTEXT` with `RtlVirtualUnwind`. The
remaining platform code is kept beside them so that Snail code needs no platform types. The Win32
side declares the functions it uses rather than including `windows.h`, which keeps compilation
fast.

### `lib/cuda/c/snail_cuda.h`

Loads the CUDA driver library when a program first asks for a GPU and resolves the driver
functions `lib/cuda` calls into a table of pointers. Nothing is linked, so a program using
`lib/cuda` builds without the CUDA toolkit.

### `lib/sdl3`

SDL 3.4.18, a C library, with its headers (`include/SDL3/`), the official Windows DLL and import
library, and a Linux shared library built from SDL's release source (`lib/sdl3/README.md` gives
where each came from and how it was built). SDL provides windows, input, audio, the 2D renderer
and the GPU API on every platform; writing those in Snail would mean writing each platform's
window system, audio and graphics drivers' interfaces again. It ships with Snail so that a program
using it builds and runs with nothing else installed. `sdl3.snail`, the bindings, is generated by
`snailc bind`.

`tests/bind/demo.h` is a small C header the bind suite generates bindings for.

### `lib/engine`

The engine library is Snail but for these files (see `docs/engine.md`):

- `shaders/*.hlsl` and `*.hlsli`: the shaders the renderer and the UI draw with. SDL's GPU API runs
  compiled shaders only, written for the GPU in its own language; `shader()` compiles them with DXC
  as the program builds. The layouts both sides share are written from Snail by `@hlsl`.
- `vendor/dxc`: DXC 1.9 (`dxc.exe`, `dxcompiler.dll`, `dxil.dll`) with its licenses, named by the
  library's `library.toml`, so the engine's shaders build the same whichever Windows SDK is
  installed.
- `vendor/music`: stb_vorbis and dr_mp3, the Ogg Vorbis and MP3 decoders the music streams and
  loaded clips go through,
  with `music_codecs.c`, which compiles both into one object, and the prebuilt
  `lib/music_codecs.lib`. Writing the decoders again in Snail would mean following both formats'
  specifications to the bit; `vendor/music/README.md` gives the two commands that rebuild the
  library.
- `desktop/c/desktop_crash.h`: the crash report, which catches a crash, an abort or a hang, writes
  a minidump and every thread's stack, and so has to run where the program's own state may be
  broken: on Win32's unhandled exception filter and a watcher thread, allocating nothing.
- `assets/fonts`: Latin subsets of Zen Kaku Gothic New, under the SIL Open Font License
  (`OFL-zenkakugothicnew.txt`), embedded for the overlay's text. `ui/font.txt` is the pixel font's
  glyphs drawn as text.

### `lib/sculpt/fonts`

The Latin subset of Zen Kaku Gothic New Bold, under the SIL Open Font License
(`OFL-zenkakugothicnew.txt`), embedded as the font `Sculpt.text` makes letters of when no other is
named. It is a copy of the one in `lib/engine/assets/fonts`, so each library stands alone.

### Test data

`tests/library/shapes/include/cshapes.h` is a C header that the C-interop tests bind to.
`tests/cuda/kernels.c` holds plain C kernels that the `lib/cuda` tests compile to PTX with clang.
The `.hlsl` and `.hlsli` files under `tests/` are shaders for the `shader()` and `@hlsl` tests and
the `lib/engine` tests. `tests/engine/fonts` holds Zen Kaku Gothic New and Bangers, under the SIL
Open Font License, for the text and layout tests, and `tests/engine/assets` two seconds of a known
sweep as Ogg Vorbis and MP3 for the decoding test.

### Configuration files

`snail.toml` and `library.toml` files configure Snail builds. `editor/vscode/*.json` is the VS Code
extension format. `.github/ISSUE_TEMPLATE/*.yml` are GitHub's issue forms. `LICENSE` holds the
text of the Mozilla Public License 2.0.

## Removed

| File | Replaced by |
|---|---|
| `install.ps1` | `tools/install` |
| `bootstrap.cmd`, `bootstrap.sh`, `compiler/bootstrap/snailc.c` | a release `snailc`, which `tools/install` builds the compiler with |
| `tests/run.py` | `tools/test` |
| `compiler/tools/profile.py` | `tools/profile` |
| `compiler/tools/compare_check.py`, `compare_emit.py` | nothing: they compared the compiler with its retired C# implementation |
| `compiler/tools/check_cats.py` | nothing: it checked `cat3`..`cat12` argument counts, which the compiler already enforces |

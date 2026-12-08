# Tests

Run every test from the repository root with the Snail test runner (`tools/test`):

```
snailc run tools/test                              # tests compiler/build/snailc.exe
snailc run tools/test -- --snailc path\to\snailc.exe
snailc run tools/test -- --baseline old.exe        # also require byte-identical generated C
snailc run tools/test -- --suite cases             # one suite only
snailc run tools/test -- --serial                  # the suites one after another
```

The suites run side by side, cut into parts that each run in a runner process of its own, and
their output comes in order. The `hot` suite, whose tests measure how quickly a running program
takes a change, and the engine tests that measure time as it passes (`engine-timed`) run after
them with the machine to themselves. The run ends with how long it took, each suite's time and the
20 slowest tests: about 35 s on a 24-core machine once the test programs' builds are cached (50 s
after the compiler changes), against 180 s with `--serial`.

`--baseline` emits C for every test program with both compilers and fails on any difference; add
other programs to the comparison with `--program file.snail`. Use it for changes that must not
alter the generated code.

## Layout

| Path | What it checks |
|---|---|
| `cases/NAME.snail` + `NAME.out` | The program builds, runs and prints exactly `NAME.out`. |
| `cases/NAME.snail` starting `# error N: TEXT` | `snailc check` fails with an error at line `N` containing `TEXT`. |
| `hello.snail` | A tour of the language. |
| `examples/` | The programs that teach the language, from `easy` to `features`: each prints exactly its `NAME.out` or `expected.out` (see `examples/README.md`). |
| `quiet/` | A program the tests start sees `SDL_AUDIO_DRIVER=dummy`, which tools/test sets so no test plays sound. |
| `main_args/` | `fn main(args: []str)` gets the arguments after the program's name, quoted and non-ASCII ones as UTF-8. |
| `zero_bytes/` | `write` and `print` give standard output every byte of their text, a zero byte in a `str` or in a literal included. |
| `library/` | Libraries: `library.toml`, C headers, embedded files and versions. |
| `embed/` | `embed()` and `embed_dir()`. |
| `tune/` | Tune builds and their errors. |
| `debug/` | Debug-build bounds and alignment checks report the Snail line. |
| `crashes/` | Crash reports: a null pointer and a division by zero placed at their Snail lines, callers included, under `snailc run` and by `snailc crash`. |
| `crash_place/` | `base/sys`'s `crash_place` named in the report under its headline, and `set_crash_folder` making a folder that keeps only the newest reports. |
| `panic_hook/` | `@on_panic` runs once after a panic, a failed assert and a crash, in debug and release builds, and a panic inside it ends the program at once. |
| `checks/` | `--check`: a use after free, a read past an `alloc` block, a signed overflow, an implicit integer conversion that changes the value and (on Linux) a data race, each stopped at its Snail line in debug and release builds; signed overflows that wrap around and conversions that keep the low bits in builds without the checks; and `as` and `u8` arithmetic, which the checks let through. |
| `testing/` | `snailc test`: the report of tests that pass, fail an assert, panic and crash, the title filter and a release build. The runner also runs `snailc test` on `lib/base`, `lib/web` and `lib/sculpt`, the tests in each library's `tests/` folder. |
| `leaking/` | The leak check of `snailc test`: tests that lose a list, a block held by a lost block, five blocks at one line and a block allocated twelve calls down fail at the lines that allocated them; memory kept by a global, a slice or an `alloc_large` block, or allocated before the tests, is no leak. Also the check left out, alone, and in a release build. |
| `windows_header/` | A program that includes `windows.h` before the runtime (Windows only). |
| `shaders/`, `shader_lib/`, `shader_space/`, `shared/` | `shader()` with DXC, includes from libraries, register-space errors. |
| `hlsl_headers/` | HLSL headers written from `@hlsl`, shared by several Snail files. |
| `api/` | `snailc api`: a library's public declarations listed with the first paragraphs of their comments, methods included, private ones left out, and narrowed by a name. |
| `names/`, `uses/`, `size/`, `notes/` | The `names`, `uses` and `size` reports, the recursion notes, and the warnings for functions nothing calls. |
| `editor/` | `snailc analyze` with unsaved text, `snailc lsp` sessions (diagnostics, hints, hover, the outline, inlay hints, completion on lines still being typed, and analyses again when `snail.toml` changes), the errors of several function bodies reported together, and, when `node` is on `PATH`, the VS Code extension's re-indentation of pasted code (`editor/vscode/test/reindent.test.js`). |
| `cuda/` | `lib/cuda` with C kernels (`kernels.c`) that the runner compiles to PTX with clang. |
| `gpu/`, `gpu_math/`, `gpu_mma/` | `@kernel` functions written in Snail, the GPU's math against the CPU's C library, and `warp_mma` on the tensor cores, with `shared_copy_async` and `warp_load_matrix` bringing its operands through shared memory. |
| `gpu_builtins/` | The integer, hint and ordered-atomic built-ins in GPU code, against the CPU's results. |
| `gpu_fail/` | A failed `assert`, `panic` or bounds check in GPU code prints its message once. |
| `engine/` | `lib/engine` (Windows only): each `NAME.snail` built with `--lib engine`, run in a folder of its own without a window, must print `NAME.out`, numbers within float rounding. One with `fuzz` blocks also passes `snailc test`, which replays the crashes saved in `engine/fuzz/`. |
| `workshop/` | `game/workshop` without a screen (Windows only): a sculpted model drawn as a game draws it, a floating part found by its check, messages the window passes on, a played click that picks a part with its source line, a note, the styles, and a level of detail picked by message and by the view. |
| `stream/` | `base/stream`: files read, written, appended, sought and mapped, a child program's output read as a stream, and a child talked with through pipes; mounts `lib/base` by name. |

`tools/test` also runs every application in `examples/` (see `examples/README.md`), against its
saved output where it has one, and `snailc init` in a temporary folder, whose new project must
run. It also asks every command for its usage with `--help` and `-h`.

Some suites run in temporary folders: universal builds with embedded files, and profile-guided
builds whose training run reads standard input.

Shader tests need DXC. The runner uses `SNAIL_DXC`, then `dxc.exe` on `PATH`, then the newest
Windows SDK's, and skips the shader tests when none is found. The `cuda/` and `gpu*/` tests need an
NVIDIA GPU and driver, and are skipped without them.

## Adding a test

Add a `cases/NAME.snail` with its expected output in `NAME.out`, or an error case with the
`# error` header. Keep each case focused on one feature. Expected output must not depend on
timing, addresses or the machine.

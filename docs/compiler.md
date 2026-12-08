# Compiler internals

This document describes how `snailc` turns Snail source into an executable: its stages, the data
structures they share, and the rules the generated C follows. It is for people changing the
compiler. The source is in `compiler/src`, organized by subsystem as listed in
[CONTRIBUTING.md](../CONTRIBUTING.md), and each file starts with a comment describing its part.

```
use graph ──► lex and parse ──► check ──► emit C ──► clang ──► executable
 driver/        syntax/          check/     emit/      driver/
```

## Stages

### Command line and configuration

`main.snail` reads the command, the target and the options, and loads the project's `snail.toml`
and any `library.toml` files (`driver/project.snail`, `driver/options.snail`). Without `-c`,
`serve`, a release-only option (`--pgo`, `--universal`, `--opt`, `--whole`, `--symbols`) or a tune
build selects a release build; `run` and `build` otherwise make a debug build.

### Loading

`driver/program.snail` loads the main file and, recursively, every file its `use` lines name.
A file is loaded after the files it uses, so the file list is in dependency order and `init`
blocks run dependencies first. Reaching a file that is still being loaded is a `use` cycle, which
is an error. `use_target` resolves a path against the using file's root or, when its first
segment names a mounted library, inside that library; a file reached through a path starting with
`../` becomes a root of its own. Opening a file costs much more than reading it, so
`driver/read_ahead.snail` opens and reads upcoming files on worker threads while the loader
parses.

### Lexing and parsing

The lexer (`syntax/lexer.snail`) turns indentation into `Indent` and `Dedent` tokens and ignores
line breaks inside brackets. Positions are 1-based lines and columns, with columns counted in
UTF-16 code units as editors report them. String escapes are left undecoded for the parser, so it
can tell an escaped `\{` from an interpolation.

The parser is recursive descent, split by grammar area through `extend Parser`
(`syntax/parse_*.snail`). Operator precedence follows Python: bitwise operators bind tighter than
comparisons. The result is a syntax tree per file (`SourceFile`), allocated zeroed in the arena.

### Checking

`check_program` (`check/checker.snail`) processes declarations in phases, so declarations may
refer to each other in any order:

1. Every type name.
2. Constant names. Constant values are resolved on demand, so a constant may use one declared
   later.
3. Type bodies: enums, then distinct types, then packed types, then structs, since array lengths
   and packed field widths depend on enum members and base types. Type attributes come after.
4. Function signatures (free functions, methods, externs), globals and `init` blocks.
5. Constant values, then the HLSL headers that `@hlsl` declarations write and the shader cache
   keys (computed on every core, see below), then global initializers, field defaults and every
   function body.
6. The method calls on values that may not change (`check/self_writes.snail`). A struct method
   takes its receiver by pointer, so each call on a `let`, a constant or a loop's copy of an item
   is noted while bodies are checked. Once every body is checked, a call whose method changes its
   struct's storage is an error. A method changes it when it assigns a field, changes a list
   field's length, takes a field by `ref` or address, or calls such a method on itself or a field.

The checker resolves every name and type and records the results in the syntax tree, which the
emitter reads. A `private` declaration is filed under `name@file` (`check/private_names.snail`).
Each name is looked up in the file its position is in, that file's private declaration first,
so a generic body or a default argument resolves where it is written. A private declaration's C
name carries a hash of its library and its path below its root, so it is the same on every
machine. It also folds constants and runs functions whose body is a single `return` when
their arguments are constant (`check/eval.snail`).

A function with compile-time parameters is checked once, with those parameters treated as typed
constants of unknown value. Errors that only one instantiation has can therefore surface first in
clang; `snailc check` runs clang over the generated C for this reason (see Diagnostics).

### Emission

`emit_program` (`emit/emitter.snail`) writes the whole program as C. Only code reachable from
`main` and the `init` blocks is emitted:

1. `require` (`emit/functions.snail`) creates the instance of `main` and of each `init` block
   and queues it.
2. Global initializers and struct and array constant initializers are built.
3. The queue is drained: emitting a body calls `require` for each function it calls, which queues
   new instances.
4. The program text is assembled (see Layout of the generated C).

Composite types are recorded with `need_type` as the code that uses them is written.
`emit_types` (`emit/c_types.snail`) then defines every declared named type, used or not, and every
recorded type, each after the types it contains. The GPU C defines only the types its code uses.

Debug builds take a different final step: `split_program` (`emit/split.snail`) writes the same
program as one shared header and many C files, so each compiles on its own core and unchanged
files are not recompiled. The functions go into the files in source order, cut after a function
whose name's hash picks it once a file holds 192 KB of C, so an edit that changes a function's size
moves no cut, and each file is named after the hash of its first function. A function of 32 KB of
C or more, such as a game's main with its loop, gets a file of its own, so an edit of it recompiles
it alone.

On Windows a plain debug build links without its PDB, which took half of a debug link's time, and
leaves the link that makes it beside the executable as `name.pdblink` (`driver/lazy_pdb.snail`). A
crash report runs that link into the build folder when it needs Snail lines. Builds with
`debug_info`, checks or `--hot` keep the PDB.

A debug build that compiled the program starts a compile server for its command line
(`driver/build_server.snail`): `snailc build --build-serve ...`, detached, which compiles and builds
the program again and waits in the build folder's `server-<key>`. A later build whose manifest does
not hold, with the same environment, writes a request there; the server takes a change to
function bodies the fast way of a hot session (`fast_take`, `driver/hot_fast.snail`), splits the
program again, function files included (`split_all_again`), builds it and answers with the exit
code and what the build said, which `write_stderr` collected (`stderr_capture`). Any other change
it answers "full", and the build compiles itself. After a build it starts the next server, which
compiles the program from its files and builds it, so what the fast way missed is put right and no
server holds more than one compile. A split release build has servers too, started and asked from
the release path of `compiler/src/main.snail`. A server ends after 10 minutes without a request,
when its folder is deleted, when the program's main file has been gone for 1.5 seconds (the build
folder is in the build cache, so a deleted program leaves it), and for a build that must replace
its snailc. One started after its build folder was deleted ends at once, without making it again.

### Building

A release build splits its C too and builds it as a debug build does (`build_split_as` in
`driver/debug_build.snail`), with the release flags: each file compiles to ThinLTO bitcode, and
lld optimizes and generates the code at the link on every core, keeping its results in a cache
that every build of the user shares, `<local data>/snailc/lto-cache` (`lto_cache`), kept under 4 GB
and two weeks; a build that finds a file's entry, as a build after its folder was deleted or of
another copy of the program does, skips optimizing it again. The split defines `@inline` functions in the shared header
(`in_split_header`, `emit/functions.snail`), so every file inlines them, and cuts smaller files
for a release, 96 KB, as each is a module of its own at the link. A program whose function files
hold less than `WholeBelow` (1 MB) of C is compiled again as one file (`split_function_bytes`,
`emit/split.snail`), except for `run`, as one file runs a few percent faster and still builds in a
few seconds. A build with `--whole`, `--pgo`,
`--universal`, `--tune`, `--check`, `--keep-c`, `--symbols` or `--debug-info`
(`driver/builder.snail`) compiles the C as one file with clang (`-O2` by default) and links it.
`--pgo` builds an instrumented executable, runs it with the training arguments and rebuilds with
the profile. `--universal` compiles the program once per CPU level, each copy with
its `main` renamed `sn_main_<name>`, and adds a dispatcher that picks a copy at startup; the copies
share embedded files.

A debug build (`driver/debug_build.snail`) compiles the shared header into a precompiled header,
compiles the C files at `-O0` in parallel, and links with lld. Bounds checks report the Snail
line through `#line` directives. The precompiled header is in two parts. The C headers and the
runtime, the first part of the shared header, make most of its cost and seldom change, so they are
precompiled once and kept in `<local data>/snailc/pch`, shared by every build with the same text
and flags (`driver/shared_pch.snail`). The program's types and declarations are a precompiled
header chained on that one. The compiles and the link run clang's compiler and lld directly, with
the commands clang's driver gives for them once (`clang -###`), kept in `<local data>/snailc/jobs`
(`driver/direct_jobs.snail`): on Windows the driver takes about 75 ms of each run to find Visual
Studio and the Windows SDK.

A hot build (`--hot`, Windows) is a debug build whose functions can be replaced while it runs. It
has a folder of its own, and these differences:
- It compiles with `-fpatchable-function-entry=16,14`, so every function starts with a 2-byte nop
  that 14 bytes of nops precede.
- It uses the C runtime in a DLL (`-fms-runtime-lib=dll`), so a patch and the program share one
  heap.
- It links with a map of every name (`<exe>.map`) and adds `runtime/snail_hot.c` as `sn_hot.c`, a
  C file compiled without the shared header.
- Its header holds every part of the runtime, the list, sort, SIMD and interpolated text helpers
  included, so a change that uses one for the first time adds only declarations.
- `main` is written to go on after a change (`emit/hot_main.snail`). Its top-level locals live in
  storage outside its frame, named after each local and its type, and a `let`'s also after the C
  of its declaration. Each declaration runs only while its storage is unset, and code before a
  loop runs only from the beginning. Each loop at `main`'s top level returns at its head when a
  patch has replaced `main` (`sn_hot_main_gen`), and the C main then calls `main` again. A `let`
  holding a lambda that captures variables stays on the stack and is made again, since the
  lambda's environment is on the stack where it is written.

At each `hot_point()`, the runtime loads the object files a session lists, as described in
`runtime/snail_hot.c`. Each object is placed near the program's image, and its names are resolved
from the map and the loaded DLLs. Every older copy of each function it redefines then gets a jump
to the new one, with the program's other threads suspended. A global it defines that the program
or an earlier patch has already is bound to that one, so the first definition keeps its value.
Interpolated text lives in the runtime's one thread-local arena, as a loaded object cannot add
thread-local storage.

A session's patch (`driver/hot_patch.snail`) compiles the whole program and compares it with what
the program runs. Each function's C is compared with the session's index of hashes. The header
and `sn_data.c` are read as lists of top-level C declarations, each named by what it declares
(`driver/hot_decls.snail`). A declaration the program lacks goes into the patch, one that is gone
is ignored, and one that changed needs a restart, except a global's starting value, which the
global keeps.

## Caching

Objects are also kept in a cache that every build of the user shares, `<local data>/snailc/objects`
(`object_cache`, `driver/debug_build.snail`), as hard links named after their keys, which hold what
an object is made from (the header's key, not when it was made). A build that has no current object
for a file takes the cache's, with the stamp of what the file read beside it for a file that reads
others. It is pruned at most hourly to two weeks and 2 GB.

Build steps are skipped when their inputs are unchanged (`driver/build_stamps.snail`). A step's key
is the SHA-256 of its inputs, such as the C text, the flags and the clang executable's identity.
Its stamp file holds the key followed by the size and write time of every file the step read, so
the step reruns when any of them changes. The keys of a split build's function files share one
stamp, `parts.key`, and a long stamp's files are checked on several threads.

On Windows the first read of a file that another process wrote waits while the virus scanner looks
at it, 5 to 10 ms for a stamp, whose hashes it examines closely. So a debug build reads the stamps
it will need ahead on a thread (`warm_files`), while it checks its manifest and compiles, and
`snailc run` reads the new manifest ahead while the program runs.

A whole build is skipped before anything is compiled when its manifest still holds
(`driver/manifest.snail`): every folder the compile listed has the same names, every path it asked
about holds the same kind of thing (a file, a folder or nothing), every file it read has the same
size and write time, the environment is unchanged, and every step's stamp holds.
`lib/base/sys.snail` records these inputs as the compiler reads them. A split build writes its
manifest as its link starts and reads it back while lld runs, so the next build finds it scanned;
a link that fails writes no stamp, and the manifest does not hold.

PTX for GPU code and DXIL for shaders are cached in the local data folder, keyed in the same way
(see GPU code and Shaders).

## Core data structures

| Structure | Defined in | Notes |
|---|---|---|
| `Pos` | `lib/base/error.snail` | File index, line and column. File id 0 means no file. |
| Syntax tree nodes | `syntax/ast_*.snail` | Node families share a common prefix of fields, so a family pointer can be cast to the node type its `kind` names. The checker fills in each expression's type and resolution. |
| `Ty` and its kinds | `check/types.snail` | Every type struct begins with the fields of `Ty`. Composite types (arrays, slices, lists, pointers, functions, tuples, vectors) are interned (`check/type_interning.snail`), so type equality is pointer equality. Untyped integer and float constants have their own types until they take a concrete one. |
| Symbols | `check/symbols.snail` | `FnSym`, `LocalSym`, `GlobalSym` and `ConstSym`, each with the C name the emitter uses. |
| `Value` | `check/symbols.snail` | A compile-time value: 64 raw bits for integers and bools, an `f64` for floats. A null `ty` means the value is not known at compile time. |
| `Checker` (`ck`) | `check/checker.snail` | The checker's global state: the files, the maps from names to types, functions, globals and constants, and their declaration order. |
| `Emitter` (`em`) | `emit/emitter.snail` | The emitter's global state, including the instance table and the queue of instances to emit. |
| `Instance` | `emit/emitter.snail` | One C function: a Snail function with one set of compile-time argument values, keyed by the function's C name and those values. |

Memory comes from a bump arena that is never freed (`lib/base/mem.snail`): a compile is one
short-lived run, so allocation is a pointer increment. Text built in the arena carries a trailing
zero byte, so any result can be passed to C. `[..]T` lists grow where a size is not known in
advance. Maps and sets are the typed `Map[K, V]` and `Set[T]` of `base/maps`, which iterate in
insertion order; the determinism rules below depend on that.

## Generics

A function with type parameters is a template (`check/generics.snail`): it is declared but never
checked or emitted. Its declaration keeps the tokens from `fn` to the end of its body
(`FnDecl.tokens`). Each list of type arguments a call needs makes an instance: those tokens are
parsed again into a syntax tree of the instance's own, since the checker writes types into the
tree, and the instance is declared and checked as an ordinary function while `ck.type_env` binds
the type parameters. `resolve_type` and `lookup_type` consult that environment first. An
instance's C name appends its type arguments to the template's (`snl_largest__f32`,
`snl_first__p_Node`), with a number added in the rare case two spellings meet. From there on the
emitter sees only ordinary functions.

A generic struct is a `StructTemplate` kept apart from the declared types. Each list of type
arguments makes a `StructTy` registered before its fields are resolved, so a field may point to
its own instance. Its `type_name` is its C name (`Pair__int__str`) and `named` its display name
(`Pair[int, str]`); `type_env` binds its parameters while its fields and methods are resolved, and
`env_owner` makes the template's bare name mean that instance inside its methods. The methods are
parsed again per instance and declared `lazy`: `refer_fn` queues one for checking when something
first names it.

A call infers the type arguments before it binds (`bind_generic_call`): it checks the arguments
that are not lambdas, each expecting its parameter's type once that is known, matching the
written parameter type against the argument's type, then checks the lambdas with the parameter
types found, letting a lambda's body give a result type nothing else gave (`ty_infer`). The
binding that follows uses the already checked arguments.

## Sequences

A generator (`-> seq[T]`) or a function with a `seq[T]` parameter is inline (`FnDecl.is_inline`,
set by the parser, which keeps its tokens). Each call is an expansion (`check/sequences.snail`):
the function parsed again and declared and checked as a function of its own, never emitted as
one. Its locals take a C name suffix unique to the expansion (`_q7`), which `declare` appends, so
that they never hide the caller's names in the C the expansion is written into. The number is
counted per C function (`hidden_name`), so a function's C stays the same when another changes. The call becomes
`CInline` with the expansion as its `fn_sym`. A non-generic inline function is also checked once
by itself, which the language server indexes; an error it shares with its expansions is
reported once. The methods of `extend seq[T]` are templates in `ck.seq_methods` with `seq_item`
naming `T`: a member call on anything `seq_item_type` gives items for, when no other method
matches, binds `T` to the receiver's item type (`bind_seq_method`) and expands with `self` a
seq parameter bound to the receiver. The methods of `extend []T` (`ck.item_methods`,
`items_self`) work the same way on arrays, slices and lists, with `self` a `[]T` local taking the
receiver as a slice; one that is not inline is instantiated per item type, the item type part of
its instance key and C name (`snl_items_binary_search__int`).

The emitter (`emit/sequences.snail`) writes an expansion as a `SeqFrame`: its parameters become C
locals initialized from the arguments, except a seq parameter and a function parameter given a
lambda that the body only calls (`LocalSym.used_as_value`, `captured`), which stay bound to their
arguments. A `for` loop over a seq writes the code making the items in place with a `Consumer`,
the loop's body: a generator's body, whose `yield` runs the consumer with the item in the frame
of the loop; a seq parameter's argument, in the frame of the call; or a plain loop over an
array, slice, list or `str`. A `break` or `continue` in the consumer leaves by `goto`
(`LoopTarget`), running the deferred statements of the blocks it leaves, whose `DeferScope`
records the frame to write them in. A `return` in an expansion's body stores any result and goes
to the frame's end label. A call that gives a value is a GNU statement expression around its
body. A bound lambda's call writes the lambda's body in place, in the frame the lambda was
written in.

## Compile-time parameters

A function such as `fn step[along: Axis](mask: u64)` gets one instance per set of compile-time
argument values used. The instance's C name appends each value to the function's name
(`step__Horizontal`; an integer is written with `m` for a minus sign), and the values are
substituted as constants, so the checker's folding and the emitter remove branches that cannot
run. Compile-time parameters may be integers, bools or enums.

A compile-time argument known only at run time must be a bool or an enum. The call becomes a `?:`
chain comparing the argument with each possible value, and an argument that contains a call is
held in a temporary first, so it is evaluated once (`dispatch` in `emit/calls.snail`).

## Layout of the generated C

A release build's C file contains, in order:

1. The C headers named by `extern include`, each once, in first-seen order. They come before the
   runtime so its short type names (`i64`, `u8`, `str`) do not affect how the headers parse.
2. The runtime prelude: `runtime/snail.h`, plus `snail_lists.h`, `snail_simd.h`, `snail_sort.h`
   and `snail_temp.h` when the program uses lists, the SIMD built-ins, `sort` or interpolated
   strings as values.
3. Type definitions, preceded by `runtime/snail_half.h` when the program uses `f16` or `bf16`, then
   a `_Static_assert` for each value that Snail declares for a C constant.
4. Globals, string, array and struct constants, and embedded files and shaders.
5. Prototypes of every instance, then lambdas, then the function bodies.
6. Startup code: `sn_init`, which runs the global initializers that are not constant and then the
   `init` blocks, and the C `main`, which calls `sn_start`, `sn_init` and the program's `main`, then
   flushes buffered output.

Other properties of the generated C:

- **Names.** Functions, methods, globals and constants are named `snl_` and their Snail name
  (`snl_search`, `snl_Board_moves`), since any other name may be declared by some C header on some
  platform; the runtime's own names start with `sn_`. Locals, parameters and fields keep their
  Snail names unless they collide with a C keyword or a macro from the standard headers, in which
  case `_` is appended (`emit/c_names.snail`).
- **Evaluation order.** C leaves the order of call arguments, compound literal fields and operator
  operands unspecified, so values that precede a call with side effects are held in temporaries,
  in source order (`emit/evaluation_order.snail`).
- **Arrays as values.** C cannot return or assign an array, so an array-valued result is wrapped
  in a single-field struct (`emit/array_values.snail`).
- **Function values.** A function value is a C function and an environment pointer; a lambda
  becomes a static C function that receives its captured variables through an environment struct
  on the stack (`emit/lambdas.snail`). A function returning a function value takes a hidden first
  parameter, `void *sn_ret_env`: a lambda in its return statement writes copies of its captures
  there, and each call passes a zeroed block on its own stack, sized and aligned by
  `check/returned_fns.snail` from the lambdas' layouts and those of the calls it returns, which
  pass `sn_ret_env` on. A `_Static_assert` checks each environment struct against that size.
- **`defer` and `with`.** Deferred code is written out at every exit from its block
  (`emit/statements.snail`).

### Determinism

The generated C must be identical for identical input. Temporaries (`_z1`, `_z2`, ...) are
numbered per function in the order the C text is produced, and types are recorded in that order
too. Code that builds C from several pieces that produce temporaries must therefore produce them
in a fixed order: pass them as separate arguments to `cat3`..`cat12`, which Snail evaluates left
to right, not as items of an array literal passed to `cat`. Never iterate a container in an order
that depends on addresses or hashing.

## GPU code

GPU C comes from a second pass of the emitter over the same checked program, with `em.device` set
and the emitter state of the CPU program saved and restored around it (`emit/device.snail`). The
pass starts from the `@kernel` functions, uses `runtime/snail_gpu.h` as its prelude, and reports
anything that needs the operating system or the CPU's C library as an error at its Snail line.
Which functions run on the GPU is known only at this point, so these rules are enforced here
rather than in the checker. clang compiles the GPU C to PTX, which `gpu_code()` embeds. See
[gpu.md](gpu.md).

## Shaders

Before function bodies are checked, the `shader()` calls whose arguments are literals are
collected from the syntax tree and their cache keys computed on every core
(`gpu/shader_keys.snail`). A key covers the shader's text, every HLSL file in its folder and every
file it includes, the entry point, the stage and the DXC binary. The shaders missing from the
cache are then compiled at once, one DXC process per core, and published into the cache. When the
checker reaches a call, it reads the shader's resource counts from DXC's listing
(`gpu/shader_compile.snail`). A shader that failed to compile, or whose call was not keyed ahead,
is compiled there, so its error names the call. See [shaders.md](shaders.md).

## Diagnostics

`fail` (`lib/base/error.snail`) reports an error at a Snail position and exits, so a compile stops
at the first error. Inside `try_call`, `fail` instead returns to the caller of `try_call`;
`snailc check`, the auxiliary commands and two steps of the checker use it to recover. Its state is
process-wide, so only one thread at a time may use it.

Function bodies are the exception to stopping at the first error. Each depends only on the
declarations checked before it, so `check_bodies` (`check/checker.snail`) checks each body under
`try_call`; a body that fails has its error recorded (`record_error`), the state its checking left
behind is reset (the scope stack, the loop being checked and the compile-time evaluation sets), and
the next body is checked. Once every body is checked, or 100 have failed, the program fails with
the first recorded error, and `report_error` prints all of them with their count. Errors in
lexing, parsing and declarations still stop the compile, since what follows depends on them.

`snailc check` (`driver/check_command.snail`) runs the front end and then has clang compile the
generated C as a debug build's files, with `#line` directives so clang's errors name Snail lines,
without linking (`check_split`). It uses the folder of the program's debug builds, so a file
compiled before passed already, the files that changed compile on every core, and the next debug
build links what the check compiled. When clang
rejects a build, the program is compiled again with `#line` directives and checked, so the errors
are also shown at their Snail lines.

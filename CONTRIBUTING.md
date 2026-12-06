# Contributing to Snail

Thank you for helping improve Snail. This document covers how the repository is organized, how
to build and test it, and the conventions every change follows.

## Repository layout

| Path | Contents |
|---|---|
| `compiler/src/` | `snailc`, written in Snail. See the subsystem table below. |
| `runtime/` | C prelude embedded into every generated program. |
| `lib/base/` | Support library shared by the compiler and the tools; `c/sys.h` is its system interface, with a Win32 and a POSIX side. |
| `lib/cuda/` | An optional library for NVIDIA GPUs through the CUDA driver API. |
| `lib/game/` | Windows, input, shapes, text, images and sound for 2D games, over `sdl3` and `math` (see `docs/game.md`). |
| `lib/engine/` | A GPU renderer, a UI canvas with text and layout, a mixer and streamed music for 3D games, over `sdl3` and `math`; Windows only for now (see `docs/engine.md`). |
| `lib/sdl3/` | SDL 3 bindings, headers and the SDL library for Windows and Linux (see `lib/sdl3/README.md`). |
| `lib/math/` | Vectors, matrices, colors, random numbers, noise, springs, collision, rays and the view frustum for games (see `docs/math.md`). |
| `lib/sculpt/` | 3D models from code as triangle meshes, over `math` and `base`: solids and outlines made into triangles, joined, cut, smoothed and placed by anchors, checked and drawn as review pictures (see `docs/sculpt.md`). |
| `tools/` | Snail programs for developing Snail: `test`, `install`, `profile`, `buildbench`. |
| `tests/` | Regression tests (see `tests/README.md`). |
| `examples/` | Example applications to start from (see `examples/README.md`). The programs that teach the language are in `tests/examples/`. |
| `skills/` | Guides for AI agents, one `SKILL.md` per topic: the language, games, hot mode. `snailc guide` prints them and `snailc setup` installs them as Claude Code skills (see `skills/README.md`). |
| `editor/vscode/` | The VS Code extension: syntax highlighting, a Run button and a client for `snailc lsp`. |
| `docs/` | Documentation; `docs/dependencies.md` lists every external requirement and non-Snail file. |

The compiler is organized by subsystem. Each file covers one topic and begins with a header
comment describing it. `docs/compiler.md` describes how the stages fit together.

| Folder | Responsibility |
|---|---|
| `syntax/` | Tokens, lexer, syntax tree, and the parser (split by grammar area through `extend Parser`). |
| `check/` | Types, symbols, name resolution, type checking and compile-time evaluation. |
| `emit/` | C generation: program layout, statements, expressions, calls, C types and C names. |
| `gpu/` | HLSL shaders: include resolution, cache keys, DXC invocation, shared HLSL headers. |
| `driver/` | Options, project files, program loading, clang invocation, debug and release builds, caching, the language server. |
| `tools/` | Auxiliary commands: `bind`, `size`, `uses`, `names`, `analyze`, token and syntax-tree dumps. |

All Snail declarations share one namespace. A file's `use` lines list the files it directly
depends on, ordered from lower to higher layers; a reference to a higher layer (for example
mutual recursion between the checker's files) resolves through the shared namespace without a
`use` line, since `use` cycles are not allowed.

The compiler mounts `lib/base` as a library (see the root `snail.toml`), so `use base/text` in the
compiler and in the tools reads `lib/base/text.snail`.

## Building and testing

At the repository root, with an installed `snailc` (see `README.md`):

```
snailc build -c release            # writes compiler/build/snailc.exe (compiler/build/snailc on Linux)
snailc run tools/test              # runs every regression test against it
```

`tools/test` accepts `--snailc <exe>` to test another compiler, `--baseline <exe>` to require
byte-identical generated C, and `--suite <name>` to run one suite; it runs its suites side by side
and prints the slowest tests at the end. See `tests/README.md`.

A change meant to make builds faster is measured with `tools/buildbench` on a large program. It
copies the program and times a cold and a clean debug build, a build with nothing changed, a build
after a one-line edit, `snailc check`, `snailc emit` with its phases, starting the program to its
first frame, `snailc run` after an edit, and a release build:

```
snailc run tools/buildbench -- <program folder> --snailc compiler/build/snailc.exe --save after.tsv
snailc run tools/buildbench -- <program folder> --against after.tsv
```

`--save` keeps each step's median, and `--against` prints the change from a saved run. Builds use
every core, so time only on an idle machine. `tools/profile` shows where snailc itself spends its
time.

## Verifying changes

Every change must keep the test suite passing. Refactors that are not meant to change behavior
have a stronger, exact check: the C the compiler generates for itself must not change.

`snailc emit` writes no Snail line numbers into release C, so comments, blank lines, indentation
and line breaks inside brackets do not affect it. Before and after a comment, formatting or
pure reorganization change, run from the repository root:

```
snailc emit -o before.c      # on the unchanged tree
snailc emit -o after.c       # after the change
```

The two files must be byte-identical, apart from the absolute paths in the `#embed` lines of
the runtime headers when the checkouts live in different folders. Identical output
proves the change cannot alter the compiler's behavior.

For changes that do alter the compiler, also check that the C generated for the test programs
is unchanged unless the change intends otherwise.

A change to the language, its error messages or the libraries that the guides in `skills/`
describe updates them in the same change. Agents trust a guide over their own compile errors, so
a stale one costs more than a missing one. `tools/test` builds every `snail` block in them and
compares the output of each block followed by a `text` block.

## Code style

The goal is code that an experienced systems programmer can read, debug and maintain without
context from its history. Favor clarity over brevity, but never add abstraction or runtime cost
for its own sake.

### Comments

Write comments in a concise, professional engineering style.

The programs in `examples/` and `tests/examples/` are the exception: they teach the language, so
their comments are written for beginners in plain, friendly language. `examples/README.md` and
`tests/examples/README.md` describe that style.

- A function's comment starts with a verb that says what it does: Returns, Reads, Parses,
  Builds, Draws, Frees, Prints. A function that answers yes or no starts "Returns true if".
- Name what goes in and what comes out, then the failure case: "Returns none if ...",
  "Panics if ...".
- Explain **why**: purpose, constraints, invariants, non-obvious behavior, and the consequence
  of getting it wrong. Do not restate what the code plainly does.
- Use precise technical terms and short, direct sentences in the present tense. One fact per
  sentence: a colon introduces a list or an example, never a chain of clauses.
- Keep the articles and verbs. Do not compress a sentence into a noun phrase.
- Put code names in backticks: `path`, `T`, `free(t.ptr)`. Editors show comments as markdown.
- No narrative, metaphors, rhetorical or playful phrasing, and no history ("ported from",
  "as the old compiler did"). State the rule itself.
- Do not comment self-explanatory code. Remove comments that only repeat a name.
- Use American English spelling (optimize, initialize, behavior).
- A file starts with a header comment stating its responsibility, followed by `use` lines.
- A declaration's comment sits directly above it. A trailing comment explains a single field or
  value.
- Wrap comment text at 100 columns.

Examples:

```snail
# Bad: a noun phrase with no verb; the reader must work out what happens.
# The T TOML text holds, or none when it is not TOML of that shape.

# Good: says what it does, what it returns and when it fails.
# Parses `text` as TOML into a `T`. Returns none if the text is not valid TOML or its keys
# do not match `T`'s fields.
fn from_toml[T](text: str) -> T?
```

```snail
# Bad: narrates and restates.
# The value is worked out before the deferred statements run, which may change what it read.

# Good: states the rule and its reason.
# The return value is evaluated before deferred statements run, since they may modify state
# the value reads.
```

```snail
# Bad: history instead of the invariant.
# They enumerate as .NET's Dictionary does, because the C the C# compiler writes follows that order.

# Good: the invariant and why it matters.
# Iteration order is deterministic and the generated C depends on it: entries are kept in
# insertion order, and a removed entry's slot is reused by the next insertion.
```

```snail
# Bad: comment that repeats the code.
# Returns true if the type is a pointer.
fn is_pointer(t: *Ty) -> bool

# Good: no comment; the name says it.
fn is_pointer(t: *Ty) -> bool
```

### Formatting

- Indent with four spaces. Separate top-level declarations with one blank line, and logical
  steps inside long functions with a blank line.
- A one-line conditional or loop (`if cond: stmt`) is fine for a short guard clause such as an
  early `return`, `continue`, `break` or `fail`, and for a short, uniform `if`/`elif`/`else`
  chain that maps conditions to simple values, when every line fits in 100 columns. Otherwise
  use the block form:

  ```snail
  if offset > bits
      fail(pd.pos, "packed fields do not fit")
  ```
- Keep lines under 120 columns. Break long expressions inside parentheses or brackets, where a
  line may continue, aligning continuation lines one indent deeper.
- Avoid dense expressions: give a complex sub-expression a named `let` when it clarifies intent
  and costs nothing.

### Naming

- `snake_case` for functions, variables, fields and methods; `PascalCase` for types, enum
  members and constants.
- Use descriptive names that say what a value holds: `value`, `path`, `count`, not `v`, `p`,
  `c`. Short names are acceptable only for conventional, narrowly scoped values: `i` and `j` for
  an index, `x` and `y` for coordinates, and in the compiler `t` for a type and `e` for an
  expression.
- Name a function for what it returns or does, not how.

### Determinism

The generated C must be identical for identical input, on every machine:

- Never iterate a container in an order that depends on addresses or hashing. The compiler's
  `Map[K, V]` and `Set[T]` (`base/maps`) iterate in insertion order, even after a removal.
- Temporaries are numbered in the order C text is produced. Build pieces of C that produce
  temporaries in a fixed order: pass them as separate arguments to `cat3`..`cat12`, which
  Snail evaluates left to right, not as items of an array literal passed to `cat`.

## Commits

- One logical change per commit, with the tests passing at every commit.
- Subject line in the imperative mood, under 72 characters. The body explains what changed
  and why, and how it was verified.
- The compiler's own source must build with the latest release, since that is how a fresh clone
  is built (see `README.md`, "Building from source"). Use a new language feature in the compiler
  only after a release that supports it.

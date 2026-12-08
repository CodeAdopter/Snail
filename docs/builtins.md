# Built-in functions

Built-ins are part of the language: they need no `use` line, and the compiler checks and writes
each one itself. Their names are reserved in every program, so a function of your own cannot be
called `print` or `min`. A method of a type may share a built-in's name. Inside the type's
methods a bare call of the name is the method when its arguments fit the method, and otherwise
the built-in, so `min(a, b)` beside a method `min(o)` is the built-in; `self.min(o)` is the method.

The tables give each built-in's arguments and result. Two properties come up throughout:

- **Folds**: a call whose arguments are known at compile time is evaluated by the compiler, so it
  can be used in a `const`, an array length or a `static_assert`.
- **GPU code**: whether a `@kernel` and the functions it calls may use the built-in. Anything not
  listed under [Built-ins in GPU code](#built-ins-in-gpu-code) is a compile error there.

The language reference ([language.md](language.md)) shows how the built-ins fit into the language;
[gpu.md](gpu.md) covers GPU code, and [shaders.md](shaders.md) `embed` and `shader`.

- [Printing and text](#printing-and-text)
- [Math](#math)
- [Integers and bits](#integers-and-bits)
- [Floats](#floats)
- [Memory and layout](#memory-and-layout)
- [Lists, slices and arrays](#lists-slices-and-arrays)
- [Vectors](#vectors)
- [Threads and atomics](#threads-and-atomics)
- [Control and hints](#control-and-hints)
- [Time and system](#time-and-system)
- [Build information](#build-information)
- [Files, shaders and GPU code](#files-shaders-and-gpu-code)
- [Built-ins in GPU code](#built-ins-in-gpu-code)

## Printing and text

| Built-in | Result | Notes |
|---|---|---|
| `print(text)`, `print(a, b, ...)` | | Writes `text`, or the values with a space between them, and a line break to standard output. A struct prints as its name and fields, `Vec(x: 1.0, y: 2.0)`, a value of a sum type as its member and what it carries, `Num(2.5)`, and a tuple as its items. |
| `write(text)`, `write(a, b, ...)` | | The same without a line break. Both write the bytes of their text and no other, a zero byte included, on every system: a line break is the one byte `\n` on Windows too, so a program's output is the same everywhere and `write` can carry bytes that are not text. |
| `format(&buffer, text)` | `str` | Writes what `print` would into a `[N]u8` (through a pointer) or a `[]u8`, and returns the part written. Text that does not fit is cut off; the buffer always ends with a zero byte, so `result.ptr as cstr` passes it to C. |
| `flush()` | | Flushes standard output. `print` and `write` already flush after every call. |
| `parse_int(s)` | `i64` | Skips leading spaces and tabs, reads an optional sign and the digits that follow, and stops at the first other byte. No digits gives 0; overflow is not detected. |
| `parse_hex(s)` | `u64` | Reads hexadecimal digits after an optional `0x` or `0X`, stopping at the first other byte. |
| `parse_float(s)` | `f64` | C's `strtod` on the number `s` starts with, after leading white space, however long it is. No number gives 0. |
| `str(c)` | `str` | A `cstr` as a `str`, measured with `strlen`; a null `cstr` gives `""`. |
| `str(bytes)` | `str` | A `[]u8`, `[N]u8` or `[..]u8` read as text, without copying, such as a digest's bytes. An array a call gives must be kept in a `let` first, as the text would outlive it. |
| `text += piece` | | On a `[..]u8` (or a pointer to one): appends a `str`, an interpolated string formatted in place, or a byte. See [Strings and printing](language.md#strings-and-printing). |
| `text.split(sep)`, `text.split()` | `str` pieces | Only as a `for` loop's sequence: the pieces between occurrences of `sep` (a `str` or a byte), or between runs of whitespace, each a view into `text`, found as the loop runs without allocating. See [Loops](language.md#loops). |
| `read_line()` | `str?` | The next line of standard input, without its line break (a `\r` before the `\n` is dropped too), or none at the end of input: `let line = read_line() or break`. The text lives in a buffer that the next `read_line` reuses, so copy it to keep it. |
| `arg_count()` | `int` | The number of command-line arguments, the program's own path included. `fn main(args: []str)` gives the arguments without it. |
| `arg(i)` | `str` | Argument `i` as UTF-8; `arg(0)` is the program. An index out of range gives `""`. |

`print` and `write` take values or an interpolated string, and `format` one value or an
interpolated string:
`print("frame {frame} took {ms:8.1} ms, key {key:016X}")`. Each `{value}` may have a spec,
`[flags][width][.precision][kind]`:

| Part | Meaning |
|---|---|
| flags | `-` left-aligns, `0` pads with zeros, `+` always shows the sign, a space puts one before positive numbers |
| width | the minimum width in characters |
| precision | digits after the point for floats. Without one, a float shows the shortest text that reads back as its value, as Python writes it: `0.1`, `3.5`, `100.0`, `1e-05`; a `0`, `+` or space flag, or the `e` or `g` kind, gives 3 digits instead |
| kind | `x` and `X` hexadecimal, `c` the character with that code, `e` and `g` exponent forms for floats |

Integers print in decimal, bools as `true` or `false`, enums by member name, and values of a type
with a `@display` method through that method; a spec with a kind prints the underlying number
instead. Interpolated values are evaluated once each, left to right. `{{` and `}}` write literal
braces.

## Math

| Built-in | Result | Notes |
|---|---|---|
| `min(a, b)`, `max(a, b)` | the operands' common type | Integers, floats and vectors, lane by lane. Folds. |
| `abs(x)` | `x`'s type (integers are promoted) | On floats it clears the sign bit, so `abs(-0.0)` is `+0.0`. Folds. |
| `clamp(x, lo, hi)` | the common type | `min(max(x, lo), hi)`. Folds. |
| `sqrt sin cos tan asin acos atan sinh cosh tanh exp exp2 log log2 log10 floor ceil round trunc erf rsqrt`, one argument | float | See below. |
| `atan2 pow copysign hypot fmod`, two arguments; `fma`, three | float | See below. |
| `fast_exp fast_exp2 fast_log fast_log2 fast_sin fast_cos fast_tanh fast_rsqrt` | float | The accurate function on the CPU; approximate hardware instructions in GPU code ([gpu.md](gpu.md#fast-math)). |

The float functions compute in the type of their arguments: an `f64` argument gives `f64`, then
an `f32` gives `f32`, so `f32` code stays in single precision (`sinf`). An `f16` or `bf16`
argument is computed in `f32` and rounded back. Integer and untyped arguments take the float type
the context expects, or `f64`. A float vector argument applies the function to each lane. With
constant arguments the functions fold: `const Tau = 2.0 * acos(-1.0)`.

`rsqrt(x)` is `1 / sqrt(x)`, `erf` the error function, and `fmod(a, b)` the remainder with the
sign of `a`, like JavaScript's `%` on numbers.

## Integers and bits

These members and methods apply to unsigned integers, distinct types over them, and `@bits(T)`
sets, whose positions come out as `T`:

| Built-in | Result | Notes |
|---|---|---|
| `x.count` | `int` | The number of set bits. Folds. |
| `x.first`, `x.last` | `int`, or `T` for a `@bits(T)` set | The lowest and highest set bit. For 0, `first` is 64 and `last` is -1. Folds. |
| `x.any`, `x.none` | `bool` | Whether `x` is nonzero, or zero. Folds. |
| `x.many` | `bool` | Whether two or more bits are set. Folds. |
| `x.pop()` | `int`, or `T` | Clears the lowest set bit of the variable `x` and returns its position: `while mask: let sq = mask.pop()`. |
| `x.swap_bytes` | `x`'s type | Reverses the byte order of a `u16`, `u32` or `u64` (`bswap`). Folds. |
| `x.rotl(n)`, `x.rotr(n)` | `x`'s type | Rotates the bits left or right by `n`, taken modulo the width, so a negative `n` rotates the other way. `x` needs a typed unsigned integer. Folds. |

| Built-in | Result | Notes |
|---|---|---|
| `wrapping_add(a, b)`, `wrapping_sub(a, b)`, `wrapping_mul(a, b)` | the operands' type | The result wrapped to the type's width, on every path. Folds. |
| `checked_add(a, b)`, `checked_sub(a, b)`, `checked_mul(a, b)` | `(T, bool)` | The wrapped result and whether the exact result fit in `T`: `let (sum, fits) = checked_add(a, b)`. |
| `pext(x, mask)`, `pdep(x, mask)` | `u64` | Bit extract and deposit: BMI2 instructions when the target has them, a correct loop otherwise. |
| `has_pext()` | `bool` | Whether `pext` and `pdep` use the instructions in this build. |
| `mul_high(a, b)` | `u64` | The upper 64 bits of the 128-bit product of two `u64` values, as in `mul_high(hash, buckets)` to map a hash onto a table of any size. |

`x + y` on `int` values that overflows wraps around too, but a build with the `undefined` check,
such as a test, stops there as at a likely bug. The `wrapping_` built-ins say that the wrap is
meant, so no check stops at them, and the `checked_` ones tell whether the result fit. Operands of one type, or one typed operand and an untyped constant, give
that type: `wrapping_add` on two `u8` values wraps at 8 bits, where `+` would promote them to
`int`. Operands of two different types combine as the operator would combine them, and two untyped
constants need an expected integer type: `let h: u32 = wrapping_mul(2654435761, 7)`.

## Floats

| Built-in | Result | Notes |
|---|---|---|
| `x.bits` | `u32` for `f32`, `u64` for `f64`, `u16` for `f16` and `bf16` | The IEEE bits. Folds. |
| `f32.from_bits(n)`, `f64.from_bits(n)`, `f16.from_bits(n)`, `bf16.from_bits(n)` | that float type | Reads bits back. NaN payloads survive the round trip. Folds, except to a NaN. |

## Memory and layout

| Built-in | Result | Notes |
|---|---|---|
| `alloc[T](count)` | `*T` | `count` items of zeroed memory, aligned to 64 bytes, with field defaults applied. Panics when out of memory. `T` cannot be an array type; put the array in a struct. |
| `free(p)` | | Releases memory from `alloc`. |
| `new T` | `*T` | An operator rather than a call: one zeroed, cache-line-aligned `T`, with field defaults applied. |
| `alloc_large[T](count)`, `free_large(p)` | `*T` | Memory on 2 MB pages when the operating system allows it, ordinary pages otherwise. |
| `large_pages()` | `bool` | Whether the last `alloc_large` got large pages. On Windows they need the "Lock pages in memory" privilege; on Linux, transparent huge pages. |
| `copy(dst, src, count)` | | Copies `count` items between two pointers to the same type. The ranges may overlap. |
| `zero(p)`, `zero(p, count)` | | Zeroes one item, or `count` items. |
| `prefetch(p)` | | Asks the CPU to start loading the cache line at `p`. |
| `sizeof(T)` | `i64` | The size of `T` in bytes. Folds. |
| `alignof(T)` | `i64` | The alignment of `T` in bytes, `@align` included. Folds. |
| `offsetof(T, field)` | `i64` | The offset of `field` in the struct or union `T`. Folds. |

`sizeof`, `alignof` and `offsetof` follow C's layout of the generated code, so they agree with
clang. For a type with C parts (an `extern` type, or a struct holding one), C's header is the
authority: `alignof` and `offsetof` are left to C, and a `sizeof` that a constant needs is taken
from the Snail declaration and checked against C's when the program builds.

## Lists, slices and arrays

| Built-in | Result | Notes |
|---|---|---|
| `list.push(v)` | | Appends `v`. |
| `list.pop()` | the item type | Removes and returns the last item; panics on an empty list. |
| `list.add()` | `*T` | Appends a zeroed item (with field defaults) and returns a pointer to it, valid until the list next grows. |
| `list.insert(i, v)` | | Puts `v` at index `i`, 0 to the length, shifting the items from there on up. The index is checked in every build. |
| `list.remove(i)` | the item type | Removes item `i`, shifting later items down, and returns it. The index is checked in every build. |
| `list.resize(n)`, `list.reserve(n)` | | Sets the length, zeroing new items; ensures capacity without changing the length. |
| `list.clear()`, `list.free()` | | Empties the list, keeping its buffer; releases the buffer. |
| `.len`, `.ptr` | `i64`, `*T` | On lists, slices, arrays and `str`; lists also have `.cap`. |
| `sort()`, `sort(by)` | | Sorts a list, slice or array in place, through a pointer or not. See below. |

`sort()` orders numbers and enums by `<` and `str` by bytes, which for UTF-8 text is code point
order. Any item type can be sorted with a comparison `by`, a function `fn(T, T) -> bool` that is
true when its first argument must come before its second:

```snail
players.sort(|a, b| a.score > b.score)     # highest score first
names.sort()
grid[0..8].sort()                           # part of an array
```

The sort is stable: items that compare equal keep their order. It insertion-sorts runs of 16
items in place and then merges them, allocating a buffer of `len` items when there are more than
16. A NaN among floats sorted by `<` ends up in no particular place. An item type that is an array
cannot be sorted, since C cannot assign arrays; put each array in a struct.

## Vectors

Vector types such as `f32x8` and `u16x16` are described in [language.md](language.md#simd-vectors).

| Built-in | Result | Notes |
|---|---|---|
| `T.splat(x)` | `T` | Every lane set to `x`. |
| `T.load(p)` | `T` | Loads lanes from `p`, which need not be aligned. |
| `v.store(p)` | | Stores the lanes to `p`. |
| `v.compress_store(p, mask)` | `int` | Writes the lanes whose bit is set in `mask` contiguously and returns how many; it may write up to a whole vector past them. |
| `v.bits` | `u64` | A bit per lane, set when the lane is nonzero, as comparisons leave them. |
| `v.any`, `v.all` | `bool` | Whether any lane, or every lane, is nonzero. |
| `v.sum`, `v.min`, `v.max` | the lane type | Reduces the lanes; float lanes add in lane order. |
| `dot4(acc, a, b)` | `acc`'s type | Adds to each `i32` lane of `acc` the four products of the unsigned bytes of `a` and the signed bytes of `b` in that lane, exactly on every target (VNNI's `vpdpbusd` where available). |

The math built-ins, `min`, `max`, `abs` and `clamp` apply to float vectors lane by lane.

## Threads and atomics

| Built-in | Result | Notes |
|---|---|---|
| `spawn(work, data)` | `u64` | Runs `fn work(data: *T)` on a new thread with a 16 MB stack, as the main thread has, and returns its handle. |
| `stack_left()` | `i64` | The bytes of stack the calling thread has left, from the call down to the end of its stack. The last few thousand are the stack's guard, so stop well before 0. Not in GPU code. |
| `join(handle)` | | Waits for the thread to finish. |
| `lock(&flag)`, `unlock(&flag)` | | A spin lock on an `int`: `lock` acquires and `unlock` releases, so writes made while holding it are visible to the next holder. |

The atomics take a pointer to an integer, bool or enum, and each has a fixed memory order:

| Built-in | Result | Order | Notes |
|---|---|---|---|
| `atomic_load(&x)` | the value | relaxed | Also on `f16` and `bf16`. |
| `atomic_load_acquire(&x)` | the value | acquire | Also on `f16` and `bf16`. |
| `atomic_store(&x, v)` | | relaxed | Also on `f16` and `bf16`. |
| `atomic_store_release(&x, v)` | | release | Also on `f16` and `bf16`. |
| `atomic_add`, `atomic_or`, `atomic_and`, `atomic_xor`, `atomic_min`, `atomic_max` | the previous value | relaxed | `atomic_add` also adds `f32` and `f64`; the bit operations and `min`/`max` need integers. |
| `atomic_swap(&x, v)` | the previous value | sequentially consistent | Also on `f16` and `bf16`. |
| `atomic_cas(&x, expected, desired)` | `bool` | sequentially consistent | Stores `desired` only if `x` holds `expected`, and reports whether it did. Also on pointers, `f16` and `bf16`. |
| `atomic_fence()` | | sequentially consistent | Orders all of this thread's memory accesses around it. |

Relaxed operations are atomic but order nothing else. To publish data, write it and then store a
flag with `atomic_store_release`; a thread that reads the flag with `atomic_load_acquire` and sees
the stored value also sees the data. A plain or relaxed store of the flag gives no such guarantee:
the compiler may move the data writes after it. A struct field marked `@volatile` is re-read on
every access but is not atomic.

## Control and hints

| Built-in | Result | Notes |
|---|---|---|
| `assert(cond)` | | Checked in every build. A failure prints `panic: file:line:col: assertion failed` and exits with code 1. When `cond` is one comparison, the failure shows the two values it compared: `assertion failed: 4 == 5`, text in quotes. When it is one search, `x in c` or `x not in c`, it shows `x` and what was searched: `assertion failed: "four" in "one two three"`, with a range as its bounds (`12 in 0..10`), an array, slice or list as `[3 items]` and a type with a `contains` method as its name. |
| `static_assert(cond)`, `static_assert(cond, "message")` | | Checked at compile time. See below. |
| `panic(message)` | | Flushes standard output, prints `panic: file:line:col: message` to standard error, naming where the call is, and exits with code 1. A place in these messages is relative to the main file's folder, or starts with the library's name (`base/text.snail:40:9`). |
| `caller()` | `str` | Where it is written, as `"file:line:col"`. As a parameter's default, where each call that leaves the argument out is written. See below. |
| `exit(code)` | | Flushes standard output and exits with `code`. |
| `unreachable()` | | Marks a point the program never reaches. See below. |
| `likely(cond)`, `unlikely(cond)` | `bool` | `cond`'s truth value, with a hint to the optimizer that it is usually true, or usually false. Folds. |

A block that ends in `panic`, `exit` or `unreachable` needs no `return` after it.

`caller()` as a default lets a function report the line it was called from, so a library's panic
names the user's code rather than the library's:

```snail
fn get(m: *Inventory, name: str, at: str = caller()) -> int
    let slot = m.find(name)
    if slot < 0: panic("no item '{name}' at {at}")
    return m.counts[slot]
```

Each call that leaves `at` out passes its own place, as text built into the program, so it costs
nothing at run time. A caller may pass its own `caller` on: `get(m, name, at)`.

`static_assert` can be written at top level, next to the declarations it checks, or as a
statement in a function body. Its condition must be known at compile time, and a false one is a
compile error that shows the message:

```snail
struct Record
    id: u64
    flags: u32

static_assert(sizeof(Record) == 16, "Record is written to disk as 16 bytes")
```

In a function with compile-time parameters, a condition on those parameters is checked for each
copy of the function the program uses, so `static_assert(n > 0)` in `fn scaled[n: int]()` rejects
`scaled[-1]()`.

`unreachable()` states that a point is never reached, so the optimizer may drop the paths that
lead to it. A debug build panics with `file:line:col: reached unreachable()` if it is reached
anyway. In a release build, reaching it is undefined behavior.

## Time and system

| Built-in | Result | Notes |
|---|---|---|
| `now_ms()` | `f64` | Milliseconds from a monotonic clock, for measuring intervals. |
| `now_ns()` | `i64` | Nanoseconds from the same clock. |
| `cycles()` | `u64` | The CPU's timestamp counter (`rdtsc` on x86-64): cheap enough to time a few instructions, but its rate is the counter's, not necessarily the CPU's current clock. In GPU code, the multiprocessor's own cycle counter. |
| `sleep_ms(n)` | | Sleeps for at least `n` milliseconds. |
| `cpu_count()` | `int` | The number of logical processors. |
| `pin(mask)`, `pin(cpus)` | | Restricts the process to some CPUs and raises its priority, so a benchmark is not moved between cores: a mask with a bit per CPU for the first 64, or a list, slice or array of CPU numbers. |
| `hot_point()` | | Where a hot build (`snailc run --hot`) puts in the changes made to its code while it runs; nothing in any other build. A frame loop calls it once a frame, as lib/game's `Window.frame` and lib/engine's `App.frame` do. |
| `hot_changes()` | `int` | How many changes the running hot build has taken: it goes up by one with each patch put in, each reset and each checkpoint brought back, and is 0 at the start and in any other build. A program that does costly work only when its code may have changed, as `game/workshop` rebuilds its model, compares it with the count it last saw. |
| `hot_message()` | `str` | The oldest message `snailc hot send` sent the running hot build that no call took yet, such as `shot frame.png`; `""` when there is none and in any other build. Its text lasts until the next call. lib/game's `Window.frame` and lib/engine's `App.frame` take `shot <file.png>`, which `snailc hot shot` sends. After `snailc hot save` or `restore`, the next one is the runtime's own, `checkpoint saved <name>`, `checkpoint restored <name>` or `checkpoint replay <name>`, which nothing answers. |
| `hot_reply(text)` | | Answers the message `hot_message()` gave last; `snailc hot` prints `text`, or reports it as an error when it starts with `error `. Nothing in any other build. |

## Build information

| Built-in | Result | Notes |
|---|---|---|
| `build_date()` | `str` | The date the program was compiled, as `"2026-11-09"`. |
| `version()` | `str` | The `version` in `snail.toml`, or `""`. |
| `cpu_variant()` | `str` | In a `--universal` build, the name of the copy that is running, such as `"v3"`; otherwise `""`. |

[Tune builds](language.md#tune-builds) add `tune_count`, `tune_name`, `tune_default`,
`tune_integer`, `tune_get` and `tune_set`.

## Files, shaders and GPU code

| Built-in | Result | Notes |
|---|---|---|
| `embed("path")` | `[]u8` | The file's bytes, built into the executable ([shaders.md](shaders.md)). |
| `embed_dir("folder")` | `[]EmbeddedFile` | Every file under the folder, each its `path` under it (with `/`) and its `data`; names starting with `.` are left out ([shaders.md](shaders.md)). |
| `shader("path", vertex: "entry")` | `ShaderCode` | An HLSL shader compiled with DXC during the build ([shaders.md](shaders.md)). |
| `gpu_code()` | `[]u8` | The program's `@kernel` functions compiled to PTX ([gpu.md](gpu.md)). |
| `gpu_args(kernel, ...)` | `GpuArgs` | One launch's arguments, checked against the kernel's parameters. |
| `gpu_arch()` | `int` | In GPU code, the architecture the running copy was built for, such as 80; 0 on the CPU. |

The built-ins only GPU code may use, such as `thread_index()`, `sync_threads()` and `warp_mma`,
are described in [gpu.md](gpu.md#built-ins-for-gpu-code).

## Built-ins in GPU code

GPU code may use the math functions (with the limits in [gpu.md](gpu.md#math)), `min`, `max`,
`abs`, `clamp`, `copy`, `zero`, every atomic including `atomic_fence`, `pext`, `pdep`,
`mul_high`, the bit members and `x.pop()`, `x.rotl` and `x.rotr`, the `wrapping_` and `checked_`
arithmetic, `.bits` and `from_bits`, `T.splat`, `T.load` and `v.store`, `likely`, `unlikely`,
`unreachable`, `static_assert`, `assert`, `panic` (with a string literal), `prefetch`, `cycles`,
`sizeof`, `alignof`, `offsetof` and `gpu_arch`, besides its own built-ins. Everything that needs
the operating system or memory allocation, such as printing, `sort`, threads and files, is a
compile error in GPU code.

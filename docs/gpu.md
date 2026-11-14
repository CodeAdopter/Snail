# GPU code

Functions marked `@kernel` run on NVIDIA GPUs. They are written in Snail, in the same files as the
rest of the program, and compiled to PTX (NVIDIA's virtual GPU instruction set) during the build.
`gpu_code()` embeds that PTX in the executable, and [lib/cuda](../lib/cuda/README.md) loads and
launches it.

```snail
use cuda/driver

@kernel
fn add(n: int, a: *f32, b: *f32, out: *f32)
    let i = block_index().x * block_size().x + thread_index().x
    if i < n
        out[i] = a[i] + b[i]

fn main()
    let (gpu, ok) = gpu_open(0)
    if not ok
        print("no GPU")
        return
    var code = load_module(gpu_code())
    let n = 1 << 20
    let a = device_alloc(n * 4)
    let b = device_alloc(n * 4)
    let out = device_alloc(n * 4)
    # ... upload(a, host_a, n * 4) and so on
    launch(&code, (n + 255) / 256, 256, 0, gpu_args(add, n, a, b, out))
    gpu_sync()
```

Building needs only clang (LLVM 19 or later, which includes the NVPTX target). Running needs an
NVIDIA driver. The CUDA toolkit is not used.

## Kernels

A kernel is a top-level function marked `@kernel`. It has no compile-time parameters and no
return value. It takes at most 32 parameters, each a number, bool, enum or pointer; pointers
point into GPU memory. Every thread of a launch runs the kernel once and uses the index built-ins
to find its position.

A kernel can call other Snail functions, which are then compiled for the GPU as well, within the
limits described in the next section. A function such as a loss or an activation can therefore
be shared by the CPU and the GPU and give the same results on both. Kernels themselves are
launched, not called.

`gpu_args(kernel, arguments...)` checks the arguments against the kernel's parameters as a call
would, and packs them into a `GpuArgs` for a launch. A pointer parameter takes a device address:
a value with a `ptr: u64` field holding the address (such as lib/cuda's `DeviceMemory`), the
`u64` address itself, or a pointer.

## What GPU code may use

GPU code is a kernel together with every function it calls, directly or indirectly. It may use
numbers, bools, enums, structs, arrays, tuples, slices, pointers, vectors, `match`, loops and
`defer`, and these built-ins: the math functions, `min`, `max`, `abs`, `clamp`, `copy`, `zero`,
the atomics, including the ordered ones and `atomic_fence`, `pext`, `pdep`, `mul_high`, `x.pop()`,
`x.rotl(n)` and `x.rotr(n)`, the `wrapping_` and `checked_` arithmetic, `.bits` and `from_bits`,
vector loads and stores, `likely`, `unlikely`, `unreachable`, `static_assert`, `assert`, `panic`
and `cycles()`, which counts the GPU's own clock on each multiprocessor. A failed `assert`, a
`panic` or a failed bounds check (in debug builds) prints the CPU's message on standard output,
with the block and thread that failed, then stops the kernel, and the launch reports an error at
the next synchronization:

```
panic: kernels.snail:14:9: assertion failed (block 2 0 0, thread 17 0 0)
panic: cuda: waiting for the GPU failed: CUDA_ERROR_LAUNCH_FAILED (unspecified launch failure)
```

When many threads fail at once, only the first prints. GPU code has no strings, so a `panic`
there takes a string literal.

GPU code cannot use anything that needs the operating system or the CPU's C library: printing,
allocation, lists, strings, threads, files, function values and lambdas, C functions, or globals
other than `@shared` ones. Each use is a compile error at its Snail line.

## Built-ins for GPU code

| Built-in | Result |
|---|---|
| `thread_index()`, `block_index()`, `block_size()`, `grid_size()` | The thread's position in its block, the block's position in the grid, and their sizes, as a `Dim3` (`x`, `y`, `z`: `i32`) |
| `lane_index()` | The thread's lane in its warp of 32, from 0 to 31 |
| `sync_threads()` | Waits until every thread of the block reaches it. Writes to `@shared` memory made before it are visible to the whole block after it. |
| `sync_warp()` | The same, for the threads of a warp |
| `thread_fence()` | Makes this thread's earlier writes to GPU memory visible to every thread before any of its later writes |
| `warp_shuffle(v, lane)` | The value of `v` in lane `lane` |
| `warp_shuffle_xor(v, mask)`, `warp_shuffle_down(v, delta)`, `warp_shuffle_up(v, delta)` | The value of `v` in lane `lane_index() ^ mask`, `lane_index() + delta` or `lane_index() - delta`. If that lane is outside the warp, the thread gets its own `v`. |
| `warp_any(c)`, `warp_all(c)`, `warp_ballot(c)` | Whether the condition holds in any lane or in every lane, or a `u32` with one bit per lane |
| `shared_memory[T]()` | A `*T` to the launch's dynamic shared memory (the `shared` bytes passed to the launch) |
| `gpu_arch()` | The architecture this copy of the GPU code is built for, such as 75 or 80, as an `i32`; 0 in CPU code (see [Building](#building)) |

The shuffles take 32- and 64-bit integers and floats. Shuffles and votes always involve the full
warp, so every lane must reach them.

## Shared memory

A global marked `@shared` is placed in the GPU's on-chip shared memory, and each block of a
launch has its own copy. Only GPU code may use it. Its contents are undefined when a block starts,
so it cannot have an initializer: a kernel writes it, then calls `sync_threads()` before other
threads read it.

```snail
@shared
var partial: [256]f32

@kernel
fn block_sum(n: int, x: *f32, total: *f32)
    let t = thread_index().x
    let i = block_index().x * 256 + t
    partial[t] = i < n ? x[i] : 0.0
    sync_threads()
    var stride = 128
    while stride > 0
        if t < stride
            partial[t] += partial[t + stride]
        sync_threads()
        stride /= 2
    if t == 0
        atomic_add(total, partial[0])
```

`atomic_add` accepts `f32` and `f64` as well as integers. `atomic_min` and `atomic_max` take
integers. All three work on the CPU too.

## Math

The GPU has no C library, so GPU code uses Snail's own math functions from `runtime/snail_gpu.h`.
They agree with the CPU's C library to within a few units in the last place (ulp). `sqrt`,
`floor`, `ceil`, `round`, `trunc`, `fma`, `copysign`, `abs`, `min` and `max` give bit-identical
results on both sides. Floating-point expressions are never contracted into fused multiply-adds
(`-ffp-contract=off` on both sides), so plain arithmetic also matches the CPU bit for bit.

Largest errors measured by `tests/gpu_math` over 200,000 inputs per function, special values
included. The reference is the CPU's C library computed in f64 and rounded to the function's
type.

| Functions | Largest error |
|---|---|
| `exp`, `exp2`, `log`, `log2`, `log10`, `acos`, `sinh`, `cosh`, `tanh`, `erf`, `rsqrt` | 1 ulp |
| `sin`, `cos`, `asin` | 2 ulp |
| `tan`, `atan`, `atan2` | 3 ulp |
| `pow`, `hypot`, `fmod` | 0 ulp (exact) |
| f64 `exp`, `exp2`, `log`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `cosh`, `pow`, `hypot` | 1 ulp |
| f64 `log2`, `sinh`, `tanh` | 2 ulp |
| f64 `log10`, `erf` | 3 ulp |
| f64 `fmod`, `rsqrt` | 0 ulp (exact) |

`sin`, `cos` and `tan` use exact (Payne-Hanek) argument reduction, so they stay accurate across
the whole f32 range, including arguments such as 1e30. `pow` and `hypot` compute in f64, which
makes them slower than the other functions on GPUs with few f64 units, such as GeForce cards.

The f64 functions (`runtime/snail_gpu_f64.h`) follow fdlibm: `sin`, `cos` and `tan` reduce
their argument exactly, with Payne and Hanek's method above 2^20 pi/2, and `pow` computes
`y log2 |x|` in double-double, so it stays accurate for results near the ends of the f64 range.
The CPU's own f64 `erf` is up to 2.5 ulp from the exact value, which accounts for most of the
3 ulp measured; the GPU's is within 1 ulp of mpmath at that input.

Math functions on float vectors, f16 and bf16 vectors included, compute each lane with the scalar
function, so a lane's result has the scalar result's bits. `min`, `max`, `abs` and `clamp` work
on vectors as on the CPU.

### Fast math

`fast_exp`, `fast_exp2`, `fast_log`, `fast_log2`, `fast_sin`, `fast_cos`, `fast_tanh` and
`fast_rsqrt` use the GPU's approximate hardware instructions and are several times faster than
the accurate functions. Their largest errors, measured the same way:

| Function | Largest relative error |
|---|---|
| `fast_exp2`, `fast_log`, `fast_log2`, `fast_rsqrt` | about 2e-7 |
| `fast_sin`, `fast_cos` (on [-pi, pi]) | about 4e-7 (absolute) |
| `fast_exp` | about 4e-6 for \|x\| up to 80, growing with \|x\| |
| `fast_tanh` | up to 5e-4 (NVIDIA specifies 2^-11) |

On the CPU, each `fast_` function is the same as the accurate function.

## f16 and bf16

`f16` and `bf16` behave the same in GPU code as on the CPU and produce the same bits. Each
operation is computed in f32 and rounded back to the 16-bit type once. GPU code converts with the
hardware's `cvt` instructions and the CPU with integer arithmetic (`runtime/snail_half.h`); both
round to nearest with ties to even and keep subnormals, and a NaN keeps its payload on both
sides. Kernels can take them as parameters. Vectors of them (`f16x8`, `bf16x16`) and the
atomics on them work in GPU code as on the CPU; `atomic_add` on `f16` is the GPU's own f16
atomic add, whose result is the same. `tests/gpu` compares 8.4 million conversions and
operations with the CPU bit for bit, from subnormals to values beyond the f16 range, and the
vector operations lane by lane.

One difference comes from the hardware, not from Snail: an invalid f32 operation such as
`inf - inf` gives a different NaN on the GPU (0x7FFFFFFF) than on x86 (0xFFC00000), so its result
rounded to f16 or bf16 has other bits. Both are NaN.

## Tensor cores

`warp_mma(&acc, &a, &b)` runs a matrix multiply-accumulate on the tensor cores. The 32 threads of
a warp together compute `acc += a * b` for a 16 x 8 tile `acc`, where `a` is a 16 x 16 tile and
`b` a 16 x 8 tile of `f16` or `bf16` values, accumulated in f32 (PTX `mma.sync` m16n8k16, sm_80
and later). All lanes of the warp must call it together.

These tensor cores arrived with sm_80, and the default `gpu_arch` also builds the GPU code for
sm_75 (see [Building](#building)). A `warp_mma` the sm_75 copy would contain is an error at its
line: put it under `if gpu_arch() >= 80`, which keeps it only in the sm_80 copy and gives older
GPUs the other branch, or set `gpu_arch = "sm_80"` for a program that needs tensor cores.

Each lane holds its own part of each tile: `a` as a `[8]f16` or `[8]bf16`, `b` as a `[4]` of the
same type, and `acc` as a `[4]f32`. With `g = lane_index() / 4` and
`t = (lane_index() % 4) * 2`, the lane holds these elements:

| Tile | Element `i` | Row | Column |
|---|---|---|---|
| `a` | 0 to 7 | `g`, plus 8 when `i % 4 >= 2` | `t + i % 2`, plus 8 when `i >= 4` |
| `b` | 0 to 3 | `t + i % 2`, plus 8 when `i >= 2` | `g` |
| `acc` | 0 to 3 | `g`, plus 8 when `i >= 2` | `t + i % 2` |

`tests/gpu_mma` multiplies a 64 x 96 matrix by a 96 x 48 matrix this way, one warp per tile of
the result, and compares the product with the CPU's: exactly for small integers, and to within
1e-4 for random values.

## Building

`gpu_arch` in `snail.toml`, or `--gpu-arch`, lists the NVIDIA architectures GPU code is built for:
`gpu_arch = "sm_75,sm_80"` (the default), or a list, `gpu_arch = ["sm_75", "sm_80"]`. The driver
compiles PTX for the GPU it runs on, and PTX built for one architecture also runs on every newer
one, so the default covers every NVIDIA GPU from the GTX 16 and RTX 20 series (Turing, compute
capability 7.5) onward.

The GPU code is compiled once for each architecture, with `gpu_arch()` giving that copy's
architecture: 75 in the sm_75 copy, 80 in the sm_80 copy, and 0 in CPU code. A branch on it is
resolved in each copy, so a kernel can use newer hardware where it exists and do without it
elsewhere:

```snail
if gpu_arch() >= 80
    warp_mma(&acc, &a, &b)          # tensor cores: only in the sm_80 copy
else
    multiply_tile(&acc, &a, &b)     # the sm_75 copy
```

Code that does not depend on the architecture compiles to the same PTX in every copy, and then
only the lowest copy is kept: `gpu_code()` is plain PTX, as for a single architecture. When the
copies differ, `gpu_code()` is a bundle of them, and lib/cuda's `load_module` loads the copy for the
newest architecture the GPU has. A GPU older than every copy cannot run the code: `can_load`
reports that before `load_module`, so a program can use the CPU instead.

The PTX declares the oldest PTX ISA version that its architecture allows, and no older than 7.0
(CUDA 11.0), so it loads with every driver from R450 on that supports the GPU. clang on its own
would declare the newest version it knows (8.7 for clang 23), which only drivers as new as clang
accept (R570 and later), so servers on long-term driver branches could not load it.

The generated GPU C and the PTX compiled from it are cached in the local data folder
(`%LOCALAPPDATA%\snailc\gpu` on Windows, `~/.cache/snailc/gpu` on Linux), keyed by the GPU C, the
target architecture and the clang executable, so an unchanged program does not run clang again.
A program that never calls `gpu_code()` compiles no GPU code.

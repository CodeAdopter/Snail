# cuda

NVIDIA GPUs from Snail, through the CUDA driver API: devices, memory, copies, streams, timing, and
launching kernels. It comes with Snail: mount it with `libs = ["cuda"]` and `use cuda/driver`.

The driver is loaded when a program first asks for a GPU (`nvcuda.dll` on Windows,
`libcuda.so.1` on Linux), so nothing is linked: a program builds without the CUDA toolkit and
runs on any machine. Without an NVIDIA driver or GPU, `gpu_count()` is 0 and `gpu_open` gives
none, so a program can fall back to the CPU.

## Kernels written in Snail

Functions marked `@kernel` are compiled to PTX with the program (see
[docs/gpu.md](../../docs/gpu.md)); `load_module(gpu_code())` loads them, and `launch` runs one with
arguments that `gpu_args` has checked against its parameters:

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
    print("{gpu.name}, compute {gpu.major}.{gpu.minor}, {gpu.memory / 1048576} MB")
    var code = load_module(gpu_code())
    let n = 1 << 20
    let a = device_alloc(n * 4)
    let b = device_alloc(n * 4)
    let out = device_alloc(n * 4)
    # ... upload(a, host_a, n * 4) and so on
    launch(&code, (n + 255) / 256, 256, 0, gpu_args(add, n, a, b, out))
    gpu_sync()
```

A `DeviceMemory` passes for a kernel's pointer parameter. `launch(&module, blocks, threads, shared,
args)` runs on the default stream; `launch_on` takes a stream and a three-dimensional grid and
block. The module finds each kernel by name the first time it is launched and keeps it.
`allow_shared(&module, "name", bytes)` lets a kernel use more than 48 KB of dynamic shared memory.

When a program's GPU code differs between the architectures it is built for (`gpu_arch`, see
[docs/gpu.md](../../docs/gpu.md#building)), `gpu_code()` is a bundle of one PTX image per
architecture, and `load_module` loads the image for the newest architecture the current GPU has;
`module.arch` tells which (75 for sm_75). `can_load(gpu_code())` says beforehand whether the GPU
can run the code at all, so a program can fall back to the CPU on an older GPU:

```snail
let (gpu, found) = gpu_open(0)
if found and can_load(gpu_code())
    var code = load_module(gpu_code())
    # ... launch on the GPU
else
    # ... compute on the CPU
```

## Kernels from PTX

PTX from elsewhere, such as C compiled by clang, loads the same way:

```
clang --target=nvptx64-nvidia-cuda -march=sm_75 -O3 -S kernels.c -o kernels.ptx
```

`embed("kernels.ptx")` builds it into the program; `kernel(&module, "name")` finds a kernel, and
`launch_kernel(k, blocks, threads, shared, &args)` runs it with an `Args`, which holds the
arguments in the kernel's parameter order: `memory(m)` passes a `DeviceMemory` as its device
address, and `i32(v)`, `u32(v)`, `i64(v)`, `u64(v)` and `f32(v)` pass numbers.
`tests/cuda/kernels.c` shows the clang builtins for indices, shared memory, barriers and atomics.

The driver compiles PTX for the GPU it runs on, and PTX made for one architecture also runs on
every newer one, so `sm_75` PTX runs on any NVIDIA GPU from the GTX 16 and RTX 20 series (Turing)
onward. A PTX file the driver cannot compile ends the program with the driver's compile log;
`can_load` checks an image's target against the GPU first.

## Errors

A failed CUDA call is an error a program cannot work around, such as a bad launch, too little
memory or a kernel that faulted, so it ends the program, naming the step and the driver's reason
(`cuda: allocating GPU memory failed: CUDA_ERROR_OUT_OF_MEMORY (out of memory)`). Launches are
queued, so a faulting kernel reports at the next `gpu_sync`, `stream_sync` or copy from the GPU.
Only `gpu_open` reports failure instead, by giving none.

## Reference

| Area | Functions |
|---|---|
| GPUs | `gpu_count()`, `gpu_open(ordinal) -> Gpu?`, `gpu_use(&gpu)` (on another thread), `gpu_close(&gpu)`, `gpu_sync()`, `gpu_memory() -> (free, total)`, `driver_version()`; `Gpu` has `name`, `major`, `minor`, `arch` (`"sm_120"`), `multiprocessors`, `max_threads`, `max_shared`, `memory` |
| Memory | `device_alloc(bytes)` (zeroed), `device_free(&m)`, `m.at(offset)`, `upload`, `download`, `upload_async`, `download_async`, `device_copy`, `device_zero`, `device_zero_async`, `device_fill32`; `pinned_alloc(bytes)` / `pinned_free(p)` for host memory that asynchronous copies use without waiting |
| Streams | `stream_create()`, `stream_sync(s)`, `stream_destroy(&s)`; the zeroed `Stream` is the default stream |
| Timing | `gpu_timer()`, `t.start(stream)`, `t.stop(stream) -> ms`, `t.destroy()` |
| Snail kernels | `load_module(gpu_code())`, `can_load(image)`, `m.arch`, `launch(&m, blocks, threads, shared, gpu_args(kernel, ...))`, `launch_on`, `allow_shared(&m, name, bytes)` |
| PTX kernels | `load_module(ptx)`, `unload_module(&m)`, `kernel(&m, name)`, `k.allow_shared(bytes)`, `launch_kernel`, `launch_kernel_on` with `Args` |

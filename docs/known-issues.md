# Known issues

Issues found while preparing the 0.1 alpha that are not yet fixed. Contributions are welcome;
see [CONTRIBUTING.md](../CONTRIBUTING.md).

## Language and compiler

- **`@ordinal`** accepts adding a value of another distinct type to a position.

## Runtime

- On Linux, the priority increase `pin` applies (nice -10) needs `CAP_SYS_NICE`; without it only
  the affinity is set. On Windows before Windows 11, `pin` with CPU numbers in more than one
  processor group pins only the calling thread, to the first group's CPUs.

## Linux

- `shader()` needs DXC and SDL GPU's DXIL path, so it works on Windows only; the shader tests skip
  on Linux.
- `SNAILC_PROFILE`, snailc's sampling profiler, works on Windows only; use `perf` on Linux.
- A function that takes a struct, tuple, list or array of more than 16 bytes by value is compiled
  without tail calls on Linux (`SN_BIG_ARGS` in `runtime/snail.h`). clang 23.1 at `-O2` otherwise
  makes a call of such a function to itself in the last position a loop that writes the next
  argument over the current one too early, so `return total(*node.next) + node.value` gave a
  wrong sum and could change the caller's variable. A deep recursion in such a function therefore
  uses a stack frame per call; pass a pointer where that matters.
- Only x86-64 with glibc is tested (Ubuntu 24.04 under WSL2, clang 23).

## GPU code

- Kernels with compile-time parameters are not available yet.
- `@shared` globals have no field defaults or initial values; a kernel fills them.
- Only NVIDIA GPUs are supported, from sm_75 (Turing: the GTX 16 and RTX 20 series) by default.

## Tools

- An HLSL include through a library resolves differently in snailc and DXC when the library's
  folder name differs from its library name.

## Internal

- Several functions are long enough to split: `main`, `check_builtin`, `builtin_call`,
  `check_stmt` and `emit_program`.
- `fail` and `try_call` use process-wide state and must only be used from one thread at a time,
  as must the arena that error messages are built in.

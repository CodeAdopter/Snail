// Kernels for tests/cuda, in plain C. tools/test compiles them to PTX with clang
// --target=nvptx64-nvidia-cuda -march=sm_75, so they run on any NVIDIA GPU of compute capability
// 7.5 or later, which includes the GTX 16 and RTX 20 series and newer.

#define KERNEL __attribute__((nvptx_kernel))
#define SHARED __attribute__((address_space(3)))

static inline int thread_index(void) { return __nvvm_read_ptx_sreg_tid_x(); }
static inline int block_index(void) { return __nvvm_read_ptx_sreg_ctaid_x(); }
static inline int block_size(void) { return __nvvm_read_ptx_sreg_ntid_x(); }

// out = a + b, one thread per element.
KERNEL void add(int n, const float *a, const float *b, float *out)
{
    int i = block_index() * block_size() + thread_index();
    if (i < n) out[i] = a[i] + b[i];
}

// x *= factor. n is a 64-bit integer and factor a float, to test those argument types.
KERNEL void scale(long long n, float factor, float *x)
{
    long long i = (long long)block_index() * block_size() + thread_index();
    if (i < n) x[i] *= factor;
}

// *total += the sum of x. Each block of 256 threads sums its part in shared memory, then adds that
// sum to *total atomically.
SHARED float part[256];

KERNEL void sum(int n, const float *x, float *total)
{
    int t = thread_index();
    int i = block_index() * 256 + t;
    part[t] = i < n ? x[i] : 0.0f;
    __nvvm_barrier_sync(0);
    for (int stride = 128; stride > 0; stride >>= 1)
    {
        if (t < stride) part[t] += part[t + stride];
        __nvvm_barrier_sync(0);
    }
    if (t == 0) __nvvm_atom_add_gen_f(total, part[0]);
}

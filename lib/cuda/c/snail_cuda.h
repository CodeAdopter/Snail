// NVIDIA's CUDA driver API for lib/cuda, loaded when the program first asks for a GPU: nvcuda.dll
// on Windows, libcuda.so.1 (or libcuda.so) on Linux. Nothing is linked, so a program using
// lib/cuda builds without the CUDA toolkit and runs on a machine without an NVIDIA driver (it then
// finds no GPU).
//
// The driver's functions are resolved by name into a table of pointers. Each is looked up under
// the versioned name that cuda.h maps its plain name to (cuMemAlloc is cuMemAlloc_v2), and the
// types are cuda.h's with fixed-width integers: CUresult is int, CUdevice int, CUdeviceptr
// uint64_t, and the handles (CUcontext, CUmodule, CUfunction, CUstream, CUevent) are pointers.
// Sizes cross the interface as int64_t, which is Snail's i64 on every platform.
//
// Every function is static; a split build calls each extern through one wrapper, so all calls
// reach the same copy of the table and of scu_state (see lib/base/c/sys.h).
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
__declspec(dllimport) void *__stdcall LoadLibraryA(const char *name);
__declspec(dllimport) void *__stdcall GetProcAddress(void *module, const char *name);
#else
#include <dlfcn.h>
#endif

typedef struct scu_api {
    int (*cuInit)(unsigned int flags);
    int (*cuDriverGetVersion)(int *version);
    int (*cuDeviceGetCount)(int *count);
    int (*cuDeviceGet)(int *device, int ordinal);
    int (*cuDeviceGetName)(char *name, int length, int device);
    int (*cuDeviceGetAttribute)(int *value, int attribute, int device);
    int (*cuDeviceTotalMem_v2)(size_t *bytes, int device);
    int (*cuDevicePrimaryCtxRetain)(void **context, int device);
    int (*cuDevicePrimaryCtxRelease_v2)(int device);
    int (*cuCtxSetCurrent)(void *context);
    int (*cuCtxGetDevice)(int *device);
    int (*cuCtxSynchronize)(void);
    int (*cuMemGetInfo_v2)(size_t *free_bytes, size_t *total_bytes);
    int (*cuMemAlloc_v2)(uint64_t *pointer, size_t bytes);
    int (*cuMemFree_v2)(uint64_t pointer);
    int (*cuMemAllocHost_v2)(void **pointer, size_t bytes);
    int (*cuMemFreeHost)(void *pointer);
    int (*cuMemcpyHtoD_v2)(uint64_t target, const void *source, size_t bytes);
    int (*cuMemcpyDtoH_v2)(void *target, uint64_t source, size_t bytes);
    int (*cuMemcpyDtoD_v2)(uint64_t target, uint64_t source, size_t bytes);
    int (*cuMemcpyHtoDAsync_v2)(uint64_t target, const void *source, size_t bytes, void *stream);
    int (*cuMemcpyDtoHAsync_v2)(void *target, uint64_t source, size_t bytes, void *stream);
    int (*cuMemsetD8_v2)(uint64_t target, unsigned char value, size_t count);
    int (*cuMemsetD32_v2)(uint64_t target, unsigned int value, size_t count);
    int (*cuMemsetD8Async)(uint64_t target, unsigned char value, size_t count, void *stream);
    int (*cuModuleLoadDataEx)(void **module, const void *image, unsigned int count, int *options, void **values);
    int (*cuModuleUnload)(void *module);
    int (*cuModuleGetFunction)(void **function, void *module, const char *name);
    int (*cuFuncSetAttribute)(void *function, int attribute, int value);
    int (*cuLaunchKernel)(void *function, unsigned int grid_x, unsigned int grid_y, unsigned int grid_z,
        unsigned int block_x, unsigned int block_y, unsigned int block_z, unsigned int shared, void *stream,
        void **parameters, void **extra);
    int (*cuStreamCreate)(void **stream, unsigned int flags);
    int (*cuStreamDestroy_v2)(void *stream);
    int (*cuStreamSynchronize)(void *stream);
    int (*cuEventCreate)(void **event, unsigned int flags);
    int (*cuEventDestroy_v2)(void *event);
    int (*cuEventRecord)(void *event, void *stream);
    int (*cuEventSynchronize)(void *event);
    int (*cuEventElapsedTime)(float *ms, void *start, void *end);
    int (*cuGetErrorName)(int error, const char **name);
    int (*cuGetErrorString)(int error, const char **text);
} scu_api;

static scu_api scu;
static int scu_state;   // 0 not loaded yet, 1 loaded and initialized, -1 unavailable

// The names in the order of scu_api's fields.
static const char *const scu_names[] = {
    "cuInit", "cuDriverGetVersion", "cuDeviceGetCount", "cuDeviceGet", "cuDeviceGetName",
    "cuDeviceGetAttribute", "cuDeviceTotalMem_v2", "cuDevicePrimaryCtxRetain", "cuDevicePrimaryCtxRelease_v2",
    "cuCtxSetCurrent", "cuCtxGetDevice", "cuCtxSynchronize", "cuMemGetInfo_v2", "cuMemAlloc_v2", "cuMemFree_v2",
    "cuMemAllocHost_v2", "cuMemFreeHost", "cuMemcpyHtoD_v2", "cuMemcpyDtoH_v2", "cuMemcpyDtoD_v2",
    "cuMemcpyHtoDAsync_v2", "cuMemcpyDtoHAsync_v2", "cuMemsetD8_v2", "cuMemsetD32_v2", "cuMemsetD8Async",
    "cuModuleLoadDataEx", "cuModuleUnload", "cuModuleGetFunction", "cuFuncSetAttribute", "cuLaunchKernel",
    "cuStreamCreate", "cuStreamDestroy_v2", "cuStreamSynchronize", "cuEventCreate", "cuEventDestroy_v2",
    "cuEventRecord", "cuEventSynchronize", "cuEventElapsedTime", "cuGetErrorName", "cuGetErrorString",
};

// Loads the driver, resolves every function and calls cuInit on the first call; later calls return
// the first call's result. Returns 0 when the driver is usable, or -1 when there is no NVIDIA
// driver, the driver lacks one of the functions, or cuInit failed, as it does without a GPU. It is
// not thread-safe, so the first call must not run concurrently with another.
static int scu_load(void)
{
    if (scu_state) return scu_state > 0 ? 0 : -1;
    scu_state = -1;
#ifdef _WIN32
    void *library = LoadLibraryA("nvcuda.dll");
#else
    void *library = dlopen("libcuda.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!library) library = dlopen("libcuda.so", RTLD_NOW | RTLD_LOCAL);
#endif
    if (!library) return -1;
    void **slots = (void **)&scu;
    for (size_t i = 0; i < sizeof scu_names / sizeof scu_names[0]; i++)
    {
#ifdef _WIN32
        slots[i] = GetProcAddress(library, scu_names[i]);
#else
        slots[i] = dlsym(library, scu_names[i]);
#endif
        if (!slots[i]) return -1;
    }
    if (scu.cuInit(0) != 0) return -1;
    scu_state = 1;
    return 0;
}

// The wrappers below take Snail's types. Except for the two error-text functions at the end, each
// returns the CUresult (0 is CUDA_SUCCESS).

static int scu_driver_version(int *version) { return scu.cuDriverGetVersion(version); }
static int scu_device_count(int *count) { return scu.cuDeviceGetCount(count); }
static int scu_device(int *device, int ordinal) { return scu.cuDeviceGet(device, ordinal); }
static int scu_device_name(uint8_t *name, int length, int device) { return scu.cuDeviceGetName((char *)name, length, device); }
static int scu_attribute(int *value, int attribute, int device) { return scu.cuDeviceGetAttribute(value, attribute, device); }

static int scu_total_memory(int64_t *bytes, int device)
{
    size_t n = 0;
    int r = scu.cuDeviceTotalMem_v2(&n, device);
    *bytes = (int64_t)n;
    return r;
}

static int scu_retain_context(void **context, int device) { return scu.cuDevicePrimaryCtxRetain(context, device); }
static int scu_release_context(int device) { return scu.cuDevicePrimaryCtxRelease_v2(device); }
static int scu_set_context(void *context) { return scu.cuCtxSetCurrent(context); }
static int scu_current_device(int *device) { return scu.cuCtxGetDevice(device); }
static int scu_synchronize(void) { return scu.cuCtxSynchronize(); }

static int scu_memory_info(int64_t *free_bytes, int64_t *total_bytes)
{
    size_t f = 0, t = 0;
    int r = scu.cuMemGetInfo_v2(&f, &t);
    *free_bytes = (int64_t)f;
    *total_bytes = (int64_t)t;
    return r;
}

static int scu_alloc(uint64_t *pointer, int64_t bytes) { return scu.cuMemAlloc_v2(pointer, (size_t)bytes); }
static int scu_free(uint64_t pointer) { return scu.cuMemFree_v2(pointer); }
static int scu_alloc_host(void **pointer, int64_t bytes) { return scu.cuMemAllocHost_v2(pointer, (size_t)bytes); }
static int scu_free_host(void *pointer) { return scu.cuMemFreeHost(pointer); }
static int scu_upload(uint64_t target, const void *source, int64_t bytes) { return scu.cuMemcpyHtoD_v2(target, source, (size_t)bytes); }
static int scu_download(void *target, uint64_t source, int64_t bytes) { return scu.cuMemcpyDtoH_v2(target, source, (size_t)bytes); }
static int scu_copy(uint64_t target, uint64_t source, int64_t bytes) { return scu.cuMemcpyDtoD_v2(target, source, (size_t)bytes); }

static int scu_upload_async(uint64_t target, const void *source, int64_t bytes, void *stream)
{
    return scu.cuMemcpyHtoDAsync_v2(target, source, (size_t)bytes, stream);
}

static int scu_download_async(void *target, uint64_t source, int64_t bytes, void *stream)
{
    return scu.cuMemcpyDtoHAsync_v2(target, source, (size_t)bytes, stream);
}

static int scu_fill8(uint64_t target, uint8_t value, int64_t count) { return scu.cuMemsetD8_v2(target, value, (size_t)count); }
static int scu_fill32(uint64_t target, uint32_t value, int64_t count) { return scu.cuMemsetD32_v2(target, value, (size_t)count); }

static int scu_fill8_async(uint64_t target, uint8_t value, int64_t count, void *stream)
{
    return scu.cuMemsetD8Async(target, value, (size_t)count, stream);
}

// Loads a module into the current context from a cubin or from zero-terminated PTX, which the
// driver compiles for the GPU. When log_bytes is positive, a failed compile leaves the driver's
// error log in log, zero-terminated (CU_JIT_ERROR_LOG_BUFFER is option 5,
// CU_JIT_ERROR_LOG_BUFFER_SIZE_BYTES option 6).
static int scu_load_module(void **module, const uint8_t *image, uint8_t *log, int log_bytes)
{
    int options[2] = { 5, 6 };
    void *values[2] = { log, (void *)(uintptr_t)log_bytes };
    if (log_bytes > 0) log[0] = 0;
    return scu.cuModuleLoadDataEx(module, image, log_bytes > 0 ? 2 : 0, options, values);
}

static int scu_unload_module(void *module) { return scu.cuModuleUnload(module); }
static int scu_function(void **function, void *module, const uint8_t *name) { return scu.cuModuleGetFunction(function, module, (const char *)name); }
static int scu_function_attribute(void *function, int attribute, int value) { return scu.cuFuncSetAttribute(function, attribute, value); }

static int scu_launch(void *function, int grid_x, int grid_y, int grid_z, int block_x, int block_y, int block_z,
    int shared, void *stream, void **parameters)
{
    return scu.cuLaunchKernel(function, (unsigned)grid_x, (unsigned)grid_y, (unsigned)grid_z, (unsigned)block_x,
        (unsigned)block_y, (unsigned)block_z, (unsigned)shared, stream, parameters, NULL);
}

// 1 is CU_STREAM_NON_BLOCKING.
static int scu_stream_create(void **stream) { return scu.cuStreamCreate(stream, 1); }
static int scu_stream_destroy(void *stream) { return scu.cuStreamDestroy_v2(stream); }
static int scu_stream_sync(void *stream) { return scu.cuStreamSynchronize(stream); }
static int scu_event_create(void **event) { return scu.cuEventCreate(event, 0); }
static int scu_event_destroy(void *event) { return scu.cuEventDestroy_v2(event); }
static int scu_event_record(void *event, void *stream) { return scu.cuEventRecord(event, stream); }
static int scu_event_sync(void *event) { return scu.cuEventSynchronize(event); }
static int scu_elapsed(float *ms, void *start, void *end) { return scu.cuEventElapsedTime(ms, start, end); }

// scu_error_name gives the error's name ("CUDA_ERROR_OUT_OF_MEMORY") and scu_error_text its
// description; each gives "?" when the driver does not know the code or is not loaded.
static const char *scu_error_name(int error)
{
    const char *s = NULL;
    if (scu_state > 0) scu.cuGetErrorName(error, &s);
    return s ? s : "?";
}

static const char *scu_error_text(int error)
{
    const char *s = NULL;
    if (scu_state > 0) scu.cuGetErrorString(error, &s);
    return s ? s : "?";
}

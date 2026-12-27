#pragma once
#include <stdio.h>
#include <stdint.h>

typedef struct Npu Npu;
typedef struct {
    char name[128], reason[192];
    int kind, device, sync_fd;
} NpuBackend;
typedef struct {
    uint32_t width, height;
    int fp16, upscale;
    struct AHardwareBuffer *input, *output;
    // Filters take padded RGB with a replicated one-pixel border. The FP16
    // path consumes [0,1], INT8 uses scale 1/255 and zero point -128 for I/O.
    int filter;
    float gain;
} NpuGraph;
enum { NPU_BASE, NPU_RCAS, NPU_OPTICS_LIGHT };

enum { NPU_OK, NPU_INVALID, NPU_UNAVAILABLE, NPU_SYSTEM, NPU_TIMEOUT,
       NPU_DRIVER, NPU_BUSY, NPU_FD };
int npu_probe(NpuBackend *list, int capacity);
int npu_build(Npu **out, const NpuBackend *backend, const NpuGraph *graph);
// Một chủ gọi tuần tự. Mượn fd vào, chuyển fd ra cho bên gọi (-1 nếu đã xong).
// Sau khi nhận fd phải gọi finish trước khi dùng lại. Hết hạn thì bỏ cả cặp bộ đệm.
int npu_run(Npu *n, int input_fd, int *output_fd, int timeout_ms);
int npu_finish(Npu *n, int timeout_ms);
void npu_free(Npu *n);
void npu_test(FILE *out);

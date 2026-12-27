#pragma once
#include <stdio.h>
#include "roi_policy.h"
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
    // RGB thêm 1 pixel mỗi phía. FP16 [0,1], INT8 bước 1/255, điểm 0 tại -128.
    int filter;
    float gain;
} NpuGraph;
enum { NPU_BASE, NPU_RCAS, NPU_OPTICS_LIGHT };

enum { NPU_OK, NPU_INVALID, NPU_UNAVAILABLE, NPU_SYSTEM, NPU_TIMEOUT,
       NPU_DRIVER, NPU_BUSY, NPU_FD, NPU_SUBMITTED };
int npu_probe(NpuBackend *list, int capacity);
int npu_build(Npu **out, const NpuBackend *backend, const NpuGraph *graph);
// Một chủ gọi tuần tự. Mượn fd vào, chuyển fd ra cho bên gọi (-1 nếu đã xong).
// Sau khi nhận fd phải gọi finish trước khi dùng lại. Hết hạn thì bỏ cả cặp bộ đệm.
int npu_run(Npu *n, int input_fd, int *output_fd, int timeout_ms);
int npu_finish(Npu *n, int timeout_ms);
void npu_free(Npu *n);
void npu_test(FILE *out);

// expiry_us khác 0 để nộp (SUBMITTED), bằng 0 để thăm dò (BUSY khi chưa xong).
// Một Npu cho mỗi cặp AHB. Chỉ OK một lần khi đúng khung và còn hạn.
int npu_tile(Npu *n, uint64_t frame, uint64_t expiry_us, int input_fd);
int npu_calibrate(FILE *log,const NpuBackend *b,int mode,int half,float gain,RoiCost *cost);

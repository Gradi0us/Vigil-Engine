#pragma once
#include "nt.h"
#include "toi_uu.h"

void missing_symbol(const char *kind, const char *dll, const char *name, u16 ordinal, const Module *from);
void missing_event(Cpu *c, const char *kind, const char *name);
// Dấu ghi phân biệt hai lỗi liên tiếp cùng mã với LastError còn từ lần trước.
extern __thread u64 api_error_stamp;
static inline void api_set_error(Cpu *c, u32 code) {
    set_err(c, code);
    if (code && opt_on(OPT_API_ERRORS)) api_error_stamp++;
}
void api_absent(const char *dll, const char *name, u16 ordinal, u32 code);
void api_error(const char *dll, const char *name, u32 code);
// Versioned, per-process QA counters. No HWNDs, titles, paths or addresses.
enum ClientStage {
    QA_TOP_CREATED, QA_CHILD_CREATED, QA_MSG_CREATED, QA_TOP_SHOWN,
    QA_GFX_ATTEMPT, QA_GFX_SUCCESS, QA_DNS_OK, QA_SENT, QA_RECEIVED,
    QA_SXS_CREATE, QA_SXS_CREATE_OK, QA_SXS_QUERY, QA_SXS_QUERY_OK,
    QA_SXS_ACTIVATE, QA_SXS_ACTIVATE_OK, QA_SXS_LOOKUP, QA_SXS_LOOKUP_OK,
    QA_LOW_REQUEST, QA_LOW_OK, QA_LOG_OPEN, QA_LOG_OPEN_OK,
    QA_LOG_MISSING, QA_LOG_ACCESS, QA_LOG_SHARING, QA_LOG_OTHER,
    // Append only. QA_GFX_ATTEMPT counts returns in all schema versions.
    QA_GFX_ENTER, QA_DXGI_ENTER, QA_TIMER_SET, QA_TIMER_CANCEL, QA_MKDIR_EX,
    QA_SCM_ENTER, QA_SVC_OPEN, QA_SVC_CREATE, QA_SVC_START, QA_SVC_QUERY,
    QA_DRIVER_LOAD, QA_IOCTL_ENTER, QA_NT_IOCTL, QA_PNP_ENUM, QA_DOS_DEVICE,
    QA_VOLUME_QUERY, QA_PROC_CREATE, QA_LOADER_ENTER, QA_FILE_ENTER, QA_WAIT_REGISTER,
    QA_WAIT_REGISTER_OK, QA_WINMM_CLOCK, QA_UPTIME, QA_DISK_SPACE, QA_DISK_SPACE_OK,
    QA_LIBRARY_OK, QA_THREAD_QUERY, QA_THREAD_QUERY_OK, QA_ENV_QUERY, QA_ENV_FOUND,
    QA_ENV_MISSING, QA_ENV_EMPTY, QA_ENV_VALUE, QA_ENV_RESIZE, QA_ENV_OTHER,
    QA_STAGE_COUNT
};
void api_stage(enum ClientStage stage);
void api_enter(const char *name);
void api_result(const char *dll, const char *name, u64 result, u32 before, u32 after);
void api_report(u32 exit_code);
ApiFn missing_bind(const Api *api);

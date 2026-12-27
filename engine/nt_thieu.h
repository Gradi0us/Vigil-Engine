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
void api_result(const char *dll, const char *name, u64 result, u32 before, u32 after);
void api_report(void);
ApiFn missing_bind(const Api *api);

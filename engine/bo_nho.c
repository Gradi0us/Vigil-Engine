// Sổ RAM: bản khung, mới chỉ đếm.
#include "bo_nho.h"
static _Atomic i64 held[RAM_KINDS];
static _Atomic int hint;
void ram_add(int kind, i64 bytes) { atomic_fetch_add_explicit(&held[kind], bytes, memory_order_relaxed); }
u64 ram_held(int kind) { i64 v = atomic_load_explicit(&held[kind], memory_order_relaxed); return v > 0 ? (u64)v : 0; }
int ram_pressure(void) { return atomic_load(&hint); }
void ram_pressure_hint(int level) { atomic_store(&hint, level); }
void ram_trimmer(const char *name, int cost, RamTrim fn, void *who) { (void)name; (void)cost; (void)fn; (void)who; }
void ram_report(FILE *f) { (void)f; }

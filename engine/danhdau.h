#pragma once
#include "vg.h"

enum { MARK_ORDERED = 1, MARK_PLAIN = 2 };
u64 pe_mark(u64 pc, u32 len);
void pe_mark_drop(u64 first, u64 last);

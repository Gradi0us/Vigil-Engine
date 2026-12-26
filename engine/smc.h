#pragma once
// Bên dịch giữ vm_mu. Địa chỉ bộ đếm còn sống tới khi tiến trình thoát.
bool vm_smc_code(u64 at);
_Atomic u64 *vm_smc_watch(u64 at, u64 *version, bool *compare);
bool vm_smc_fault(u64 at);
void vm_smc_reset(u64 at, u64 end);
void vm_smc_report(u64 mismatches);

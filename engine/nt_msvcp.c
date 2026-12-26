// Thư viện C++ của Visual C++ (msvcp140 và họ hàng). Thân hàm là mã x64 tự viết trong guest/msvc/cpp140.cpp, dựng sẵn thành ảnh PE ở nt_msvcp_anh.c;
// pe.c nạp ảnh đó như một DLL đi kèm chương trình (pe_nhung), nên bảng ảo, lớp cha ảo và ngoại lệ chạy đúng ABI, và lời gọi giữa hai bên không phải ra khỏi mã đã dịch.
// Bảng dưới chỉ để engine biết có các DLL này (tên tệp trong System32, builtin_keys), và giữ vài hàm chạy thẳng bằng mã máy.
#include "nt.h"
#include <pthread.h>

static pthread_mutex_t shared_ptr_lock = PTHREAD_MUTEX_INITIALIZER;
static u64 shared_lock(Cpu *c) { (void)c; pthread_mutex_lock(&shared_ptr_lock); return 0; }
static u64 shared_unlock(Cpu *c) { (void)c; pthread_mutex_unlock(&shared_ptr_lock); return 0; }

extern const Api api_msvcp[];
static u64 f_mark(Cpu *c) { (void)c; return 140; }
#define MARK(dll) { dll, "__vigil_ban_dung_san", f_mark, NULL }
const Api api_msvcp[] = {
    { "msvcp140", "_Lock_shared_ptr_spin_lock", shared_lock, NULL },
    { "msvcp140", "_Unlock_shared_ptr_spin_lock", shared_unlock, NULL },
    MARK("msvcp140"), MARK("msvcp140_1"), MARK("msvcp140_2"), MARK("msvcp140_atomic_wait"), MARK("msvcp140_codecvt_ids"), MARK("concrt140"), MARK("vgcpp140"), MARK("msvcp120"), MARK("msvcp110"), MARK("msvcp100"), { 0 } };

// CMake Android cũng lấy tệp này từ danh sách SRC của Makefile.
#if __has_include("nt_msvcp32_anh.inc")
#include "nt_msvcp32_anh.inc"
#else
const u8 *pe_nhung32(const char *bare, u32 *size);
const u8 *pe_nhung32(const char *bare, u32 *size) {
    (void)bare;
    *size = 0;
    return NULL;
}
#endif

// Bộ chạy .NET của Vigil Engine: đọc EXE/DLL .NET (ECMA-335), dịch IL một lần sang mã thanh ghi gọn rồi thông dịch thẳng trên máy chủ.
//
//   clr_meta.c    đọc metadata: bảng, heap, tìm và nạp assembly
//   clr_type.c    kiểu, bố cục trường, vtable, giao diện, generic, chữ ký
//   clr_gc.c      heap: đánh dấu và quét, không dời đối tượng
//   clr_trans.c   IL -> mã trong (Ins)
//   clr_exec.c    vòng chạy, ngoại lệ, gọi hàm từ C
//   clr_jit.c     mã trong -> lệnh ARM64 cho phương thức chạy nhiều
//   clr_core.c    khởi động, chuỗi, mảng, khoá, luồng
//   clr_ic_*.c    các hàm mà mscorlib gọi vào bộ chạy (InternalCall)
//   clr_native.c  P/Invoke, delegate thành con trỏ hàm
//
// Bật bằng VIGIL_CLR=native. Thư viện lớp (mscorlib.dll...) lấy từ bản Mono đặt ở C:\windows\mono\mono-2.0.
#pragma once
#include "nt.h"
#include <setjmp.h>
#include <stdarg.h>

#define ALIAS(T) __typeof__(T) __attribute__((may_alias)) // truy cập cùng một ô bằng nhiều kiểu
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

typedef struct Image Image;
typedef struct Class Class;
typedef struct Method Method;
typedef struct Field Field;
typedef struct ClrThread ClrThread;
typedef struct Ins Ins;

// ---- đối tượng ----
typedef struct Object { Class *cls; _Atomic u32 lock; u32 hash; } Object;
typedef struct String { Object o; i32 len; u16 ch[2]; } String;                       // chữ ở lệch 20, luôn có số 0 cuối
typedef struct Array { Object o; i32 len; u32 pad; i32 *bounds; u8 data[]; } Array;   // bounds: [rank] độ dài rồi [rank] cận dưới; NULL với mảng một chiều thường
enum { OBJ_HDR = 16, STR_CHARS = 20, ARR_DATA = 32 };
_Static_assert(offsetof(String, ch) == STR_CHARS && offsetof(Array, data) == ARR_DATA, "bố cục đối tượng");

// ---- metadata ----
enum { T_MODULE, T_TYPEREF, T_TYPEDEF, T_FIELDPTR, T_FIELD, T_METHODPTR, T_METHOD, T_PARAMPTR, T_PARAM, T_IFACEIMPL, T_MEMBERREF, T_CONSTANT, T_CUSTOMATTR,
       T_FIELDMARSHAL, T_DECLSEC, T_CLASSLAYOUT, T_FIELDLAYOUT, T_SIGNATURE, T_EVENTMAP, T_EVENTPTR, T_EVENT, T_PROPMAP, T_PROPPTR, T_PROPERTY, T_METHODSEM,
       T_METHODIMPL, T_MODULEREF, T_TYPESPEC, T_IMPLMAP, T_FIELDRVA, T_ENCLOG, T_ENCMAP, T_ASSEMBLY, T_ASMPROC, T_ASMOS, T_ASMREF, T_ASMREFPROC, T_ASMREFOS,
       T_FILE, T_EXPTYPE, T_MANRES, T_NESTED, T_GENPARAM, T_METHODSPEC, T_GENPARAMCON, T_COUNT = 64 };
typedef struct { const u8 *data; u32 rows; u16 size; u8 ncol; u8 off[9], w[9]; } Table;
struct Image {
    Image *next;
    const u8 *file; size_t file_size; bool pe64;
    char path[1024];                    // đường dẫn trên máy chủ
    const char *name;                   // tên assembly
    const char *culture; u16 ver[4]; u32 asm_flags; const u8 *pubkey; u32 pubkey_len; u8 token[8]; bool has_token;
    const u8 *sect; int nsect;
    const u8 *cli; u32 entry, cli_flags;
    const u8 *res; u32 res_size;
    const u8 *strings, *us, *blob, *guid; u32 strings_n, us_n, blob_n, guid_n;
    const char *runtime_ver;
    Table t[T_COUNT];
    Class **typedefs, **typerefs;       // theo dòng, dòng 1 ở ô 1
    Image **asmrefs;
    u32 *nest_of;                       // typedef -> typedef bao ngoài
    struct NameEnt { u32 row; i32 next; } *names; i32 *name_hash; u32 name_mask; // tìm typedef theo tên
    void **strs;                        // ldstr đã nội hoá, theo lệch trong #US (bảng băm nhỏ)
    void *user;
    Object *asm_obj, *mod_obj;          // RuntimeAssembly, RuntimeModule
    Image *manifest; Image **files;      // netmodule: assembly chứa nó; assembly nhiều tệp: các netmodule theo dòng bảng File, xem image_module
    bool corlib, from_bytes, refonly, sys, pad; u8 wraps; int dom; // pad: thư viện của Mono, ở chương trình 32 bit trường con trỏ của nó vẫn giữ chỗ 8 byte vì mã C đọc ghi thẳng. dom: AppDomain đã nạp nó, 0 là mặc định
    struct Dyn *dyn;                    // Reflection.Emit, xem clr_emit.c
    struct Sym *sym; bool sym_known;    // PDB, xem clr_pdb.c
};
extern Image *clr_images, *corlib;
#define PTR32 __builtin_expect(wow_on, 0)      // chương trình 32 bit: IntPtr, con trỏ chiếm 4 byte trong bộ nhớ (S_IP), trong khung vẫn 8 byte và luôn mở rộng theo dấu. Mọi vùng nhớ đều dưới 2 GB
Image *image_open(const char *host_path, bool quiet);
Image *image_from_bytes(const u8 *data, size_t n);
extern __thread bool image_refonly;                      // đang nạp cho ReflectionOnlyLoad
Image *image_by_name(const char *name, Image *asker);   // nạp theo tên đơn, NULL nếu không thấy
Image *image_asmref(Image *im, u32 row);
Image *image_module(Image *im, u32 row);                 // netmodule ở dòng row của bảng File; NULL nếu thiếu tệp hay chỉ là tệp tài nguyên
const u8 *image_rva(Image *im, u32 rva);
u32 md(Image *im, int table, u32 row, int col);         // row đếm từ 1
static inline const char *md_str(Image *im, u32 off) { return (const char *)im->strings + off; }
static inline const char *md_name(Image *im, int table, u32 row, int col) { return md_str(im, md(im, table, row, col)); }
const u8 *md_blob(Image *im, u32 off, u32 *len);
u32 sig_u(const u8 **p);                                // số nén
i32 sig_i(const u8 **p);
u32 md_find(Image *im, int table, int col, u32 key);    // bảng đã xếp: dòng đầu có col == key, 0 nếu không có
u32 md_list_end(Image *im, int table, u32 row, int col, int child); // cuối (không gồm) của danh sách con
u32 tok_typedefref(u32 coded);                          // TypeDefOrRef -> token
Class *image_find(Image *im, const char *ns, const char *name); // chỉ kiểu ngoài cùng; theo cả ExportedType
void public_key_token(const u8 *key, u32 n, u8 out[8]);
void sha1_buf(const u8 *p, size_t n, u8 out[20]);

// ---- kiểu ----
enum { ET_END, ET_VOID, ET_BOOLEAN, ET_CHAR, ET_I1, ET_U1, ET_I2, ET_U2, ET_I4, ET_U4, ET_I8, ET_U8, ET_R4, ET_R8, ET_STRING, ET_PTR, ET_BYREF, ET_VALUETYPE, ET_CLASS,
       ET_VAR, ET_ARRAY, ET_GENERICINST, ET_TYPEDBYREF, ET_I = 0x18, ET_U, ET_FNPTR = 0x1b, ET_OBJECT, ET_SZARRAY, ET_MVAR, ET_CMOD_REQD, ET_CMOD_OPT, ET_INTERNAL, ET_SENTINEL = 0x41, ET_PINNED = 0x45 };
enum { K_DEF, K_INST, K_SZARRAY, K_MDARRAY, K_PTR, K_BYREF, K_FNPTR, K_VAR, K_MVAR };
// cách cất một giá trị trong bộ nhớ
enum { S_I1, S_U1, S_I2, S_U2, S_IP, S_I4, S_U4, S_I8, S_R4, S_R8, S_REF, S_VT, S_VOID };

struct Field { Class *cls; Class *type; const char *name; u32 offset, row; u16 flags; u8 tls; bool has_rva; Field *def; };
struct Class {
    Class **supers; Method **vt;         // vòng chạy dùng nhiều nhất
    u32 size;                            // cỡ đối tượng kể cả đầu; chuỗi, mảng: phần cố định
    u32 vsize;                           // cỡ giá trị khi nằm trong trường, ô mảng, ngăn xếp
    u16 depth; u8 et, kind, st;          // st: S_*
    u8 is_vt, is_enum, is_iface, is_dlg, is_abstract, has_refs, is_open, is_gdef, is_exc;
    u8 align, sc;                        // sc: lớp cỡ của heap, 0xff: chưa tính hoặc lớn
    _Atomic u8 init;                     // cctor: 0 chưa, 1 đang chạy, 2 xong, 3 lỗi
    u8 lv_layout, lv_vt, lv_members, before_field_init, has_cctor, blittable_known, blittable, contagious, has_final, is_byreflike, weird, made; // mức đã nạp
    u32 *refs; u32 nrefs;                // lệch của con trỏ trong giá trị (tính từ đầu giá trị, không kể đầu đối tượng)
    Class *parent, *elem, *gdef;         // elem: mảng, con trỏ, byref, và kiểu nền của enum
    Class **gargs; u32 ngargs;           // tham số generic (của định nghĩa: chính các K_VAR của nó)
    Image *im; u32 row, flags;
    const char *name, *ns;
    Class *nest;                         // kiểu bao ngoài
    Class **itfs; u32 nitf; u32 *itf_off; // mọi giao diện (kể cả của cha) và chỗ của chúng trong vt
    Class **ditfs; u32 nditf; bool ditf_ok;
    Field *fields; u32 nfields;
    Method *methods; u32 nmethods;
    u32 nvt;                             // số ô vt dành cho phương thức ảo của lớp
    u8 *statics; u32 statics_size; u32 *srefs; u32 nsrefs; // vùng tĩnh
    u32 tls_size, tls_id; u32 *trefs; u32 ntrefs;
    Method *cctor, *invoke;              // invoke: của delegate
    u8 rank;
    u32 gpar_index, gpar_flags; void *gpar_owner; u32 gpar_row; Class **gcons; u32 ngcons; bool gcons_ok; // K_VAR, K_MVAR
    Class *a_sz, *a_ptr, *a_ref, *a_md;  // kiểu dẫn xuất đã tạo (a_md: danh sách qua next_md)
    Class *next_md, *next_hash, *next_static;
    Object *type_obj;                    // RuntimeType
    _Atomic u32 init_owner; Object *init_exc;
    u32 native_size, native_align; void *marsh; // bố cục khi đưa sang mã Windows
    const u8 *fnsig; Image *fnim;
    Class *px, *proxy_of; u64 *px_rc; bool px_act, shadow; u8 neu;   // lớp proxy của kiểu này; kiểu được bọc nếu đây là lớp proxy; xem clr_remote.c
    Method *ctor0, *lack; u8 *alloc_info; // lack: phương thức trừu tượng hay của giao diện mà lớp thiếu
    const char *bad;                     // lý do kiểu không nạp được: mọi lần dùng sau đều ném TypeLoadException
};
typedef struct { i32 off; u32 size; } JNote;                // size > 0: biến có thể bị trỏ tới; 0: ô có trường nhỏ hơn 8 byte bị ghi riêng
struct Ins { u32 h; i32 d, a, b; union { void *p; i64 i; double r; u64 u; float f; }; };
_Static_assert(sizeof(Ins) == 24, "Ins");
typedef struct { u32 from, to, handler, hend, filter; u8 kind; i32 slot, xoff; Class *cls; } Clause; // kind: 0 catch, 1 filter, 2 finally, 4 fault. slot: chỗ cất riêng trong khung
typedef void (*ICall)(ClrThread *t, u8 *a, void *r);     // a: các tham số, mỗi cái chiếm bội số 8 byte. Đọc hết a rồi mới ghi r: hai vùng có thể chồng nhau
struct Method {
    Ins *ins;                            // NULL: chưa dịch
    u32 frame, argsize, zoff, zsize;     // cỡ khung, vùng xoá về 0 lúc vào
    u32 thisadj;                         // 16 với phương thức thực thể của kiểu giá trị: đối tượng hộp -> con trỏ giá trị
    u16 flags, iflags;
    i32 slot;
    Class *cls; const char *name;
    Image *im; u32 row; const u8 *sig;
    Class *ret; Class **params; u16 nparams; u8 hasthis, resolved, vararg, crawls, wrap; // wrap: phương thức do bộ chạy dựng. crawls: có hỏi ngăn xếp gọi, không được chép vào nơi gọi
    Class **gargs; u32 ngargs; Method *gdef, *next_hash; bool is_open, is_icall, is_pinvoke, no_inline, trivial_ctor;
    u32 ninl; u8 inl_state, busy;
    ICall icall; void *native;           // native: kế hoạch P/Invoke
    Clause *cl; u32 ncl; u32 nins;
    u32 *ilmap;                          // chỉ số Ins -> lệch IL
    u16 *inmap; struct Inl *inl;         // chỉ số Ins -> thân nội tuyến chứa nó (0: chính phương thức); NULL nếu không có
    const u8 *body;                      // thân của DynamicMethod
    Object *refl; Class *refl_of;        // MethodInfo đã tạo
    u32 rsize;                           // cỡ giá trị trả về, làm tròn 8
    void *jcode; u32 *jorig, *jent; u32 hot; u8 jbad, noprox; u32 njn; JNote *jn; // mã máy, xem clr_jit.c: op gốc và cửa vào theo từng Ins
};
enum { F_STATIC = 0x10, F_LITERAL = 0x40, M_STATIC = 0x10, M_FINAL = 0x20, M_VIRTUAL = 0x40, M_NEWSLOT = 0x100, M_ABSTRACT = 0x400, M_SPECIAL = 0x800, M_PINVOKE = 0x2000, MI_RUNTIME = 3, MI_ICALL = 0x1000, MI_SYNC = 0x20, MI_NOINLINE = 8 };

typedef struct Inl { Method *m; u32 il; u16 up; } Inl;     // il: lệch của lời gọi, trong thân `up`
typedef struct { Class **c; u32 nc; Class **m; u32 nm; } GCtx;
Class *cls_typedef(Image *im, u32 row);
Class *cls_token(Image *im, u32 tok, const GCtx *g);     // TypeDef, TypeRef, TypeSpec. NULL và đặt lỗi nếu không có
Class *cls_sig(Image *im, const u8 **p, const GCtx *g);  // byref, void và cmod cũng hiểu
Class *cls_array(Class *e); Class *cls_mdarray(Class *e, int rank); Class *cls_ptr(Class *e); Class *cls_byref(Class *e);
Class *cls_inst(Class *def, Class **args, u32 n);
Class *cls_inflate(Class *c, const GCtx *g);
Class *cls_get(const char *ns, const char *name);        // trong mscorlib, chết nếu không có
void cls_layout(Class *c); void cls_vtable(Class *c); void cls_members(Class *c); void cls_statics(Class *c);
Class **cls_ditfs(Class *c, u32 *n);                     // giao diện khai trực tiếp
bool cls_assignable(Class *to, Class *from);             // kiểu tĩnh: from dùng được ở chỗ to
bool cls_isinst_slow(Class *c, Class *to);
static inline bool cls_is(Class *c, Class *to) { return c == to || (to->kind <= K_INST && !to->is_iface && c->depth >= to->depth && c->supers[to->depth - 1] == to); }
static inline bool cls_isinst(Class *c, Class *to) { return cls_is(c, to) || cls_isinst_slow(c, to); }
Class *cls_nullable_arg(Class *c);                       // T của Nullable<T>, NULL nếu không phải
char *cls_fullname(Class *c, char *out, size_t cap, int style); // style: 0 kiểu .NET (A.B+C[T]), 1 kèm assembly, 2 tên ngắn trong stack trace
Field *cls_field(Class *c, const char *name);            // cả lớp cha
Method *cls_method(Class *c, const char *name, int nparams); // -1: bất kỳ; chỉ trong lớp này
Method *cls_method_up(Class *c, const char *name, int nparams);
Method *mth_token(Image *im, u32 tok, const GCtx *g, Class **constr);
Field *fld_token(Image *im, u32 tok, const GCtx *g);
Method *mth_inst(Method *def, Class **args, u32 n);      // generic method
Method *mth_on(Class *inst, Method *def);                // cùng phương thức, trên thể hiện generic của lớp
void mth_sig(Method *m);                                 // điền ret, params
bool sig_same(Method *a, Method *b);
bool type_same(Class *a, Class *b);
Method *vt_find(Class *c, Method *decl);                 // phương thức thật mà callvirt decl trên đối tượng lớp c gọi tới
Method *itf_find(Class *c, Method *decl);
u32 gparam_rows(Image *im, u32 owner_coded, u32 *first);
int cls_custom_attr(Image *im, u32 coded_parent, const char *ns, const char *name); // dòng CustomAttribute, 0 nếu không có
const char *mth_ctor_class(Image *im, u32 type_coded, const char **ns);
bool gctx_open(const GCtx *g); bool acc_class(Class *from, Class *c), acc_member(Class *from, Class *owner, u32 vis); // luật truy cập: mã của lớp from có được dùng kiểu c, thành viên có mức vis (flags & 7) của owner không
GCtx mth_ctx(Method *m); GCtx cls_ctx(Class *c);

extern struct Known {
    Class *object, *string, *array, *valuetype, *enum_, *void_, *boolean, *char_, *i1, *u1, *i2, *u2, *i4, *u4, *i8, *u8_, *r4, *r8, *i, *u, *typedref,
        *delegate, *mdelegate, *exception, *rtype, *type, *rtypehandle, *rmethodhandle, *rfieldhandle, *nullable, *thread, *ithread, *appdomain, *decimal, *guid, *datetime, *stringbuilder,
        *rassembly, *rmodule, *rmethod, *rctor, *rfield, *rprop, *revent, *rparam, *attribute, *argiterator, *safehandle, *criticalhandle, *handleref, *ilist, *icollection, *ienumerable, *rolist, *rocollection,
        *a_object, *a_string, *a_type, *a_u1, *a_char, *a_i4, *missing, *dbnull, *weakref;
    u32 d_method, d_target, d_ptr, d_impl, d_list, d_virtual, d_minfo; // lệch trong Delegate, MulticastDelegate
    u32 x_msg, x_inner, x_trace, x_tracestr, x_hr, x_class, x_dyn;    // Exception
    u32 t_impl, t_generic;                                       // Type._impl
} K;
extern pthread_mutex_t clr_lock;                         // khoá nạp kiểu và dịch (đệ quy)
extern __thread u32 clr_locks;                          // số lần luồng này đang giữ clr_lock (bionic không cho xem ai đang giữ khoá)
#define LOCKED() (pthread_mutex_lock(&clr_lock), clr_locks++)
#define UNLOCK() (clr_locks--, pthread_mutex_unlock(&clr_lock))
bool frame_step(Method *m, u32 at, u32 *in, Method **who, u32 *il); // clr_exec.c
bool pdb_line(Method *m, u32 il, const char **file, u32 *line, u32 *col); // tệp và dòng nguồn của một lệnh IL
void *perm(size_t n);                                    // bộ nhớ sống mãi, đã xoá 0
char *perm_str(const char *s); const void *low_of(const void *p, size_t n); // hằng nằm trong tệp của engine đưa cho mã .NET: chương trình 32 bit cần bản chép ở vùng thấp

// ---- khung chạy và luồng ----
typedef struct Frame { Method *m; Ins *ip; u8 *fp; u8 *asp; void *nret; } Frame; // nret: chỗ mã máy quay lại sau lời gọi đang chạy; NULL: vòng thông dịch gọi
typedef struct Act { sigjmp_buf jb; struct Act *prev; Frame *base; Cpu *cpu_saved; CallFrame *gframes; u64 r[16], rip; u32 in_api, catch_all; Object *exc; } Act;
enum { NSC = 40 };
typedef struct { u8 *cur, *end; void *block; } Cache;
struct ClrThread {
    Frame *fr;                           // khung đang chạy
    u8 *stack_end, *cstk; Frame *frames_end;
    _Atomic u32 in_alloc, park_req;      // xem clr_gc.c
    u32 tid;                             // số nhỏ, dùng trong khoá
    u64 alloc_left;
    Cache cache[NSC];
    Frame *frames; u8 *stack;
    u8 *asp0, *asp_end;                  // vùng localloc
    Act *act;
    Cpu *cpu; Thread *et;
    _Atomic u32 native;                  // 1: đang ở ngoài mã .NET, GC không cần dừng luồng này
    void *host_sp, *host_base;           // ngăn xếp C: đỉnh lúc rời mã .NET, đáy
    u64 regs[12]; _Atomic u32 parked;    // thanh ghi lúc rời; số hiệu lượt GC đang đứng chờ
    pthread_t pt;
    Object *thread_obj, *internal;       // Thread, InternalThread
    u8 **tls; u32 ntls; Method *px_skip;
    ClrThread *next; bool dead;
    Object *unw_exc; Frame *unw_to; int unw_cl;
    Object *hw_exc; u32 hw_code;         // ngoại lệ phần cứng vừa ném, xem throw_hw
    u32 last_err, pinv_err;              // mã lỗi của lời gọi API gần nhất; của P/Invoke có SetLastError gần nhất (Marshal.GetLastWin32Error)
    i64 allocated;
    int depth; bool background, pool, main, fg;
    pthread_cond_t cv;                   // Monitor.Wait
    Object *wait_on; bool pulsed; ClrThread *wait_next; u32 id;
    _Atomic bool interrupted, sock_stop; bool in_sock; _Atomic u32 pend, aborting; Object *abort_state, *context; struct Dom *dom, *home; // dom: AppDomain phụ đang chạy, NULL là domain mặc định // pend: 1 Thread.Abort đang chờ, 2 Thread.Suspend; xem clr_pend
    jmp_buf *oom;
};
extern __thread ClrThread *clr_self;
extern ClrThread *clr_threads; extern pthread_mutex_t threads_lock;

void clr_interp(ClrThread *t, Frame *base);              // chạy tới khi khung `base` trả về
bool clr_translate(ClrThread *t, Method *m);             // dịch m; ném ngoại lệ nếu hỏng
void clr_prepare(ClrThread *t, Method *m);
void clr_pend(ClrThread *t);                             // gọi ở điểm an toàn khi t->pend khác 0
bool clr_writes4(u32 op); // op chỉ ghi 4 byte thấp của ô đích
extern bool clr_jit_on, clr_jit_prof; extern u32 clr_jit_div; void clr_jit_report(void); void clr_jit_count(Method *m, const Ins *ip, bool raw); void clr_jit_init(void); bool clr_jit_compile(Method *m); void *clr_jit_entry(const Method *m, const Ins *ip); u64 clr_jit_go(ClrThread *t, Frame *fr, u8 *fp, void *code);
void clr_invoke(ClrThread *t, Method *m, const u64 *args, void *ret);        // args: đúng bố cục khung (mỗi tham số bội số 8 byte)
Object *clr_invoke_catch(ClrThread *t, Method *m, const u64 *args, void *ret); // trả về ngoại lệ, NULL nếu êm
Object *clr_invoke_obj(ClrThread *t, Method *m, Object *self_, Object **argv, int n, Object **exc); // kiểu MethodInfo.Invoke: tham số đóng hộp
void cls_init(ClrThread *t, Class *c);                   // chạy cctor nếu cần
_Noreturn void clr_throw(ClrThread *t, Object *exc);
_Noreturn void clr_throw_new(ClrThread *t, const char *ns, const char *name, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
Object *clr_exc_new(ClrThread *t, const char *ns, const char *name, const char *msg);
_Noreturn void throw_nre(ClrThread *t); _Noreturn void throw_oor(ClrThread *t); _Noreturn void throw_argnull(ClrThread *t, const char *p);
_Noreturn void throw_arg(ClrThread *t, const char *msg); _Noreturn void throw_argp(ClrThread *t, const char *param, const char *msg); _Noreturn void throw_range(ClrThread *t, const char *param, const char *msg); // ArgumentOutOfRangeException(param, msg)
_Noreturn void throw_cast(ClrThread *t, Class *from, Class *to);
void clr_type_error(const char *ns, const char *name, const char *fmt, ...) __attribute__((format(printf, 3, 4))); // ghi lỗi nạp kiểu của luồng này
Object *clr_type_resolve(ClrThread *t, const char *name); bool clr_pending_type_error(void); _Noreturn void clr_throw_type_error(ClrThread *t);
_Noreturn void clr_unsupported(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
_Noreturn void clr_unhandled(ClrThread *t, Object *exc);
void clr_trace_fill(ClrThread *t, Object *exc, bool rethrow);
extern bool clr_trace;                                   // VIGIL_CLR_TRACE=1
void exec_setup(void);
extern const u32 *op_table;                              // địa chỉ nhãn của từng op, tính từ nhãn gốc

// ---- heap ----
void gc_init(void);
Object *gc_alloc_slow(ClrThread *t, Class *c, u64 size); // size đã gồm đầu
int gc_sizeclass(u64 size); extern u32 gc_scsize[NSC];
static inline Object *gc_alloc(ClrThread *t, Class *c, u64 size, int sc) {
    Cache *k = &t->cache[sc];
    atomic_store_explicit(&t->in_alloc, 1, memory_order_relaxed); atomic_signal_fence(memory_order_seq_cst); // phải bật trước khi đọc cur: GC chen vào giữa sẽ thu lại cả dải
    u8 *p = k->cur;
    if (unlikely(p >= k->end)) { atomic_store_explicit(&t->in_alloc, 0, memory_order_relaxed); atomic_signal_fence(memory_order_seq_cst); return gc_alloc_slow(t, c, size); }
    k->cur = p + gc_scsize[sc];
    ((Object *)p)->cls = c;
    atomic_signal_fence(memory_order_seq_cst); atomic_store_explicit(&t->in_alloc, 0, memory_order_relaxed);
    if (unlikely(atomic_load_explicit(&t->park_req, memory_order_relaxed))) { extern void gc_park_now(ClrThread *); gc_park_now(t); }
    return (Object *)p;
}
Object *obj_new(ClrThread *t, Class *c);                 // chưa gọi ctor
Object *obj_box(ClrThread *t, Class *c, const void *v);  // Nullable<T> hiểu đúng
String *str_alloc(ClrThread *t, i32 len);
String *str_utf8(ClrThread *t, const char *s); String *str_utf8n(ClrThread *t, const char *s, i64 n); String *str_u16(ClrThread *t, const u16 *s, i32 n);
String *str_intern(ClrThread *t, String *s, bool add);
char *str_c(String *s);                                  // UTF-8, malloc
Array *arr_new(ClrThread *t, Class *acls, i64 n);
Array *arr_new_md(ClrThread *t, Class *acls, const i32 *len, const i32 *lo);
#define ARR(a, T) ((ALIAS(T) *)(a)->data)
void gc_collect(ClrThread *t);
void gc_root(void *slot);                                // ô chứa con trỏ sống mãi
void gc_leave(ClrThread *t); void gc_enter(ClrThread *t); // rời, trở lại mã .NET (chờ GC nếu đang chạy)
i64 gc_total(void); extern u32 gc_count;
u64 gch_new(Object *o, int kind); Object *gch_get(u64 h); void gch_set(u64 h, Object *o); void gch_free(u64 h); // kind: 0 weak, 1 weak track, 2 normal, 3 pinned
Object *gc_find(const void *p);                          // đối tượng chứa địa chỉ, NULL nếu không thuộc heap
void gc_thread_flush(ClrThread *t);
void gc_ephemerons(Array *a);

// ---- lõi ----
_Noreturn void clr_main(Cpu *c);                         // vào từ mscoree!_CorExeMain khi VIGIL_CLR=native
ClrThread *clr_attach(Cpu *c);
void mon_enter(ClrThread *t, Object *o); bool mon_try(ClrThread *t, Object *o, i32 ms); bool mon_exit(ClrThread *t, Object *o); bool mon_owned(ClrThread *t, Object *o);
i32 obj_hash(Object *o);
Object *type_object(ClrThread *t, Class *c); static inline Class *type_class(Object *o) { return o ? *(Class **)((u8 *)o + K.t_impl) : NULL; }
Object *method_object(ClrThread *t, Method *m, Class *refl); Object *field_object(ClrThread *t, Field *f, Class *refl);
Object *assembly_object(ClrThread *t, Image *im); Object *module_object(ClrThread *t, Image *im);
Object *dlg_new(ClrThread *t, Class *c, Object *target, Method *m);
void clr_exit(ClrThread *t, u32 code);
#define FLD(o, off, T) (*(ALIAS(T) *)((u8 *)(o) + (off)))
u32 fld_off(Class *c, const char *name);                 // lệch kể cả đầu đối tượng; chết nếu không có
void *static_addr(ClrThread *t, Field *f);
Object *attrs_object(ClrThread *t, Image *im, u32 coded_parent, Class *filter, bool data, Array **out); // thuộc tính tuỳ biến
bool attrs_defined(Image *im, u32 coded_parent, Class *filter);
Object *const_box(ClrThread *t, Image *im, u32 coded_parent, Class *as); // hằng trong bảng Constant

// ---- InternalCall ----
typedef struct { const char *name; ICall fn; } IcEnt;    // "Lớp::Tên" hoặc "Lớp::Tên(kiểu,kiểu)"
extern const IcEnt ic_core[], ic_refl[], ic_io[], ic_globe[], ic_native[], ic_com[], ic_marshal[], ic_sys[], ic_emit[], ic_remote[], ic_domain[], ic_perf[];
typedef struct Dom { struct Dom *next; int id; Object *ad, *setup; Array *data; char *name; bool dead, unloading; Class **k, **v; u32 n, mask; const char *dirs[8]; int ndirs; } Dom;
extern bool px_dom; bool dom_neutral(Class *c); Class *dom_class(Dom *d, Class *c); int dom_cur(void); Object *dom_ad(ClrThread *t);
static inline Class *dom_here(ClrThread *t, Class *c) { return unlikely(t && t->dom != NULL) && !c->shadow && dom_neutral(c) ? dom_class(t->dom, c) : c; }
extern bool px_mode; bool px_cbo(Class *c); bool px_same(ClrThread *t, Object *o, Object *x); bool px_mbr(Class *c); void px_scan(Image *im); Method *px_method(Method *g); bool px_has(ClrThread *t, Object *o, Class *to); Object *px_new(ClrThread *t, Class *c); Object *px_load(ClrThread *t, Object *o, Field *f, bool get); void px_store(ClrThread *t, Object *o, Field *f, Object *tmp); // clr_remote.c
ICall icall_find(Method *m);
char *mth_signame(Method *m, char *out, size_t cap);     // "Lớp::Tên(kiểu,...)"
#define IC(n) static void n(ClrThread *t __attribute__((unused)), u8 *a __attribute__((unused)), void *r __attribute__((unused)))
#define A(T, i) (*(ALIAS(T) *)(a + 8 * (i)))
#define RET(T, v) (*(ALIAS(T) *)r = (v))

// ---- mã Windows ----
typedef bool (*ClrHook)(ClrThread *t, u8 *a, void *r);   // chạy ở đầu một phương thức của thư viện; true: đã làm thay, r là kết quả (8 byte)
ClrHook com_hook(const Method *m);                       // clr_com.c
u64 native_stub(const char *dll, const char *name, ApiFn fn); // run.c
u64 call_native(ClrThread *t, u64 fn, int n, const u64 *a, bool keep_err); u64 vcall(ClrThread *t, u64 p, int slot, int n, const u64 *a);
u64 com_out(ClrThread *t, Object *o, Class *itf, u8 nt); Object *com_in(ClrThread *t, u64 p); void com_release(ClrThread *t, u64 p); u64 rcw_itf(ClrThread *t, Object *o, Class *itf); Object *ccw_object(u64 p); u32 itf_base(Class *c); // con trỏ COM: com_out đã AddRef, com_in không nhận quyền giữ
void var_out(ClrThread *t, Object *o, u8 *n); Object *var_in(ClrThread *t, const u8 *n); u64 sa_from(ClrThread *t, Array *a, u32 vt); Array *sa_to(ClrThread *t, u64 p, Class *want, u32 vt); void sa_back(ClrThread *t, u64 p, Array *a, u32 vt); void sa_free(ClrThread *t, u64 p); // VARIANT, SAFEARRAY
Class *disp_class(void); bool disp_ok(Object *o); bool cls_vis(Class *c); Class *def_itf(Class *c); void disp_table(u64 *v); u32 sa_vt(Class *e); _Noreturn void no_disp(ClrThread *t);
bool cls_is_com(Class *c); bool com_has(ClrThread *t, Object *o, Class *itf); Method *com_method(Method *decl); void com_ctor(ClrThread *t, u8 *a, void *r); void com_cls_call(ClrThread *t, u8 *a, void *r); // COM: clr_native.c
void pinvoke_prepare(ClrThread *t, Method *m);           // đặt m->icall
u64 win(ClrThread *t, const char *dll, const char *fn, int n, const u64 *arg); // gọi API Windows từ C, cất GetLastError vào t->last_err
#define WIN(dll, fn, ...) win(t, dll, #fn, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
u32 marsh_size(Class *c, u32 *align);
void marsh_to_native(ClrThread *t, Class *c, const u8 *val, u8 *nat); void marsh_from_native(ClrThread *t, Class *c, const u8 *nat, u8 *val); void marsh_free(ClrThread *t, Class *c, u8 *nat);
u64 dlg_to_native(ClrThread *t, Object *d); Object *dlg_from_native(ClrThread *t, u64 fn, Class *c);
const char *image_resource(Image *im, const char *name, const u8 **p, u32 *n); // NULL: không có
bool dyn_owns(Image *im, u32 tok);                       // token do Reflection.Emit cấp
Class *dyn_class(Image *im, u32 tok, const GCtx *g); Method *dyn_method(Image *im, u32 tok, const GCtx *g); Field *dyn_field(Image *im, u32 tok, const GCtx *g); String *dyn_string(Image *im, u32 tok);
u32 dyn_mtok(Image *im, u32 row); u32 dyn_utok(Image *im, u32 tok); bool dyn_norun(Image *im); Image *dyn_home(Image *im);
const u8 *dyn_vasig(Image *im, u32 tok); u32 sig_extra(Image *im, u32 tok, const GCtx *g, Class **out, u32 max);
int dyn_kind(Image *im, u32 tok); const u8 *dyn_sig(Image *im, u32 tok); const u8 *dyn_locals(Image *im); bool dyn_unmade(Image *im, u32 row); u32 dyn_list_end(Image *im, u32 row, int col); const u8 *dyn_rva(Image *im, u32 rva); const char *dyn_attr_class(Image *im, u32 row, const char **ns);
Class *type_by_name(ClrThread *t, const char *name, Image *asker, bool icase, bool loads);
void asm_fullname(Image *im, char *out, size_t cap);

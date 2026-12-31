// Direct3D 12 của chương trình 32 bit: chữ ký từng hàm, đổi bố cục struct lồng nhau, và vùng Map mà mã 32 bit ghi thẳng được.
// Chữ ký theo quy ước ở đầu nt_wow.c, thêm:
//   kXn  con trỏ tới struct, mảng loại X do arg12() đổi. n: ô 4 byte giữ số phần tử (this là ô 0), 0 nếu không dùng
//   I##  con trỏ nhận ID3DBlob     U##  IUnknown đưa vào     @x  hook12()
// Mọi đời của một giao diện dùng chung một bảng hàm, nên QueryInterface sang đời khác trả đúng con trỏ cũ như Windows.
#include "nt_wow.h"
#define PTR(T, v) ((T *)(u64)(v))
#define LEN(a) (sizeof(a) / sizeof *(a))

#define OBJ "sippJ1", "sip", "sip", "sipppp@P", "sippip", "sippU##", "sipp"
#define CHILD OBJ, "sippJ1"
#define SESSION "sippJ1"
static const char *const m_device[] = { OBJ, "sip", "sipppJ2", "sipipJ2", "sipkG0pJ2", "sipkC0pJ2", "sipiipppJ5", "sipipi@4", "sipppJ2", "sipi", "sipipipJ4",
    "sippi", "sipppi", "sippppi", "sipppi", "sipppi", "sippi", "sipikh1pikh4pi", "sipiiii", "spppiip", "spppii", "sippipippJ6", "sipppJ2",
    "sippqpippJ6", "sippippJ4", "sipppipP", "sipppJ2", "sippiP", "sipiko1", "sipiko1", "sipqipJ3", "sip", "sippiiqpppp", "sipppJ2", "sipi", "sipkI0ppJ3", "sippppppip", "sppp",
    "sippipJ3", "sipko3piip", "sipiko1p", // 1
    "sipkS0pJ2", // 2
    "sipppJ2", "sipppJ2", "sipiiko2pq", // 3
    "sipiiipJ4", "sipppJ2", "sippipipppJ7", "sippppJ3", "sippipppJ5", "spppiipp", // 4
    "sipppJ2", "sip", "sippp", "sippippp", "sippipipJ5", "sipppJ2", "sippp", "sipip", // 5
    "sipiipp", "sippppJ3", "sipppJ2", // 6, 7
    "spppiipp", "sippipipppJ7", "sippqpippJ6", "sipppi", "sippiiqpppp", // 8
    "sipppJ2", "sipii", "sippppJ3", // 9
    "sippipippippJ9", "sippqpipippJ8", "sippippippJ7", // 10
    "sippi", "spppiippko3p", "sippipJ3", "sipipippJ5" }; // 11..14
static const char *const m_queue[] = { CHILD, "sippipppipppi", "sippppppi", "sipiko1@2", "sipipi", "sipipi", "sip", "sippq@2", "sippq", "sipp", "sippp", "sppp" };
static const char *const m_alloc[] = { CHILD, "sip" };
static const char *const m_fence[] = { CHILD, "sqp@8", "sipqp@/", "sipq", "sip" };
static const char *const m_heap[] = { CHILD, "sppp", SESSION };
static const char *const m_res[] = { "sippJ1", "sip", "sip@9", "sipppp@P", "sippip", "sippU##", "sipp", "sippJ1", "sipikR0p@0", "sipikR0@1", "sppp", "sqp", "sipippii", "sippiiip", "sippp", SESSION, "sppp" };
static const char *const m_dheap[] = { CHILD, "sppp", "sppp@3", "sppp" };
static const char *const m_child[] = { CHILD };
static const char *const m_pso[] = { CHILD, "sipI##", "sippJ1" };
static const char *const m_lib[] = { CHILD, "sippp", "sippkG0pJ3", "sippkC0pJ3", "sip", "sippi", "sippkS0pJ3" };
static const char *const m_deser[] = { "sippJ1", "sip", "sip@9", "spp@5" };
static const char *const m_vdeser[] = { "sippJ1", "sip", "sip@9", "sipip@6", "spp@7" };
static const char *const m_list[] = { CHILD, "sip", "sip", "sippp", "sipp", "sipiiii", "sipiiiii", "sipiii", "sippqpqq", "sipkT0iiikT0p", "sippp", "sipppppqi", "sippipii", "sipi", "sipip", "sipip",
    "sipp", "sipi", "sipp", "sipikB1", "sipp", "sipiko1", "sipp", "sipp", "sipiq", "sipiq", "sipiii", "sipiii", "sipiipi", "sipiipi", "sipiq", "sipiq", "sipiq", "sipiq", "sipiq", "sipiq",
    "sipp", "sipiip", "sipiip", "sipikr0ikz0", "sipiifiip", "sipipip", "sipqippip", "sipqippip", "sippkD0", "sippii", "sippii", "sippiiipq", "sippqi", "sipipi", "sipipi", "sip", "sippipqpq",
    "sippqpqiko7p", "sippqpqiko7p", "sipff", "sipiip", "sippiiipipii", "sipi", // 1
    "sipipp", "sipp", // 2, 3
    "sipikA1kE0i", "sip", "sipppi", "sipppi", "sippip", "sippip", "sipqqi", "sipp", "sipp", // 4
    "sipip", "sipp", "sipiii", // 5, 6
    "sipikV1", "sipii", "sipfff", "sipi", "sipp", "sipp" }; // 7..10
static const char *const m_dred[] = { "sippJ1", "sip", "sip", "sipi", "sipi", "sipi", "sipi", "sipi" };
static const char *const m_dred_data[] = { "sippJ1", "sip", "sip", "sipP", "sipP", "sipP", "sipP", "sipP", "sip" }; // engine chưa ghi vết: chỉ trả NULL
static const char *const m_sdk[] = { "sippJ1", "sip", "sip", "sipip" };
static const char *const m_object[] = { OBJ };

typedef struct { const char *name; const char *const *m; int n; } Fam;
#define FAM(n, t) { "ID3D12" n, t, (int)LEN(t) }
enum { F_OBJECT, F_CHILD, F_PAGEABLE, F_DEVICE, F_QUEUE, F_ALLOC, F_LIST, F_FENCE, F_HEAP, F_RES, F_DHEAP, F_QHEAP, F_ROOT, F_PSO, F_SIG, F_LIB, F_DESER, F_VDESER, F_DRED, F_DRED_DATA, F_SDK, F_N };
static const Fam fams[F_N] = { // tên trùng tên mà nt_d3d12.c đặt cho bảng hàm: từ đối tượng lần ra loại của nó
    [F_OBJECT] = FAM("Object", m_object), [F_CHILD] = FAM("DeviceChild", m_child), [F_PAGEABLE] = FAM("Pageable", m_child), [F_DEVICE] = FAM("Device", m_device), [F_QUEUE] = FAM("CommandQueue", m_queue),
    [F_ALLOC] = FAM("CommandAllocator", m_alloc), [F_LIST] = FAM("GraphicsCommandList", m_list), [F_FENCE] = FAM("Fence", m_fence), [F_HEAP] = FAM("Heap", m_heap), [F_RES] = FAM("Resource", m_res),
    [F_DHEAP] = FAM("DescriptorHeap", m_dheap), [F_QHEAP] = FAM("QueryHeap", m_child), [F_ROOT] = FAM("RootSignature", m_child), [F_PSO] = FAM("PipelineState", m_pso), [F_SIG] = FAM("CommandSignature", m_child),
    [F_LIB] = FAM("PipelineLibrary", m_lib), [F_DESER] = FAM("RootSignatureDeserializer", m_deser), [F_VDESER] = FAM("VersionedRootSignatureDeserializer", m_vdeser),
    [F_DRED] = FAM("DeviceRemovedExtendedDataSettings", m_dred), [F_DRED_DATA] = FAM("DeviceRemovedExtendedData", m_dred_data), [F_SDK] = FAM("SDKConfiguration", m_sdk) };
_Static_assert((int)F_N == (int)WOW12_IFACES, "số giao diện");
static WowIface faces[F_N];
static const char *sigs[F_N][96];
static pthread_once_t faces_once = PTHREAD_ONCE_INIT;
static const char *patch(const char *s) { // điền số giao diện vào I##, U##
    static const char dig[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    if (!strchr(s, '#')) return s;
    char *t = strdup(s); if (!t) die("hết bộ nhớ");
    for (char *q = t; (q = strchr(q, '#')); q += 2) { u32 k = wow_iface_named(q[-1] == 'I' ? "ID3D10Blob" : "IUnknown"); q[0] = dig[k / 62]; q[1] = dig[k % 62]; }
    return t;
}
static void faces_make(void) {
    for (int f = 0; f < F_N; f++) {
        faces[f].name = fams[f].name; faces[f].count = (u16)fams[f].n;
        for (int k = 0; k < fams[f].n; k++) sigs[f][k] = patch(fams[f].m[k]);
    }
}
const WowIface *wow12_iface(u32 k) { pthread_once(&faces_once, faces_make); return k < F_N ? &faces[k] : NULL; }
const char *wow12_sig(u32 k, int slot) { pthread_once(&faces_once, faces_make); return sigs[k][slot]; }
int wow12_kind(u64 real) { // (com_vtable cắt tên ở 39 chữ) đối tượng của nt_d3d12.c thuộc giao diện nào, -1 nếu không phải. Ô đầu của mọi bảng hàm engine là cửa API mang tên bảng
    extern bool native_label(u32, char *, size_t);
    u32 k; char n[96];
    if ((real & 7) || !real) return -1;
    const u64 *vt = *PTR(const u64 *, real);
    if (!vt || !wow_is_stub(vt[0], &k) || !native_label(k, n, sizeof n) || strncmp(n, "ID3D12", 6)) return -1;
    size_t len = strcspn(n, ".!");
    for (int f = 0; f < F_N; f++) if (!strncmp(fams[f].name, n, len) && (!fams[f].name[len] || len >= 39)) return f;
    return -1;
}

const char *wow12_export(const char *name) {
    static const struct { const char *name, *sig; } t[] = {
        { "D3D12CreateDevice", "sipipJ2" }, { "D3D12GetDebugInterface", "sipJ0" }, { "D3D12GetInterface", "sippJ1" }, { "D3D12EnableExperimentalFeatures", "siippp" },
        { "D3D12SerializeRootSignature", "sikQ0iI##I##" }, { "D3D12SerializeVersionedRootSignature", "sikW0I##I##" },
        { "D3D12CreateRootSignatureDeserializer", "sipipJ2" }, { "D3D12CreateVersionedRootSignatureDeserializer", "sipipJ2" } };
    extern void dvk_low_maps(void); static const char *done[LEN(t)];
    dvk_low_maps();
    for (size_t k = 0; k < LEN(t); k++) if (!strcmp(t[k].name, name)) { if (!done[k]) done[k] = patch(t[k].sig); return done[k]; }
    return NULL;
}

// ======== đổi struct ========
enum { MOST = 4096 }; // số phần tử quá mức này thì engine đằng nào cũng từ chối
typedef struct { u8 *at; size_t need; } Room; // at NULL: mới đo
static void *take(Room *r, size_t n) { n = (n + 7) & ~(size_t)7; void *p = r->at; if (p) r->at += n; r->need += n; return p; }
static void put64(u8 *o, u64 v) { memcpy(o, &v, 8); }
static void put_code(u8 *o, const u32 *q) { put64(o, q[0]); put64(o + 8, q[1]); }
static void put_input(u8 *o, const u32 *q, Room *r) { // D3D12_INPUT_LAYOUT_DESC
    u32 n = q[1] < MOST ? q[1] : MOST; const u32 *e = PTR(u32, q[0]); u8 *t = e && n ? take(r, 32ul * n) : NULL;
    if (!o) return;
    put64(o, (u64)t); memcpy(o + 8, &n, 4);
    for (u32 k = 0; t && k < n; k++, e += 7) { put64(t + 32 * k, e[0]); memcpy(t + 32 * k + 8, e + 1, 24); }
}
static void put_stream_out(u8 *o, const u32 *q, Room *r) { // D3D12_STREAM_OUTPUT_DESC
    u32 n = q[1] < MOST ? q[1] : MOST; const u32 *e = PTR(u32, q[0]); u8 *t = e && n ? take(r, 24ul * n) : NULL;
    if (!o) return;
    put64(o, (u64)t); memcpy(o + 8, &n, 4); put64(o + 16, q[2]); memcpy(o + 24, q + 3, 8);
    for (u32 k = 0; t && k < n; k++, e += 4) { memcpy(t + 24 * k, e, 4); put64(t + 24 * k + 8, e[1]); memcpy(t + 24 * k + 16, e + 2, 8); }
}
static void *graphics(const u32 *q, Room *r) {
    u8 *o = take(r, 656), *b = o; const u8 *p = (const u8 *)q;
    if (o) {
        put64(o, wow_ptr64(q[0]));
        for (int k = 0; k < 5; k++) put_code(o + 8 + 16 * k, q + 1 + 2 * k);
        memcpy(o + 120, p + 64, 428);                     // BlendState .. DepthStencilState: chỉ có số 4 byte
        memcpy(o + 568, p + 500, 60);                     // IBStripCutValue .. NodeMask
        put_code(o + 632, q + 140); memcpy(o + 648, p + 568, 4);
        o += 88;
    }
    put_stream_out(o, q + 11, r);
    put_input(b ? b + 552 : NULL, q + 123, r);
    return b;
}
static void *compute(const u32 *q, Room *r) {
    u8 *o = take(r, 56);
    if (o) { put64(o, wow_ptr64(q[0])); put_code(o + 8, q + 1); memcpy(o + 24, q + 3, 4); put_code(o + 32, q + 4); memcpy(o + 48, q + 6, 4); }
    return o;
}
enum { SUB_PLAIN, SUB_OBJECT, SUB_CODE, SUB_SO, SUB_INPUT, SUB_VIEWS };
static const struct { u16 size; u8 kind; } subs[] = { // từng mảnh của D3D12_PIPELINE_STATE_STREAM_DESC, cỡ bên 32 bit
    { 4, SUB_OBJECT }, { 8, SUB_CODE }, { 8, SUB_CODE }, { 8, SUB_CODE }, { 8, SUB_CODE }, { 8, SUB_CODE }, { 8, SUB_CODE }, { 20, SUB_SO }, { 328, 0 }, { 4, 0 }, { 44, 0 }, { 52, 0 }, { 8, SUB_INPUT }, { 4, 0 }, { 4, 0 },
    { 36, 0 }, { 4, 0 }, { 8, 0 }, { 4, 0 }, { 8, SUB_CODE }, { 4, 0 }, { 56, 0 }, { 12, SUB_VIEWS }, { 0, 0 }, { 8, SUB_CODE }, { 8, SUB_CODE }, { 60, 0 }, { 44, 0 }, { 40, 0 }, { 4, 0 } };
static const u8 sub64[] = { [SUB_OBJECT] = 8, [SUB_CODE] = 16, [SUB_SO] = 32, [SUB_INPUT] = 16, [SUB_VIEWS] = 24 };
static void *stream(const u32 *q, Room *r) { // mảnh canh theo cỡ con trỏ: 4 ở đây, 8 trong engine
    u32 n = q[0]; const u8 *p = PTR(u8, q[1]);
    u8 *head = take(r, 16), *o = take(r, p ? 3ul * n + 400 : 0), *b = o;
    if (!p) { if (head) put64(head, n); return head; }
    for (u32 at = 0; at + 4 <= n; ) {
        u32 t; memcpy(&t, p + at, 4);
        if (o) memcpy(o, &t, 4);
        if (t >= LEN(subs) || !subs[t].size || n - at <= 4) { if (o) o += 4; break; } // loại lạ hay chỉ có số loại: đưa nguyên cho engine từ chối. Mảnh cuối thiếu đuôi thì Windows vẫn đọc trọn
        const u32 *v = (const u32 *)(const void *)(p + at + 4); u8 *d = o ? subs[t].kind ? o + 8 : o + 4 : NULL; u32 z = subs[t].kind ? 8u + sub64[subs[t].kind] : 4u + subs[t].size;
        switch (subs[t].kind) {
        case SUB_OBJECT: if (d) put64(d, wow_ptr64(v[0])); break;
        case SUB_CODE: if (d) put_code(d, v); break;
        case SUB_SO: put_stream_out(d, v, r); break;
        case SUB_INPUT: put_input(d, v, r); break;
        case SUB_VIEWS: if (d) { memcpy(d, v, 4); put64(d + 8, v[1]); memcpy(d + 16, v + 2, 4); } break;
        default: if (d) memcpy(d, v, subs[t].size);
        }
        if (o) o += (z + 7) & ~7u;
        at += 4 + subs[t].size;
    }
    if (head) { put64(head, (u64)(o - b)); put64(head + 8, (u64)b); }
    return head;
}
static void root_params(u8 *o, const u32 *q, Room *r) { // D3D12_ROOT_SIGNATURE_DESC mọi đời: khoảng và sampler có cùng bố cục hai bên
    u32 n = q[0] < MOST ? q[0] : MOST; const u32 *e = PTR(u32, q[1]); u8 *t = e && n ? take(r, 32ul * n) : NULL;
    if (!o) return;
    memcpy(o, &n, 4); put64(o + 8, (u64)t); memcpy(o + 16, q + 2, 4); put64(o + 24, q[3]); memcpy(o + 32, q + 4, 4);
    for (u32 k = 0; t && k < n; k++, e += 5, t += 32) {
        memcpy(t, e, 4); memcpy(t + 24, e + 4, 4);
        if (!e[0]) { memcpy(t + 8, e + 1, 4); put64(t + 16, e[2]); } else memcpy(t + 8, e + 1, 12);
    }
}
static u32 at_most(u32 n) { return n < 1u << 20 ? n : 1u << 20; }
static void end_access(u8 *o, const u32 *q) { // D3D12_RENDER_PASS_ENDING_ACCESS: 32 byte thành 56
    memcpy(o, q, 4);
    if (q[0] == 2) { put64(o + 8, wow_ptr64(q[1])); put64(o + 16, wow_ptr64(q[2])); memcpy(o + 24, q + 3, 4); put64(o + 32, q[4]); memcpy(o + 40, q + 5, 12); }
    else memcpy(o + 8, q + 1, 8);
}
static void *barrier_groups(const u32 *q, u32 n, Room *r) { // D3D12_BARRIER_GROUP
    u8 *o = take(r, 16ul * n), *b = o;
    for (u32 k = 0; k < n; k++, q += 3) {
        u32 type = q[0], c = at_most(q[1]); const u32 *e = PTR(u32, q[2]); u8 *t = NULL;
        if (type == 1 || type == 2) t = take(r, (type == 1 ? 64ul : 40ul) * c);
        if (!o) continue;
        memcpy(o, q, 8); put64(o + 8, type == 1 || type == 2 ? (u64)t : q[2]); o += 16;
        for (u32 j = 0; t && j < c; j++) {
            if (type == 1) { memcpy(t, e, 24); put64(t + 24, wow_ptr64(e[6])); memcpy(t + 32, e + 7, 28); t += 64; e += 14; }
            else { memcpy(t, e, 16); put64(t + 16, wow_ptr64(e[4])); memcpy(t + 24, e + 6, 16); t += 40; e += 10; }
        }
    }
    return b;
}
static void *convert(char kind, u32 n, const u32 *q, Room *r) {
    u8 *o, *b; n = at_most(n);
    switch (kind) {
    case 'G': return graphics(q, r);
    case 'C': return compute(q, r);
    case 'S': return stream(q, r);
    case 'Q': o = take(r, 40); root_params(o, q, r); return o;
    case 'W': o = take(r, 48); if (o) memcpy(o, q, 4); root_params(o ? o + 8 : NULL, q + 1, r); return o;
    case 'I': if ((o = take(r, 24))) { memcpy(o, q, 8); put64(o + 8, q[2]); memcpy(o + 16, q + 3, 4); } return o; // COMMAND_SIGNATURE_DESC
    case 'D': if ((o = take(r, 24))) { memcpy(o, q, 4); put64(o + 8, q[1]); memcpy(o + 16, q + 2, 8); } return o; // DISCARD_REGION
    case 'R': if ((o = take(r, 16))) put_code(o, q); return o; // RANGE
    case 'T': if ((o = take(r, 48))) { put64(o, wow_ptr64(q[0])); memcpy(o + 8, q + 1, 4); memcpy(o + 16, q + 2, q[1] ? 32 : 4); } return o; // TEXTURE_COPY_LOCATION
    case 'h': case 'r': case 'z': if ((b = o = take(r, 8ul * n))) for (u32 k = 0; k < n; k++) put64(o + 8 * k, q[k]); return b; // CPU_DESCRIPTOR_HANDLE
    case 'o': if ((b = o = take(r, 8ul * n))) for (u32 k = 0; k < n; k++) put64(o + 8 * k, wow_ptr64(q[k])); return b;
    case 'B': // RESOURCE_BARRIER
        if ((b = o = take(r, 32ul * n))) for (u32 k = 0; k < n; k++, o += 32, q += 6) {
            memcpy(o, q, 8); put64(o + 8, wow_ptr64(q[2]));
            if (q[0] == 1) put64(o + 16, wow_ptr64(q[3])); else if (!q[0]) memcpy(o + 16, q + 3, 12);
        }
        return b;
    case 'A': // RENDER_PASS_RENDER_TARGET_DESC
        if ((b = o = take(r, 88ul * n))) for (u32 k = 0; k < n; k++, o += 88, q += 15) { put64(o, q[0]); memcpy(o + 8, q + 1, 24); end_access(o + 32, q + 7); }
        return b;
    case 'E': if ((o = take(r, 168))) { put64(o, q[0]); memcpy(o + 8, q + 1, 48); end_access(o + 56, q + 13); end_access(o + 112, q + 21); } return o; // RENDER_PASS_DEPTH_STENCIL_DESC
    case 'V': return barrier_groups(q, n, r);
    }
    die("nt_wow_d3d12: không có loại struct '%c'", kind);
}
// s: kiểu và ô giữ số phần tử. small: chỗ sẵn trên ngăn xếp, đủ thì khỏi xin bộ nhớ. Kết quả khác small thì bên gọi phải free
void *wow12_arg(const char *s, u32 at, const u32 *a, void *small, size_t room) {
    if (!at) return NULL;
    const u32 *q = PTR(u32, at); Room r = { 0 };
    u32 n = s[0] == 'r' ? a[3] ? a[1] != 0 : a[1] : s[0] == 'z' ? 1 : a[s[1] - '0']; // OMSetRenderTargets: một handle cho cả dải, hay mỗi đích một handle
    convert(s[0], n, q, &r);
    size_t need = r.need ? r.need : 8;
    u8 *p = need <= room ? small : malloc(need);
    if (!p) die("hết bộ nhớ");
    memset(p, 0, need); r = (Room){ .at = p };
    convert(s[0], n, q, &r);
    return p;
}

// ======== vùng Map ========
// Driver đặt được vùng ánh xạ dưới 2 GB thì mã 32 bit ghi thẳng. Không thì nó cầm một bản ở vùng thấp suốt đời tài nguyên. Direct3D 12 cho Map một lần rồi ghi mãi,
// nên bản này được đẩy lên trước mỗi lần nộp lệnh, và lấy về khi Map hay khi fence đã tiến.
typedef struct { u8 *low, *high; size_t size; int users, maps; bool up; } Area; // hai tài nguyên đặt chồng lên nhau trong một heap thì dùng chung
typedef struct Low { struct Low *next; u64 res; Area *a; int maps; } Low;
static Low *lows; static _Atomic int low_n; static pthread_mutex_t low_mu = PTHREAD_MUTEX_INITIALIZER;
typedef struct Desc32 { struct Desc32 *next; u64 owner, from; u32 low; } Desc32; // mô tả root signature đã đổi, sống cùng bộ đọc của nó
static Desc32 *descs;
static u64 vcall(Cpu *c, u64 o, int slot, int n, const u64 *v) { return wow_engine_at(c, (*PTR(u64 *, o))[slot], n, v); }
static void push_up(const Area *l) { // chỉ ghi đoạn khác: vùng đích có thể là bộ nhớ không đệm
    for (size_t at = 0; at < l->size; at += 256) { size_t n = l->size - at < 256 ? l->size - at : 256; if (memcmp(l->high + at, l->low + at, n)) memcpy(l->high + at, l->low + at, n); }
}
static void sync_lows(bool up) {
    if (!atomic_load_explicit(&low_n, memory_order_relaxed)) return;
    pthread_mutex_lock(&low_mu);
    for (Low *l = lows; l; l = l->next) if (l->maps && l->a->up == up) { if (up) push_up(l->a); else memcpy(l->a->low, l->a->high, l->a->size); }
    pthread_mutex_unlock(&low_mu);
}
void wow12_fence(void);
void wow12_fence(void) { sync_lows(false); }
static void low_drop(Low *l) { Area *a = l->a; a->maps -= l->maps; if (!--a->users) { munmap(a->low, (a->size + 65535) & ~65535ul); free(a); } free(l); atomic_fetch_sub(&low_n, 1); }
static Area *area_of(u8 *high, size_t size, bool up) { // đang giữ low_mu
    for (Low *l = lows; l; l = l->next) if (high >= l->a->high && (size_t)(high - l->a->high) < l->a->size && size <= l->a->size - (size_t)(high - l->a->high)) { l->a->users++; return l->a; }
    Area *a = calloc(1, sizeof *a); void *p = a ? wow_mmap(size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0) : MAP_FAILED;
    if (p == MAP_FAILED) { free(a); return NULL; }
    *a = (Area){ p, high, size, 1, 0, up };
    return a;
}
static u32 low_of(Cpu *c, u64 res, u64 high) {
    _Alignas(8) u8 d[72] = { 0 }; u32 hp[5] = { 0 }; u64 size; u8 *at = PTR(u8, high);
    vcall(c, res, 10, 2, (u64[]){ res, (u64)d }); vcall(c, res, 14, 3, (u64[]){ res, (u64)hp, 0 }); memcpy(&size, d + 16, 8);
    if (*(u32 *)(void *)d != 1) return wow_ptr32(high);
    pthread_mutex_lock(&low_mu);
    Low **p = &lows, *l;
    while ((l = *p) && l->res != res) p = &l->next;
    if (l && (at < l->a->high || (size_t)(at - l->a->high) >= l->a->size || size > l->a->size - (size_t)(at - l->a->high))) { *p = l->next; low_drop(l); l = NULL; } // địa chỉ của một tài nguyên đã hủy được dùng lại
    if (!l && (l = calloc(1, sizeof *l))) {
        if (!(l->a = area_of(at, size, hp[0] == 2 || (hp[0] == 4 && hp[1] == 2)))) { free(l); l = NULL; }
        else { l->res = res; l->next = lows; lows = l; atomic_fetch_add(&low_n, 1); }
    }
    u32 r = 0;
    if (l) { l->maps++; if (!l->a->maps++ || !l->a->up) memcpy(l->a->low, l->a->high, l->a->size); r = (u32)(u64)(l->a->low + (at - l->a->high)); }
    pthread_mutex_unlock(&low_mu);
    return r;
}
static void low_unmap(u64 res, const u32 *wrote) { // wrote: đoạn đã ghi, rỗng thì không có gì để chép
    if (!atomic_load_explicit(&low_n, memory_order_relaxed)) return;
    pthread_mutex_lock(&low_mu);
    for (Low *l = lows; l; l = l->next) if (l->res == res && l->maps) { if (l->a->up || !wrote || wrote[1] > wrote[0]) push_up(l->a); l->maps--; l->a->maps--; break; }
    pthread_mutex_unlock(&low_mu);
}
static void forget(u64 o) { // đối tượng đã hết đời
    pthread_mutex_lock(&low_mu);
    for (Low **p = &lows, *l; (l = *p); p = &l->next) if (l->res == o) { *p = l->next; low_drop(l); break; }
    for (Desc32 **p = &descs, *d; (d = *p); ) if (d->owner == o) { *p = d->next; wow_free(PTR(void, d->low)); free(d); } else p = &d->next;
    pthread_mutex_unlock(&low_mu);
}
static u32 desc_low(u64 owner, u64 at, bool versioned) { // D3D12_(VERSIONED_)ROOT_SIGNATURE_DESC của engine xuống bố cục 32 bit
    if (!at) return 0;
    pthread_mutex_lock(&low_mu);
    Desc32 *d = descs;
    while (d && (d->owner != owner || d->from != at)) d = d->next;
    if (!d) {
        const u8 *v = PTR(u8, at) + (versioned ? 8 : 0); u32 np, *o; u64 p, s; memcpy(&np, v, 4); memcpy(&p, v + 8, 8); memcpy(&s, v + 24, 8);
        o = wow_calloc(1, 24 + 20ul * np); d = calloc(1, sizeof *d); if (!o || !d) die("hết bộ nhớ");
        o[0] = versioned ? *PTR(u32, at) : 0; u32 *h = o + 1, *e = o + 6; const u8 *q = PTR(u8, p);
        h[0] = np; h[1] = np ? (u32)(u64)e : 0; memcpy(h + 2, v + 16, 4); h[3] = wow_ptr32(s); memcpy(h + 4, v + 32, 4);
        for (u32 k = 0; k < np; k++, q += 32, e += 5) { memcpy(e, q, 4); memcpy(e + 4, q + 24, 4); if (!e[0]) { u64 r; memcpy(&r, q + 16, 8); memcpy(e + 1, q + 8, 4); e[2] = wow_ptr32(r); } else memcpy(e + 1, q + 8, 12); }
        *d = (Desc32){ descs, owner, at, (u32)(u64)o }; descs = d;
    }
    pthread_mutex_unlock(&low_mu);
    return d->low + (versioned ? 0 : 4);
}
static u64 feature(Cpu *c, u64 o, int slot, const u32 *a) { // CheckFeatureSupport: ba câu hỏi có con trỏ trong struct
    u32 id = a[1], *q = PTR(u32, a[2]), z = a[3]; u64 t[8] = { 0 }, n = z; u8 *b = (u8 *)t; bool odd = id == 2 || id == 31 || id == 34;
    if (!q || !odd) {
        u64 r = vcall(c, o, slot, 4, (u64[]){ o, id, a[2], z });
        if (id == 6 && q && !(i32)r && q[0] > 31) q[0] = 31; // GPU_VIRTUAL_ADDRESS_SUPPORT: tiến trình 32 bit chỉ được 2 GB cho mỗi tài nguyên
        return r;
    }
    if (id == 2 && z == 12) { n = 24; memcpy(b, q, 4); t[1] = q[1]; memcpy(b + 16, q + 2, 4); }
    else if (id == 31 && z == 36) { n = 56; memcpy(b, q, 20); t[3] = q[5]; t[4] = q[6]; t[5] = q[7]; t[6] = q[8]; }
    else if (id == 34 && z == 12) { n = 16; memcpy(b, q, 8); t[1] = q[2]; }
    else n = 1; // sai cỡ: để engine từ chối
    u64 r = vcall(c, o, slot, 4, (u64[]){ o, id, (u64)b, n });
    if ((i32)r < 0 || n == 1) return r;
    if (id == 2) memcpy(q + 2, b + 16, 4); else if (id == 31) { q[6] = (u32)t[4]; q[8] = (u32)t[6]; } else memcpy(q, b, 8);
    return r;
}
bool wow12_hook(Cpu *c, char h, int slot, u32 *a, u64 *out) { // true: đã làm thay cả hàm
    u64 o = wow_ptr64(a[0]), t = 0;
    switch (h) {
    case '0': { // Map(ô con, đoạn đọc, void **)
        u64 range[2] = { 0 }, none = ~0ull; if (a[2]) { range[0] = PTR(u32, a[2])[0]; range[1] = PTR(u32, a[2])[1]; }
        t = none; *out = vcall(c, o, slot, 4, (u64[]){ o, a[1], a[2] ? (u64)range : 0, a[3] ? (u64)&t : 0 });
        if (!a[3] || t == none) return true;
        if ((i32)*out < 0 || !(t >> 31)) *PTR(u32, a[3]) = (u32)t;
        else if (!(*PTR(u32, a[3]) = low_of(c, o, t))) { vcall(c, o, slot + 1, 3, (u64[]){ o, a[1], 0 }); *out = 0x8007000Eu; }
        return true;
    }
    case '/': if (a[3]) return false; *out = vcall(c, o, slot, 3, (u64[]){ o, a[1] | (u64)a[2] << 32, 0 }); sync_lows(false); return true; // không có event: hàm tự chờ
    case '1': low_unmap(o, PTR(u32, a[2])); return false;
    case '2': sync_lows(true); return false;
    case '3': vcall(c, o, slot, 2, (u64[]){ o, (u64)&t }); if (t >> 32) die("descriptor heap nằm trên 4 GB"); *PTR(u32, a[1]) = (u32)t; *out = a[1]; return true;
    case '4': *out = feature(c, o, slot, a); return true;
    case '5': case '7': *out = desc_low(o, vcall(c, o, slot, 1, &o), h == '7'); return true;
    case '6': *out = vcall(c, o, slot, 3, (u64[]){ o, a[1], a[2] ? (u64)&t : 0 }); if (a[2]) *PTR(u32, a[2]) = (i32)*out < 0 ? 0 : desc_low(o, t, true); return true;
    case '8': { static _Atomic u64 seen; *out = vcall(c, o, slot, 1, &o); if (atomic_load_explicit(&low_n, memory_order_relaxed) && atomic_exchange(&seen, *out ^ o << 16) != (*out ^ o << 16)) sync_lows(false); return true; }
    case '9': // quên trước khi hủy hẳn, kẻo luồng khác vừa nhận lại đúng vùng nhớ đó
        if (atomic_load_explicit(&low_n, memory_order_relaxed)) { vcall(c, o, 1, 1, &o); if ((u32)vcall(c, o, 2, 1, &o) == 1) forget(o); }
        *out = vcall(c, o, slot, 1, &o); if (!(u32)*out) forget(o);
        return true;
    }
    return false;
}

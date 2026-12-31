// Ghép sau nt_d3dc.c: thư viện hàm lib_4_0/lib_5_0, in từng đoạn mã và các hàm ít dùng của d3dcompiler_47.
// Đoạn LIBH do engine tự ghi và tự đọc: số hàm, rồi với mỗi hàm {tên, số tham số, có trả về}. Tên nằm sau bảng.
static void lib_chunk(Buf *out) {
    u32 n = 0; for (int i = 0; i < cc->nf; i++) if (cc->funcs[i]->exported && cc->funcs[i]->body) { bool dup = false; for (int k = 0; k < i; k++) if (cc->funcs[k] == cc->funcs[i]) dup = true; n += !dup; }
    if (!n) { Tok z = { 0 }; err(&z, 3501, "library has no exported function"); }
    Buf names = { 0 }; buf_u32(out, n); for (int i = 0; i < cc->nf && n; i++) {
        Func *f = cc->funcs[i]; bool dup = !f->exported || !f->body; for (int k = 0; k < i; k++) if (cc->funcs[k] == f) dup = true;
        if (dup) continue;
        buf_u32(out, 4 + 12 * n + (u32)names.n); buf_u32(out, (u32)f->n); buf_u32(out, f->ret->k != K_VOID); buf_put(&names, f->name, strlen(f->name) + 1);
    }
    buf_put(out, names.s, names.n); free(names.s); align4(out);
}
typedef struct Lib Lib; typedef struct { u64 vt; Lib *l; u32 i; } LibFn;
struct Lib { u64 vt; _Atomic int ref; u32 ver; u8 *b; u32 len, n; LibFn none, fn[]; };
F(lf_desc) {
    LibFn *f = P(LibFn, 0); struct { u32 ver; const char *creator; u32 v[23], bits; u32 level; u64 need; const char *name; i32 params; u32 ret, vs9, ps9; } *d = P(void, 1); if (!d || f == &f->l->none) return E_FAIL;
    u32 e[3]; memcpy(e, f->l->b + 4 + 12 * f->i, 12); memset(d, 0, sizeof *d); d->ver = 0xfff00000u | f->l->ver; d->creator = "Vigil HLSL Shader Compiler 1.0"; d->level = f->l->ver >> 4 & 15 ? (f->l->ver >> 4 & 15) >= 5 ? 0xb000 : 0xa000 : 0; d->name = (const char *)f->l->b + e[0]; d->params = (i32)e[1]; d->ret = e[2]; return S_OK;
}
F(lf_fail) { (void)c; return E_FAIL; }
F(lf_null) { (void)c; return 0; }
F(lb_qi) { static const Guid me = { 0x54384f1b, 0x5b3e, 0x4bb7, { 0xae, 0x01, 0x60, 0xba, 0x30, 0x97, 0xcb, 0xb6 } }; void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; if (!P(Guid, 1) || (!guid_eq(P(Guid, 1), &iid_unk) && !guid_eq(P(Guid, 1), &me))) return E_NOINTERFACE; P(Lib, 0)->ref++; *o = P(Lib, 0); return S_OK; }
F(lb_add) { return (u32)++P(Lib, 0)->ref; }
F(lb_rel) { Lib *l = P(Lib, 0); int k = --l->ref; if (!k) { free(l->b); free(l); } return (u32)k; }
F(lb_desc) { struct { const char *creator; u32 flags, n; } *d = P(void, 1); if (!d) return E_FAIL; d->creator = "Vigil HLSL Shader Compiler 1.0"; d->flags = 0; d->n = P(Lib, 0)->n; return S_OK; }
F(lb_fn) { Lib *l = P(Lib, 0); return (u64)(U32(1) < l->n ? &l->fn[U32(1)] : &l->none); }
F(a_reflect_lib) {
    u32 l; void **o = P(void *, 3); static const Guid me = { 0x54384f1b, 0x5b3e, 0x4bb7, { 0xae, 0x01, 0x60, 0xba, 0x30, 0x97, 0xcb, 0xb6 } };
    if (wow_on) return E_NOTIMPL_; // bảng giao diện 32 bit chưa có ID3D11LibraryReflection
    if (!o) return E_INVALIDARG; *o = NULL; if (!dx_ok(P(u8, 0), arg(c, 1))) return INVALID_CALL; if (!P(Guid, 2) || !guid_eq(P(Guid, 2), &me)) return E_INVALIDARG;
    const u8 *p = part(P(u8, 0), arg(c, 1), "LIBH", &l); u32 n; if (!p || l < 8) return E_FAIL;
    memcpy(&n, p, 4); if (n > (l - 4) / 12) return E_FAIL; Lib *r = calloc(1, sizeof *r + n * sizeof(LibFn)); if (r) r->b = calloc(1, l + 1); if (!r || !r->b) { free(r); return E_OUTOFMEMORY; }
    memcpy(r->b, p, l); r->len = l; r->n = n; r->ref = 1; r->ver = 0x50; for (u32 i = 0; i < n; i++) { u32 at; memcpy(&at, p + 4 + 12 * i, 4); if (at >= l) { free(r->b); free(r); return E_FAIL; } }
    static const ApiFn f[] = { lb_qi, lb_add, lb_rel, lb_desc, lb_fn }, g[] = { lf_desc, lf_null, lf_null, lf_fail, lf_null, lf_fail, lf_null };
    r->vt = com_vtable("ID3D11LibraryReflection", f, COUNT(f)); u64 v = com_vtable("ID3D11FunctionReflection", g, COUNT(g)); r->none = (LibFn){ v, r, 0 }; for (u32 i = 0; i < n; i++) r->fn[i] = (LibFn){ v, r, i }; *o = r; return S_OK;
}
// Vị trí từng lệnh, tính từ đầu blob. Cờ 1: kể cả khai báo.
static bool inst_next(const u32 *w, u32 n, u32 *at, u32 *len, bool *run) { if (*at >= n) return false; u32 t = w[*at], op = t & 2047; *len = op == 53 ? (*at + 1 < n ? w[*at + 1] : 0) : t >> 24 & 127; *run = !(op == 53 || (op >= 88 && op <= 106) || (op >= 113 && op <= 116) || (op >= 143 && op <= 162) || op == 206); return *len && *len <= n - *at; }
F(a_offsets) {
    u32 l; const u8 *b = P(u8, 0), *p = part(b, arg(c, 1), "SHEXSHDR", &l); if (!p || l < 8) return p ? E_FAIL : INVALID_CALL;
    u32 n = l / 4, at = 2, len, seen = 0; u64 first = arg(c, 3), want = arg(c, 4), got = 0; bool run; u32 *w = malloc(l); if (!w) return E_OUTOFMEMORY; memcpy(w, p, n * 4ul); if (w[1] < n) n = w[1];
    for (; inst_next(w, n, &at, &len, &run); at += len) { if (!run && !(U32(2) & 1)) continue; if (seen >= first && got < want) { if (arg(c, 5)) { u64 off = (u64)(p - b) + at * 4ul; if (wow_on) P(u32, 5)[got] = (u32)off; else P(u64, 5)[got] = off; } got++; } seen++; }
    free(w); if (arg(c, 6)) { if (wow_on) *P(u32, 6) = seen; else *P(u64, 6) = seen; } return got == want ? S_OK : D3D_FALSE;
}
F(a_region) {
    Buf o = { 0 }; void **out = P(void *, 7); if (!out) return E_INVALIDARG; *out = NULL; size_t end = 0;
    if (!disassemble_at(P(u8, 0), arg(c, 1), &o, arg(c, 4), arg(c, 5), &end)) { free(o.s); return INVALID_CALL; }
    if (arg(c, 6)) *P(u64, 6) = end; buf_put(&o, "", 0); *out = blob_of(o.s, o.n + 1); return S_OK;
}
// Gói nhiều shader: định dạng riêng của engine, chỉ đọc lại được gói do chính nó tạo.
F(a_pack) {
    struct { const void *p; u64 n; } *s = P(void, 1); u32 n = U32(0); void **o = P(void *, 3); if (wow_on) return E_NOTIMPL_; if (!n || !s || !o || U32(2) > 1 || n > 1u << 20) return E_INVALIDARG;
    Buf b = { 0 }; *o = NULL; buf_put(&b, "VGSP", 4); buf_u32(&b, n); for (u32 i = 0; i < n; i++) buf_u32(&b, (u32)s[i].n); for (u32 i = 0; i < n; i++) buf_put(&b, s[i].p, s[i].n); *o = blob_of(b.s, b.n); return *o ? S_OK : E_OUTOFMEMORY;
}
F(a_unpack) {
    const u8 *b = P(u8, 0); u64 z = arg(c, 1); u32 n, want = U32(2), first = U32(3); void **o = P(void *, 6); if (wow_on) return E_NOTIMPL_; if (!b || !o || z < 8 || memcmp(b, "VGSP", 4)) return E_INVALIDARG;
    memcpy(&n, b + 4, 4); if (P(u32, 7)) *P(u32, 7) = n; if (n > (z - 8) / 4) return E_FAIL; for (u32 i = 0; i < want; i++) o[i] = NULL;
    for (u32 i = 0; i < want; i++) { u32 k = P(u32, 4) ? P(u32, 4)[i] : first + i, l = 0; if (k >= n) return E_INVALIDARG; u64 at = 8 + 4ull * n; for (u32 q = 0; q <= k; q++) { at += l; memcpy(&l, b + 8 + 4 * q, 4); } if (at + l > z) return E_FAIL; u32 hr = blob_dup(b + at, l, &o[i]); if (hr) return hr; }
    return S_OK;
}
// Ghép shader lúc chạy từ các hàm thư viện: chưa làm. Trả lỗi rõ ràng để chương trình đi đường biên dịch thường.
F(a_nolink1) { if (arg(c, 0) && !wow_on) *P(void *, 0) = NULL; return E_NOTIMPL_; }
F(a_nolink2) { if (arg(c, 1) && !wow_on) *P(void *, 1) = NULL; return E_NOTIMPL_; }
F(a_nolink3) { if (arg(c, 2) && !wow_on) *P(void *, 2) = NULL; return E_NOTIMPL_; }
#define SHADERLIB(d) { d, "D3DReflectLibrary", a_reflect_lib, NULL }, { d, "D3DGetTraceInstructionOffsets", a_offsets, NULL }, { d, "D3DDisassembleRegion", a_region, NULL }, { d, "D3DCompressShaders", a_pack, NULL }, { d, "D3DDecompressShaders", a_unpack, NULL }, \
    { d, "D3DCreateLinker", a_nolink1, NULL }, { d, "D3DCreateFunctionLinkingGraph", a_nolink2, NULL }, { d, "D3DLoadModule", a_nolink3, NULL }, { d, "D3DDisassemble10Effect", a_nolink3, NULL }

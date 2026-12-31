// Ghép sau nt_shaderlib.h: biên dịch tệp hiệu ứng fx_4_0/fx_4_1 của Direct3D 10 ra khối FX10 (nt_d3d10fx.c đọc lại).
// Khối: đầu 26 số, vùng tự do (tên, kiểu, giá trị, mã shader), rồi bảng biến và technique. Mọi chỉ số trỏ vào vùng tự do.
typedef struct FxVal { struct FxVal *next; const char *name, *str; Type *t; Expr *e; } FxVal;          // chú giải
typedef struct FxSh { const char *profile, *entry, *args, *so; u32 at, n; bool null; } FxSh;         // một shader chưa dịch
typedef struct FxSet { struct FxSet *next; int state, index, kind; u32 num[4], ty; int nn; const char *name, *ix; int k; FxSh *sh; const Tok *at; } FxSet; // kind như AssignmentType
typedef struct FxObj { struct FxObj *next; Var *v; int ot; FxSet **blk; const char **str; FxSh **sh; int count; } FxObj;
typedef struct FxPass { struct FxPass *next; const char *name; FxVal *ann; FxSet *set; } FxPass;
typedef struct FxTech { struct FxTech *next; const char *name; FxVal *ann; FxPass *pass; } FxTech;
struct Fx { FxObj *obj, **obj_end; FxTech *tech, **tech_end; Buf u, s; struct { const Type *t; u32 at; } seen[1024]; int nseen; };
enum { OT_STRING = 1, OT_BLEND, OT_DSS, OT_RAST, OT_PS, OT_VS, OT_GS, OT_GSSO, OT_TEX, OT_T1, OT_T1A, OT_T2, OT_T2A, OT_T2MS, OT_T2MSA, OT_T3, OT_CUBE, OT_CB, OT_RTV, OT_DSV, OT_SAMP, OT_BUF, OT_CUBEA };
enum { C_NUM, C_BOOL, C_FILL, C_CULL, C_WMASK, C_CMP, C_SOP, C_BLEND, C_BOP, C_FILTER, C_ADDR, C_OBJ, C_SH };
static const struct { const char *n; u8 id, cat; } fx_states[] = {
    { "RasterizerState", 0, C_OBJ }, { "DepthStencilState", 1, C_OBJ }, { "BlendState", 2, C_OBJ }, { "RenderTargetView", 3, C_OBJ }, { "DepthStencilView", 4, C_OBJ }, { "VertexShader", 6, C_SH }, { "PixelShader", 7, C_SH }, { "GeometryShader", 8, C_SH }, { "DS_StencilRef", 9, C_NUM }, { "AB_BlendFactor", 10, C_NUM }, { "AB_SampleMask", 11, C_NUM },
    { "FillMode", 12, C_FILL }, { "CullMode", 13, C_CULL }, { "FrontCounterClockwise", 14, C_BOOL }, { "DepthBias", 15, C_NUM }, { "DepthBiasClamp", 16, C_NUM }, { "SlopeScaledDepthBias", 17, C_NUM }, { "DepthClipEnable", 18, C_BOOL }, { "ScissorEnable", 19, C_BOOL }, { "MultisampleEnable", 20, C_BOOL }, { "AntialiasedLineEnable", 21, C_BOOL },
    { "DepthEnable", 22, C_BOOL }, { "DepthWriteMask", 23, C_WMASK }, { "DepthFunc", 24, C_CMP }, { "StencilEnable", 25, C_BOOL }, { "StencilReadMask", 26, C_NUM }, { "StencilWriteMask", 27, C_NUM }, { "FrontFaceStencilFail", 28, C_SOP }, { "FrontFaceStencilDepthFail", 29, C_SOP }, { "FrontFaceStencilPass", 30, C_SOP }, { "FrontFaceStencilFunc", 31, C_CMP }, { "BackFaceStencilFail", 32, C_SOP }, { "BackFaceStencilDepthFail", 33, C_SOP }, { "BackFaceStencilPass", 34, C_SOP }, { "BackFaceStencilFunc", 35, C_CMP },
    { "AlphaToCoverageEnable", 36, C_BOOL }, { "BlendEnable", 37, C_BOOL }, { "SrcBlend", 38, C_BLEND }, { "DestBlend", 39, C_BLEND }, { "BlendOp", 40, C_BOP }, { "SrcBlendAlpha", 41, C_BLEND }, { "DestBlendAlpha", 42, C_BLEND }, { "BlendOpAlpha", 43, C_BOP }, { "RenderTargetWriteMask", 44, C_NUM },
    { "Filter", 45, C_FILTER }, { "AddressU", 46, C_ADDR }, { "AddressV", 47, C_ADDR }, { "AddressW", 48, C_ADDR }, { "MipLODBias", 49, C_NUM }, { "MaxAnisotropy", 50, C_NUM }, { "ComparisonFunc", 51, C_CMP }, { "BorderColor", 52, C_NUM }, { "MinLOD", 53, C_NUM }, { "MaxLOD", 54, C_NUM }, { "Texture", 55, C_OBJ } };
static const struct { u8 cat; const char *n; u32 v; } fx_names[] = {
    { C_FILL, "WIREFRAME", 2 }, { C_FILL, "SOLID", 3 }, { C_CULL, "NONE", 1 }, { C_CULL, "FRONT", 2 }, { C_CULL, "BACK", 3 }, { C_WMASK, "ZERO", 0 }, { C_WMASK, "ALL", 1 },
    { C_CMP, "NEVER", 1 }, { C_CMP, "LESS", 2 }, { C_CMP, "EQUAL", 3 }, { C_CMP, "LESS_EQUAL", 4 }, { C_CMP, "GREATER", 5 }, { C_CMP, "NOT_EQUAL", 6 }, { C_CMP, "GREATER_EQUAL", 7 }, { C_CMP, "ALWAYS", 8 },
    { C_SOP, "KEEP", 1 }, { C_SOP, "ZERO", 2 }, { C_SOP, "REPLACE", 3 }, { C_SOP, "INCR_SAT", 4 }, { C_SOP, "DECR_SAT", 5 }, { C_SOP, "INVERT", 6 }, { C_SOP, "INCR", 7 }, { C_SOP, "DECR", 8 },
    { C_BLEND, "ZERO", 1 }, { C_BLEND, "ONE", 2 }, { C_BLEND, "SRC_COLOR", 3 }, { C_BLEND, "INV_SRC_COLOR", 4 }, { C_BLEND, "SRC_ALPHA", 5 }, { C_BLEND, "INV_SRC_ALPHA", 6 }, { C_BLEND, "DEST_ALPHA", 7 }, { C_BLEND, "INV_DEST_ALPHA", 8 }, { C_BLEND, "DEST_COLOR", 9 }, { C_BLEND, "INV_DEST_COLOR", 10 }, { C_BLEND, "SRC_ALPHA_SAT", 11 }, { C_BLEND, "BLEND_FACTOR", 14 }, { C_BLEND, "INV_BLEND_FACTOR", 15 }, { C_BLEND, "SRC1_COLOR", 16 }, { C_BLEND, "INV_SRC1_COLOR", 17 }, { C_BLEND, "SRC1_ALPHA", 18 }, { C_BLEND, "INV_SRC1_ALPHA", 19 },
    { C_BOP, "ADD", 1 }, { C_BOP, "SUBTRACT", 2 }, { C_BOP, "REV_SUBTRACT", 3 }, { C_BOP, "MIN", 4 }, { C_BOP, "MAX", 5 }, { C_ADDR, "WRAP", 1 }, { C_ADDR, "MIRROR", 2 }, { C_ADDR, "CLAMP", 3 }, { C_ADDR, "BORDER", 4 }, { C_ADDR, "MIRROR_ONCE", 5 },
    { C_FILTER, "MIN_MAG_MIP_POINT", 0 }, { C_FILTER, "MIN_MAG_POINT_MIP_LINEAR", 1 }, { C_FILTER, "MIN_POINT_MAG_LINEAR_MIP_POINT", 4 }, { C_FILTER, "MIN_POINT_MAG_MIP_LINEAR", 5 }, { C_FILTER, "MIN_LINEAR_MAG_MIP_POINT", 16 }, { C_FILTER, "MIN_LINEAR_MAG_POINT_MIP_LINEAR", 17 }, { C_FILTER, "MIN_MAG_LINEAR_MIP_POINT", 20 }, { C_FILTER, "MIN_MAG_MIP_LINEAR", 21 }, { C_FILTER, "ANISOTROPIC", 0x55 }, { C_FILTER, "TEXT_1BIT", 0x80000000u } };
static char *tok_str(void) { const Tok *t = tk(); if (t->k != TK_STR) unexpected(); cc->at++; return dupn(t->s + 1, t->n >= 2 ? (size_t)t->n - 2 : 0); }
static bool fx_is(const Tok *t, const char *s) { return t->k == TK_ID && (size_t)t->n == strlen(s) && ieq(t->s, s, (size_t)t->n); } // tên trạng thái không phân biệt hoa thường
static FxVal *fx_annot(void) { // <kiểu tên = giá trị; ...>
    FxVal *first = NULL, **tail = &first; if (!eat('<')) return NULL;
    while (!eat('>')) {
        FxVal *a = NEW(FxVal); if (fx_is(tk(), "string")) { cc->at++; a->name = ident(); need('='); a->str = tok_str(); }
        else { Mods m = { 0 }; mods(&m); Type *t = type_try(false); if (!t || t->k != K_NUM) unexpected(); a->name = ident(); a->t = dims(t, false); if (eat('=')) a->e = initializer(&a->t); }
        need(';'); *tail = a; tail = &a->next;
    }
    return first;
}
static FxSh *fx_shader(void) { // CompileShader(p, f(..)), compile p f(..), ConstructGSWithSO(.., ".."), NULL. Trả NULL khi là tên biến
    const Tok *t = tk(); FxSh *s;
    if (fx_is(t, "NULL")) { cc->at++; s = NEW(FxSh); s->null = true; return s; }
    if (fx_is(t, "ConstructGSWithSO")) { cc->at++; need('('); s = fx_shader(); if (!s) err(t, 3000, "stream output from a shader variable is not supported"); need(','); s->so = tok_str(); need(')'); return s; }
    bool call = fx_is(t, "CompileShader"); if (!call && !fx_is(t, "compile")) return NULL;
    cc->at++; if (call) need('('); s = NEW(FxSh); s->profile = ident(); if (call) need(','); s->entry = path_ident(); need('(');
    Buf b = { 0 }; for (int d = 1; ; cc->at++) { const Tok *x = tk(); if (x->k == TK_EOF) unexpected(); if (isp(x, '(')) d++; if (isp(x, ')') && !--d) break; buf_put(&b, x->s, (size_t)x->n); buf_str(&b, " "); }
    s->args = b.n ? dupn(b.s, b.n) : NULL; free(b.s); cc->at++; if (call) need(')'); return s;
}
static void fx_const(FxSet *s, int cat) { // hằng số, tên hằng, {a,b,c,d}
    bool br = eat('{');
    do {
        const Tok *t = tk(); u32 v[16]; int b = B_INT; bool hit = false;
        if (t->k == TK_ID && !isp(&t[1], '(')) {
            if (cat == C_BOOL || cat == C_NUM) { if (fx_is(t, "TRUE") || fx_is(t, "FALSE")) { v[0] = (t->s[0] | 32) == 't'; b = B_BOOL; hit = true; } }
            bool cmp = cat == C_FILTER && t->n > 11 && ieq(t->s, "COMPARISON_", 11); Tok u = *t; if (cmp) { u.s += 11; u.n -= 11; }
            for (size_t i = 0; i < COUNT(fx_names) && !hit; i++) if (fx_names[i].cat == cat && fx_is(&u, fx_names[i].n)) { v[0] = fx_names[i].v | (cmp ? 0x80 : 0); hit = true; }
            if (hit) cc->at++;
        }
        if (!hit) {
            Expr *e = assign_expr(); int n = e->t->k == K_NUM ? comps(e->t) : 0;
            if (e->k == E_INIT && n <= 4 && n) { for (int i = 0; i < e->n && s->nn < 4; i++) { if (!fold_expr(e->arg[i], v, &b)) err(t, 3084, "state value must be a literal"); s->num[s->nn++] = b == B_FLOAT ? v[0] : fu(b == B_UINT ? (float)v[0] : (float)(i32)v[0]); } s->ty = 1; continue; }
            if (e->k == E_CAST && n > 1 && n <= 4 && fold_expr(&(Expr){ .k = E_CAST, .t = T_F1, .a = e->a, .at = t }, v, &b)) { for (int i = 0; i < n && s->nn < 4; i++) s->num[s->nn++] = v[0]; s->ty = 1; continue; }
            if (!fold_expr(e, v, &b)) { Var *g = root_var(e); if (!g || (!g->cb && g->t->k != K_OBJ)) err(t, 3084, "state value must be a literal or an effect variable"); s->kind = 2; s->name = g->name; return; }
        }
        if (s->nn < 4) s->num[s->nn++] = v[0];
        s->ty = b == B_FLOAT ? 1 : b == B_UINT ? 3 : b == B_BOOL ? 4 : 2;
    } while (br && eat(','));
    if (br) need('}');
}
static FxSet *fx_new(int st, int ix, const Tok *at) { FxSet *s = NEW(FxSet); s->state = st; s->index = ix; s->kind = 1; s->at = at; return s; }
static void fx_ref(FxSet *s, int cat) { // vế phải: shader, tên biến, biến[chỉ số] hoặc hằng
    bool p = (isp(tk(), '(') || isp(tk(), '<')) && tk()[1].k == TK_ID && (isp(&tk()[2], ')') || isp(&tk()[2], '>')); if (p) cc->at++;
    if (cat == C_SH && (s->sh = fx_shader())) { if (s->sh->null) { s->kind = 1; s->nn = 1; s->num[0] = 0; s->ty = 2; s->sh = NULL; } else s->kind = 7; }
    else if (cat == C_OBJ || cat == C_SH) {
        if (fx_is(tk(), "NULL")) { cc->at++; s->kind = 1; s->nn = 1; s->ty = 2; }
        else { s->kind = 2; s->name = path_ident(); if (eat('[')) { const Tok *t = tk(); if (t->k == TK_ID && isp(&t[1], ']')) { Sym *y = sym_get(t->s, (size_t)t->n); Var *g = y && y->kind == SY_VAR ? y->p : NULL; if (g && g->cb) { s->kind = 4; s->ix = ident(); } } if (s->kind == 2) { s->kind = 3; s->k = const_int(); } need(']'); } }
    } else fx_const(s, cat);
    if (p && !eat(')')) need('>');
}
static FxSet *fx_block(bool pass) { // { tên[i] = giá trị; SetX(...); }
    FxSet *first = NULL, **tail = &first; need('{');
    #define PUSH(x) do { *tail = (x); while (*tail) tail = &(*tail)->next; } while (0)
    while (!eat('}')) {
        const Tok *t = tk(); if (eat(';')) continue; if (t->k != TK_ID) unexpected();
        if (pass && t->n > 3 && ieq(t->s, "Set", 3) && isp(&t[1], '(')) {
            cc->at += 2; FxSet *s;
            if (fx_is(t, "SetVertexShader") || fx_is(t, "SetPixelShader") || fx_is(t, "SetGeometryShader")) { s = fx_new((t->s[3] | 32) == 'v' ? 6 : (t->s[3] | 32) == 'p' ? 7 : 8, 0, t); fx_ref(s, C_SH); PUSH(s); }
            else if (fx_is(t, "SetBlendState")) { s = fx_new(2, 0, t); fx_ref(s, C_OBJ); PUSH(s); if (eat(',')) { s = fx_new(10, 0, t); fx_const(s, C_NUM); PUSH(s); } if (eat(',')) { s = fx_new(11, 0, t); fx_const(s, C_NUM); PUSH(s); } }
            else if (fx_is(t, "SetDepthStencilState")) { s = fx_new(1, 0, t); fx_ref(s, C_OBJ); PUSH(s); if (eat(',')) { s = fx_new(9, 0, t); fx_const(s, C_NUM); PUSH(s); } }
            else if (fx_is(t, "SetRasterizerState")) { s = fx_new(0, 0, t); fx_ref(s, C_OBJ); PUSH(s); }
            else if (fx_is(t, "SetRenderTargets")) { FxSet *l[10]; int n = 0; do { if (n >= 9) unexpected(); l[n] = fx_new(3, n, t); fx_ref(l[n++], C_OBJ); } while (eat(',')); l[n - 1]->state = 4; l[n - 1]->index = 0; for (int i = 0; i < n; i++) PUSH(l[i]); }
            else err(t, 3000, "'%.*s': unknown pass function", t->n, t->s);
            need(')'); need(';'); continue;
        }
        size_t k = 0; while (k < COUNT(fx_states) && !fx_is(t, fx_states[k].n)) k++;
        if (k == COUNT(fx_states)) err(t, 3000, "'%.*s': unrecognized state", t->n, t->s);
        cc->at++; int ix = 0; if (eat('[')) { ix = const_int(); need(']'); } need('='); FxSet *s = fx_new(fx_states[k].id, ix, t); fx_ref(s, fx_states[k].cat); need(';'); PUSH(s);
    }
    return first;
}
static void fx_technique(void) {
    FxTech *t = NEW(FxTech); cc->at++; t->name = tk()->k == TK_ID ? ident() : NULL; t->ann = fx_annot(); need('{'); FxPass **tail = &t->pass;
    while (!eat('}')) { if (!fx_is(tk(), "pass")) unexpected(); cc->at++; FxPass *p = NEW(FxPass); p->name = tk()->k == TK_ID ? ident() : NULL; p->ann = fx_annot(); p->set = fx_block(true); *tail = p; tail = &p->next; }
    eat(';'); *cc->fx->tech_end = t; cc->fx->tech_end = &t->next;
}
static void fx_obj_init(FxObj *o) { // phần sau tên của một biến đối tượng: chú giải đã đọc
    o->blk = al(sizeof(FxSet *) * (size_t)o->count); o->str = al(sizeof(char *) * (size_t)o->count); o->sh = al(sizeof(FxSh *) * (size_t)o->count); bool st = o->ot == OT_BLEND || o->ot == OT_DSS || o->ot == OT_RAST || o->ot == OT_SAMP;
    if (isp(tk(), '{') && st && !isp(&tk()[1], '{')) { o->blk[0] = fx_block(false); for (int i = 1; i < o->count; i++) o->blk[i] = o->blk[0]; return; }
    bool eq = eat('='); if (!eq && !isp(tk(), '{')) return;
    if (fx_is(tk(), "sampler_state")) cc->at++;
    bool list = o->count > 1 && eat('{'); for (int i = 0; i < o->count; i++) { if (st) o->blk[i] = fx_block(false); else if (o->ot == OT_STRING) o->str[i] = tok_str(); else if (o->ot == OT_VS || o->ot == OT_PS || o->ot == OT_GS) { if (!(o->sh[i] = fx_shader())) unexpected(); if (o->sh[i]->so) o->ot = OT_GSSO; } else unexpected(); if (!list || !eat(',')) break; }
    if (list) need('}');
}
static FxObj *fx_obj(Var *v, int ot) { FxObj *o = NEW(FxObj); o->v = v; o->ot = ot; o->count = v->count; *cc->fx->obj_end = o; cc->fx->obj_end = &o->next; return o; }
static int fx_kind(const Type *o) { static const u8 m[] = { [O_1D] = OT_T1, [O_1DA] = OT_T1A, [O_2D] = OT_T2, [O_2DA] = OT_T2A, [O_2DMS] = OT_T2MS, [O_2DMSA] = OT_T2MSA, [O_3D] = OT_T3, [O_CUBE] = OT_CUBE, [O_CUBEA] = OT_CUBEA, [O_BUFFER] = OT_BUF, [O_SAMPLER] = OT_SAMP, [O_SAMPCMP] = OT_SAMP, [O_LEGACY] = OT_SAMP }; return o->ob < COUNT(m) && m[o->ob] ? m[o->ob] : OT_TEX; }
static bool fx_global(Var *v, Type *el) { if (el->k != K_OBJ || el->ob == O_CBUF) return false; fx_obj_init(fx_obj(v, fx_kind(el))); glob_add(v); return true; }
static void fx_state_decl(const Tok *t) { // string, BlendState, VertexShader...: con trỏ đang ở tên
    static const struct { const char *n; u8 ot; } ks[] = { { "string", OT_STRING }, { "BlendState", OT_BLEND }, { "DepthStencilState", OT_DSS }, { "RasterizerState", OT_RAST }, { "RenderTargetView", OT_RTV }, { "DepthStencilView", OT_DSV }, { "VertexShader", OT_VS }, { "PixelShader", OT_PS }, { "GeometryShader", OT_GS } };
    int ot = 0; for (size_t i = 0; i < COUNT(ks); i++) if (fx_is(t, ks[i].n)) ot = ks[i].ot;
    if (!ot) err(t, 3000, "'%.*s' is not supported in effects", t->n, t->s);
    do { const Tok *at = tk(); char *nm = ident(); Type *o = NEW(Type); o->k = K_OBJ; o->name = dupn(t->s, (size_t)t->n); o->ob = O_NONE; Var *v = var_new(nm, dims(o, false), at); v->count = v->t->k == K_ARR ? v->t->count : 1; char c = 0; int pk = -1; suffixes(v, &c, &pk); FxObj *f = fx_obj(v, ot); fx_obj_init(f); sym_add(nm, SY_VAR, v); } while (eat(','));
    need(';');
}
// ---- ghi ra ----
static u32 fx_text(struct Fx *f, const char *s) { if (!s) return 0; u32 at = (u32)f->u.n; buf_put(&f->u, s, strlen(s) + 1); return at; }
static u32 fx_type(struct Fx *f, const Type *t, int ot, const char *nm) {
    for (int i = 0; i < f->nseen; i++) if (f->seen[i].t == t) return f->seen[i].at;
    u32 el = 0; const Type *e = t; while (e->k == K_ARR) { el = el ? el * (u32)e->count : (u32)e->count; e = e->el; } u32 *mem = NULL;
    if (e->k == K_STRUCT) { mem = al(16 * (size_t)e->nf + 4); for (int i = 0; i < e->nf; i++) { mem[i * 4] = fx_text(f, e->f[i].name); mem[i * 4 + 1] = fx_text(f, e->f[i].sem); mem[i * 4 + 2] = (u32)cb_field(e, i); mem[i * 4 + 3] = fx_type(f, e->f[i].t, 0, NULL); } }
    u32 name = fx_text(f, nm ? nm : tname(e)); align4(&f->u); u32 at = (u32)f->u.n, stride = e->k == K_OBJ ? 0 : ((u32)cb_size(e) + 15) & ~15u;
    buf_u32(&f->u, name); buf_u32(&f->u, e->k == K_OBJ ? 2 : e->k == K_STRUCT ? 3 : 1); buf_u32(&f->u, el); buf_u32(&f->u, stride * (el ? el : 1)); buf_u32(&f->u, stride); buf_u32(&f->u, e->k == K_OBJ ? 0 : (u32)comps(e) * 4 * (el ? el : 1));
    if (e->k == K_OBJ) buf_u32(&f->u, (u32)ot);
    else if (e->k == K_STRUCT) { buf_u32(&f->u, (u32)e->nf); buf_put(&f->u, mem, 16 * (size_t)e->nf); }
    else { static const u8 st[] = { [B_BOOL] = 4, [B_INT] = 2, [B_UINT] = 3, [B_FLOAT] = 1 }; buf_u32(&f->u, (u32)(e->sh + 1) | (u32)st[e->base] << 3 | (u32)e->r << 8 | (u32)e->c << 11 | (e->sh == 2 && !e->rowm ? 1u << 14 : 0)); }
    if (f->nseen < 1024) { f->seen[f->nseen].t = t; f->seen[f->nseen++].at = at; } return at;
}
static u32 fx_value(struct Fx *f, const Type *t, const Expr *e) { if (!e) return 0; u32 z = ((u32)cb_size(t) + 15) & ~15u; u8 *d = al(z + 16); cb_default(d, (int)z, t, 0, e); align4(&f->u); u32 at = (u32)f->u.n; buf_put(&f->u, d, z); return at; }
static void fx_annots(struct Fx *f, FxVal *a) {
    static Type str = { .k = K_OBJ, .name = "String" }; u32 n = 0; for (FxVal *x = a; x; x = x->next) n++;
    buf_u32(&f->s, n); for (; a; a = a->next) { u32 nm = fx_text(f, a->name), ty = a->str ? fx_type(f, &str, OT_STRING, "String") : fx_type(f, a->t, 0, NULL), v = a->str ? fx_text(f, a->str) : fx_value(f, a->t, a->e); if (!v) { align4(&f->u); v = (u32)f->u.n; buf_put(&f->u, NULL, ((size_t)cb_size(a->t) + 15) & ~15ul); } buf_u32(&f->s, nm); buf_u32(&f->s, ty); buf_u32(&f->s, v); }
}
static u32 fx_pair(struct Fx *f, u32 a, u32 b) { align4(&f->u); u32 at = (u32)f->u.n; buf_u32(&f->u, a); buf_u32(&f->u, b); return at; }
static void fx_sets(struct Fx *f, const FxSet *s, bool count) {
    u32 n = 0; for (const FxSet *x = s; x; x = x->next) n++;
    if (count) buf_u32(&f->s, n);
    for (; s; s = s->next) {
        u32 at; if (s->kind == 1) { align4(&f->u); at = (u32)f->u.n; buf_u32(&f->u, (u32)s->nn); for (int i = 0; i < s->nn; i++) { buf_u32(&f->u, s->ty); buf_u32(&f->u, s->num[i]); } }
        else if (s->kind == 2) at = fx_text(f, s->name); else if (s->kind == 3) { u32 k = fx_text(f, s->name); at = fx_pair(f, k, (u32)s->k); } else if (s->kind == 4) { u32 a = fx_text(f, s->name), b = fx_text(f, s->ix); at = fx_pair(f, a, b); } else { u32 so = fx_text(f, s->sh->so); at = fx_pair(f, s->sh->at, so); }
        buf_u32(&f->s, (u32)s->state); buf_u32(&f->s, (u32)s->index); buf_u32(&f->s, (u32)s->kind); buf_u32(&f->s, at);
    }
}
static void fx_code(struct Fx *f, FxSh *s, const char *text, size_t n, u32 flags) {
    if (!s || s->null || s->at) return; void *b = NULL; size_t z = 0; char *m = NULL; const char *ua = uargs; u32 r = hlsl_compile9(text, n, NULL, NULL, NULL, s->entry, s->profile, flags, s->args, &b, &z, &m); uargs = ua;
    if (m) { buf_put(&cc->msg, m, strlen(m)); free(m); } if (r) { free(b); cc->hr = r; Tok t = { 0 }; err(&t, 3000, "shader '%s' of this effect does not compile", s->entry); }
    align4(&f->u); s->at = (u32)f->u.n; buf_u32(&f->u, (u32)z); buf_put(&f->u, b, z); free(b);
}
static u32 fx_compile(const char *text, size_t n, u32 flags, int minor, Buf *out) { // text đã qua tiền xử lý. Gọi trong setjmp của run_fx
    struct Fx *f = NEW(struct Fx); cc->fx = f; f->obj_end = &f->obj; f->tech_end = &f->tech; cc->kind = SH_VS; cc->major = 4; cc->minor = minor; cc->rowm = !!(flags & 8); if (flags & 1u << 12) cc->compat = true;
    cc->main_file = "effect"; src_push(text, n, cc->main_file, cc->main_file, NULL); preprocess(); cc->blk = 0; block_in(); while (tk()->k != TK_EOF) { Attr a = { 0 }; global_decl(&a); }
    buf_u32(&f->u, 0); u32 cnt[OT_CUBEA + 1] = { 0 }, nsh = 0, inl = 0;
    for (FxObj *o = f->obj; o; o = o->next) for (int i = 0; i < o->count; i++) if (o->sh && o->sh[i]) { fx_code(f, o->sh[i], text, n, flags); nsh++; }
    for (FxTech *t = f->tech; t; t = t->next) for (FxPass *p = t->pass; p; p = p->next) for (FxSet *s = p->set; s; s = s->next) if (s->kind == 7) { fx_code(f, s->sh, text, n, flags); nsh++; inl++; }
    u32 ncb = 0, nnum = 0, nobj = 0, ntech = 0, nstr = 0; for (int i = 0; i < cc->ncb; i++) { ncb++; nnum += (u32)cc->cbs[i]->n; } if (ncb > 60) err(tk(), 3059, "too many constant buffers");
    for (int i = 0; i < cc->ncb; i++) {
        Cb *b = cc->cbs[i]; u32 nm = fx_text(f, b->name); buf_u32(&f->s, nm); buf_u32(&f->s, ((u32)b->size + 15) & ~15u); buf_u32(&f->s, b->tb ? 1 : 0); buf_u32(&f->s, (u32)b->n); buf_u32(&f->s, (u32)b->reg); fx_annots(f, NULL);
        for (int k = 0; k < b->n; k++) { Var *v = b->v[k]; u32 w[6] = { fx_text(f, v->name), fx_type(f, v->t, 0, NULL), fx_text(f, v->sem), (u32)v->off, 0, 0 }; w[4] = fx_value(f, v->t, v->init); buf_put(&f->s, w, 24); fx_annots(f, v->ann); }
    }
    for (FxObj *o = f->obj; o; o = o->next, nobj++) {
        const Type *e = o->v->t; while (e->k == K_ARR) e = e->el; u32 w[4] = { fx_text(f, o->v->name), fx_type(f, o->v->t, o->ot, e->name), fx_text(f, o->v->sem), (u32)o->v->reg }; buf_put(&f->s, w, 16); cnt[o->ot] += (u32)o->count;
        for (int i = 0; i < o->count; i++) { if (o->ot == OT_STRING) { nstr++; u32 a = fx_text(f, o->str[i] ? o->str[i] : ""); buf_u32(&f->s, a); } else if (o->ot == OT_BLEND || o->ot == OT_DSS || o->ot == OT_RAST || o->ot == OT_SAMP) fx_sets(f, o->blk ? o->blk[i] : NULL, true); else if (o->ot >= OT_PS && o->ot <= OT_GSSO) { FxSh *s = o->sh[i]; u32 so = s && s->so ? fx_text(f, s->so) : 0; buf_u32(&f->s, s ? s->at : 0); if (o->ot == OT_GSSO) buf_u32(&f->s, so); } }
        fx_annots(f, o->v->ann);
    }
    for (FxTech *t = f->tech; t; t = t->next, ntech++) {
        u32 np = 0; for (FxPass *p = t->pass; p; p = p->next) np++;
        u32 nm = fx_text(f, t->name); buf_u32(&f->s, nm); buf_u32(&f->s, np); fx_annots(f, t->ann);
        for (FxPass *p = t->pass; p; p = p->next) { u32 na = 0; for (FxSet *s = p->set; s; s = s->next) na++; nm = fx_text(f, p->name); buf_u32(&f->s, nm); buf_u32(&f->s, na); fx_annots(f, p->ann); fx_sets(f, p->set, false); }
    }
    align4(&f->u); u32 tex = 0; for (int i = OT_TEX; i <= OT_CUBEA; i++) if (i != OT_CB && i != OT_RTV && i != OT_DSV && i != OT_SAMP) tex += cnt[i];
    u32 h[19] = { minor ? 0xfeff1011u : 0xfeff1001u, ncb, nnum, nobj, 0, 0, 0, ntech, (u32)f->u.n, nstr, tex, cnt[OT_DSS], cnt[OT_BLEND], cnt[OT_RAST], cnt[OT_SAMP], cnt[OT_RTV], cnt[OT_DSV], nsh, inl };
    buf_put(out, h, sizeof h); buf_put(out, f->u.s, f->u.n); buf_put(out, f->s.s, f->s.n); return 0;
}
u32 fx10_compile(const char *src, size_t len, const char *file, const void *defs, void *inc, u32 flags, const char *profile, void **out, size_t *size, char **msg);
u32 fx10_compile(const char *src, size_t len, const char *file, const void *defs, void *inc, u32 flags, const char *profile, void **out, size_t *size, char **msg) {
    void *pp = NULL; size_t pn = 0; *out = NULL; *msg = NULL; u32 r = run(src, len, file, defs, inc, NULL, NULL, 0, true, &pp, &pn, msg); if (r) return r;
    free(*msg); *msg = NULL; Cc *old = cc, *me = calloc(1, sizeof(Cc)); if (!me) { free(pp); return E_OUTOFMEMORY; }
    cc = me; cc->flags = flags; globals_reset(); static __thread Chunk ch; memset(&ch, 0, sizeof ch); strcpy(ch.tag, "FX10"); int j = setjmp(me->jb);
    if (!j) { fx_compile(pp, pn ? pn - 1 : 0, flags, profile && strstr(profile, "4_1") ? 1 : 0, &ch.b); *out = box(&ch, 1, size); r = *out ? 0 : E_OUTOFMEMORY; } else r = j == 2 ? E_OUTOFMEMORY : me->hr ? me->hr : E_FAIL;
    cc = me; free(ch.b.s); if (me->fx) { free(me->fx->u.s); free(me->fx->s.s); } if (me->msg.n) { *msg = me->msg.s; me->msg.s = NULL; } free(me->msg.s);
    for (Blk *b = me->mem; b; ) { Blk *x = b->next; free(b); b = x; } free(me); free(pp); cc = old; return r;
}

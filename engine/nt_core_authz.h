// AUTHZ cho mô hình một người dùng của engine.
typedef struct { Obj o; Sid sid; bool token; } AuthContext;
static void auth_manager_free(Obj *o) { free(o); }
static void auth_context_free(Obj *o) { free(o); }
static Obj *auth_get(u64 h, void (*release)(Obj *)) {
    Obj *o = handle_get(h, OBJ_OTHER);
    if (o && o->destroy != release) { obj_put(o); return NULL; }
    return o;
}
static u64 auth_unsupported(Cpu *c, const char *fn) {
    missing_event(c, "unsupported", fn);
    return fail(c, E_NOTSUPPORTED);
}
static u64 auth_new(Cpu *c, AuthContext *a, int out, void (*release)(Obj *)) {
    if (!a) return fail(c, 8);
    obj_init(&a->o, OBJ_OTHER, release);
    u64 h = handle_new(&a->o);
    if (!h) { obj_put(&a->o); return fail(c, 8); }
    *P(u64, out) = h;
    return 1;
}
F(AuthzInitializeResourceManager) {
    if (!arg(c, 5)) return fail(c, E_PARAM);
    if (U32(0) != 1 || arg(c, 1) || arg(c, 2) || arg(c, 3))
        return auth_unsupported(c, "authz.dll!AuthzInitializeResourceManager");
    return auth_new(c, calloc(1, sizeof(AuthContext)), 5, auth_manager_free);
}
static u64 auth_context(Cpu *c, bool token) {
    if (!arg(c, 6)) return fail(c, E_PARAM);
    if ((U32(0) & ~(token ? 0u : 2u)) || arg(c, 3) || arg(c, 5))
        return auth_unsupported(c, token ? "authz.dll!AuthzInitializeContextFromToken" : "authz.dll!AuthzInitializeContextFromSid");
    Obj *manager = auth_get(arg(c, 2), auth_manager_free);
    if (!manager) return fail(c, E_HANDLE);
    obj_put(manager);
    if (token) {
        Token *t = token_get(c, arg(c, 1));
        if (!t) return 0;
        obj_put(&t->o);
    } else if (!sid_ok(P(void, 1))) return fail(c, 1337);
    AuthContext *a = calloc(1, sizeof *a);
    if (!a) return fail(c, 8);
    const void *sid = token ? (const void *)sid_user() : P(void, 1);
    memcpy(&a->sid, sid, sid_len(sid));
    a->token = token || (!(U32(0) & 2) && sid_same(sid, sid_user()));
    return auth_new(c, a, 6, auth_context_free);
}
F(AuthzInitializeContextFromToken) { return auth_context(c, true); }
F(AuthzInitializeContextFromSid) { return auth_context(c, false); }
static u64 auth_close(Cpu *c, void (*release)(Obj *)) {
    Obj *o = auth_get(arg(c, 0), release);
    if (!o) return fail(c, E_HANDLE);
    bool ok = handle_close(arg(c, 0));
    obj_put(o);
    return ok;
}
F(AuthzFreeResourceManager) { return auth_close(c, auth_manager_free); }
F(AuthzFreeContext) { return auth_close(c, auth_context_free); }
F(AuthzAccessCheck) {
    typedef struct { u32 want; u64 principal, objects; u32 count; u64 opt; } Request;
    typedef struct { u32 count; u32 *grant, *audit, *error; } Reply;
    Request *q = P(Request, 2); Reply *r = P(Reply, 7); const u8 *sd = P(u8, 4);
    if (!q || !r || !sd || sd[0] != 1 || !sid_ok(sd_part(sd, SD_OWNER)) || !r->grant || !r->error || r->count != 1) return fail(c, E_PARAM);
    if (U32(0) || arg(c, 3) || U32(6) || arg(c, 8) || q->count || q->principal || q->opt)
        return auth_unsupported(c, "authz.dll!AuthzAccessCheck");
    AuthContext *a = (AuthContext *)auth_get(arg(c, 1), auth_context_free);
    if (!a) return fail(c, E_HANDLE);
    Acl *acl = sd_ctl(sd) & 4 ? sd_part(sd, SD_DACL) : NULL;
    u32 allow = acl ? 0 : 0x1fffff, deny = 0;
    if (sid_same(&a->sid, sd_part(sd, SD_OWNER))) allow |= 0x60000;
    for (u32 i = 0; acl && i < acl->count; i++) {
        u8 *p = acl_at(acl, i);
        if (!p || p[0] > 1) { obj_put(&a->o); return auth_unsupported(c, "authz.dll!AuthzAccessCheck"); }
        u16 len; memcpy(&len, p + 2, 2);
        if (len < 16 || p + len > (u8 *)acl + acl->size || !sid_ok(p + 8) || 8 + sid_len(p + 8) > len) { obj_put(&a->o); return fail(c, 1336); }
        if (p[1] & 8 || !(a->token ? token_member(p + 8) : sid_same(&a->sid, p + 8))) continue;
        u32 mask; memcpy(&mask, p + 4, 4);
        if (p[0]) deny |= mask & ~allow; else allow |= mask & ~deny;
    }
    obj_put(&a->o);
    u32 need = q->want & ~0x02000000u;
    bool max = (q->want & 0x02000000u) != 0;
    bool ok = !(need & ~allow) && (!max || allow);
    *r->grant = ok ? (max ? allow : need) : 0;
    *r->error = ok ? 0 : E_ACCESS;
    if (r->audit) *r->audit = 0;
    return 1;
}
#define AUTHZ_ENTRY(n) { "authz", #n, f_##n, NULL },
#define AUTHZ_TABLE \
    AUTHZ_ENTRY(AuthzInitializeResourceManager) AUTHZ_ENTRY(AuthzFreeResourceManager) \
    AUTHZ_ENTRY(AuthzInitializeContextFromSid) AUTHZ_ENTRY(AuthzInitializeContextFromToken) \
    AUTHZ_ENTRY(AuthzFreeContext) AUTHZ_ENTRY(AuthzAccessCheck)

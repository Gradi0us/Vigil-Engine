// Shell_NotifyIcon on the shared desktop. Only fixed-size values cross the
// process boundary. Never keep guest pointers, handles to image data or text
// from balloon notifications. Activation requires a selection in the app.
static Tray local_tray;
static _Atomic bool used_tray;
static Tray *tray_lock(void) {
    if (ban_on) { lock(); return &sh->tray; }
    pthread_mutex_lock(&home);
    return &local_tray;
}
static void tray_unlock(Tray *t) {
    if (t == &local_tray) pthread_mutex_unlock(&home);
    else unlock();
}
static void tray_forget(Tray *t, u32 pid, u32 h) {
    for (size_t i = 0; i < sizeof(t->icons)/sizeof(*t->icons); i++) {
        TrayIcon *v = &t->icons[i];
        if (v->pid == pid && (!h || v->h == h)) *v = (TrayIcon){0};
    }
}
void ban_tray_destroy(u32 h) {
    if (!atomic_load(&used_tray)) return;
    Tray *t = tray_lock();
    tray_forget(t, (u32)getpid(), h);
    tray_unlock(t);
}
static u32 tray_u32(const u8 *p) {
    u32 v;
    memcpy(&v, p, sizeof v);
    return v;
}
static const u8 tray_zero[16];
static TrayIcon *tray_item(Tray *t, u32 h, u32 id, const u8 *guid, bool add) {
    const u32 pid = (u32)getpid();
    TrayIcon *empty = NULL;
    const bool by_guid = memcmp(guid, tray_zero, 16) != 0;
    for (size_t i = 0; i < sizeof(t->icons)/sizeof(*t->icons); i++) {
        TrayIcon *v = &t->icons[i];
        if (!v->pid) { if (!empty) empty = v; continue; }
        if (v->pid != pid || memcmp(guid, v->guid, 16)) continue;
        if (by_guid || (v->h == h && v->id == id)) return add ? NULL : v;
    }
    if (!add || !empty) return NULL;
    if (!++t->serial) ++t->serial;
    *empty = (TrayIcon){ .pid=pid, .h=h, .id=id, .cookie=t->serial };
    memcpy(empty->guid, guid, 16);
    return empty;
}
bool ban_notify_icon(u32 action, const void *data, bool wide) {
    if (action > 4 || !data) return false;
    // Win64 layout after WOW conversion. Do not access fields beyond cbSize.
    const u8 *p = data;
    const u32 cb = tray_u32(p), unit = wide ? 2 : 1;
    const u32 state = 40 + 128 * unit, version = state + 8 + 256 * unit;
    const u32 guid_at = version + 8 + 64 * unit;
    if (cb < 40 + 64 * unit || cb > guid_at + 24) return false;
    const u32 h = tray_u32(p+8), id = tray_u32(p+16), flags = tray_u32(p+20);
    if ((flags & 32) && (cb < guid_at + 16 || !memcmp(p+guid_at,tray_zero,16))) return false;
    if (action == 3) return true; // no separate focus owner on Android
    if (action == 4 && (cb < version + 4 || tray_u32(p+version) > 4)) return false;
    Rect a, b;
    if (action == 0 && (!h || !win_rects(h, &a, &b))) return false;
    u16 label[128] = {0};
    if (action <= 1 && (flags & 4)) {
        const size_t n = cb >= state ? 127 : 64;
        if (wide) memcpy(label, p+40, n * 2);
        else {
            char tmp[128] = {0};
            memcpy(tmp, p+40, n);
            a2w(tmp, -1, label, 127);
        }
    }
    Tray *t = tray_lock();
    TrayIcon *v = tray_item(t, h, id, flags & 32 ? p+guid_at : tray_zero, action == 0);
    if (v) {
        if (action == 2) *v = (TrayIcon){0};
        else if (action == 4) v->version = tray_u32(p+version);
        else {
            if (flags & 1) v->msg = tray_u32(p+24);
            if (flags & 4) memcpy(v->label, label, sizeof label);
            if ((flags & 8) && cb >= state+8 && (tray_u32(p+state+4) & 1))
                v->hidden = (tray_u32(p+state) & 1) != 0;
            atomic_store(&used_tray, true);
        }
    }
    tray_unlock(t);
    return v != NULL;
}
static Rect tray_area(int i) {
    const int right = MAX(24, screen_w - 4 - i*24), bottom = MAX(24, screen_h - 4);
    return (Rect){right-24,bottom-24,right,bottom};
}
bool ban_icon_rect(const void *identifier, void *rect) {
    const u8 *p = identifier;
    if (!p || !rect || tray_u32(p) != 40) return false;
    Tray *t = tray_lock();
    const TrayIcon *v = tray_item(t, tray_u32(p+8), tray_u32(p+16), p+20, false);
    const bool ok = v && !v->hidden;
    if (ok) {
        const Rect area = tray_area((int)(v-t->icons));
        memcpy(rect, &area, sizeof area);
    }
    tray_unlock(t);
    return ok;
}
int ban_tray_rows(char *out, int cap) {
    if (!out || cap <= 0) return 0;
    int n = 0;
    out[0] = 0;
    Tray *t = tray_lock();
    for (size_t i = 0; i < sizeof(t->icons)/sizeof(*t->icons) && n < cap-560; i++) {
        const TrayIcon *v = &t->icons[i];
        if (!v->pid || !v->msg || v->hidden) continue;
        n += snprintf(out+n, (size_t)(cap-n), "%u\t", v->cookie);
        n += utf8(out+n, v->label);
        out[n++] = '\n';
        out[n] = 0;
    }
    tray_unlock(t);
    return n;
}
bool ban_tray_select(u32 cookie) {
    Tray *t = tray_lock();
    bool ok = false;
    int slot = -1;
    BanPost event = {0};
    for (size_t i = 0; i < sizeof(t->icons)/sizeof(*t->icons); i++) {
        const TrayIcon *v = &t->icons[i];
        if (!v->pid || v->cookie != cookie || !v->msg || v->hidden) continue;
        const Rect area = tray_area((int)i);
        const u32 point = ((u32)(area.b-12) << 16) | (u16)(area.r-12);
        // NIN_SELECT with packed coordinates and ID for NOTIFYICON_VERSION_4.
        // Older icons receive a button release with their ID in wParam.
        const bool modern = v->version == 4;
        event = (BanPost){ v->h, 0, v->msg, modern ? point : v->id,
                           modern ? ((v->id << 16) | 0x400u) : 0x202u };
        if (t != &local_tray) {
            slot = owner_slot((i32)v->pid);
            ok = slot >= 0 && (u32)slot == v->h >> 26 && to_proc(slot, &event);
        }
        break;
    }
    tray_unlock(t);
    if (t == &local_tray) return event.h && gui_post(event.h,event.msg,event.wp,event.lp);
    if (ok) ring(slot);
    return ok;
}

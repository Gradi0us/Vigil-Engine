// Handle của thiết bị (\\.\Tên): mọi yêu cầu đi qua DevOps.io, xong ngay hay xong sau đều báo về chương trình qua dev_finish. Ghép vào nt_core.c.

Obj *dev_obj(const DevOps *ops, void *data, u32 access, u8 type) {
    LOCK(file_mu); File *f = file_new_st(-1, access, false, NULL, (struct stat){ 0 }); f->ops = ops; f->dev_data = data; f->type = type; UNLOCK(file_mu);
    return &f->o;
}
extern struct Mod32 *wow_modules; // nt_wow_pe.c: khác NULL khi chương trình là 32 bit
static void iosb_put(u64 iosb, u32 st, u64 info) { ((Ov *)iosb)->bytes = info; atomic_store_explicit((_Atomic u64 *)&((Ov *)iosb)->internal, st, memory_order_release); }
void dev_finish(File *f, const DevIo *q, u32 st, u64 info) { // yêu cầu đã trả 0x103 nay xong. Gọi được từ mọi luồng, đúng một lần
    u64 ev = q->event & ~1ull;
    iosb_put(q->iosb, st, info);
    if (!q->nt && ex_finish(q->ctx, st ? nt_to_win(st) : 0, (u32)info)) return;
    if (ev) signal_handle(ev);
    if (q->apc && q->thread) thread_queue_apc(q->thread, q->apc, 3, (u64[]){ q->ctx, q->iosb, 0 });
    else if (f->port && q->ctx && (q->nt || !(q->event & 1))) port_post(f->port, f->key, q->ctx, (u32)info, st);
}
extern const DevOps nhan2_disk_ops __attribute__((weak));
// Gửi yêu cầu. q NULL: chờ tới khi xong. Trả NTSTATUS; 0x103 là chưa xong, dev_finish sẽ báo. q->thread chỉ được giữ khi trả 0x103.
static u32 dev_send(Cpu *c, File *f, int op, u32 code, u64 off, const void *in, u32 nin, void *out, u32 nout, u64 *info, DevIo *q) {
    bool async = q && f->flags & 0x40000000 && !(q->nt && wow_modules); // cầu 32 bit chỉ cho IO_STATUS_BLOCK sống trong lúc gọi
    *info = 0;
    // Đĩa tích hợp trả ngay. Khi lỗi, NT giữ nguyên IOSB, Win32 chỉ đặt Internal=PENDING.
    bool disk = q && op == DEV_IOCTL && f->ops && f->ops == &nhan2_disk_ops;
    if (q) {
        if (q->event & ~1ull) { u32 old = get_err(c); WIN("ResetEvent", q->event & ~1ull); set_err(c, old); }
        if (!disk) iosb_put(q->iosb, 0x103, 0);
        else if (!q->nt) ((Ov *)q->iosb)->internal = 0x103;
    }
    u32 st = f->ops ? f->ops->io ? f->ops->io(f, op, code, off, in, nin, out, nout, info, async ? q : NULL) : 0xC0000010u : 0xC0000010u;
    if (st == 0x103) return st;
    if (q && st >> 30 == 3) {
        if (!disk) iosb_put(q->iosb, st, 0); // hỏng ngay từ đầu: Windows không bật event, không gửi gói
    }
    else if (q) {
        if (async && f->notify & 1 && !st) { iosb_put(q->iosb, st, *info); if (q->event & ~1ull && !(f->notify & 2)) signal_handle(q->event & ~1ull); }
        else dev_finish(f, q, st, *info);
    }
    return st;
}
static u64 dev_rw(Cpu *c, File *f, void *buf, u32 n, u32 *got, Ov *ov, bool wr) { // ReadFile, WriteFile trên thiết bị
    DevIo q = { .iosb = (u64)ov, .event = ov ? ov->event : 0, .ctx = (u64)ov }; u64 info;
    u32 st = dev_send(c, f, wr ? DEV_WRITE : DEV_READ, 0, ov ? (u64)ov->off_hi << 32 | ov->off : 0, wr ? buf : NULL, wr ? n : 0, wr ? NULL : buf, wr ? 0 : n, &info, ov ? &q : NULL);
    if (got) *got = (u32)info;
    return st == 0x103 || st >> 31 ? fail(c, nt_to_win(st)) : 1;
}
extern u32 socket_ioctl(Obj *o, u32 code, const void *in, u32 nin, void *out, u32 nout, u64 *info, const DevIo *q) __attribute__((weak)); // nt_net_afd.h
// Mã điều khiển trên bất kỳ handle nào: thiết bị có DevOps, còn lại (tệp, thư mục) hỏi nhan2_ioctl và xong ngay
static u32 any_ioctl(Cpu *c, u64 h, int op, u32 code, const void *in, u32 nin, void *out, u32 nout, u64 *info, DevIo *q) {
    Obj *o = handle_get(h, OBJ_ANY); u32 st, old = get_err(c); *info = 0;
    if (!o) return 0xC0000008u;
    if (o->type == OBJ_SOCKET && socket_ioctl) { if (q) { if (q->event & ~1ull) WIN("ResetEvent", q->event & ~1ull); iosb_put(q->iosb, 0x103, 0); } st = socket_ioctl(o, code, in, nin, out, nout, info, q); if (q && st >> 30 == 3) iosb_put(q->iosb, st, 0); obj_put(o); set_err(c, old); return st; }
    if (o->type != OBJ_FILE) { obj_put(o); return 0xC0000010u; }
    File *f = (File *)o;
    if (f->ops) st = dev_send(c, f, op, code, 0, in, nin, out, nout, info, q);
    else {
        u32 got = 0, e = nhan2_ioctl ? (u32)nhan2_ioctl(h, code, in, nin, out, nout, &got) : 1;
        st = to_status(e); *info = got;
        if (q && st >> 30 == 3) iosb_put(q->iosb, st, 0);
        else if (q) {
            if (q->event & ~1ull) WIN("ResetEvent", q->event & ~1ull);
            if (f->notify & 1 && !st) { iosb_put(q->iosb, st, got); if (q->event & ~1ull) signal_handle(q->event & ~1ull); } else dev_finish(f, q, st, got);
        }
    }
    obj_put(o); set_err(c, old); return st;
}
static void file_sparse(u64 h, bool on) {
    File *f = (File *)handle_get(h, OBJ_FILE); struct stat st; FileMeta m; if (!f) return;
    if (f->fd >= 0 && f->type == FT_DISK && !fstat(f->fd, &st)) { meta_read(f->host, f->fd, &st, &m); if (!!(m.attr & FA_SPARSE) != on) { m.attr ^= FA_SPARSE; meta_write(f->host, f->fd, &st, &m, !(st.st_mode & 0222)); } }
    obj_put(&f->o);
}
F(DeviceIoControl) { // (tay cầm, mã, vào, cỡ, ra, cỡ, *đã trả, OVERLAPPED)
    Ov *ov = P(Ov, 7); DevIo q = { .iosb = (u64)ov, .event = ov ? ov->event : 0, .ctx = (u64)ov }; u64 info;
    u32 st = any_ioctl(c, arg(c, 0), U32(1) >> 16 == 9 ? DEV_FSCTL : DEV_IOCTL, U32(1), P(void, 2), U32(3), P(void, 4), U32(5), &info, ov ? &q : NULL);
    if (P(u32, 6) && st != 0x103) *P(u32, 6) = (u32)info;
    if (!st && U32(1) == 0x900C4) file_sparse(arg(c, 0), !P(u8, 2) || !U32(3) || *P(u8, 2)); // FSCTL_SET_SPARSE
    return st == 0x103 || st >> 31 ? fail(c, nt_to_win(st)) : 1;
}
static u64 nt_ioctl(Cpu *c, int op) { // tay cầm, sự kiện, APC, ngữ cảnh, khối trạng thái, mã, vào, cỡ, ra, cỡ
    u64 *io = P(u64, 4), info; if (!io) return 0xC0000005u;
    DevIo q = { .iosb = (u64)io, .event = arg(c, 1), .apc = arg(c, 2), .ctx = arg(c, 3), .nt = true }; if (q.apc) q.thread = handle_get(~0ull - 1, OBJ_THREAD);
    u32 st = any_ioctl(c, arg(c, 0), op, U32(5), P(void, 6), U32(7), P(void, 8), U32(9), &info, &q);
    if (st != 0x103 && q.thread) obj_put(q.thread);
    return st;
}
F(NtDeviceIoControlFile) { return nt_ioctl(c, DEV_IOCTL); }
F(NtFsControlFile) { return nt_ioctl(c, DEV_FSCTL); }
static bool dev_nt_rw(Cpu *c, bool wr, u32 *st) { // NtReadFile, NtWriteFile: false nếu handle không phải thiết bị
    u32 old = get_err(c); File *f = (File *)handle_get(arg(c, 0), OBJ_FILE); set_err(c, old);
    if (!f || !f->ops) { if (f) obj_put(&f->o); return false; }
    u64 info; const i64 *at = P(i64, 7); u32 n = U32(6); void *buf = P(void, 5);
    DevIo q = { .iosb = arg(c, 4), .event = arg(c, 1), .apc = arg(c, 2), .ctx = arg(c, 3), .nt = true }; if (q.apc) q.thread = handle_get(~0ull - 1, OBJ_THREAD);
    *st = !(f->access & (wr ? A_WRITE | A_APPEND : A_READ)) ? 0xC0000022u : dev_send(c, f, wr ? DEV_WRITE : DEV_READ, 0, at && *at >= 0 ? (u64)*at : 0, wr ? buf : NULL, wr ? n : 0, wr ? NULL : buf, wr ? 0 : n, &info, &q);
    if (*st != 0x103 && q.thread) obj_put(q.thread);
    obj_put(&f->o); return true;
}

// vigil-run: mở một EXE Windows x64.
#include "nt_ext.h"
#include "toi_uu.h"
#include "frame_log.h"
#include "bo_nho.h"
#include <signal.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

void pe_start(const char *host_exe, bool check_only);
void seh_install_signals(void);
void shared_page_init(void);
bool jit_init(void);

static void usage(void) {
    puts("vigil-run [lựa chọn] chuong-trinh.exe [tham số của chương trình]\n"
         "  --root THUMUC   thư mục đóng vai ổ C:\\ (mặc định ~/.vigil/c)\n"
         "  --check         chỉ liệt kê những hàm Windows mà EXE cần nhưng engine chưa có\n"
         "  --interp        chạy từng lệnh, không dịch sang ARM64 (chậm, để đối chiếu)\n"
         "  --tso           giữ thứ tự ghi nhớ kiểu x86 ngay từ đầu, không chờ tới luồng thứ hai\n"
         "  --trace         in mọi lời gọi Windows API ra stderr\n"
         "  --stats         in thống kê khi xong\n"
         "  --toi-uu        in bảng các lớp tối ưu và tóm tắt khung khi xong (như VIGIL_STATS=1)\n"
         "  --opt DANHSACH  bật tắt lớp tối ưu, ví dụ \"gpu.gop=0;nhip.dem=1\", \"tat\", \"bat\" (như VIGIL_OPT)");
}

// Ghép tham số theo đúng luật tách dòng lệnh của Windows
static char *command_line(int n, char **v) {
    size_t cap = 16;
    for (int i = 0; i < n; i++) cap += 2 * strlen(v[i]) + 4;
    char *line = malloc(cap), *o = line;
    if (!line) die("hết bộ nhớ");
    for (int i = 0; i < n; i++) {
        const char *s = v[i];
        bool quote = !*s || strpbrk(s, " \t\"");
        if (i) *o++ = ' ';
        if (quote) *o++ = '"';
        for (int slashes = 0;; s++) {
            if (*s == '\\') { slashes++; continue; }
            int k = *s == '"' ? 2 * slashes + 1 : !*s && quote ? 2 * slashes : slashes;
            while (k--) *o++ = '\\';
            slashes = 0;
            if (!*s) break;
            *o++ = *s;
        }
        if (quote) *o++ = '"';
    }
    *o = 0;
    return line;
}

// Tách ngược lại theo đúng luật của Windows, để có g_argv khi dòng lệnh đến từ tiến trình mẹ
static void split_line(const char *s) {
    char **v = malloc((strlen(s) / 2 + 3) * sizeof(*v)), *o = malloc(strlen(s) + 2); int n = 0;
    if (!v || !o) die("hết bộ nhớ");
    if (*s == '"') { v[n++] = o; for (s++; *s && *s != '"'; s++) *o++ = *s; if (*s) s++; } // tên chương trình: dấu \ không có nghĩa đặc biệt
    else { v[n++] = o; while (*s && *s != ' ' && *s != '\t') *o++ = *s++; }
    *o++ = 0;
    for (;;) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        v[n++] = o;
        for (bool q = false; *s && (q || (*s != ' ' && *s != '\t'));) {
            int k = 0;
            while (*s == '\\') { k++; s++; }
            if (*s == '"') {
                for (int i = 0; i < k / 2; i++) *o++ = '\\';
                if (k & 1) *o++ = *s++;
                else if (q && s[1] == '"') { *o++ = '"'; s += 2; }
                else { q = !q; s++; }
            } else { while (k--) *o++ = '\\'; if (*s && (q || (*s != ' ' && *s != '\t'))) *o++ = *s++; }
        }
        *o++ = 0;
    }
    v[n] = NULL; g_argc = n; g_argv = v;
}


static struct timespec began;
static bool opt_table;
void main_report(void); void jit_help_print(void);
void main_report(void) {
    if (fl_on()) fl_finish(stderr);
    if (atomic_load(&ram_stats)) { ram_line(stderr); ram_detail(stderr); }
    if (opt_table) { frame_report(stderr); opt_report(stderr); ram_report(stderr); }
    else if (lock_trace) opt_counters(stderr);
    if (!opt_stats) return;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    fprintf(stderr, "vigil: %.3f giây, %lu khối, %lu lệnh x86 đã dịch, %lu byte ARM64, %lu lần gọi API ở luồng cuối\n",
            (double)(t.tv_sec - began.tv_sec) + (double)(t.tv_nsec - began.tv_nsec) * 1e-9, (long)blocks_made, (long)insns_made, (long)host_bytes, self ? (long)self->cpu.native : 0);
    jit_help_print();
}

void priority_begin(void); // nt_core.c
static bool run_driver; // tiến trình này là máy chủ của một driver .sys (nt_driver_may.c)
static _Noreturn void run(const char *exe, bool check, bool force_tso) {
    pe_start(exe, check);
    gate_init();
    use_jit = !opt_interp && jit_init();
    if (force_tso) enable_tso();
    seh_install_signals();
    proc_begin();
    priority_begin();
    modules_attach(self, 1);
    extern void svc_boot(void);
    if (opt_on(OPT_SYS_SERVICES) && proc_parent()==4) svc_boot();
    u64 peb = *(u64 *)(self->teb + TEB_PEB);
    if (!exe) {
        extern u32 msiexec_main(Cpu *), driver_main(Cpu *);
        atomic_store(&self->cpu.in_api, 1);
        process_exit(run_driver ? driver_main(&self->cpu) : msiexec_main(&self->cpu));
    }
    if (!main_module->entry && main_module->size) {
        // PE32+ thuần IL có thể chỉ ghi token Main trong IMAGE_COR20_HEADER.
        u32 size;
        u32 clr[6] = {0};
        const void *header = pe_dir(main_module, 14, &size);
        if (header && size >= 72) memcpy(clr, header, sizeof clr);
        if (clr[0] >= 72 && clr[0] <= size &&
            (clr[4] & 0x11) == 1 && clr[5] && clr[2] && clr[3] &&
            (u64)clr[2] + clr[3] <= main_module->size)
            main_module->entry = api_address("mscoree", "_CorExeMain");
    }
    if (!main_module->entry) die("EXE không có điểm vào");
    atomic_store(&self->cpu.in_api, 1);                                 // như run_stages() trong nt_thread.c
    process_exit((u32)guest_call(&self->cpu, main_module->entry, 1, &peb));
}
static void opt_begin(const char *exe) { // thư mục gốc đã biết
    const char *f = getenv("VIGIL_OPT_FILE"), *s = getenv("VIGIL_STATS"), *r = getenv("VIGIL_ROOT"), *h = getenv("HOME");
    char path[1200];
    if (vg_root[0]) r = vg_root;
    if (r && *r) snprintf(path, sizeof(path), "%s/ProgramData/Vigil/toi-uu.txt", r); else snprintf(path, sizeof(path), "%s/.vigil/c/ProgramData/Vigil/toi-uu.txt", h && *h ? h : "/tmp");
    opt_load(f && *f ? f : path);
    if (s && *s && strcmp(s, "0")) opt_table = true;
    ram_stats_start();
    frame_session(exe);
}
static void begin(void) { clock_gettime(CLOCK_MONOTONIC, &began); signal(SIGPIPE, SIG_IGN); run_init(); shared_page_init(); }

// Tiến trình con: mọi thứ nằm trong gói khởi động mà mẹ đưa qua một fd
static _Noreturn void run_child(int fd) {
    StartBlob b;
    if (!proc_start_read(fd, &b)) die("gói khởi động hỏng");
    opt_interp = b.interp; opt_stats = b.stats;
    cmdline_utf8 = b.line ? b.line : "";
    // Restrict the V8 interpreter experiment to HoYoPlay's renderer.
    const char *path = b.exe ? b.exe : "";
    const char *leaf = strrchr(path,'/');
    leaf = leaf ? leaf+1 : path;
    const char *back = strrchr(leaf,'\\');
    if (back) leaf = back+1;
    static const char role[] = " --type=renderer";
    const char *renderer = strstr(cmdline_utf8,role);
    const char *after = renderer ? renderer + sizeof(role)-1 : NULL;
    const char *profile = getenv("VIGIL_CEF_JITLESS");
    if (!strcasecmp(leaf,"HYPHelper.exe") && after &&
        (!*after || *after==' ' || *after=='\t') && (!profile || strcmp(profile,"0")) &&
        !strstr(cmdline_utf8,"--js-flags")) {
        size_t n = strlen(cmdline_utf8);
        static const char extra[] = " --js-flags=--jitless";
        char *line = n < 32767-sizeof extra ? malloc(n+sizeof extra) : NULL;
        if (line) {
            memcpy(line,cmdline_utf8,n);
            memcpy(line+n,extra,sizeof extra);
            cmdline_utf8=line;
            if (getenv("VIGIL_HISTORY")) fprintf(stderr,"[R1818] CEF renderer requested jitless\n");
        }
    }
    split_line(cmdline_utf8);
    opt_begin(b.exe);
    begin();
    proc_start_handles();
    if (b.script && (run_driver = !strcmp(b.script,"@driver"))) run(NULL, false, b.tso);
    if (b.script && !strcmp(b.script,"@msiexec")) run(NULL, false, b.tso);
    if (b.script) { u32 r; proc_begin(); r = cmd_main(b.script); proc_end(r); _exit(r & 255 ? (int)(r & 255) : r != 0); }
    run(b.exe, false, b.tso);
}

#ifdef VIGIL_QA_USB
int qa_usb_mount(const char *exe);
#endif
int main(int argc, char **argv) {
#ifdef VIGIL_QA_USB
    if (argc == 3 && !strcmp(argv[1], "--start") && qa_usb_mount(NULL))
        die("USB test volume unavailable");
#endif
    (void)syscall(SYS_membarrier, 16, 0, 0); // đăng ký khi còn một luồng thì xong ngay; đợi tới gate_init (đã có luồng khác) thì nhân phải chờ hết một lượt RCU, 5 tới 30 ms
    bool check = false, force_tso = false;
    int i = 1;
    if (argc == 3 && !strcmp(argv[1], "--start")) run_child(atoi(argv[2]));
    for (; i < argc && !strncmp(argv[i], "--", 2); i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--root") && i + 1 < argc) snprintf(vg_root, sizeof(vg_root), "%s", argv[++i]);
        else if (!strcmp(a, "--check")) check = true;
        else if (!strcmp(a, "--interp")) opt_interp = true;
        else if (!strcmp(a, "--tso")) force_tso = true;
        else if (!strcmp(a, "--trace")) trace_api = true;
        else if (!strcmp(a, "--stats")) opt_stats = true;
        else if (!strcmp(a, "--toi-uu")) { opt_table = true; setenv("VIGIL_STATS", "1", 1); } // tiến trình con cũng in
        else if (!strcmp(a, "--opt") && i + 1 < argc) setenv("VIGIL_OPT", argv[++i], 1);
        else { usage(); return strcmp(a, "--help") ? 2 : 0; }
    }
    if (i == argc) { usage(); return 2; }
    struct stat st;
    if (stat(argv[i], &st)) die("không thấy tệp %s", argv[i]);
    if (vg_root[0]) {
        mkdir(vg_root, 0755);
        char full[4096];
        if (!realpath(vg_root, full) || strlen(full) >= sizeof(vg_root)) die("không dùng được thư mục %s", vg_root);
        strcpy(vg_root, full);
    }
    char exe[4096], win[1100];
    if (!realpath(argv[i], exe)) die("không mở được %s", argv[i]);
#ifdef VIGIL_QA_USB
    if (qa_usb_mount(argv[i])) die("USB test volume unavailable");
#endif
    opt_init();
    opt_begin(exe);
    begin();
    path_win(exe, win, sizeof(win));
    // Cùng lối vào với msiexec do CreateProcess gọi.
    if (strlen(exe) >= 4 && !strcasecmp(exe + strlen(exe) - 4, ".msi")) {
        g_argc = argc - i + 2;
        g_argv = calloc((size_t)g_argc + 1, sizeof *g_argv);
        if (!g_argv) die("msiexec");
        g_argv[0] = "msiexec.exe";
        g_argv[1] = "/i";
        g_argv[2] = win;
        for (int k = i + 1; k < argc; k++) g_argv[k - i + 2] = argv[k];
        cmdline_utf8 = command_line(g_argc, g_argv);
        run(NULL, false, force_tso);
    }
    g_argc = argc - i;
    g_argv = argv + i;
    g_argv[0] = win;
    cmdline_utf8 = command_line(g_argc, g_argv);
    run(exe, check, force_tso);
}

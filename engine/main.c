// vigil-run: mở một EXE Windows x64.
#include "nt_ext.h"
#include <signal.h>
#include <sys/stat.h>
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
         "  --stats         in thống kê khi xong");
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
void main_report(void);
void main_report(void) {
    if (!opt_stats) return;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    fprintf(stderr, "vigil: %.3f giây, %lu khối, %lu lệnh x86 đã dịch, %lu byte ARM64, %lu lần gọi API ở luồng cuối\n",
            (double)(t.tv_sec - began.tv_sec) + (double)(t.tv_nsec - began.tv_nsec) * 1e-9, (long)blocks_made, (long)insns_made, (long)host_bytes, self ? (long)self->cpu.native : 0);
}

static _Noreturn void run(const char *exe, bool check, bool force_tso) {
    pe_start(exe, check);
    use_jit = !opt_interp && jit_init();
    if (force_tso) enable_tso();
    seh_install_signals();
    proc_begin();
    modules_attach(self, 1);
    u64 peb = *(u64 *)(self->teb + TEB_PEB);
    if (!main_module->entry) die("EXE không có điểm vào");
    process_exit((u32)guest_call(&self->cpu, main_module->entry, 1, &peb));
}
static void begin(void) { clock_gettime(CLOCK_MONOTONIC, &began); signal(SIGPIPE, SIG_IGN); run_init(); shared_page_init(); }

// Tiến trình con: mọi thứ nằm trong gói khởi động mà mẹ đưa qua một fd
static _Noreturn void run_child(int fd) {
    StartBlob b;
    if (!proc_start_read(fd, &b)) die("gói khởi động hỏng");
    opt_interp = b.interp; opt_stats = b.stats;
    cmdline_utf8 = b.line ? b.line : "";
    split_line(cmdline_utf8);
    begin();
    proc_start_handles();
    if (b.script) { u32 r; proc_begin(); r = cmd_main(b.script); proc_end(r); _exit(r & 255 ? (int)(r & 255) : r != 0); }
    run(b.exe, false, b.tso);
}

int main(int argc, char **argv) {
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
    begin();
    char exe[4096], win[1100];
    if (!realpath(argv[i], exe)) die("không mở được %s", argv[i]);
    path_win(exe, win, sizeof(win));
    g_argc = argc - i;
    g_argv = argv + i;
    g_argv[0] = win;
    cmdline_utf8 = command_line(g_argc, g_argv);
    run(exe, check, force_tso);
}

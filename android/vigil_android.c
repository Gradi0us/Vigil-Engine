// Khởi động engine trong tiến trình của app Android, và lớp JNI mỏng phủ lên vigil_android.h.
#include "vigil_android.h"
#include "screen.h"
#include "bo_nho.h"
#include "snd.h"
#include "toi_uu.h"
#include "gpu_compile_stats.h"
#include <sys/prctl.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <jni.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

int vigil_main(int argc, char **argv);                  // main.c, dịch với -Dmain=vigil_main
void bionic_begin(void); void relay_join(void);
__attribute__((visibility("default"))) int vigil_run_main(int argc, char **argv);
int vigil_run_main(int argc, char **argv) {
    // Only parse the private option inserted before the exe by vigil_desk_run.
    if (argc > 4 && !strcmp(argv[1], "--root") && !strncmp(argv[3], "--vg-profile=", 13)) {
        char *end;
        long mask = strtol(argv[3]+13, &end, 10);
        if (*end || mask < 0 || mask > 31 || end == argv[3]+13) return 2;
        // Windowed apps must stay attached to their existing shared desktop.
        char opts[96];
        snprintf(opts, sizeof opts, "he.driver=%d;he.dichvu=%d;ban.chung=1", !!(mask&1), !!(mask&2));
        const char *old = getenv("VIGIL_OPT");
        char *merged = NULL;
        if (asprintf(&merged, "%s;%s", old ? old : "", opts) < 0) return 2;
        setenv("VIGIL_OPT", merged, 1);
        free(merged);
        opt_live(opts);
        if (mask & 4) setenv("VIGIL_HID_REPORTS", "1", 1); else unsetenv("VIGIL_HID_REPORTS");
        if (mask & 16) setenv("VIGIL_SHARED_EVENTS", "1", 1); else unsetenv("VIGIL_SHARED_EVENTS");
        memmove(argv + 3, argv + 4, (size_t)(argc-3) * sizeof(*argv));
        argc--;
    }
    bionic_begin(); relay_join(); if (getenv("VIGIL_BAN")) ban_init(); return vigil_main(argc, argv); } // run_main.c gọi
void bionic_begin(void);
void relay_host(void); void relay_stop(void); // chuyen_man.c
enum { ARGS = 64 };
#define TAG "vigil"
static void nap(long ms) { nanosleep(&(struct timespec){ ms / 1000, ms % 1000 * 1000000 }, NULL); }

// ---- giữ chỗ cho những địa chỉ Windows cố định, trước khi máy ảo Java lấy mất ----
static struct { u64 at, size; bool held; const char *what; } spots[] = {
    { 0x7ffe0000, 0x10000, false, "trang giờ của Windows" }, { 0x140000000, 0x10000000, false, "ảnh EXE 64 bit" }, { 0x180000000, 0x10000000, false, "ảnh DLL 64 bit" },
    { 0x400000, 0x1000000, false, "ảnh EXE 32 bit" }, { 0x10000000, 0x2000000, false, "ảnh DLL 32 bit" } };
static void spots_hold(void) {
    for (size_t i = 0; i < sizeof spots / sizeof *spots; i++) {
        void *p = mmap((void *)spots[i].at, spots[i].size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); // không có MAP_FIXED: chỗ đã có chủ thì máy trả về chỗ khác
        spots[i].held = p == (void *)spots[i].at;
        if (!spots[i].held && p != MAP_FAILED) munmap(p, spots[i].size);
        __android_log_print(spots[i].held ? ANDROID_LOG_INFO : ANDROID_LOG_WARN, TAG, "%#llx (%s): %s", (unsigned long long)spots[i].at, spots[i].what, spots[i].held ? "còn trống" : "ĐÃ CÓ CHỦ");
    }
}
static void spots_free(void) { for (size_t i = 0; i < sizeof spots / sizeof *spots; i++) if (spots[i].held) { munmap((void *)spots[i].at, spots[i].size); spots[i].held = false; } }

// ---- nhật ký: stdout và stderr đi thẳng vào tệp, để tiến trình tắt ngang cũng không mất dòng nào. Một luồng đọc theo tệp đó ----
typedef struct { int fd; void (*line)(void *, const char *, int); void *who; } Tail;
static void *tail_main(void *arg) {
    Tail t = *(Tail *)arg; free(arg);
    char b[4096], row[1024]; int n = 0; off_t at = 0;
    for (;;) {
        const ssize_t k = pread(t.fd, b, sizeof b, at);
        if (k <= 0) { nap(100); continue; }
        at += k;
        if (t.line) t.line(t.who, b, (int)k);
        for (ssize_t i = 0; i < k; i++) {
            if (b[i] != '\n' && n < (int)sizeof row - 1) { row[n++] = b[i]; continue; }
            row[n] = 0; n = 0;
            __android_log_write(ANDROID_LOG_INFO, TAG, row);
            if (b[i] != '\n') row[n++] = b[i];
        }
    }
    return NULL;
}
static bool thread_run(void *(*fn)(void *), void *arg, size_t stack) {
    pthread_t t; pthread_attr_t a;
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, stack);
    const int r = pthread_create(&t, &a, fn, arg);
    pthread_attr_destroy(&a);
    return r == 0;
}
static void log_open(const char *path, const char *tmp, void (*line)(void *, const char *, int), void *who) {
    char def[1100];
    if (!path) { snprintf(def, sizeof def, "%s/vigil.log", tmp); path = def; }
    const int fd = open(path, O_RDWR | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0660);
    if (fd < 0) { __android_log_print(ANDROID_LOG_ERROR, TAG, "không mở được nhật ký %s: %s", path, strerror(errno)); return; }
    fchmod(fd, 0660); fflush(NULL); dup2(fd, 1); dup2(fd, 2);
    const int null = open("/dev/null", O_RDONLY);
    if (null >= 0) { dup2(null, 0); if (null > 2) close(null); } // chương trình đọc bàn phím ở cửa sổ lệnh thì thấy hết tệp
    Tail *t = malloc(sizeof *t);
    if (t) { *t = (Tail){ fd, line, who }; if (!thread_run(tail_main, t, 256 << 10)) free(t); }
}

// ---- chạy ----
static int run_argc; static char *run_argv[ARGS + 1];
static _Atomic int game_tid;
static void *run_main(void *arg) {
    atomic_store(&game_tid, gettid());
    char dir[1100]; const char *exe = arg, *cut = strrchr(exe, '/');
    if (cut && cut > exe && (snprintf(dir, sizeof dir, "%.*s", (int)(cut-exe), exe) >= (int)sizeof dir || chdir(dir))) {
        fprintf(stderr,"vigil: cwd unavailable, abort launch\n");
        fflush(stderr);
        _exit(126);
    }
    spots_free();
    vigil_main(run_argc, run_argv); // không bao giờ về: chương trình xong thì process_exit kết thúc cả tiến trình
    return NULL;
}
static bool add(const char *s) { return run_argc < ARGS && (run_argv[run_argc++] = strdup(s)); }
int vigil_start(const VigilStart *s) {
    static atomic_flag once = ATOMIC_FLAG_INIT;
    if (!s || !s->exe || !s->root || !s->tmp) return -2;
    if (atomic_flag_test_and_set(&once)) return -1;
    setenv("HOME", s->tmp, 1); setenv("TMPDIR", s->tmp, 1); mkdir(s->tmp, 0700);
    add("vigil-run"); add("--root"); add(s->root);
    char *opt = strdup(s->options ? s->options : ""), *save = NULL;
    for (char *w = opt ? strtok_r(opt, " ", &save) : NULL; w; w = strtok_r(NULL, " ", &save)) {
        char *eq = strchr(w, '=');
        if (!strncmp(w, "--", 2)) add(w);
        else if (eq) { *eq = 0; setenv(w, eq + 1, 1); }
    }
    free(opt); if (getenv("VIGIL_TRACE")) add("--trace"); // đặt ở ô "thêm" của app để lần theo riêng một chương trình
    opt_init();                                         // thư viện nạp trước khi có VIGIL_OPT, nên đọc lại
    char *exe = strdup(s->exe);
    if (!exe) return -3;
    add(s->exe);
    for (const char *const *a = s->args; a && *a; a++) add(*a);
    log_open(s->log, s->tmp, s->line, s->who);
    bionic_begin(); vigil_hint_start();
    const bool desk = opt_on(OPT_DESK_SHARE);           // mặt bàn chung thay hẳn đường chuyển màn cũ
    if (!desk) relay_host();
    const char *back = getenv("VIGIL_SCREEN_BACKEND");
    if (!back || strcmp(back, "headless")) screen_backend = &screen_android;
    if (desk) ban_init();                // chủ là tiến trình của app, kể cả khi EXE đầu tiên không có cửa sổ mà chỉ mở EXE khác
    return thread_run(run_main, exe, 16 << 20) ? 0 : -3;
}
// ---- màn hình nền: tiến trình này chỉ giữ mặt bàn chung, mỗi chương trình là một tiến trình con ----
static char *desk_root;
int vigil_desk_open(const char *root, const char *tmp, const char *log) {
    static atomic_flag once = ATOMIC_FLAG_INIT;
    if (!root || !tmp) return -2;
    if (atomic_flag_test_and_set(&once)) return -1;
    setenv("HOME", tmp, 1); setenv("TMPDIR", tmp, 1); mkdir(tmp, 0700);
    const char *o = getenv("VIGIL_OPT"); char all[4096];
    snprintf(all, sizeof all, "%s%sban.chung=1", o ? o : "", o && *o ? ";" : ""); setenv("VIGIL_OPT", all, 1); // cho các tiến trình con
    char on[] = "ban.chung=1"; opt_init(); opt_live(on); // thư viện đã đọc VIGIL_OPT lúc nạp
    desk_root = strdup(root);
    log_open(log, tmp, NULL, NULL);
    spots_free(); bionic_begin();
    screen_backend = &screen_android;
    ban_init();
    return ban_on ? 0 : -3;
}
static void *reap_main(void *arg) { // nhận mã thoát, không thì con chết mà vẫn nằm lại trong bảng tiến trình
    const pid_t p = (pid_t)(intptr_t)arg; int st = 0;
    while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
    if (WIFSIGNALED(st) || WEXITSTATUS(st)) fprintf(stderr, "vigil: tiến trình %d xong, mã %d, tín hiệu %d\n", p, WIFEXITED(st) ? WEXITSTATUS(st) : -1, WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    ban_input();
    return NULL;
}
int vigil_desk_run(const char *exe, const char *const *args, const char *flags) {
    const char *run = getenv("VIGIL_CHILD"), *cut = exe ? strrchr(exe, '/') : NULL;
    if (!ban_on || !run || !cut) return -2;
    char *v[ARGS + 8], *f = strdup(flags ? flags : ""), *save = NULL, dir[1100]; int n = 0;
    if (!f) return -3;
    v[n++] = (char *)run; v[n++] = "--root"; v[n++] = desk_root;
    for (char *w = strtok_r(f, " ", &save); w && n < ARGS; w = strtok_r(NULL, " ", &save)) if (!strncmp(w, "--", 2)) v[n++] = w;
    v[n++] = (char *)exe;
    for (const char *const *a = args; a && *a && n < ARGS + 7; a++) v[n++] = (char *)*a;
    v[n] = NULL;
    snprintf(dir, sizeof dir, "%.*s", (int)(cut - exe), exe);
    const pid_t p = fork();
    if (!p) { // chỉ dùng lời gọi nhân tới lúc exec: luồng khác có thể đang giữ khoá của malloc
        sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
        for (int s = 1; s < 32; s++) if (s != SIGPIPE) signal(s, SIG_DFL);
        if (chdir(dir)) _exit(126);
        execv(run, v);
        static const char bad[] = "vigil: không mở được libvigilrun.so\n"; if (write(2, bad, sizeof bad - 1) < 0) {}
        _exit(127);
    }
    free(f);
    if (p < 0) return -3;
    if (!thread_run(reap_main, (void *)(intptr_t)p, 64 << 10)) signal(SIGCHLD, SIG_IGN);
    return p;
}

static void *stop_main(void *arg) { (void)arg; nap(3000); fprintf(stderr, "vigil: chương trình không chịu đóng sau 3 giây, cắt\n"); fflush(NULL); relay_stop(); _exit(130); }
void vigil_stop(void) {
    static atomic_flag once = ATOMIC_FLAG_INIT;
    if (atomic_flag_test_and_set(&once)) return;
    vigil_close_request();
    if (!thread_run(stop_main, NULL, 256 << 10)) { relay_stop(); _exit(130); }
}
void vigil_background(bool on) {
    vigil_metrics_background(on);
    role_app_background(on);
    snd_background(on);
}

// ======== JNI: com.vigil.engine.Engine ========
static JavaVM *vm; static jclass engine; static jmethodID on_log, on_rumble, on_renew;
static JNIEnv *env_here(void) { // luồng của engine lần đầu gọi sang Java thì gắn vào máy ảo, và ở lại tới khi tiến trình tắt
    JNIEnv *e = NULL;
    if ((*vm)->GetEnv(vm, (void **)&e, JNI_VERSION_1_6) == JNI_OK) return e;
    return (*vm)->AttachCurrentThreadAsDaemon(vm, &e, NULL) == JNI_OK ? e : NULL;
}
static void java_log(void *who, const char *text, int n) { // gửi mảng byte: NewStringUTF sẽ dừng app nếu chữ không đúng kiểu của nó
    (void)who;
    JNIEnv *e = env_here();
    jbyteArray a = e ? (*e)->NewByteArray(e, n) : NULL;
    if (!a) return;
    (*e)->SetByteArrayRegion(e, a, 0, n, (const jbyte *)text);
    (*e)->CallStaticVoidMethod(e, engine, on_log, a);
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    (*e)->DeleteLocalRef(e, a);
}
static void java_renew(void *who) {
    (void)who;
    JNIEnv *e = env_here();
    if (!e) return;
    (*e)->CallStaticVoidMethod(e, engine, on_renew);
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
}
static void java_rumble(void *who, int i, int low, int high) {
    (void)who;
    JNIEnv *e = env_here();
    if (!e) return;
    (*e)->CallStaticVoidMethod(e, engine, on_rumble, i, low, high);
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
}
static char *copy_text(JNIEnv *e, jstring s) { // UTF-8 thật, lấy qua String.getBytes: GetStringUTFChars viết ký tự ngoài BMP theo kiểu riêng của Java
    if (!s) return NULL;
    jclass k = (*e)->GetObjectClass(e, s);
    jmethodID m = (*e)->GetMethodID(e, k, "getBytes", "(Ljava/lang/String;)[B");
    jstring utf = (*e)->NewStringUTF(e, "UTF-8");
    jbyteArray b = m && utf ? (jbyteArray)(*e)->CallObjectMethod(e, s, m, utf) : NULL;
    if ((*e)->ExceptionCheck(e) || !b) { (*e)->ExceptionClear(e); return NULL; }
    const jsize n = (*e)->GetArrayLength(e, b);
    char *o = malloc((size_t)n + 1);
    if (o) { (*e)->GetByteArrayRegion(e, b, 0, n, (jbyte *)o); o[n] = 0; }
    (*e)->DeleteLocalRef(e, b); (*e)->DeleteLocalRef(e, utf); (*e)->DeleteLocalRef(e, k);
    return o;
}
static jint j_start(JNIEnv *e, jclass c, jstring exe, jobjectArray args, jstring root, jstring tmp, jstring log, jstring options) {
    (void)c;
    char *v[ARGS + 1] = { 0 }; int n = args ? (*e)->GetArrayLength(e, args) : 0;
    if (n > ARGS) n = ARGS;
    for (int i = 0; i < n; i++) { jstring a = (jstring)(*e)->GetObjectArrayElement(e, args, i); v[i] = copy_text(e, a); if (!v[i]) v[i] = strdup(""); (*e)->DeleteLocalRef(e, a); }
    char *t[5] = { copy_text(e, exe), copy_text(e, root), copy_text(e, tmp), copy_text(e, log), copy_text(e, options) };
    vigil_on_rumble(java_rumble, NULL); vigil_on_renew(java_renew, NULL);
    const VigilStart s = { t[0], (const char *const *)v, t[1], t[2], t[3], t[4], java_log, NULL };
    const int r = vigil_start(&s);
    for (int i = 0; i < 5; i++) free(t[i]);
    for (int i = 0; i < n; i++) free(v[i]);
    return r;
}
static void j_surface(JNIEnv *e, jclass c, jobject s) { (void)c; ANativeWindow *w = s ? ANativeWindow_fromSurface(e, s) : NULL; vigil_surface(w); if (w) ANativeWindow_release(w); }
static void j_stop(JNIEnv *e, jclass c) { (void)e; (void)c; vigil_stop(); }
static void j_background(JNIEnv *e, jclass c, jboolean on) { (void)e; (void)c; vigil_background(on); }
static void j_touch(JNIEnv *e, jclass c, jint a, jint f, jfloat x, jfloat y) { (void)e; (void)c; vigil_touch(a, f, x, y); }
static void j_pointer(JNIEnv *e, jclass c, jfloat x, jfloat y) { (void)e; (void)c; vigil_pointer(x, y); }
static void j_motion(JNIEnv *e, jclass c, jint x, jint y) { (void)e; (void)c; vigil_motion(x, y); }
static void j_button(JNIEnv *e, jclass c, jint b, jboolean down) { (void)e; (void)c; vigil_button(b, down); }
static void j_wheel(JNIEnv *e, jclass c, jint d) { (void)e; (void)c; vigil_wheel(d); }
static jboolean j_key(JNIEnv *e, jclass c, jint k, jboolean down) { (void)e; (void)c; return vigil_android_key(k, down); }
static void j_text(JNIEnv *e, jclass c, jint ch) { (void)e; (void)c; vigil_text((u32)ch); }
static void j_pad(JNIEnv *e, jclass c, jint i, jboolean on, jint buttons, jint lt, jint rt, jint lx, jint ly, jint rx, jint ry) {
    (void)e; (void)c;
    const VigilPad p = { (u16)buttons, (u8)lt, (u8)rt, (i16)lx, (i16)ly, (i16)rx, (i16)ry };
    vigil_pad(i, on ? &p : NULL);
}
static void j_vk(JNIEnv *e, jclass c, jint vk, jboolean down) { (void)e; (void)c; vigil_key(vk, down); }
extern uint64_t fluid_submitted(void);
extern uint64_t fluid_generated_total(void);
extern _Atomic int vigil_metric_api;
static jlong j_submitted(JNIEnv *e, jclass c) {
    (void)e; (void)c;
    return image_level[IMAGE_FLUID] == 2 ? (jlong)fluid_submitted() : -1;
}
static jlong j_frames(JNIEnv *e, jclass c) { (void)e; (void)c; return (jlong)vigil_frames(); }
extern i32 vigil_present_tid(void);
extern void dvk_memory_stats(u64 out[8]);
extern uint64_t vigil_guest_vk_bytes(void);
static jdoubleArray j_metric(JNIEnv *e, jclass c) {
    (void)c;
    u64 vk[8];
    dvk_memory_stats(vk);
    // Direct vulkan-1.dll allocations bypass the GL/D3D suballocator.
    const uint64_t direct = vigil_guest_vk_bytes();
    RamInfo m;
    ram_info(&m);
    ram_guest(&m); // cùng cách tính với GlobalMemoryStatusEx
    jdouble values[] = { direct == UINT64_MAX ? -1 : (double)vk[0] + direct,
                         direct == UINT64_MAX ? -1 : (double)vk[1] + direct, (double)atomic_load(&ram_pages.used),
                         (double)m.total, (double)m.swap_total, atomic_load(&game_tid), vigil_present_tid(), (double)fluid_generated_total(), atomic_load(&vigil_metric_api) };
    const jsize n = (jsize)(sizeof values / sizeof values[0]);
    jdoubleArray a = (*e)->NewDoubleArray(e, n);
    if (a) (*e)->SetDoubleArrayRegion(e, a, 0, n, values);
    return a;
}
static jlong j_guest_exit(JNIEnv *e, jclass c) {
    (void)e; (void)c;
    extern _Atomic int64_t vigil_guest_exit;
    return (jlong)atomic_load(&vigil_guest_exit);
}
static jstring j_gpu_model(JNIEnv *e, jclass c) {
    (void)c;
    const char *name = vigil_compile_gpu();
    if (!name) return NULL;
    // Driver strings are UTF-8. Restrict the diagnostic label to printable
    // ASCII before passing to JNI's modified UTF-8 interface.
    char safe[96];
    size_t n = 0;
    for (; n + 1 < sizeof safe && name[n]; n++)
        safe[n] = name[n] >= 32 && name[n] < 127 ? name[n] : ' ';
    safe[n] = 0;
    return (*e)->NewStringUTF(e, safe);
}
static jlongArray j_compile_stats(JNIEnv *e, jclass c) {
    (void)c;
    if (!vigil_compile_gpu()) return NULL;
    jlong v[VC_FIELDS];
    for (int i = 0; i < VC_FIELDS; i++)
        v[i] = (jlong)atomic_load_explicit(vigil_compile+i, memory_order_relaxed);
    jlongArray a = (*e)->NewLongArray(e, VC_FIELDS);
    if (a) (*e)->SetLongArrayRegion(e, a, 0, VC_FIELDS, v);
    return a;
}
static jdoubleArray j_timings(JNIEnv *e, jclass c) {
    (void)c;
    if (!atomic_load(&ram_stats)) return NULL;
    double t[4]; timing_read(t);
    jdoubleArray a = (*e)->NewDoubleArray(e, 4);
    if (a) (*e)->SetDoubleArrayRegion(e, a, 0, 4, t);
    return a;
}
static jint j_gaps(JNIEnv *e, jclass c, jfloatArray out) {
    (void)c;
    float g[1024]; const jsize cap = (*e)->GetArrayLength(e, out); const int n = vigil_gaps(g, cap < 1024 ? cap : 1024);
    if (n > 0) (*e)->SetFloatArrayRegion(e, out, 0, n, g);
    return n;
}
static jint j_hint(JNIEnv *e, jclass c, jboolean on, jlong ns) { (void)e; (void)c; vigil_hint(on, ns); return vigil_hinted(); }
static jbyteArray bytes_of(JNIEnv *e, const char *p, size_t n) { jbyteArray a = (*e)->NewByteArray(e, (jsize)n); if (a) (*e)->SetByteArrayRegion(e, a, 0, (jsize)n, (const jbyte *)p); return a; }
static jbyteArray j_opts(JNIEnv *e, jclass c) { // mỗi dòng: tên, mặc định, đổi được khi đang chạy, đang bật, số lần, việc nó làm, thuộc mức "cao", đã có mã
    (void)c;
    char *b = malloc(OPT_COUNT * 512u); size_t n = 0;
    if (!b) return NULL;
#define X(id, name, def, live, what) n += (size_t)snprintf(b + n, 512, "%s\t%d\t%d\t%d\t%llu\t%.300s\t%d\t%d\n", name, def, live, opt_on(OPT_##id), (unsigned long long)atomic_load(&vg_opt_hits[OPT_##id]), what, opt_fast(OPT_##id), opt_ready(OPT_##id));
    OPTS(X)
#undef X
    jbyteArray a = bytes_of(e, b, n); free(b);
    return a;
}
static jboolean j_opt_set(JNIEnv *e, jclass c, jstring name, jint on) { // chỉ những công tắc đổi được giữa lúc chạy
    (void)c;
    static const u8 live[OPT_COUNT] = {
#define X(id, name, def, live, what) live,
        OPTS(X)
#undef X
    };
    char *n = copy_text(e, name);
    if (n && image_set(n, on)) { free(n); return JNI_TRUE; }
    const int k = n ? opt_find(n) : -1; free(n);
    if (k < 0 || !live[k]) return JNI_FALSE;
    atomic_store(&vg_opt[k], on != 0);
    return JNI_TRUE;
}
static jbyteArray j_opt_report(JNIEnv *e, jclass c) {
    (void)c;
    char *b = NULL; size_t n = 0; FILE *f = open_memstream(&b, &n);
    if (!f) return NULL;
    opt_report(f); fclose(f);
    jbyteArray a = b ? bytes_of(e, b, n) : NULL; free(b);
    return a;
}
static jintArray j_sound(JNIEnv *e, jclass c) { // hụt, mở lại, độ trễ tính bằng mẫu ở 48 kHz, số nguồn
    (void)c;
    SndStats s = { 0 }; snd_stats(&s);
    const jint v[4] = { (jint)s.underruns, (jint)s.restarts, s.latency, s.voices };
    jintArray a = (*e)->NewIntArray(e, 4); if (a) (*e)->SetIntArrayRegion(e, a, 0, 4, v);
    return a;
}
static jint j_desk_open(JNIEnv *e, jclass c, jstring root, jstring tmp, jstring log) {
    (void)c; char *t[3] = { copy_text(e, root), copy_text(e, tmp), copy_text(e, log) };
    const int r = vigil_desk_open(t[0], t[1], t[2]);
    for (int i = 0; i < 3; i++) free(t[i]);
    return r;
}
static jint j_desk_run(JNIEnv *e, jclass c, jstring exe, jobjectArray args, jstring flags) {
    (void)c; char *v[ARGS + 1] = { 0 }; int n = args ? (*e)->GetArrayLength(e, args) : 0;
    if (n > ARGS) n = ARGS;
    for (int i = 0; i < n; i++) { jstring a = (jstring)(*e)->GetObjectArrayElement(e, args, i); v[i] = copy_text(e, a); if (!v[i]) v[i] = strdup(""); (*e)->DeleteLocalRef(e, a); }
    char *x = copy_text(e, exe), *f = copy_text(e, flags);
    const int r = vigil_desk_run(x, (const char *const *)v, f);
    free(x); free(f); for (int i = 0; i < n; i++) free(v[i]);
    return r;
}
static jbyteArray j_desk_rows(JNIEnv *e, jclass c) { (void)c; enum { CAP = 128 << 10 }; char *b = malloc(CAP); if (!b) return NULL; const int n = ban_rows(b, CAP); jbyteArray a = bytes_of(e, b, (size_t)n); free(b); return a; }
static jbyteArray j_tray_rows(JNIEnv *e, jclass c) {
    (void)c;
    char rows[20 << 10];
    int n = ban_tray_rows(rows, sizeof rows);
    return bytes_of(e, rows, (size_t)n);
}
static jboolean j_tray_select(JNIEnv *e, jclass c, jint cookie) {
    (void)e; (void)c;
    return ban_tray_select((u32)cookie);
}
static jint j_desk_wait(JNIEnv *e, jclass c, jint seen, jint ms) { (void)e; (void)c; return (jint)ban_wait((u32)seen, ms); }
static void j_desk_do(JNIEnv *e, jclass c, jint h, jint what, jint l, jint t, jint r, jint b) { (void)e; (void)c; ban_do_rect((u32)h, what, l, t, r, b); }
static jboolean j_desk_thumb(JNIEnv *e, jclass c, jint h, jintArray out, jint w, jint k) {
    (void)c; if (w <= 0 || k <= 0 || w > 2048 || k > 2048 || (*e)->GetArrayLength(e, out) < w * k) return JNI_FALSE;
    u32 *p = malloc((size_t)w * (size_t)k * 4); const bool ok = p && ban_thumb((u32)h, p, w, k);
    if (ok) (*e)->SetIntArrayRegion(e, out, 0, w * k, (const jint *)p);
    free(p); return ok;
}
static jboolean j_desk_wall(JNIEnv *e, jclass c, jintArray px, jint w, jint k) {
    (void)c; if (!px) return ban_wall(NULL, 0, 0);
    if (w <= 0 || k <= 0 || w > 4096 || k > 4096 || (*e)->GetArrayLength(e, px) < w * k) return JNI_FALSE;
    jint *p = (*e)->GetPrimitiveArrayCritical(e, px, NULL); if (!p) return JNI_FALSE;
    const bool ok = ban_wall((const u32 *)p, w, k); (*e)->ReleasePrimitiveArrayCritical(e, px, p, JNI_ABORT); return ok;
}
extern bool system_builtin(const char *name);
static jboolean j_builtin(JNIEnv *e, jclass c, jstring name) {
    (void)c;
    const char *s = (*e)->GetStringUTFChars(e, name, NULL);
    if (!s) return JNI_FALSE;
    bool found = system_builtin(s);
    (*e)->ReleaseStringUTFChars(e, name, s);
    return found;
}
static jint j_desk_alive(JNIEnv *e, jclass c) { (void)e; (void)c; return ban_alive(); }
static void j_desk_end(JNIEnv *e, jclass c) { (void)e; (void)c; ban_linger(true); fflush(NULL); relay_stop(); _exit(0); }
VIGIL_API jint JNI_OnLoad(JavaVM *v, void *x) {
    prctl(PR_SET_DUMPABLE, 1); // bản phát hành bị hệ thống đặt 0: /proc/self/pagemap thuộc root, RAM ảo không đọc được trang và game hết RAM
    (void)x;
    static const JNINativeMethod fn[] = {
        { "trayRows", "()[B", (void *)j_tray_rows }, { "traySelect", "(I)Z", (void *)j_tray_select },
        { "builtin", "(Ljava/lang/String;)Z", (void *)j_builtin },
        { "start", "(Ljava/lang/String;[Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I", (void *)j_start },
        { "surface", "(Landroid/view/Surface;)V", (void *)j_surface }, { "stop", "()V", (void *)j_stop }, { "background", "(Z)V", (void *)j_background },
        { "touch", "(IIFF)V", (void *)j_touch }, { "pointer", "(FF)V", (void *)j_pointer }, { "motion", "(II)V", (void *)j_motion }, { "button", "(IZ)V", (void *)j_button }, { "wheel", "(I)V", (void *)j_wheel },
        { "key", "(IZ)Z", (void *)j_key }, { "text", "(I)V", (void *)j_text }, { "pad", "(IZIIIIIII)V", (void *)j_pad },
        { "guestExit", "()J", (void *)j_guest_exit },
        { "gpuModel", "()Ljava/lang/String;", (void *)j_gpu_model }, { "compileStats", "()[J", (void *)j_compile_stats },
        { "vk", "(IZ)V", (void *)j_vk }, { "frames", "()J", (void *)j_frames }, { "submitted", "()J", (void *)j_submitted }, { "metric", "()[D", (void *)j_metric }, { "timings", "()[D", (void *)j_timings }, { "gaps", "([F)I", (void *)j_gaps }, { "hint", "(ZJ)I", (void *)j_hint },
        { "opts", "()[B", (void *)j_opts }, { "optSet", "(Ljava/lang/String;I)Z", (void *)j_opt_set }, { "optReport", "()[B", (void *)j_opt_report }, { "sound", "()[I", (void *)j_sound },
        { "deskOpen", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I", (void *)j_desk_open }, { "deskRun", "(Ljava/lang/String;[Ljava/lang/String;Ljava/lang/String;)I", (void *)j_desk_run },
        { "deskRows", "()[B", (void *)j_desk_rows }, { "deskWait", "(II)I", (void *)j_desk_wait }, { "deskDo", "(IIIIII)V", (void *)j_desk_do }, { "deskThumb", "(I[III)Z", (void *)j_desk_thumb },
        { "deskWall", "([III)Z", (void *)j_desk_wall }, { "deskAlive", "()I", (void *)j_desk_alive }, { "deskEnd", "()V", (void *)j_desk_end } };
    spots_hold();
    vm = v;
    JNIEnv *e;
    if ((*v)->GetEnv(v, (void **)&e, JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    jclass k = (*e)->FindClass(e, "com/vigil/engine/Engine");
    if (!k || (*e)->RegisterNatives(e, k, fn, sizeof fn / sizeof *fn)) return JNI_ERR;
    engine = (jclass)(*e)->NewGlobalRef(e, k);
    on_log = (*e)->GetStaticMethodID(e, k, "onLog", "([B)V"); on_rumble = (*e)->GetStaticMethodID(e, k, "onRumble", "(III)V"); on_renew = (*e)->GetStaticMethodID(e, k, "onRenew", "()V");
    return engine && on_log && on_rumble && on_renew ? JNI_VERSION_1_6 : JNI_ERR;
}

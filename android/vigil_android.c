// Khởi động engine trong tiến trình của app Android, và lớp JNI mỏng phủ lên vigil_android.h.
#include "vigil_android.h"
#include "screen.h"
#include "snd.h"
#include <android/log.h>
#include <android/native_window_jni.h>
#include <errno.h>
#include <fcntl.h>
#include <jni.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int vigil_main(int argc, char **argv);                  // main.c, dịch với -Dmain=vigil_main
enum { ARGS = 64 };
#define TAG "vigil"
static void nap(long ms) { nanosleep(&(struct timespec){ ms / 1000, ms % 1000 * 1000000 }, NULL); }

// ---- giữ chỗ cho những địa chỉ Windows cố định, trước khi máy ảo Java lấy mất ----
static struct { u64 at, size; bool held; const char *what; } spots[] = {
    { 0x7ffe0000, 0x10000, false, "trang giờ của Windows" }, { 0x140000000, 0x10000000, false, "ảnh EXE 64 bit" }, { 0x180000000, 0x10000000, false, "ảnh DLL 64 bit" } };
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
    const int fd = open(path, O_RDWR | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0) { __android_log_print(ANDROID_LOG_ERROR, TAG, "không mở được nhật ký %s: %s", path, strerror(errno)); return; }
    fflush(NULL); dup2(fd, 1); dup2(fd, 2);
    const int null = open("/dev/null", O_RDONLY);
    if (null >= 0) { dup2(null, 0); if (null > 2) close(null); } // chương trình đọc bàn phím ở cửa sổ lệnh thì thấy hết tệp
    Tail *t = malloc(sizeof *t);
    if (t) { *t = (Tail){ fd, line, who }; if (!thread_run(tail_main, t, 256 << 10)) free(t); }
}

// ---- chạy ----
static int run_argc; static char *run_argv[ARGS + 1];
static void *run_main(void *arg) {
    (void)arg;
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
    free(opt);
    add(s->exe);
    for (const char *const *a = s->args; a && *a; a++) add(*a);
    log_open(s->log, s->tmp, s->line, s->who);
    const char *back = getenv("VIGIL_SCREEN_BACKEND");
    if (!back || strcmp(back, "headless")) screen_backend = &screen_android;
    return thread_run(run_main, NULL, 16 << 20) ? 0 : -3;
}
static void *stop_main(void *arg) { (void)arg; nap(3000); fprintf(stderr, "vigil: chương trình không chịu đóng sau 3 giây, cắt\n"); fflush(NULL); _exit(130); }
void vigil_stop(void) {
    static atomic_flag once = ATOMIC_FLAG_INIT;
    if (atomic_flag_test_and_set(&once)) return;
    vigil_close_request();
    if (!thread_run(stop_main, NULL, 64 << 10)) _exit(130);
}
void vigil_background(bool on) { snd_background(on); } // chưa đóng băng luồng Windows (AND-13): chương trình vẫn chạy, chỉ im tiếng

// ======== JNI: com.vigil.engine.Engine ========
static JavaVM *vm; static jclass engine; static jmethodID on_log, on_rumble;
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
    vigil_on_rumble(java_rumble, NULL);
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
VIGIL_API jint JNI_OnLoad(JavaVM *v, void *x) {
    (void)x;
    static const JNINativeMethod fn[] = {
        { "start", "(Ljava/lang/String;[Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I", (void *)j_start },
        { "surface", "(Landroid/view/Surface;)V", (void *)j_surface }, { "stop", "()V", (void *)j_stop }, { "background", "(Z)V", (void *)j_background },
        { "touch", "(IIFF)V", (void *)j_touch }, { "pointer", "(FF)V", (void *)j_pointer }, { "motion", "(II)V", (void *)j_motion }, { "button", "(IZ)V", (void *)j_button }, { "wheel", "(I)V", (void *)j_wheel },
        { "key", "(IZ)Z", (void *)j_key }, { "text", "(I)V", (void *)j_text }, { "pad", "(IZIIIIIII)V", (void *)j_pad } };
    spots_hold();
    vm = v;
    JNIEnv *e;
    if ((*v)->GetEnv(v, (void **)&e, JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    jclass k = (*e)->FindClass(e, "com/vigil/engine/Engine");
    if (!k || (*e)->RegisterNatives(e, k, fn, sizeof fn / sizeof *fn)) return JNI_ERR;
    engine = (jclass)(*e)->NewGlobalRef(e, k);
    on_log = (*e)->GetStaticMethodID(e, k, "onLog", "([B)V"); on_rumble = (*e)->GetStaticMethodID(e, k, "onRumble", "(III)V");
    return engine && on_log && on_rumble ? JNI_VERSION_1_6 : JNI_ERR;
}

#!/usr/bin/env python3
"""Soát mọi hàm engine gọi từ thư viện C, xem bionic của Android có không và có từ API nào.
Dùng: python3 android/soat_bionic.py [tệp ELF hoặc .o ...] [--api 29]
Không đưa tệp nào thì soát engine/build/vigil-run-arm64 (make arm64). Không cần NDK: bảng dưới ghi theo tài liệu bionic.
Mã thoát 0: đủ. 1: có hàm thiếu hoặc cần API cao hơn. Hàm không có trong bảng thì in ra để người đọc tự tra."""
import glob, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
# Có sẵn từ API 21 trở về trước (mọi máy ARM64)
OLD = set("""_exit abort accept accept4 access acos acosf acosh acoshf acosl alarm asin asinf asinh asinhf asprintf atan atan2 atan2f atanf atanh atanhf atexit atof atoi atol atoll
bind bsearch btowc calloc cbrt cbrtf ceil ceilf chdir chmod chown clearerr clock clock_getres clock_gettime clock_nanosleep clock_settime close closedir connect copysign copysignf cos cosf cosh coshf creat ctime ctime_r
daylight difftime dirfd dladdr dlclose dlerror dlopen dlsym dl_iterate_phdr dprintf drem dup dup2 dup3 environ epoll_create epoll_create1 epoll_ctl epoll_wait epoll_pwait erf erfc erfcf erff errno eventfd eventfd_read eventfd_write
execl execle execlp execv execve execvp exit exp exp2 exp2f expf expm1 expm1f fabs fabsf fallocate fchdir fchmod fchmodat fchown fclose fcntl fdatasync fdim fdimf fdopen fdopendir feclearexcept fegetenv fegetround feholdexcept feof feraiseexcept ferror fesetenv
fesetround fetestexcept feupdateenv fflush ffs fgetc fgetpos fgets fgetwc fileno flock flockfile floor floorf fma fmaf fmax fmaxf fmin fminf fmod fmodf fnmatch fopen fork fpathconf fprintf fputc fputs fread free freeaddrinfo freopen frexp frexpf fscanf fseek fseeko fsetpos fstat
fstatat fstatfs fstatvfs fsync ftell ftello ftruncate ftw nftw nice futimens fwrite gai_strerror getaddrinfo getauxval getc getchar getcwd getdelim getegid getenv geteuid getgid gethostbyname gethostname getline getnameinfo getopt getopt_long getpagesize getpeername getpgid getpid getppid getpriority
getpwnam getpwuid getpwuid_r getrlimit getrusage getsockname getsockopt gettid gettimeofday getuid getxattr gmtime gmtime_r hypot hypotf if_indextoname if_nametoindex ilogb ilogbf in6addr_any in6addr_loopback inet_addr inet_aton inet_ntoa inet_ntop inet_pton
inotify_add_watch inotify_init inotify_init1 inotify_rm_watch ioctl isalnum isalpha isatty isdigit islower isprint isspace isupper iswalpha iswctype j0 j0f j1 j1f jn jnf kill ldexp ldexpf lgamma lgammaf lgamma_r link linkat listen listxattr llabs lldiv llrint llrintf llround llroundf localeconv localtime localtime_r log log10 log10f log1p log1pf
log2 log2f logb logbf logf longjmp lrint lrintf lround lroundf lseek lseek64 lstat madvise malloc malloc_usable_size mallopt mbrtowc mbsrtowcs mbstowcs mbtowc memalign memccpy memchr memcmp memcpy memmem memmove memrchr memset mincore mkdir mkdirat mkfifo mknod mkstemp mktime mlock mlockall mmap modf modff mprotect mremap msync munlock munmap
nan nanf nanosleep nearbyint nearbyintf newlocale nextafter nextafterf nexttoward nexttowardf open open_by_handle openat opendir pathconf pause pclose perror personality pipe pipe2 poll popen posix_fadvise posix_fallocate posix_memalign pow powf ppoll prctl pread printf prlimit pselect psignal
pthread_atfork pthread_attr_destroy pthread_attr_getstack pthread_attr_getstacksize pthread_attr_init pthread_attr_setdetachstate pthread_attr_setguardsize pthread_attr_setschedparam pthread_attr_setschedpolicy pthread_attr_setstack pthread_attr_setstacksize pthread_cond_broadcast pthread_cond_destroy pthread_cond_init pthread_cond_signal pthread_cond_timedwait
pthread_cond_wait pthread_condattr_destroy pthread_condattr_init pthread_condattr_setclock pthread_condattr_setpshared pthread_create pthread_detach pthread_equal pthread_exit pthread_getattr_np pthread_getcpuclockid pthread_getschedparam pthread_getspecific pthread_gettid_np pthread_join pthread_key_create pthread_key_delete pthread_kill pthread_mutex_destroy pthread_mutex_init
pthread_mutex_lock pthread_mutex_timedlock pthread_mutex_trylock pthread_mutex_unlock pthread_mutexattr_destroy pthread_mutexattr_gettype pthread_mutexattr_init pthread_mutexattr_setpshared pthread_mutexattr_settype pthread_once pthread_rwlock_destroy pthread_rwlock_init pthread_rwlock_rdlock pthread_rwlock_timedrdlock pthread_rwlock_timedwrlock pthread_rwlock_tryrdlock pthread_rwlock_trywrlock
pthread_rwlock_unlock pthread_rwlock_wrlock pthread_self pthread_setname_np pthread_setschedparam pthread_setspecific pthread_sigmask ptrace putc putchar putenv puts pwrite qsort raise rand rand_r random read readdir readdir_r readlink readlinkat readv realloc realpath recv recvfrom recvmmsg recvmsg remainder remainderf remove remquo remquof rename renameat rewind rint rintf rmdir round roundf
scalbln scalbn scalbnf scanf sched_get_priority_max sched_get_priority_min sched_getaffinity sched_getcpu sched_getparam sched_getscheduler sched_setaffinity sched_setparam sched_setscheduler sched_yield select sem_destroy sem_getvalue sem_init sem_post sem_timedwait sem_trywait sem_wait send sendfile sendmmsg sendmsg sendto setbuf setenv setitimer setjmp setlocale setpgid setpriority setrlimit setsid setsockopt setvbuf
shutdown sigaction sigaddset sigaltstack sigdelset sigemptyset sigfillset sigismember siglongjmp signal signalfd sigpending sigprocmask sigsetjmp sigsuspend sigwait sin sincos sincosf sinf sinh sinhf sleep snprintf socket socketpair splice sprintf sqrt sqrtf srand srandom sscanf stat statfs statvfs stderr stdin stdout stpcpy stpncpy strcasecmp strcasestr strcat strchr strcmp strcoll strcpy strcspn strdup
strerror strerror_r strftime strlcat strlcpy strlen strncasecmp strncat strncmp strncpy strndup strnlen strpbrk strptime strrchr strsep strsignal strspn strstr strtod strtof strtoimax strtok strtok_r strtol strtold strtoll strtoul strtoull strtoumax strxfrm symlink symlinkat syscall sysconf sysinfo system tan tanf tanh tanhf tcgetpgrp tcflush tcgetattr tcsetattr tgamma tgammaf tgkill time timegm timelocal timer_create timer_delete timer_settime timerfd_create timerfd_gettime timerfd_settime
times timezone tolower toupper towlower towupper trunc truncate truncf ttyname_r tzname tzset umask uname ungetc unlink unlinkat unshare uselocale usleep utime utimensat utimes vasprintf vdprintf vfork vfprintf vfscanf vprintf vsnprintf vsprintf vsscanf wait wait4 waitid waitpid wcrtomb wcscmp wcslen wcstombs wcwidth wmemcpy write writev y0 y0f y1 y1f yn ynf _setjmp _longjmp __cxa_finalize __cxa_atexit
__stack_chk_fail __stack_chk_guard android_set_abort_message""".split())
NEW = {}                                                # tên -> API đầu tiên có nó
for api, names in {
    23: "cabs cabsf cabsl cacos cacosf cacosh cacoshf carg cargf casin casinf casinh casinhf catan catanf catanh catanhf ccos ccosf ccosh ccoshf cexp cexpf cimag cimagf conj conjf cproj cprojf creal crealf csin csinf csinh csinhf csqrt csqrtf ctan ctanf ctanh ctanhf error fmemopen open_memstream mkostemp mkstemps "
        "process_vm_readv process_vm_writev sigqueue sigtimedwait sigwaitinfo wcsnlen getgrgid_r sethostname pthread_mutex_consistent_none malloc_info_none",
    24: "getifaddrs freeifaddrs lockf preadv pwritev strchrnul scandirat fileno_unlocked adjtimex_none if_nameindex if_freenameindex",
    26: "catclose catopen ctermid clog clogf cpow cpowf getsubopt nl_langinfo pthread_getname_np sync_file_range mallinfo hasmntopt strtod_l strtof_l login_tty openpty forkpty",
    28: "aligned_alloc endhostent fexecve fflush_unlocked fgets_unlocked fputs_unlocked getentropy getlogin_r getrandom glob globfree iconv iconv_close iconv_open posix_spawn posix_spawnp posix_spawn_file_actions_init posix_spawnattr_init pthread_attr_setinheritsched pthread_mutexattr_setprotocol "
        "pthread_setschedprio sem_timedwait_monotonic_np pthread_cond_timedwait_monotonic_np sigaction64 sigprocmask64 swab syncfs wcsftime_l",
    29: "getloadavg reallocarray timespec_get android_fdsan_exchange_owner_tag res_nquery",
    30: "memfd_create mlock2 pthread_cond_clockwait pthread_mutex_clocklock pthread_rwlock_clockrdlock pthread_rwlock_clockwrlock renameat2 sem_clockwait statx call_once cnd_init cnd_signal cnd_wait mtx_init mtx_lock mtx_unlock thrd_create thrd_join tss_create gettid_none",
    31: "ffsl_none pidfd_getfd pidfd_open pidfd_send_signal process_madvise", 33: "backtrace backtrace_symbols backtrace_symbols_fd preadv2 pwritev2",
    34: "close_range copy_file_range memset_explicit posix_spawn_file_actions_addchdir_np mempcpy_none", 35: "tcgetwinsize tcsetwinsize timespec_getres localtime_rz mktime_z wcsrtombs_none",
    36: "qsort_r pthread_getaffinity_np pthread_setaffinity_np sig2str str2sig"}.items():
    for n in names.split():
        if not n.endswith("_none"): NEW[n] = api
NEW["mempcpy"] = 23
# Chỉ có ở glibc -> cách thay
NONE = {
    "pthread_cancel": "tự gửi tín hiệu hoặc dùng cờ dừng", "pthread_setcancelstate": "bỏ", "pthread_setcanceltype": "bỏ", "pthread_testcancel": "cờ dừng", "pthread_yield": "sched_yield", "pthread_tryjoin_np": "cờ xong việc rồi pthread_join", "pthread_timedjoin_np": "cờ xong việc với pthread_cond_timedwait",
    "pthread_mutexattr_setrobust": "khoá tệp fcntl, hoặc futex với kiểm tid còn sống", "pthread_mutex_consistent": "như trên", "pthread_barrier_wait_old": "",
    "shm_open": "memfd_create (syscall) hoặc ASharedMemory_create", "shm_unlink": "như shm_open", "sem_open": "futex trên vùng nhớ chung", "sem_unlink": "như trên", "mq_open": "socketpair hoặc pipe", "aio_read": "luồng riêng gọi pread", "aio_write": "luồng riêng gọi pwrite", "lio_listio": "luồng riêng",
    "wordexp": "tự tách chuỗi", "wordfree": "như trên", "strfromd": "snprintf", "strfromf": "snprintf", "fcloseall": "fflush(NULL)", "getcontext": "tự viết bằng hợp ngữ", "makecontext": "tự viết bằng hợp ngữ", "swapcontext": "tự viết bằng hợp ngữ", "setcontext": "tự viết bằng hợp ngữ",
    "canonicalize_file_name": "realpath(p, NULL)", "get_current_dir_name": "getcwd(NULL, 0)", "secure_getenv": "getenv", "explicit_bzero": "memset rồi rào biên dịch", "strverscmp": "tự viết", "malloc_trim": "mallopt(M_PURGE, 0)", "mallinfo2": "mallinfo", "valloc": "posix_memalign", "pvalloc": "posix_memalign", "cfree": "free",
    "random_r": "bộ sinh số riêng", "srandom_r": "bộ sinh số riêng", "drand48_r": "erand48", "exp10": "pow(10, x)", "exp10f": "powf(10, x)", "pow10": "pow(10, x)", "scalb": "scalbn", "significand_none": "", "strerrordesc_np": "strerror", "strerrorname_np": "bảng riêng", "sigabbrev_np": "strsignal", "error_at_line_none": "", "tmpnam_r": "mkstemp",
    "getdirentries": "readdir", "fgetxattr_none": "", "obstack_free": "malloc", "argp_parse": "getopt_long", "gnu_get_libc_version": "bỏ", "gethostid": "bỏ", "getdomainname_none": "", "ether_ntoa_r": "snprintf", "rpmatch": "bỏ", "euidaccess": "faccessat với AT_EACCESS", "eaccess": "như trên", "updwtmp": "bỏ", "getutxent_none": "", "crypt": "bỏ", "fgetspent": "bỏ",
    "__libc_single_threaded": "bỏ", "__res_ninit": "android_res_nquery", "register_printf_function": "bỏ", "sigstack": "sigaltstack", "vlimit": "setrlimit", "ustat": "statvfs", "pthread_attr_setaffinity_np": "sched_setaffinity(tid) sau khi luồng chạy", "pthread_getattr_default_np": "pthread_attr_init",
}
# Tên riêng của glibc cho cùng một hàm: khi dịch bằng NDK thì đầu tệp của bionic gọi thẳng tên gốc
def real(n):
    m = re.fullmatch(r"__isoc(?:99|23)_(\w+)", n)
    if m: return m[1]
    if n == "__longjmp_chk": return "longjmp"
    m = re.fullmatch(r"__(\w+)_chk", n)
    if m: return m[1]
    return {"__errno_location": "errno", "__ctype_b_loc": "isalnum", "__ctype_tolower_loc": "tolower", "__ctype_toupper_loc": "toupper", "__environ": "environ", "__timezone": "timezone", "__tzname": "tzname", "__daylight": "daylight", "__getauxval": "getauxval", "__sigsetjmp": "sigsetjmp",
            "__open_2": "open", "__openat_2": "openat", "__sched_cpucount": "sched_getaffinity", "__libc_current_sigrtmin": "sigaction", "__libc_current_sigrtmax": "sigaction", "__xpg_strerror_r": "strerror_r", "__xpg_basename": "strrchr", "__sched_cpualloc": "malloc", "__sched_cpufree": "free"}.get(n, n)
SKIP = {"__libc_start_main", "__gmon_start__", "_ITM_deregisterTMCloneTable", "_ITM_registerTMCloneTable", "_GLOBAL_OFFSET_TABLE_"}

def main():
    args, api = sys.argv[1:], 29
    if "--api" in args: k = args.index("--api"); api = int(args[k + 1]); del args[k:k + 2]
    files = args or [os.path.join(HERE, "../engine/build/vigil-run-arm64")]
    nm = next((t for t in ("aarch64-linux-gnu-nm", "llvm-nm", "nm") if subprocess.run(["which", t], capture_output=True).returncode == 0), None)
    if not nm: sys.exit("không có nm")
    used, defined = {}, set()
    for f in files:
        if not os.path.isfile(f): sys.exit(f"không có {f}: chạy make -C engine arm64 trước")
        whole = f.endswith((".o", ".a"))
        for row in subprocess.run([nm, *([] if whole else ["-D"]), f], capture_output=True, text=True, check=True).stdout.splitlines():
            p = row.split()
            if len(p) < 2: continue
            kind, name = p[-2], p[-1].split("@")[0]
            if kind == "U": used.setdefault(name, set()).add(os.path.basename(f))
            elif kind not in "wv": defined.add(name)      # yếu: engine tự kiểm trước khi gọi
    good = late = missing = 0; odd = []
    for n in sorted(used):
        if n in SKIP or n in defined or n.startswith(("ANativeWindow_", "__android_log_")): continue # libandroid, liblog: có từ API 21
        r = real(n)
        if r in OLD or NEW.get(r, 99) <= api: good += 1
        elif r in NEW: late += 1; print(f"CẦN API {NEW[r]}  {r}: thấp hơn mức đó thì phải gọi qua syscall hoặc dlsym")
        elif r in NONE: missing += 1; print(f"THIẾU        {r}: {NONE[r]}")
        else: odd.append(r)
    if odd: print("CHƯA RÕ      " + " ".join(sorted(set(odd))))
    heads = re.compile(r'#\s*include\s*<(execinfo|wordexp|error|argp|obstack|mqueue|aio|ucontext_np|gnu/[\w/-]+|bits/[\w/-]+|libio|sys/io|sys/kd|sys/soundcard|sys/shm|sys/ustat|crypt|printf|monetary|utmpx|shadow|threads)\.h>')
    for f in sorted(glob.glob(os.path.join(HERE, "../engine/*.[ch]")) + glob.glob(os.path.join(HERE, "../core/*.[ch]"))):
        for i, line in enumerate(open(f, encoding="utf-8", errors="replace"), 1):
            m = heads.search(line)
            if m: print(f"ĐẦU TỆP      {os.path.basename(f)}:{i}: <{m[1]}.h> thiếu hoặc rỗng trên Android API {api}"); missing += 1
    print(f"{len(files)} tệp, {len(used)} hàm nhập: {good} có từ API {api} trở xuống, {late} cần API cao hơn, {missing} thiếu, {len(set(odd))} chưa rõ")
    return 1 if late or missing or odd else 0
sys.exit(main())

"""Read-only QA summary. The outer process may have exited successfully.

Only fixed, public Win32 API labels and counts leave the device. A child exit
code does not identify its cause. A success record is not a gameplay signal.
"""
from collections import Counter
import re

_RUN = re.compile(rb"^VIGIL_LOI_DIR=/data/(?:user/\d+|data)/com\.vigil\.engine/"
                  rb"(cache/qa-api-[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12})\r?$", re.M)
_FILE = re.compile(r"api-\d{1,10}-([0-9a-f]{8})\.tsv")
_STAGES = ("top_level_created", "child_created", "message_only_created", "top_level_shown",
           "graphics_device_calls", "graphics_device_ok", "dns_ok", "send_positive", "recv_positive")
_STAGE_SCHEMAS = {
    b"@stage-v1": _STAGES,
    b"@stage-v2": _STAGES + ("sxs_create", "sxs_create_ok", "sxs_query", "sxs_query_ok",
                              "sxs_activate", "sxs_activate_ok", "sxs_lookup", "sxs_lookup_ok"),
}
_STAGE_SCHEMAS[b"@stage-v3"] = _STAGE_SCHEMAS[b"@stage-v2"] + (
    "local_low_requested", "local_low_ok", "output_log_open", "output_log_ok",
    "output_log_missing", "output_log_access_denied", "output_log_sharing", "output_log_other",
)
# graphics_device_calls is the number of completed calls. Count entries
# separately to expose calls that never returned, even for failing devices.
_STAGE_SCHEMAS[b"@stage-v4"] = _STAGE_SCHEMAS[b"@stage-v3"] + (
    "graphics_device_entered", "dxgi_factory_entered", "waitable_timer_set",
    "waitable_timer_cancel", "create_directory_ex",
)
_STAGE_SCHEMAS[b"@stage-v5"] = _STAGE_SCHEMAS[b"@stage-v4"] + (
    "scm_open", "service_open", "service_create", "service_start", "service_status",
    "nt_load_driver", "device_io_control", "nt_device_io_control", "setup_class_devices",
    "query_dos_device", "volume_query", "process_create", "library_load", "file_create_open",
    "wait_registration",
)
_STAGE_SCHEMAS[b"@stage-v6"] = _STAGE_SCHEMAS[b"@stage-v5"] + (
    "wait_registration_ok", "winmm_clock", "uptime", "disk_space", "disk_space_ok",
    "library_load_ok", "thread_query", "thread_query_ok", "environment_query", "environment_found",
)
# v7 counts lookups where the value is resolved, including calls inside Win32.
# Size-only requests and insufficient capacity share one bucket.
_ENV_FIELDS = ("environment_missing", "environment_empty", "environment_value",
               "environment_resize", "environment_other")
_STAGE_SCHEMAS[b"@stage-v7"] = _STAGE_SCHEMAS[b"@stage-v6"] + _ENV_FIELDS


def check_environment(stages):
    """Validate the new counters without reinterpreting v1-v6 captures."""
    if not any(key in stages for key in _ENV_FIELDS):
        return
    keys = _ENV_FIELDS + ("environment_found", "environment_query")
    if any(type(stages.get(key)) is not int or not 0 <= stages[key] < 2**64 for key in keys):
        raise ValueError("incomplete environment counters")
    missing, empty, value, resize, other = (stages[key] for key in _ENV_FIELDS)
    found = empty + value + resize
    if stages["environment_found"] != found or stages["environment_query"] != found + missing + other:
        raise ValueError("inconsistent environment counters")


_SOCKET = {"connect", "recv", "send", "WSARecv", "WSASend", "select", "WSAPoll", "WSAIoctl",
           "WSAGetOverlappedResult", "getaddrinfo", "GetAddrInfoW"}
_PUBLIC = _SOCKET | {
    "GetConsoleScreenBufferInfo", "GetEnvironmentVariableA", "GetEnvironmentVariableW",
    "NtQueryInformationThread", "CreateFileA", "CreateFileW", "GetProcAddress",
    "LoadLibraryW", "LoadLibraryExW", "LoadLibraryA", "LoadLibraryExA",
    "OpenSCManagerA", "OpenServiceA", "OpenServiceW", "CreateServiceA", "CreateServiceW",
    "DeviceIoControl", "NtDeviceIoControlFile", "NtLoadDriver", "QueryServiceStatusEx",
    "QueryDosDeviceW", "GetVolumePathNamesForVolumeNameW", "StartServiceA",
    "OpenSCManagerW", "StartServiceW", "D3D11CreateDevice", "D3D12CreateDevice",
    "D3D11CreateDeviceAndSwapChain", "D3D11CoreCreateDevice", "D3D11On12CreateDevice",
    "vkCreateDevice", "CreateDXGIFactory", "CreateDXGIFactory1", "CreateDXGIFactory2",
    "CreateDirectoryExA", "CreateDirectoryExW", "CancelWaitableTimer",
    "SetWaitableTimer", "SetWaitableTimerEx",
    "PowerReadACValue", "PowerReadDCValue", "NdfCreateWebIncident", "NdfExecuteDiagnosis",
}


def _bucket(module, name, code):
    if module in ("ws2_32.dll", "wsock32.dll") and name in _SOCKET and code in (997, 10035):
        return "pending"
    if name in ("GetEnvironmentVariableA", "GetEnvironmentVariableW") and code == 203:
        return "unset_env"
    if name == "NtQueryInformationThread" and code == 0xc0000004:
        return "size_mismatch"
    if name == "GetConsoleScreenBufferInfo" and code == 6:
        return "invalid_console"
    if name in ("CreateFileW", "CreateFileA") and code in (2, 3):
        return "path_lookup"
    if code in (126, 127, 182, 0xc0000135, 0xc0000139):
        return "module_or_export_lookup"
    return "other"


def parse_report(filename, data):
    match = _FILE.fullmatch(filename)
    if not match:
        raise ValueError("unexpected report name")
    counts = Counter()
    stages = {}
    schema = None
    for line in data.splitlines():
        parts = line.split(b"\t")
        if (len(parts) != 3 or not re.fullmatch(rb"\d{1,10}", parts[1])
                or not re.fullmatch(rb"\d{1,20}", parts[2])):
            raise ValueError("incomplete API row")
        module, sep, raw = parts[0].decode("ascii", "replace").partition("!")
        code, n = int(parts[1]), int(parts[2])
        if parts[0] in _STAGE_SCHEMAS:
            if schema is not None and schema != parts[0]:
                raise ValueError("mixed stage counters")
            schema = parts[0]
            fields = _STAGE_SCHEMAS[schema]
            if code >= len(fields) or fields[code] in stages or n > 0xffffffffffffffff:
                raise ValueError("invalid stage row")
            stages[fields[code]] = n
            continue
        if not sep or not module or not raw or code > 0xffffffff or not 0 < n <= 0xffffffffffffffff:
            raise ValueError("invalid API row")
        name = raw if raw in _PUBLIC else "other"
        counts[(_bucket(module.lower(), name, code), name, code)] += n
    if schema and len(stages) != len(_STAGE_SCHEMAS[schema]):
        raise ValueError("incomplete stage counters")
    check_environment(stages)
    return {"exit": "0x" + match[1], **({"stages": stages} if stages else {}),
            "outcomes": [{"kind": k, "api": a, "status": f"0x{v:08x}", "count": n}
                         for (k, a, v), n in sorted(counts.items())]}


def collect(env, private, *, desktop=False):
    """Validate the original launch session, even if another task is open."""
    paths = _RUN.findall(env)
    if len(paths) != 1:
        raise RuntimeError("missing or ambiguous private QA directory")
    folder = paths[0].decode("ascii")
    names = private("ls -1 " + folder).decode("ascii").splitlines()
    if not names or len(names) > 512 or any(not _FILE.fullmatch(f) for f in names):
        raise RuntimeError("missing or unexpected private QA reports")
    if len(set(names)) != len(names):
        raise RuntimeError("duplicate report names")
    rows = [parse_report(f, private("cat " + folder + "/" + f)) for f in sorted(names)]
    current = "cat files/desk.env" if desktop else "cat files/run.env"
    if _RUN.findall(private(current)) != paths:
        raise RuntimeError("QA run changed during collection")
    return {"reports": rows, "exit_counts": dict(Counter(r["exit"] for r in rows))}


_SCHEDULER = frozenset(b"""
    Sleep SleepEx NtDelayExecution WaitForSingleObject WaitForSingleObjectEx
    NtWaitForSingleObject WaitForMultipleObjects WaitForMultipleObjectsEx
    NtWaitForMultipleObjects MsgWaitForMultipleObjects MsgWaitForMultipleObjectsEx
    WSAWaitForMultipleEvents WaitOnAddress SleepConditionVariableCS
    SleepConditionVariableSRW GetQueuedCompletionStatus GetQueuedCompletionStatusEx
    RegisterWaitForSingleObject UnregisterWaitEx SetThreadpoolWait
    CreateThread CreateEventA CreateEventW CreateMutexA CreateMutexW
    SignalObjectAndWait WaitForThreadpoolWaitCallbacks WaitForThreadpoolWorkCallbacks
""".split())
_TIMING = re.compile(
    rb"^\[R315TIME\] api=(\w{1,48}) entered=(\d{1,10}) returned=(\d{1,10})"
    rb" timed=(\d{1,10}) timeouts=(\d{1,10}) longest_us=(\d{1,20}) total_us=(\d{1,20})\r?$", re.M)


def scheduler_waits(log):
    """Return only bounded scheduler counters. Times on different threads overlap."""
    rows = []
    for api, *numbers in _TIMING.findall(log):
        if api not in _SCHEDULER:
            continue
        entered, returned, timed, timeouts, longest, total = map(int, numbers)
        if not (timeouts <= timed <= returned <= entered < 2**32 and entered
                and longest <= total <= longest * timed and total < 2**64):
            continue
        rows.append(dict(api=api.decode("ascii"), entered=entered, returned=returned,
                         timed=timed, timeouts=timeouts, longest_us=longest, total_us=total))
    return rows


_RECORD = re.compile(
    rb"^\[R182\] ms=(\d{1,17}) pid=(\d{1,10}) ppid=\d{1,10} tid=(\d{1,10}) "
    rb"role=app image=.{1,63} event=(image|wait_register|exit|terminate) code=([0-9a-f]{8})\r?$", re.M)
_END_API = re.compile(
    rb"^\[R182\] pid=(\d{1,10}) tid=(\d{1,10}) first=\d{1,20} .{0,2000}?"
    rb"\b(?:kernel32|kernelbase)\.ExitProcess\?[0-9a-f]{1,8}@(\d{1,20})\+0:-\r?$", re.M)
_SOCKET_CLOSED = re.compile(
    rb"^\[R194\] pid=(\d{1,10}) ms=(\d{1,17}) socket=\d{1,10} stage=close code=0 value=\d{1,20}\r?$", re.M)
_CPU = re.compile(rb"^\[R315CPU\] cache=([01]) strict=([01]) tso=([01])\r?$", re.M)
_BEGIN = re.compile(
    rb"^\[R182\] ms=(\d{1,17}) pid=(\d{1,10}) ppid=\d{1,10} tid=\d{1,10} "
    rb"role=app image=.{1,63} event=start code=00000000\r?$", re.M)
_PE = re.compile(
    rb"^\[VPE\] bytes=(\d{1,14}) lanes=([1-4]) elapsed_us=(\d{1,15}) ok=([01])\r?$", re.M)
_JIT = re.compile(
    rb"^\[R315JIT\] phase=(image|exit|terminate) build_us=(\d{1,18}) restore_us=(\d{1,18}) "
    rb"clear_us=(\d{1,18}) link_us=(\d{1,18})\r?$", re.M)


def startup_jit(log):
    """Elapsed time inside timed translation stages, excluding pre-image work.

    This measures the initializer thread only. No per-frame denominator, process
    IDs, code locations or paths. Decline to merge ambiguous multi-process data.
    """
    cpu, rows = _CPU.findall(log), _JIT.findall(log)
    if len(cpu) != 1:
        return None
    # On the direct Android path pe_start() publishes image before jit_init().
    # Only in this verified order do the JIT counters start at zero.
    if len(rows) == 1 and rows[0][0] in (b'exit', b'terminate'):
        starts = [m for m in _RECORD.finditer(log) if m[4] == b'image']
        if len(starts) == 1 and starts[0].start() < _CPU.search(log).start() < _JIT.search(log).start():
            rows.insert(0, (b'image', b'0', b'0', b'0', b'0'))
    if len(rows) != 2 or rows[0][0] != b"image" or rows[1][0] == b"image":
        return None
    times = [int(b) - int(a) for a, b in zip(rows[0][1:], rows[1][1:])]
    if min(times) < 0:
        return None
    return dict(cache=cpu[0][0] == b'1', strict=cpu[0][1] == b'1', tso_at_init=cpu[0][2] == b'1',
                main_us=dict(zip(('build', 'restore', 'clear', 'link'), times)),
                main_total_us=sum(times))


def _image_load(log, pid, image_ms):
    """Attribute a single pre-image transfer only, never a later DLL or child."""
    begins = list(_BEGIN.finditer(log))
    image = _RECORD.search(log)
    if len(begins) != 1 or not image or begins[0][2] != pid or begins[0].end() > image.start():
        return None
    span = image_ms - int(begins[0][1])
    if span < 0:
        return None
    out = {"start_to_image_ms": span}
    transfers = _PE.findall(log, begins[0].end(), image.start())
    if len(transfers) == 1:
        size, lanes, micros, success = map(int, transfers[0])
        if success and size and 0 < micros <= 1000 * (span + 1):
            out["transfer"] = dict(bytes=size, lanes=lanes, elapsed_us=micros)
    return out


def direct_exit_summary(log):
    """Correlate the guest exit and the final unreturned Win32 call, not its cause.

    This is strictly for direct runs with one complete app history. Do not
    attribute a launcher's API calls to a game or guess from the host low byte.
    """
    records = _RECORD.findall(log)
    starts = [r for r in records if r[3] == b"image"]
    ends = [r for r in records if r[3] in (b"exit", b"terminate")]
    if len(starts) != 1 or len(ends) != 1:
        return None
    start, pid = int(starts[0][0]), starts[0][1]
    end, owner, thread, event, code = ends[0]
    end = int(end)
    if owner != pid or end < start or records[0] != starts[0] or records[-1] != ends[0]:
        return None
    elapsed = end - start
    row = {"elapsed_ms": elapsed, "exit": "0x" + code.decode("ascii")}
    load = _image_load(log, pid, start)
    if load is not None:
        row["image_load"] = load
    calls = [int(us) // 1000 for p, t, us in _END_API.findall(log) if p == pid and t == thread]
    if event == b"exit" and len(calls) == 1 and start <= calls[0] <= end:
        row["last_call"] = "ExitProcess"
    waits = sorted(int(ms) - start for ms, p, _, e, _ in records
                   if p == pid and e == b"wait_register" and start <= int(ms) <= end)
    if waits:
        row["wait_registration_ms"] = waits
    closes = [int(ms) - start for p, ms in _SOCKET_CLOSED.findall(log)
              if p == pid and start <= int(ms) <= end]
    if closes:
        row["last_observed_close_ms"] = max(closes)
    jit = startup_jit(log)
    if jit and jit['main_total_us'] <= 1000 * (elapsed + 2):
        row['startup_jit'] = jit
    return row


def recovered_exits(log):
    return ["0x" + x.decode("ascii") for x in re.findall(
        rb"\[R315RETURN\] restore requested child_exit=0x([0-9a-f]{8})\b", log)]


def launch_events(log):
    """Distinguish a child exit from the later UI decision. No IDs or text."""
    pattern = (rb"^\[R315(CHILD\] foreground launch|RETURN\] restore requested)"
               rb" child_exit=0x([0-9a-f]{8}) elapsed_ms=(\d{1,10})\r*$")
    events = [{"event": "child_exit" if t.startswith(b"CHILD") else "restore_request",
               "exit": "0x" + code.decode("ascii"), "elapsed_ms": int(ms)}
              for t, code, ms in re.findall(pattern, log, re.M)]
    dropped = re.findall(rb"^\[R315CHILD\] dropped=(\d{1,10})\r*$", log, re.M)
    return {"events": events, "dropped": sum(map(int, dropped))}

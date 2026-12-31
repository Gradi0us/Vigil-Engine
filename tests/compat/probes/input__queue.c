// Khu input: hàng đợi thông điệp, gửi qua luồng, hẹn giờ, chờ thông điệp, móc.
#include "../probe.h"
#pragma comment(lib, "user32.lib")

static volatile LONG seen_user, seen_timer; static WPARAM timer_id; static DWORD in_send; static volatile LONG reply_ok = -1; static DWORD reply_state; static DWORD wnd_sleep;
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_USER + 1) { InterlockedIncrement(&seen_user); in_send = InSendMessageEx(NULL); return (LRESULT)(w + l); }
    if (m == WM_USER + 2) { if (wnd_sleep) Sleep(wnd_sleep); return 5; }
    if (m == WM_USER + 3) { reply_ok = ReplyMessage(99); reply_state = InSendMessageEx(NULL); return 1; }
    if (m == WM_TIMER) { InterlockedIncrement(&seen_timer); timer_id = w; return 0; }
    return DefWindowProcW(h, m, w, l);
}
static HWND mk(void) { WNDCLASSW c; memset(&c, 0, sizeof c); c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(NULL); c.lpszClassName = L"VigilProbeQ"; RegisterClassW(&c); return CreateWindowExW(0, L"VigilProbeQ", L"q", WS_POPUP, 0, 0, 50, 50, NULL, NULL, c.hInstance, NULL); }
static void drain(void) { MSG m; int n = 0; while (n++ < 1000 && PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {} }
static void msg_line(const char *n, const MSG *m) { char b[96]; snprintf(b, sizeof b, "msg %u w %lld l %lld", m->message, (long long)m->wParam, (long long)m->lParam); P_STR(n, b); }

static void t_post(void) {
    HWND h = mk(); MSG m; const DWORD tid = GetCurrentThreadId(); UINT a, b; int i; drain(); memset(&m, 0, sizeof m);
    P_VAL("peek empty", PeekMessageW(&m, NULL, 0, 0, PM_REMOVE));
    P_NUM("PostMessage", PostMessageW(h, WM_USER + 1, 1, 2)); P_NUM("PostThreadMessage", PostThreadMessageW(tid, WM_APP + 1, 3, 4)); P_NUM("PostMessage null hwnd", PostMessageW(NULL, WM_APP + 2, 5, 6));
    P_HR("queue status posted", GetQueueStatus(QS_ALLINPUT)); P_HR("queue status again", GetQueueStatus(QS_ALLINPUT));
    P_NUM("peek noremove", PeekMessageW(&m, NULL, 0, 0, PM_NOREMOVE)); msg_line("first", &m); P_NUM("hwnd first", m.hwnd == h); P_NUM("peek filter app", PeekMessageW(&m, NULL, WM_APP, WM_APP + 9, PM_REMOVE)); msg_line("filtered", &m); P_NUM("thread message hwnd null", m.hwnd == NULL);
    P_NUM("peek by hwnd", PeekMessageW(&m, h, 0, 0, PM_REMOVE)); msg_line("by hwnd", &m); P_NUM("peek -1", PeekMessageW(&m, (HWND)(LONG_PTR)-1, 0, 0, PM_REMOVE)); msg_line("thread only", &m); P_NUM("peek empty now", PeekMessageW(&m, NULL, 0, 0, PM_REMOVE));
    P_VAL("PostMessage bad hwnd", PostMessageW((HWND)(LONG_PTR)0x7ffffff0, WM_USER, 0, 0)); P_VAL("PostThreadMessage bad", PostThreadMessageW(0x7ffffff0, WM_USER, 0, 0)); P_VAL("PeekMessage bad hwnd", PeekMessageW(&m, (HWND)(LONG_PTR)0x7ffffff0, 0, 0, PM_REMOVE)); P_VAL("PostMessage pointer message", PostMessageW(h, WM_GETTEXT, 5, 0)); P_VAL("SendMessage bad hwnd", SendMessageW((HWND)(LONG_PTR)0x7ffffff0, WM_USER, 0, 0));
    P_NUM("SendMessage same thread", SendMessageW(h, WM_USER + 1, 10, 20)); P_HR("InSendMessage same thread", in_send); P_VAL("SendMessageTimeout bad", SendMessageTimeoutW((HWND)(LONG_PTR)0x7ffffff0, WM_USER, 0, 0, SMTO_NORMAL, 100, NULL));
    PostQuitMessage(7); PostMessageW(h, WM_USER + 9, 0, 0); P_NUM("GetMessage before quit", GetMessageW(&m, NULL, 0, 0)); msg_line("before quit", &m); P_NUM("GetMessage quit", GetMessageW(&m, NULL, 0, 0)); msg_line("quit", &m); P_NUM("quit hwnd null", m.hwnd == NULL); P_NUM("peek after quit", PeekMessageW(&m, NULL, 0, 0, PM_REMOVE));
    PostQuitMessage(8); P_NUM("quit with filter", PeekMessageW(&m, NULL, WM_APP, WM_APP + 1, PM_REMOVE)); msg_line("quit filtered", &m);
    a = RegisterWindowMessageW(L"VigilProbeMsgA"); b = RegisterWindowMessageA("vigilprobemsga"); P_NUM("registered range", a >= 0xC000 && a <= 0xFFFF); P_NUM("registered same", a == b); P_OK("registered empty", RegisterWindowMessageW(L""));
    for (i = 0; i < 9990; i++) PostMessageW(h, WM_USER + 7, i, 0); P_NUM("10 more", PostMessageW(h, WM_USER + 7, 0, 0)); for (i = 0; i < 50; i++) PostMessageW(h, WM_USER + 7, 0, 0); P_VAL("queue full", PostMessageW(h, WM_USER + 7, 0, 0));
    for (i = 0; PeekMessageW(&m, NULL, 0, 0, PM_REMOVE) && i < 20000; i++) {} P_NUM("queue limit", i);
    P_NUM("message extra info", SetMessageExtraInfo(77)); P_NUM("message extra info get", GetMessageExtraInfo()); SetMessageExtraInfo(0);
    DestroyWindow(h);
}

static HANDLE ready; static HWND other; static DWORD other_id;
static DWORD WINAPI window_thread(void *x) { MSG m; UINT_PTR k; const DWORD t = GetTickCount(); (void)x; other = mk(); k = SetTimer(NULL, 0, 200, NULL); SetEvent(ready); while (GetTickCount() - t < 10000 && GetMessageW(&m, NULL, 0, 0) > 0) DispatchMessageW(&m); KillTimer(NULL, k); DestroyWindow(other); return 17; }
static volatile LONG cb_hits; static LRESULT cb_result; static ULONG_PTR cb_data;
static void CALLBACK sent_cb(HWND h, UINT m, ULONG_PTR d, LRESULT r) { (void)h; (void)m; cb_hits++; cb_result = r; cb_data = d; }
static void t_threads(void) {
    HANDLE t; DWORD_PTR r = 0; DWORD t0, code = 0; MSG m; int i; ready = CreateEventW(NULL, FALSE, FALSE, NULL); seen_user = 0; t = CreateThread(NULL, 0, window_thread, NULL, 0, &other_id); if (WaitForSingleObject(ready, 5000)) { P_SKIP("threads"); return; }
    P_NUM("SendMessage cross", SendMessageW(other, WM_USER + 1, 3, 4)); P_HR("InSendMessageEx cross", in_send); P_NUM("SendMessageTimeout ok", SendMessageTimeoutW(other, WM_USER + 1, 5, 6, SMTO_NORMAL, 2000, &r)); P_NUM("timeout result", r);
    wnd_sleep = 400; t0 = GetTickCount(); P_VAL("SendMessageTimeout expires", SendMessageTimeoutW(other, WM_USER + 2, 0, 0, SMTO_NORMAL, 60, &r)); P_NUM("expired early enough", GetTickCount() - t0 < 350); wnd_sleep = 0;
    P_NUM("SendMessage reply value", SendMessageW(other, WM_USER + 3, 0, 0)); SendMessageW(other, WM_NULL, 0, 0); P_NUM("ReplyMessage in send", reply_ok); P_HR("InSendMessageEx after reply", reply_state); P_NUM("SendNotifyMessage", SendNotifyMessageW(other, WM_USER + 1, 0, 0)); P_HR("InSendMessageEx sendmessage null", InSendMessageEx(NULL)); SendMessageW(other, WM_NULL, 0, 0);
    P_NUM("SendMessageCallback", SendMessageCallbackW(other, WM_USER + 1, 7, 8, sent_cb, 55)); for (i = 0; i < 100 && !cb_hits; i++) { PeekMessageW(&m, NULL, 0, 0, PM_REMOVE); Sleep(10); } P_NUM("callback hits", cb_hits); P_NUM("callback result", cb_result); P_NUM("callback data", cb_data);
    P_VAL("DestroyWindow other thread", DestroyWindow(other)); P_NUM("window thread id", GetWindowThreadProcessId(other, NULL) == other_id); P_NUM("GetFocus other", GetFocus() == other); P_NUM("AttachThreadInput", AttachThreadInput(GetCurrentThreadId(), other_id, TRUE)); P_NUM("AttachThreadInput off", AttachThreadInput(GetCurrentThreadId(), other_id, FALSE)); P_VAL("AttachThreadInput self", AttachThreadInput(GetCurrentThreadId(), GetCurrentThreadId(), TRUE));
    P_NUM("post quit", PostThreadMessageW(other_id, WM_QUIT, 0, 0)); P_NUM("thread ended", WaitForSingleObject(t, 5000)); GetExitCodeThread(t, &code); P_NUM("exit code", code); P_NUM("window died with thread", IsWindow(other)); P_VAL("PostThreadMessage ended", PostThreadMessageW(other_id, WM_USER, 0, 0)); CloseHandle(t); CloseHandle(ready);
}

static volatile LONG proc_hits; static UINT_PTR proc_id; static UINT proc_msg;
static void CALLBACK timer_proc(HWND h, UINT m, UINT_PTR id, DWORD t) { (void)h; (void)t; proc_hits++; proc_id = id; proc_msg = m; }
static void run(DWORD ms) { const DWORD t = GetTickCount(); MSG m; while (GetTickCount() - t < ms) { while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(2); } }
static void t_timer(void) {
    HWND h = mk(); UINT_PTR id; MSG m; int i; DWORD t0; drain(); seen_timer = 0;
    P_NUM("SetTimer", SetTimer(h, 5, 20, NULL)); run(300); P_NUM("ticks several", seen_timer >= 5 && seen_timer <= 20); P_NUM("tick id", timer_id); P_NUM("SetTimer replace", SetTimer(h, 5, 1000, NULL) != 0); seen_timer = 0; run(150); P_NUM("replaced is slow", seen_timer); P_NUM("KillTimer", KillTimer(h, 5)); P_OK("KillTimer again", KillTimer(h, 5)); P_OK("KillTimer never", KillTimer(NULL, 98765));
    seen_timer = 0; SetTimer(h, 6, 0, NULL); run(200); P_NUM("zero period is limited", seen_timer >= 5 && seen_timer <= 25); KillTimer(h, 6);
    id = SetTimer(NULL, 0, 20, timer_proc); P_NUM("thread timer id", id != 0); run(150); P_NUM("timerproc called", proc_hits >= 2); P_NUM("timerproc id", proc_id == id); P_NUM("timerproc msg", proc_msg); KillTimer(NULL, id);
    // WM_TIMER xếp sau thông điệp gửi, không dồn nhiều cái
    seen_timer = 0; SetTimer(h, 7, 10, NULL); Sleep(120); PostMessageW(h, WM_USER + 1, 0, 0); P_NUM("peek first", PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)); P_NUM("first is posted", m.message == WM_USER + 1); for (i = 0; i < 20 && PeekMessageW(&m, h, WM_TIMER, WM_TIMER, PM_REMOVE); i++) {} P_NUM("late timers coalesce", i <= 2); P_HR("queue status timer", HIWORD(GetQueueStatus(QS_TIMER)) & ~QS_TIMER); KillTimer(h, 7);
    t0 = GetTickCount(); P_NUM("MsgWait timeout", MsgWaitForMultipleObjects(0, NULL, FALSE, 30, QS_ALLINPUT)); P_NUM("MsgWait waited", GetTickCount() - t0 >= 15); PostMessageW(h, WM_USER, 0, 0); P_NUM("MsgWait message", MsgWaitForMultipleObjects(0, NULL, FALSE, 500, QS_ALLINPUT));
    PeekMessageW(&m, NULL, 0, 0, PM_NOREMOVE); P_NUM("MsgWait after peek", MsgWaitForMultipleObjects(0, NULL, FALSE, 30, QS_ALLINPUT)); P_NUM("MsgWaitEx inputavailable", MsgWaitForMultipleObjectsEx(0, NULL, 30, QS_ALLINPUT, MWMO_INPUTAVAILABLE)); drain();
    { HANDLE e = CreateEventW(NULL, TRUE, TRUE, NULL); P_NUM("MsgWait event", MsgWaitForMultipleObjects(1, &e, FALSE, 100, QS_ALLINPUT)); ResetEvent(e); PostMessageW(h, WM_USER, 0, 0); P_NUM("MsgWait event or msg", MsgWaitForMultipleObjects(1, &e, FALSE, 100, QS_ALLINPUT)); drain(); CloseHandle(e); }
    DestroyWindow(h);
}

static volatile LONG hook_get, hook_call, hook_cbt; static HHOOK hk[3];
static LRESULT CALLBACK get_hook(int c, WPARAM w, LPARAM l) { if (c == HC_ACTION && w == PM_REMOVE && ((MSG *)l)->message == WM_APP + 3) { hook_get++; ((MSG *)l)->wParam = 1000; } return CallNextHookEx(hk[0], c, w, l); }
static LRESULT CALLBACK call_hook(int c, WPARAM w, LPARAM l) { if (c == HC_ACTION && ((CWPSTRUCT *)l)->message == WM_USER + 1) hook_call++; return CallNextHookEx(hk[1], c, w, l); }
static LRESULT CALLBACK cbt_hook(int c, WPARAM w, LPARAM l) { (void)w; (void)l; if (c == HCBT_CREATEWND) { hook_cbt++; return 1; } return 0; }
static LRESULT CALLBACK sub_proc(HWND h, UINT m, WPARAM w, LPARAM l) { WNDPROC old = (WNDPROC)GetPropW(h, L"old"); if (m == WM_USER + 1) return 1000 + CallWindowProcW(old, h, m, w, l); return CallWindowProcW(old, h, m, w, l); }
static void t_hooks(void) {
    HWND h = mk(); MSG m; const DWORD id = GetCurrentThreadId(); drain();
    hk[0] = SetWindowsHookExW(WH_GETMESSAGE, get_hook, NULL, id); hk[1] = SetWindowsHookExW(WH_CALLWNDPROC, call_hook, NULL, id); P_NUM("hooks", hk[0] && hk[1]); PostMessageW(h, WM_APP + 3, 1, 0); PeekMessageW(&m, NULL, 0, 0, PM_REMOVE); P_NUM("getmessage hook", hook_get); P_NUM("hook changes wparam", m.wParam); SendMessageW(h, WM_USER + 1, 0, 0); P_NUM("callwndproc hook", hook_call);
    P_NUM("unhook", UnhookWindowsHookEx(hk[0])); P_OK("unhook again", UnhookWindowsHookEx(hk[0])); UnhookWindowsHookEx(hk[1]); hk[2] = SetWindowsHookExW(WH_CBT, cbt_hook, NULL, id); { HWND k = CreateWindowExW(0, L"VigilProbeQ", L"q", WS_POPUP, 0, 0, 5, 5, NULL, NULL, GetModuleHandleW(NULL), NULL); P_NUM("cbt denies create", k == NULL); } P_NUM("cbt hits", hook_cbt); UnhookWindowsHookEx(hk[2]);
    P_OK("hook bad type", SetWindowsHookExW(99, get_hook, NULL, id)); P_OK("hook null proc", SetWindowsHookExW(WH_KEYBOARD, NULL, NULL, id)); P_OK("global hook without module", SetWindowsHookExW(WH_GETMESSAGE, get_hook, NULL, 0));
    { WNDPROC old = (WNDPROC)GetWindowLongPtrW(h, GWLP_WNDPROC); P_NUM("wndproc readable", old == proc); SetPropW(h, L"old", (HANDLE)old); P_NUM("subclass", SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)sub_proc) == (LONG_PTR)old); P_NUM("subclass result", SendMessageW(h, WM_USER + 1, 1, 1)); SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)old); }
    P_OK("hotkey", RegisterHotKey(h, 1, MOD_CONTROL | MOD_ALT | MOD_SHIFT, VK_F9)); P_OK("hotkey twice", RegisterHotKey(h, 2, MOD_CONTROL | MOD_ALT | MOD_SHIFT, VK_F9)); P_OK("hotkey off", UnregisterHotKey(h, 1)); P_OK("hotkey off again", UnregisterHotKey(h, 1));
    DestroyWindow(h);
}
static void t_accel(void) {
    HWND h = mk(); ACCEL a[2], o[4]; HACCEL t; MSG m; memset(a, 0, sizeof a); a[0].fVirt = FVIRTKEY; a[0].key = VK_F5; a[0].cmd = 500; a[1].fVirt = FVIRTKEY | FCONTROL; a[1].key = 'S'; a[1].cmd = 501; t = CreateAcceleratorTableW(a, 2); P_NUM("CreateAcceleratorTable", t != NULL); P_NUM("CopyAcceleratorTable count", CopyAcceleratorTableW(t, NULL, 0)); P_NUM("CopyAcceleratorTable", CopyAcceleratorTableW(t, o, 4)); P_NUM("copied cmd", o[1].cmd);
    memset(&m, 0, sizeof m); m.hwnd = h; m.message = WM_KEYDOWN; m.wParam = VK_F5; P_NUM("TranslateAccelerator F5", TranslateAcceleratorW(h, t, &m)); m.wParam = 'S'; P_NUM("TranslateAccelerator S without ctrl", TranslateAcceleratorW(h, t, &m)); P_NUM("Destroy", DestroyAcceleratorTable(t)); P_OK("CreateAcceleratorTable empty", CreateAcceleratorTableW(a, 0));
    DestroyWindow(h);
}
PROBE_MAIN({ "post", t_post }, { "threads", t_threads }, { "timer", t_timer }, { "hooks", t_hooks }, { "accel", t_accel })

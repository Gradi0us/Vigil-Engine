// Phép thử hộp thoại, menu và điều khiển. Tự bấm phím, bấm chuột bằng SendInput rồi tự kiểm.
//   dialog.exe            tự kiểm
//   dialog.exe hop        như trên, thêm MessageBox và hộp chọn tệp thật. Cần VIGIL_MSGBOX=show
//   dialog.exe xem        như trên, dừng lại ở vài chỗ để chụp ảnh
//   dialog.exe viet       in ra kịch bản VIGIL_INPUT ứng với chỗ của các điều khiển
//   dialog.exe tay        hiện mẫu đơn, chờ kịch bản đó bấm, rồi kiểm kết quả
#define UNICODE
#define _WIN32_IE 0x0600
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static int items, wrong;
static void check(const char *name, int ok) { items++; if (!ok) wrong++; printf("%s %s\n", ok ? "ok " : "SAI", name); fflush(stdout); }
static HWND dlg; // mẫu đơn đang mở, phím đi qua IsDialogMessage
static void pump(int ms) { // chạy vòng thông điệp ít nhất ms mili giây
    const DWORD end = GetTickCount() + (DWORD)ms; MSG m;
    do { while (PeekMessage(&m, NULL, 0, 0, PM_REMOVE)) { if (dlg && IsDialogMessage(dlg, &m)) continue; TranslateMessage(&m); DispatchMessage(&m); } Sleep(1); } while (GetTickCount() < end);
}
static void key(int vk) { INPUT i[2] = { { .type = INPUT_KEYBOARD }, { .type = INPUT_KEYBOARD } }; i[0].ki.wVk = i[1].ki.wVk = (WORD)vk; i[1].ki.dwFlags = KEYEVENTF_KEYUP; SendInput(2, i, sizeof(*i)); }
static void hold(int vk, int down) { INPUT i = { .type = INPUT_KEYBOARD }; i.ki.wVk = (WORD)vk; i.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP; SendInput(1, &i, sizeof(i)); }
static void chord(int mod, int vk) { hold(mod, 1); key(vk); hold(mod, 0); }
static void type(const wchar_t *s) { for (; *s; s++) { INPUT i[2] = { { .type = INPUT_KEYBOARD }, { .type = INPUT_KEYBOARD } }; i[0].ki.wScan = i[1].ki.wScan = *s; i[0].ki.dwFlags = KEYEVENTF_UNICODE; i[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP; SendInput(2, i, sizeof(*i)); } }
static void mouse(int x, int y, DWORD flags) { INPUT i = { .type = INPUT_MOUSE }; SetCursorPos(x, y); i.mi.dwFlags = flags; if (flags) SendInput(1, &i, sizeof(i)); }
static void click(int x, int y) { mouse(x, y, MOUSEEVENTF_LEFTDOWN); mouse(x, y, MOUSEEVENTF_LEFTUP); }
static POINT mid(HWND h) { RECT r; GetWindowRect(h, &r); return (POINT){ (r.left + r.right) / 2, (r.top + r.bottom) / 2 }; }
static void click_on(HWND h) { const POINT p = mid(h); click(p.x, p.y); }
static int text_is(HWND h, const wchar_t *want) { wchar_t s[512]; GetWindowText(h, s, 512); return !wcscmp(s, want); }

// ---- dựng DLGTEMPLATEEX và DLGTEMPLATE trong bộ nhớ ----
static WORD buf[4096]; static WORD *at; static WORD *count_at; static int modern;
static void w(unsigned v) { *at++ = (WORD)v; }
static void d(unsigned v) { w(v & 0xffff); w(v >> 16); }
static void str(const wchar_t *s) { do w(*s); while (*s++); }
static void begin(int ex, DWORD style, int cx, int cy, const wchar_t *title) {
    at = buf; modern = ex; style |= DS_SETFONT;
    if (ex) { w(1); w(0xffff); d(0); d(0); d(style); } else { d(style); d(0); }
    count_at = at; w(0); w(0); w(0); w((unsigned)cx); w((unsigned)cy); w(0); w(0); str(title);
    w(9); if (ex) { w(400); w(0); } str(L"Segoe UI");
}
static void add(const wchar_t *cls, const wchar_t *text, DWORD style, DWORD ex, int id, int x, int y, int cx, int cy) {
    while ((at - buf) & 1) w(0);
    style |= WS_CHILD | WS_VISIBLE;
    if (modern) { d(0); d(ex); d(style); } else { d(style); d(ex); }
    w((unsigned)x); w((unsigned)y); w((unsigned)cx); w((unsigned)cy); if (modern) d((unsigned)id); else w((unsigned)id);
    str(cls); str(text); w(0); ++*count_at;
}
enum { ID_NAME = 100, ID_NOTE, ID_TICK, ID_R1, ID_R2, ID_R3, ID_LIST, ID_COMBO, ID_SPIN_EDIT, ID_SPIN, ID_SLIDER, ID_BAR, ID_GRID, ID_TREE, ID_TAB, ID_LABEL, ID_NUMBER };
static void form(void) { // mẫu đơn dùng chung cho tự kiểm và kịch bản
    begin(1, WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | WS_VISIBLE, 340, 226, L"Mẫu đơn đăng ký chơi");
    add(L"Static", L"&Tên người chơi:", 0, 0, ID_LABEL, 8, 9, 60, 9);
    add(L"Edit", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, ID_NAME, 70, 7, 94, 13);
    add(L"Button", L"&Nhớ tên này", WS_TABSTOP | BS_AUTOCHECKBOX, 0, ID_TICK, 8, 25, 80, 11);
    add(L"Button", L"Độ khó", BS_GROUPBOX, 0, -1, 8, 39, 156, 28);
    add(L"Button", L"&Dễ", WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON, 0, ID_R1, 14, 50, 34, 11);
    add(L"Button", L"&Vừa", BS_AUTORADIOBUTTON, 0, ID_R2, 58, 50, 40, 11);
    add(L"Button", L"&Khó", BS_AUTORADIOBUTTON, 0, ID_R3, 108, 50, 40, 11);
    add(L"ListBox", L"", WS_TABSTOP | WS_GROUP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, WS_EX_CLIENTEDGE, ID_LIST, 8, 72, 74, 52);
    add(L"ComboBox", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 0, ID_COMBO, 90, 72, 74, 80);
    add(L"Edit", L"", WS_TABSTOP | ES_NUMBER, WS_EX_CLIENTEDGE, ID_NUMBER, 90, 91, 40, 13);
    add(UPDOWN_CLASSW, L"", UDS_AUTOBUDDY | UDS_ALIGNRIGHT | UDS_SETBUDDYINT | UDS_ARROWKEYS, 0, ID_SPIN, 0, 0, 0, 0);
    add(TRACKBAR_CLASSW, L"", WS_TABSTOP | TBS_AUTOTICKS, 0, ID_SLIDER, 88, 108, 78, 18);
    add(PROGRESS_CLASSW, L"", 0, 0, ID_BAR, 8, 130, 156, 9);
    add(L"Edit", L"", WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_WANTRETURN, WS_EX_CLIENTEDGE, ID_NOTE, 8, 145, 156, 52);
    add(WC_LISTVIEWW, L"", WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SHOWSELALWAYS, 0, ID_GRID, 176, 24, 152, 71);
    add(WC_TABCONTROLW, L"", WS_TABSTOP | WS_CLIPSIBLINGS, 0, ID_TAB, 172, 7, 160, 92);
    add(WC_TREEVIEWW, L"", WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS, WS_EX_CLIENTEDGE, ID_TREE, 172, 104, 160, 93);
    add(L"Button", L"Đồng ý", WS_TABSTOP | WS_GROUP | BS_DEFPUSHBUTTON, 0, IDOK, 224, 205, 50, 14);
    add(L"Button", L"&Hủy", WS_TABSTOP, 0, IDCANCEL, 282, 205, 50, 14);
}
static int commands, last_command, tab_changes, column_clicks, list_changes, tree_changes, scrolls, activated; static HIMAGELIST icons;
static HTREEITEM node(HWND t, HTREEITEM up, const wchar_t *s, int image) { TVINSERTSTRUCT k = { .hParent = up, .hInsertAfter = TVI_LAST }; k.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE; k.item.pszText = (wchar_t *)s; k.item.iImage = k.item.iSelectedImage = image; return TreeView_InsertItem(t, &k); }
static HTREEITEM roots[3], kid;
static void make_icons(void) { // ba ảnh 16x16 tự vẽ, màu hồng là trong suốt
    HDC s = GetDC(NULL), m = CreateCompatibleDC(s); HBITMAP b = CreateCompatibleBitmap(s, 48, 16); HGDIOBJ old = SelectObject(m, b); const RECT all = { 0, 0, 48, 16 }; HBRUSH pink = CreateSolidBrush(RGB(255, 0, 255));
    static const COLORREF c[3] = { RGB(240, 180, 60), RGB(70, 140, 220), RGB(90, 180, 90) };
    FillRect(m, &all, pink);
    for (int i = 0; i < 3; i++) { HBRUSH k = CreateSolidBrush(c[i]); HGDIOBJ o = SelectObject(m, k); if (i == 0) { Rectangle(m, 1, 3, 15, 14); Rectangle(m, 1, 1, 8, 4); } else if (i == 1) Ellipse(m, 17, 1, 31, 15); else { const POINT t[3] = { { 40, 1 }, { 47, 14 }, { 33, 14 } }; Polygon(m, t, 3); } SelectObject(m, o); DeleteObject(k); }
    SelectObject(m, old); icons = ImageList_Create(16, 16, ILC_COLOR32 | ILC_MASK, 3, 4); ImageList_AddMasked(icons, b, RGB(255, 0, 255));
    DeleteObject(pink); DeleteObject(b); DeleteDC(m); ReleaseDC(NULL, s);
}
static void fill(HWND h) {
    static const wchar_t *const lang[] = { L"Tiếng Việt", L"English", L"日本語", L"Ελληνικά", L"Русский", L"Français", L"Deutsch", L"Español", L"Português", L"Italiano" }, *const res[] = { L"1280 × 720", L"1600 × 900", L"1920 × 1080", L"2560 × 1440" };
    static const wchar_t *const row[][3] = { { L"Truyện Kiều", L"812", L"Đã xong" }, { L"Lạc Long Quân", L"95", L"Đang chơi" }, { L"Thánh Gióng", L"1240", L"Đang chơi" }, { L"Sơn Tinh", L"37", L"Chưa chơi" }, { L"Âu Cơ", L"410", L"Đã xong" } };
    for (int i = 0; i < 10; i++) SendDlgItemMessage(h, ID_LIST, LB_ADDSTRING, 0, (LPARAM)lang[i]);
    for (int i = 0; i < 4; i++) SendDlgItemMessage(h, ID_COMBO, CB_ADDSTRING, 0, (LPARAM)res[i]);
    SendDlgItemMessage(h, ID_COMBO, CB_SETCURSEL, 0, 0);
    CheckRadioButton(h, ID_R1, ID_R3, ID_R1);
    SendDlgItemMessage(h, ID_SPIN, UDM_SETRANGE32, 1, 99); SendDlgItemMessage(h, ID_SPIN, UDM_SETPOS32, 0, 4);
    SendDlgItemMessage(h, ID_SLIDER, TBM_SETRANGE, TRUE, MAKELPARAM(0, 10)); SendDlgItemMessage(h, ID_SLIDER, TBM_SETPOS, TRUE, 3);
    SendDlgItemMessage(h, ID_BAR, PBM_SETPOS, 65, 0);
    SetDlgItemText(h, ID_NOTE, L"Ghi chú nhiều dòng.\r\nDòng thứ hai dài hơn bề rộng của ô nên phải tự gãy xuống dòng dưới.\r\nHết.");
    HWND t = GetDlgItem(h, ID_TAB), g = GetDlgItem(h, ID_GRID), r = GetDlgItem(h, ID_TREE);
    TCITEM q = { .mask = TCIF_TEXT }; q.pszText = (wchar_t *)L"Trò chơi"; TabCtrl_InsertItem(t, 0, &q); q.pszText = (wchar_t *)L"Bạn bè"; TabCtrl_InsertItem(t, 1, &q); q.pszText = (wchar_t *)L"Thành tích"; TabCtrl_InsertItem(t, 2, &q);
    ListView_SetExtendedListViewStyle(g, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES); ListView_SetImageList(g, icons, LVSIL_SMALL); TreeView_SetImageList(r, icons, TVSIL_NORMAL);
    LVCOLUMN c = { .mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT, .cx = 112 }; c.pszText = (wchar_t *)L"Tên"; ListView_InsertColumn(g, 0, &c); c.cx = 50; c.fmt = LVCFMT_RIGHT; c.pszText = (wchar_t *)L"Phút"; ListView_InsertColumn(g, 1, &c); c.cx = 78; c.fmt = LVCFMT_LEFT; c.pszText = (wchar_t *)L"Trạng thái"; ListView_InsertColumn(g, 2, &c);
    for (int i = 0; i < 5; i++) { LVITEM k = { .mask = LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE, .iItem = i, .lParam = _wtoi(row[i][1]), .iImage = i % 3 }; k.pszText = (wchar_t *)row[i][0]; ListView_InsertItem(g, &k); ListView_SetItemText(g, i, 1, (wchar_t *)row[i][1]); ListView_SetItemText(g, i, 2, (wchar_t *)row[i][2]); }
    roots[0] = node(r, TVI_ROOT, L"Miền Bắc", 0); node(r, roots[0], L"Hà Nội", 1); kid = node(r, roots[0], L"Hạ Long", 1); node(r, kid, L"Vịnh", 2);
    roots[1] = node(r, TVI_ROOT, L"Miền Trung", 0); node(r, roots[1], L"Huế", 1); roots[2] = node(r, TVI_ROOT, L"Miền Nam", 0); node(r, roots[2], L"Cần Thơ", 2);
    TreeView_Expand(r, roots[0], TVE_EXPAND);
}
static INT_PTR CALLBACK form_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_INITDIALOG) { dlg = h; fill(h); return lp != 1; }
    if (m == WM_COMMAND) { commands++; last_command = LOWORD(wp); if (LOWORD(wp) == ID_LIST && HIWORD(wp) == LBN_SELCHANGE) list_changes++; if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) EndDialog(h, LOWORD(wp)); return TRUE; }
    if (m == WM_HSCROLL || m == WM_VSCROLL) { scrolls++; if ((HWND)lp == GetDlgItem(h, ID_SLIDER)) SendDlgItemMessage(h, ID_BAR, PBM_SETPOS, (WPARAM)SendDlgItemMessage(h, ID_SLIDER, TBM_GETPOS, 0, 0) * 10, 0); return TRUE; }
    if (m == WM_NOTIFY) { const NMHDR *n = (const NMHDR *)lp; if (n->code == TCN_SELCHANGE) tab_changes++; else if (n->code == LVN_COLUMNCLICK) column_clicks = ((const NMLISTVIEW *)lp)->iSubItem + 1; else if (n->code == TVN_SELCHANGED) tree_changes++; else if (n->code == LVN_ITEMACTIVATE) activated++; return FALSE; }
    return FALSE;
}

// ---- khuôn, phím, nút mặc định ----
static int step; static int seen[32]; static DWORD t0;
static INT_PTR CALLBACK small_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_INITDIALOG) { SetWindowLongPtr(h, DWLP_USER, lp); step = 0; SetTimer(h, 1, 30, NULL); return TRUE; }
    if (m == WM_COMMAND && HIWORD(wp) == BN_CLICKED) { if (LOWORD(wp) == IDOK) EndDialog(h, 1000 + GetDlgItemInt(h, 10, NULL, TRUE)); else if (LOWORD(wp) == IDCANCEL) EndDialog(h, -7); else if (LOWORD(wp) == 11) seen[11]++; return TRUE; }
    if (m == WM_TIMER) {
        const HWND f = GetFocus();
        switch (step++) {
        case 0: seen[0] = GetDlgCtrlID(f); seen[1] = GetWindowLongPtr(h, DWLP_USER) == 77; type(L"-42"); break;
        case 1: key(VK_TAB); break;
        case 2: seen[2] = GetDlgCtrlID(f); key(VK_SPACE); break;
        case 3: seen[3] = GetWindowLong(GetDlgItem(h, 11), GWL_STYLE) & BS_DEFPUSHBUTTON && !(GetWindowLong(GetDlgItem(h, IDOK), GWL_STYLE) & BS_DEFPUSHBUTTON); key(VK_TAB); break;
        case 4: seen[4] = GetDlgCtrlID(f); chord(VK_SHIFT, VK_TAB); break;
        case 5: seen[5] = GetDlgCtrlID(f); chord(VK_MENU, 'S'); break; // chữ gạch chân của nhãn đưa tới ô nhập đứng sau
        case 6: { DWORD a = 9, b = 9; seen[6] = GetDlgCtrlID(f); SendMessage(f, EM_GETSEL, (WPARAM)&a, (LPARAM)&b); seen[7] = a == 0 && b == 3; key(VK_RETURN); break; }
        default: EndDialog(h, -99); break;
        }
        return TRUE;
    }
    return FALSE;
}
static void small_form(int ex) {
    begin(ex, WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME, 120, 60, L"Khuôn nhỏ");
    add(L"Static", L"&Số:", 0, 0, 9, 6, 8, 20, 9);
    add(L"Edit", L"", WS_TABSTOP | WS_BORDER, 0, 10, 30, 6, 40, 12);
    add(L"Button", L"&Thử", WS_TABSTOP, 0, 11, 80, 6, 34, 14);
    add(L"Button", L"OK", WS_TABSTOP | BS_DEFPUSHBUTTON, 0, IDOK, 30, 40, 40, 14);
    add(L"Button", L"Hủy", WS_TABSTOP, 0, IDCANCEL, 74, 40, 40, 14);
}
static INT_PTR CALLBACK esc_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_INITDIALOG) { SetTimer(h, 1, 20, NULL); return TRUE; }
    if (m == WM_TIMER) { KillTimer(h, 1); seen[8] = !IsWindowEnabled((HWND)lp) || !IsWindowEnabled(GetWindow(h, GW_OWNER)); key(VK_ESCAPE); return TRUE; }
    if (m == WM_COMMAND && LOWORD(wp) == IDCANCEL) { EndDialog(h, 55); return TRUE; }
    return FALSE;
}
static void templates(HWND owner) {
    for (int ex = 0; ex < 2; ex++) {
        char name[128]; memset(seen, 0, sizeof(seen)); small_form(ex);
        const INT_PTR r = DialogBoxIndirectParam(GetModuleHandle(NULL), (LPCDLGTEMPLATE)buf, owner, small_proc, 77);
        sprintf(name, "%s: chạy, gõ số, Enter bấm nút mặc định", ex ? "DLGTEMPLATEEX" : "DLGTEMPLATE"); check(name, r == 958);
        sprintf(name, "%s: tiêu điểm đầu, Tab, Shift+Tab, Alt+chữ gạch chân", ex ? "DLGTEMPLATEEX" : "DLGTEMPLATE"); check(name, seen[0] == 10 && seen[1] && seen[2] == 11 && seen[4] == IDOK && seen[5] == 11 && seen[6] == 10);
        sprintf(name, "%s: phím cách bấm nút, nút mặc định dời theo tiêu điểm", ex ? "DLGTEMPLATEEX" : "DLGTEMPLATE"); check(name, seen[11] == 1 && seen[3]);
        sprintf(name, "%s: tới ô nhập thì chọn hết chữ", ex ? "DLGTEMPLATEEX" : "DLGTEMPLATE"); check(name, seen[7]);
    }
    small_form(1);
    check("Esc thành IDCANCEL, chủ bị khoá rồi được mở lại", DialogBoxIndirectParam(NULL, (LPCDLGTEMPLATE)buf, owner, esc_proc, (LPARAM)owner) == 55 && seen[8] && IsWindowEnabled(owner) && GetForegroundWindow() == owner);
    HWND h = CreateDialogIndirectParam(NULL, (LPCDLGTEMPLATE)buf, owner, esc_proc, (LPARAM)owner); RECT r = { 0, 0, 4, 8 }, c;
    KillTimer(h, 1); GetClientRect(h, &c); MapDialogRect(h, &r);
    check("CreateDialogIndirectParam ẩn khi thiếu WS_VISIBLE, cỡ theo đơn vị hộp thoại", h && !IsWindowVisible(h) && c.right == MulDiv(120, r.right, 4) && c.bottom == MulDiv(60, r.bottom, 8) && r.right >= 5 && r.right <= 8 && r.bottom >= 13 && r.bottom <= 18);
    BOOL ok; SetDlgItemInt(h, 10, 4000000000u, FALSE); check("Get/SetDlgItemInt, số quá lớn khi đọc có dấu", GetDlgItemInt(h, 10, &ok, FALSE) == 4000000000u && ok && (GetDlgItemInt(h, 10, &ok, TRUE), !ok));
    check("GetNextDlgTabItem, GetDlgCtrlID", GetNextDlgTabItem(h, GetDlgItem(h, IDCANCEL), FALSE) == GetDlgItem(h, 10) && GetNextDlgTabItem(h, GetDlgItem(h, 10), TRUE) == GetDlgItem(h, IDCANCEL) && GetDlgCtrlID(GetDlgItem(h, 11)) == 11);
    DestroyWindow(h);
}

// ---- điều khiển trong mẫu đơn ----
static void controls(void) {
    HWND name = GetDlgItem(dlg, ID_NAME), list = GetDlgItem(dlg, ID_LIST), combo = GetDlgItem(dlg, ID_COMBO), note = GetDlgItem(dlg, ID_NOTE), grid = GetDlgItem(dlg, ID_GRID), tree = GetDlgItem(dlg, ID_TREE), tab = GetDlgItem(dlg, ID_TAB), num = GetDlgItem(dlg, ID_NUMBER), slider = GetDlgItem(dlg, ID_SLIDER); RECT r; DWORD a, b;
    // ô nhập
    click_on(name); type(L"Nguyễn Văn A"); pump(30);
    check("ô nhập: gõ tiếng Việt", text_is(name, L"Nguyễn Văn A"));
    key(VK_HOME); hold(VK_SHIFT, 1); for (int i = 0; i < 6; i++) key(VK_RIGHT); hold(VK_SHIFT, 0); chord(VK_CONTROL, 'C'); key(VK_END); chord(VK_CONTROL, 'V'); pump(30);
    check("ô nhập: chọn bằng Shift, chép, dán", text_is(name, L"Nguyễn Văn ANguyễn"));
    chord(VK_CONTROL, 'Z'); pump(20); check("ô nhập: Ctrl+Z", text_is(name, L"Nguyễn Văn A"));
    GetWindowRect(name, &r); mouse(r.left + 4, r.top + 8, MOUSEEVENTF_LEFTDOWN); mouse(r.right - 4, r.top + 8, 0); mouse(r.right - 4, r.top + 8, MOUSEEVENTF_LEFTUP); pump(20); SendMessage(name, EM_GETSEL, (WPARAM)&a, (LPARAM)&b); type(L"Trưng Trắc"); pump(20);
    check("ô nhập: kéo chuột chọn hết rồi gõ đè", a == 0 && b == 12 && text_is(name, L"Trưng Trắc"));
    check("ô nhập nhiều dòng: đếm dòng, gãy dòng, lấy dòng", SendMessage(note, EM_GETLINECOUNT, 0, 0) >= 4 && SendMessage(note, EM_LINEFROMCHAR, 24, 0) == 1 && SendMessage(note, EM_LINEINDEX, 1, 0) == 21);
    SendMessage(note, EM_SETSEL, 0, 0); SetFocus(note); chord(VK_CONTROL, VK_END); type(L"Thêm"); key(VK_RETURN); type(L"nữa"); pump(30);
    wchar_t s[512]; GetWindowText(note, s, 512); const size_t n = wcslen(s); check("ô nhập nhiều dòng: Ctrl+End, Enter xuống dòng", n > 9 && !wcscmp(s + n - 9, L"Thêm\r\nnữa"));
    SendMessage(note, EM_SETSEL, 0, 0); SendMessage(note, EM_SCROLLCARET, 0, 0);
    SetFocus(num); SendMessage(num, EM_SETSEL, 0, -1); type(L"a7"); pump(20); check("ES_NUMBER bỏ chữ cái", text_is(num, L"7"));
    // tăng giảm
    HWND spin = GetDlgItem(dlg, ID_SPIN); GetWindowRect(spin, &r); click((r.left + r.right) / 2, r.top + 4); pump(20); key(VK_UP); pump(20);
    check("nút tăng giảm: bấm chuột, đọc lại số người dùng gõ", text_is(num, L"8") || text_is(num, L"9"));
    // nút tròn, ô tích
    click_on(GetDlgItem(dlg, ID_TICK)); click_on(GetDlgItem(dlg, ID_R1)); key(VK_RIGHT); pump(30);
    check("ô tích, phím mũi tên đổi nút tròn trong nhóm", IsDlgButtonChecked(dlg, ID_TICK) && !IsDlgButtonChecked(dlg, ID_R1) && IsDlgButtonChecked(dlg, ID_R2) && GetFocus() == GetDlgItem(dlg, ID_R2));
    // danh sách
    SendMessage(list, LB_GETITEMRECT, 2, (LPARAM)&r); MapWindowPoints(list, NULL, (POINT *)&r, 2); list_changes = 0; click(r.left + 20, (r.top + r.bottom) / 2); pump(20); const int at = (int)SendMessage(list, LB_GETCURSEL, 0, 0); key(VK_DOWN); key(VK_DOWN); pump(20);
    check("danh sách: bấm chuột, phím xuống, LBN_SELCHANGE", at == 2 && SendMessage(list, LB_GETCURSEL, 0, 0) == 4 && list_changes == 3);
    key(VK_END); pump(20); check("danh sách: End cuộn tới cuối", SendMessage(list, LB_GETCURSEL, 0, 0) == 9 && SendMessage(list, LB_GETTOPINDEX, 0, 0) > 0);
    check("danh sách: tìm, chèn, xoá", SendMessage(list, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)L"français") == 5 && SendMessage(list, LB_INSERTSTRING, 0, (LPARAM)L"Đầu") == 0 && SendMessage(list, LB_GETCOUNT, 0, 0) == 11 && SendMessage(list, LB_DELETESTRING, 0, 0) == 10);
    POINT p = mid(list); mouse(p.x, p.y, 0); { INPUT i = { .type = INPUT_MOUSE }; i.mi.dwFlags = MOUSEEVENTF_WHEEL; i.mi.mouseData = 240; SendInput(1, &i, sizeof(i)); } pump(20);
    check("bánh xe cuộn danh sách", SendMessage(list, LB_GETTOPINDEX, 0, 0) == 0);
    // hộp sổ xuống
    click_on(combo); pump(40); const int dropped = (int)SendMessage(combo, CB_GETDROPPEDSTATE, 0, 0); COMBOBOXINFO ci = { .cbSize = sizeof(ci) }; const BOOL info = GetComboBoxInfo(combo, &ci);
    GetWindowRect(ci.hwndList, &r); click(r.left + 20, r.top + (r.bottom - r.top) * 5 / 8); pump(40);
    check("hộp sổ xuống: mở, bấm mục thứ ba, tự đóng", dropped && info && SendMessage(combo, CB_GETCURSEL, 0, 0) == 2 && !SendMessage(combo, CB_GETDROPPEDSTATE, 0, 0));
    key(VK_DOWN); pump(20); wchar_t cs[64]; GetWindowText(combo, cs, 64); check("hộp sổ xuống: phím xuống khi đang đóng", !wcscmp(cs, L"2560 × 1440"));
    // thanh kéo, thanh tiến độ
    SetFocus(slider); scrolls = 0; key(VK_RIGHT); key(VK_RIGHT); pump(20);
    check("thanh kéo báo WM_HSCROLL, thanh tiến độ theo sau", SendMessage(slider, TBM_GETPOS, 0, 0) == 5 && scrolls >= 2 && SendDlgItemMessage(dlg, ID_BAR, PBM_GETPOS, 0, 0) == 50);
    // thẻ
    TabCtrl_GetItemRect(tab, 1, &r); MapWindowPoints(tab, NULL, (POINT *)&r, 2); click((r.left + r.right) / 2, (r.top + r.bottom) / 2); pump(20);
    check("thẻ: bấm chuyển, TCN_SELCHANGE", TabCtrl_GetCurSel(tab) == 1 && tab_changes == 1); TabCtrl_SetCurSel(tab, 0);
    // bảng nhiều cột
    ListView_GetItemRect(grid, 1, &r, LVIR_BOUNDS); MapWindowPoints(grid, NULL, (POINT *)&r, 2); click(r.left + 30, (r.top + r.bottom) / 2); pump(20); key(VK_DOWN); pump(20); wchar_t gs[64]; ListView_GetItemText(grid, 2, 1, gs, 64);
    check("bảng: chọn dòng, phím xuống, đọc ô", ListView_GetNextItem(grid, -1, LVNI_SELECTED) == 2 && ListView_GetSelectedCount(grid) == 1 && !wcscmp(gs, L"1240"));
    hold(VK_SHIFT, 1); key(VK_UP); hold(VK_SHIFT, 0); pump(20); check("bảng: Shift chọn nhiều dòng", ListView_GetSelectedCount(grid) == 2);
    HWND head = ListView_GetHeader(grid); Header_GetItemRect(head, 1, &r); MapWindowPoints(head, NULL, (POINT *)&r, 2); click((r.left + r.right) / 2, (r.top + r.bottom) / 2); pump(20); check("bảng: bấm tiêu đề cột", column_clicks == 2);
    mouse(r.right - 1, (r.top + r.bottom) / 2, MOUSEEVENTF_LEFTDOWN); mouse(r.right + 19, (r.top + r.bottom) / 2, 0); mouse(r.right + 19, (r.top + r.bottom) / 2, MOUSEEVENTF_LEFTUP); pump(20); check("bảng: kéo mép cột cho rộng ra", ListView_GetColumnWidth(grid, 1) == 70); ListView_SetColumnWidth(grid, 1, 50);
    key(VK_HOME); pump(20);
    check("bảng: tìm theo tên, theo lParam", ({ LVFINDINFO f = { .flags = LVFI_STRING, .psz = L"Sơn Tinh" }; int q = ListView_FindItem(grid, -1, &f); LVFINDINFO g = { .flags = LVFI_PARAM, .lParam = 410 }; q == 3 && ListView_FindItem(grid, -1, &g) == 4; }));
    // cây
    TreeView_GetItemRect(tree, roots[1], &r, TRUE); MapWindowPoints(tree, NULL, (POINT *)&r, 2); click((r.left + r.right) / 2, (r.top + r.bottom) / 2); pump(20); const int picked = TreeView_GetSelection(tree) == roots[1];
    key(VK_RIGHT); key(VK_RIGHT); pump(20); TVITEM ti = { .mask = TVIF_TEXT | TVIF_HANDLE, .hItem = TreeView_GetSelection(tree), .pszText = gs, .cchTextMax = 64 }; TreeView_GetItem(tree, &ti);
    check("cây: bấm chọn, phím phải mở nhánh rồi vào con", picked && !wcscmp(gs, L"Huế") && TreeView_GetParent(tree, ti.hItem) == roots[1] && tree_changes >= 2);
    check("cây: đếm, xoá nhánh, handle cũ hết dùng được", TreeView_GetCount(tree) == 8 && TreeView_DeleteItem(tree, kid) && TreeView_GetCount(tree) == 6 && !TreeView_Expand(tree, kid, TVE_EXPAND));
}

// ---- menu ----
static int menu_cmd, menu_pops, menu_loops, menu_hilite, track_step; static HMENU bar, game, more;
static LRESULT CALLBACK main_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_COMMAND: menu_cmd = LOWORD(wp); if (menu_cmd == 203) CheckMenuItem(game, 203, GetMenuState(game, 203, MF_BYCOMMAND) & MF_CHECKED ? MF_UNCHECKED : MF_CHECKED); return 0;
    case WM_INITMENUPOPUP: menu_pops++; return 0;
    case WM_ENTERMENULOOP: menu_loops++; return 0;
    case WM_EXITMENULOOP: menu_loops--; return 0;
    case WM_MENUSELECT: if (HIWORD(wp) != 0xffff) menu_hilite = LOWORD(wp); return 0;
    case WM_ERASEBKGND: { RECT r; HBRUSH k = CreateSolidBrush(RGB(58, 90, 120)); GetClientRect(h, &r); FillRect((HDC)wp, &r, k); DeleteObject(k); return 1; }
    }
    return DefWindowProc(h, m, wp, lp);
}
static HWND main_window(void) {
    WNDCLASS k = { .lpfnWndProc = main_proc, .hInstance = GetModuleHandle(NULL), .lpszClassName = L"vigil.dialog", .hCursor = LoadCursor(NULL, IDC_ARROW), .hIcon = LoadIcon(NULL, IDI_APPLICATION) }; RegisterClass(&k);
    bar = CreateMenu(); game = CreatePopupMenu(); more = CreatePopupMenu(); HMENU help = CreatePopupMenu();
    AppendMenu(game, MF_STRING, 201, L"&Ván mới\tCtrl+N"); AppendMenu(game, MF_STRING | MF_GRAYED, 202, L"&Tiếp tục"); AppendMenu(game, MF_STRING | MF_CHECKED, 203, L"Â&m thanh"); AppendMenu(game, MF_SEPARATOR, 0, NULL);
    AppendMenu(more, MF_STRING, 211, L"&Dễ"); AppendMenu(more, MF_STRING, 212, L"&Vừa"); AppendMenu(more, MF_STRING, 213, L"&Khó"); CheckMenuRadioItem(more, 211, 213, 212, MF_BYCOMMAND);
    AppendMenu(game, MF_POPUP, (UINT_PTR)more, L"Độ &khó"); AppendMenu(game, MF_SEPARATOR, 0, NULL); AppendMenu(game, MF_STRING, 299, L"Th&oát\tAlt+F4");
    AppendMenu(help, MF_STRING, 301, L"&Giới thiệu"); AppendMenu(bar, MF_POPUP, (UINT_PTR)game, L"&Trò chơi"); AppendMenu(bar, MF_POPUP, (UINT_PTR)help, L"Trợ &giúp");
    HWND h = CreateWindow(L"vigil.dialog", L"Cửa sổ chính", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 40, 1120, 620, NULL, bar, k.hInstance, NULL);
    pump(20);
    return h;
}
static VOID CALLBACK track_timer(HWND h, UINT m, UINT_PTR id, DWORD t) { // bấm phím khi menu của TrackPopupMenu đang mở
    (void)m; (void)t;
    if (track_step == 0) key(VK_DOWN), key(VK_DOWN); else if (track_step == 1) key(VK_RETURN); else if (track_step == 2) KillTimer(h, id);
    track_step++;
}
static VOID CALLBACK shot_timer(HWND h, UINT m, UINT_PTR id, DWORD t) { (void)m; (void)t; if (track_step++ == 0) { RECT r; GetMenuItemRect(h, bar, 0, &r); mouse(r.left + 60, r.bottom + 4 + 22 * 3 + 7 + 10, 0); } else if (track_step > 18) KillTimer(h, id), key(VK_ESCAPE), key(VK_ESCAPE), key(VK_ESCAPE); }
static void menus(HWND h) {
    RECT r, c; GetClientRect(h, &c); GetMenuItemRect(h, bar, 0, &r);
    check("thanh menu chiếm chỗ phía trên vùng client", GetMenu(h) == bar && ({ POINT o = { 0, 0 }; ClientToScreen(h, &o); o.y == r.bottom || o.y == r.bottom + 1; }) && r.right - r.left > 40);
    check("đếm, mã, trạng thái, chữ của mục", GetMenuItemCount(game) == 7 && GetMenuItemID(game, 0) == 201 && GetMenuItemID(game, 4) == (UINT)-1 && GetSubMenu(game, 4) == more && GetMenuState(bar, 202, MF_BYCOMMAND) & MF_GRAYED && GetMenuState(more, 1, MF_BYPOSITION) & MF_CHECKED && ({ wchar_t s[32]; GetMenuString(bar, 299, s, 32, MF_BYCOMMAND) == 13 && !wcscmp(s, L"Th&oát\tAlt+F4"); }));
    // vòng lặp menu chạy trong DefWindowProc, nên mọi phím phải được gửi trước khi vào nó
    click(r.left + 10, (r.top + r.bottom) / 2); click(r.left + 30, r.bottom + 4 + 11); pump(80);
    check("bấm chuột mở menu rồi chọn mục", menu_cmd == 201 && menu_pops >= 1 && menu_loops == 0);
    menu_cmd = 0; chord(VK_MENU, 'T'); key(VK_DOWN); key(VK_DOWN); key(VK_RETURN); pump(80);
    check("Alt+chữ gạch chân, phím mũi tên, Enter; dấu tích đổi", menu_cmd == 203 && !(GetMenuState(game, 203, MF_BYCOMMAND) & MF_CHECKED));
    menu_cmd = 0; chord(VK_MENU, 'T'); type(L"k"); type(L"d"); pump(80); check("chữ gạch chân đi vào menu con", menu_cmd == 211);
    menu_cmd = 0; chord(VK_MENU, 'T'); type(L"t"); key(VK_RETURN); key(VK_ESCAPE); key(VK_ESCAPE); key(VK_ESCAPE); pump(80); check("mục mờ không chạy", menu_cmd == 0 && menu_loops == 0);
    menu_cmd = 0; track_step = 0; SetTimer(h, 9, 30, track_timer);
    check("TrackPopupMenu trả lệnh đã chọn, không gửi WM_COMMAND", TrackPopupMenu(more, TPM_RETURNCMD | TPM_LEFTALIGN, 400, 300, 0, h, NULL) == 212 && menu_cmd == 0);
    ACCEL a[2] = { { FCONTROL | FVIRTKEY, 'N', 201 }, { FVIRTKEY, VK_F5, 202 } }; HACCEL t = CreateAcceleratorTable(a, 2); MSG m; int hits = 0; menu_cmd = 0; chord(VK_CONTROL, 'N'); key(VK_F5);
    for (const DWORD end = GetTickCount() + 60; GetTickCount() < end; Sleep(1)) while (PeekMessage(&m, NULL, 0, 0, PM_REMOVE)) if (TranslateAccelerator(h, t, &m)) hits++; else TranslateMessage(&m), DispatchMessage(&m);
    check("phím tắt gửi WM_COMMAND, mục mờ thì không", hits == 2 && menu_cmd == 201); DestroyAcceleratorTable(t);
    MENUITEMINFO i = { .cbSize = sizeof(i), .fMask = MIIM_ID | MIIM_STRING | MIIM_DATA, .wID = 220, .dwItemData = 1234, .dwTypeData = (wchar_t *)L"&Rất khó" }; InsertMenuItem(more, 1, TRUE, &i); wchar_t s[32]; MENUITEMINFO g = { .cbSize = sizeof(g), .fMask = MIIM_ID | MIIM_STRING | MIIM_DATA, .dwTypeData = s, .cch = 32 };
    check("InsertMenuItem, GetMenuItemInfo, DeleteMenu", GetMenuItemInfo(more, 1, TRUE, &g) && g.wID == 220 && g.dwItemData == 1234 && !wcscmp(s, L"&Rất khó") && DeleteMenu(game, 220, MF_BYCOMMAND) && GetMenuItemCount(more) == 3);
    static const WORD mt[] = { 0, 0, MF_POPUP | MF_END, 'A', 0, MF_GRAYED, 501, 'B', 0, MF_END, 502, 'C', 'D', 0 }; HMENU u = LoadMenuIndirect(mt); check("LoadMenuIndirect", GetMenuItemCount(u) == 1 && GetMenuItemCount(GetSubMenu(u, 0)) == 2 && GetMenuState(u, 501, MF_BYCOMMAND) & MF_GRAYED && GetMenuItemID(GetSubMenu(u, 0), 1) == 502); DestroyMenu(u);
    HMENU sys = GetSystemMenu(h, FALSE); check("menu hệ thống có mục đóng", GetMenuState(sys, SC_CLOSE, MF_BYCOMMAND) != (UINT)-1);
}

// ---- thứ khác ----
static int hook_keys, hook_creates, hook_stop; static HHOOK hk, hc;
static LRESULT CALLBACK key_hook(int c, WPARAM wp, LPARAM lp) { if (c == HC_ACTION && !(lp >> 31 & 1)) { hook_keys++; if (hook_stop && wp == 'Q') return 1; } return CallNextHookEx(hk, c, wp, lp); }
static LRESULT CALLBACK cbt_hook(int c, WPARAM wp, LPARAM lp) { if (c == HCBT_CREATEWND) hook_creates++; return CallNextHookEx(hc, c, wp, lp); }
static int ll_keys, ll_moves, got_msgs, sent_msgs; static HHOOK hq[4];
static LRESULT CALLBACK ll_key(int c, WPARAM wp, LPARAM lp) { if (c == HC_ACTION && wp == WM_KEYDOWN) { ll_keys++; if (((KBDLLHOOKSTRUCT *)lp)->vkCode == 'X') return 1; } return CallNextHookEx(NULL, c, wp, lp); }
static LRESULT CALLBACK ll_mouse(int c, WPARAM wp, LPARAM lp) { if (wp == WM_MOUSEMOVE && ((MSLLHOOKSTRUCT *)lp)->pt.x == 321) ll_moves++; return CallNextHookEx(NULL, c, wp, lp); }
static LRESULT CALLBACK get_hook(int c, WPARAM wp, LPARAM lp) { if (((MSG *)lp)->message == WM_USER + 5) got_msgs++; return CallNextHookEx(NULL, c, wp, lp); }
static LRESULT CALLBACK call_hook(int c, WPARAM wp, LPARAM lp) { if (((CWPSTRUCT *)lp)->message == WM_USER + 6) sent_msgs++; return CallNextHookEx(NULL, c, wp, lp); }
static int compares; static int CALLBACK by_minutes(LPARAM a, LPARAM b, LPARAM x) { compares += (int)x; return (int)(a - b); }
static int asked; static LRESULT CALLBACK virtual_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) { if (m == WM_NOTIFY && ((NMHDR *)lp)->code == LVN_GETDISPINFO) { NMLVDISPINFO *k = (NMLVDISPINFO *)lp; asked++; if (k->item.mask & LVIF_TEXT) wsprintf(k->item.pszText, L"Dòng %d", k->item.iItem); return 0; } return DefWindowProc(h, m, wp, lp); }
static void others(HWND h) {
    RECT r2;
    hk = SetWindowsHookEx(WH_KEYBOARD, key_hook, NULL, GetCurrentThreadId()); hc = SetWindowsHookEx(WH_CBT, cbt_hook, NULL, GetCurrentThreadId());
    HWND e = CreateWindow(L"Edit", L"", WS_CHILD | WS_VISIBLE | WS_BORDER, 20, 20, 120, 24, h, (HMENU)1, NULL, NULL); SetFocus(e); hook_stop = 1; key('A'); key('Q'); key('B'); pump(30); hook_stop = 0;
    check("móc WH_KEYBOARD thấy phím và chặn được, WH_CBT thấy cửa sổ mới", text_is(e, L"ab") && hook_keys == 3 && hook_creates >= 1); UnhookWindowsHookEx(hk); UnhookWindowsHookEx(hc);
    hq[0] = SetWindowsHookEx(WH_KEYBOARD_LL, ll_key, GetModuleHandle(NULL), 0); hq[1] = SetWindowsHookEx(WH_MOUSE_LL, ll_mouse, GetModuleHandle(NULL), 0); hq[2] = SetWindowsHookEx(WH_GETMESSAGE, get_hook, NULL, GetCurrentThreadId()); hq[3] = SetWindowsHookEx(WH_CALLWNDPROC, call_hook, NULL, GetCurrentThreadId());
    SetWindowText(e, L""); SetFocus(e); key('Y'); key('X'); key('Z'); mouse(320, 200, 0); { INPUT i = { .type = INPUT_MOUSE }; i.mi.dx = 1; i.mi.dwFlags = MOUSEEVENTF_MOVE; SendInput(1, &i, sizeof(i)); } PostMessage(h, WM_USER + 5, 0, 0); SendMessage(h, WM_USER + 6, 0, 0); pump(40); for (int i = 0; i < 4; i++) UnhookWindowsHookEx(hq[i]);
    check("móc bàn phím và chuột mức thấp, WH_GETMESSAGE, WH_CALLWNDPROC", text_is(e, L"yz") && ll_keys == 3 && ll_moves == 1 && got_msgs == 1 && sent_msgs == 1);
    CreateCaret(e, NULL, 1, 16); POINT p; SetCaretPos(5, 3); GetCaretPos(&p); check("con nháy", p.x == 5 && p.y == 3); DestroyWindow(e);
    HWND g = CreateWindow(WC_LISTVIEW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT, 20, 20, 300, 150, h, (HMENU)2, NULL, NULL); LVCOLUMN c = { .mask = LVCF_WIDTH, .cx = 100 }; ListView_InsertColumn(g, 0, &c);
    static const int v[] = { 30, 10, 20, 10, 40 }; for (int i = 0; i < 5; i++) { LVITEM k = { .mask = LVIF_PARAM, .iItem = i, .lParam = v[i] }; ListView_InsertItem(g, &k); }
    ListView_SortItems(g, by_minutes, 1); LVITEM q = { .mask = LVIF_PARAM }; int last = 0, sorted = 1; for (int i = 0; i < 5; i++) { q.iItem = i; ListView_GetItem(g, &q); sorted &= q.lParam >= last; last = (int)q.lParam; }
    check("LVM_SORTITEMS gọi hàm so sánh của chương trình", sorted && compares > 0); DestroyWindow(g);
    WNDCLASS k = { .lpfnWndProc = virtual_proc, .lpszClassName = L"vigil.virtual" }; RegisterClass(&k); HWND f = CreateWindow(L"vigil.virtual", L"", WS_CHILD | WS_VISIBLE, 400, 20, 300, 200, h, NULL, NULL, NULL); g = CreateWindow(WC_LISTVIEW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_OWNERDATA, 0, 0, 300, 200, f, (HMENU)3, NULL, NULL); c.cx = 200; ListView_InsertColumn(g, 0, &c); ListView_SetItemCount(g, 1000000); ListView_EnsureVisible(g, 654321, FALSE); UpdateWindow(g); pump(20);
    wchar_t s[64] = L""; ListView_GetItemText(g, 654321, 0, s, 64); check("danh sách ảo một triệu dòng chỉ hỏi dòng đang thấy", !wcscmp(s, L"Dòng 654321") && asked > 5 && asked < 200 && ListView_GetTopIndex(g) > 654300); DestroyWindow(f);
    HWND x = CreateWindow(L"Static", L"", WS_POPUP | WS_VISIBLE, 300, 300, 200, 100, NULL, NULL, NULL, NULL); HRGN rg = CreateEllipticRgn(0, 0, 200, 100); SetWindowRgn(x, rg, TRUE); HRGN o = CreateRectRgn(0, 0, 0, 0); check("SetWindowRgn: góc bị cắt không nhận chuột", WindowFromPoint((POINT){ 302, 302 }) != x && WindowFromPoint((POINT){ 400, 350 }) == x && GetWindowRgn(x, o) == COMPLEXREGION); DeleteObject(o); DestroyWindow(x);
    HWND s2 = CreateWindow(L"ScrollBar", L"", WS_CHILD | WS_VISIBLE | SBS_VERT, 700, 20, 17, 200, h, (HMENU)4, NULL, NULL); SCROLLINFO si = { .cbSize = sizeof(si), .fMask = SIF_ALL, .nMax = 99, .nPage = 10, .nPos = 95 }; SetScrollInfo(s2, SB_CTL, &si, TRUE); si.nPos = 0; GetScrollInfo(s2, SB_CTL, &si); check("thanh cuộn kẹp vị trí theo trang", si.nPos == 90 && si.nPage == 10); DestroyWindow(s2);
    HDC dc = GetDC(h); RECT all = { 100, 100, 200, 200 }, red = { 110, 110, 130, 130 }; HBRUSH b = CreateSolidBrush(RGB(200, 30, 30)); FillRect(dc, &all, (HBRUSH)GetStockObject(WHITE_BRUSH)); FillRect(dc, &red, b); ScrollWindowEx(h, 40, 30, &all, &all, NULL, NULL, 0); check("ScrollWindowEx dời điểm ảnh", GetPixel(dc, 160, 150) == RGB(200, 30, 30) && GetPixel(dc, 175, 175) == RGB(255, 255, 255)); DeleteObject(b); ReleaseDC(h, dc); InvalidateRect(h, NULL, TRUE);
    HWND tip = CreateWindowEx(WS_EX_TOPMOST, TOOLTIPS_CLASS, NULL, WS_POPUP | TTS_ALWAYSTIP, 0, 0, 0, 0, h, NULL, NULL, NULL), bt = CreateWindow(L"Button", L"Rê chuột vào đây", WS_CHILD | WS_VISIBLE, 500, 300, 140, 30, h, (HMENU)5, NULL, NULL); TOOLINFO ti = { .cbSize = sizeof(ti), .uFlags = TTF_IDISHWND | TTF_SUBCLASS, .hwnd = h, .uId = (UINT_PTR)bt, .lpszText = (wchar_t *)L"Chú giải tự hiện sau nửa giây" }; SendMessage(tip, TTM_SETDELAYTIME, TTDT_INITIAL, 60); SendMessage(tip, TTM_ADDTOOL, 0, (LPARAM)&ti);
    p = mid(bt); mouse(p.x - 5, p.y, 0); pump(20); mouse(p.x, p.y, 0); pump(120); const int tip_up = IsWindowVisible(tip); GetWindowRect(tip, &r2); mouse(5, 5, 0); pump(160); check("chú giải hiện khi rê chuột, mất khi chuột đi", tip_up && r2.right - r2.left > 100 && !IsWindowVisible(tip)); DestroyWindow(tip); DestroyWindow(bt);
    BITMAPINFO bi = { .bmiHeader = { sizeof(BITMAPINFOHEADER), 64, -64, 1, 32, 0, 0, 0, 0, 0, 0 } }; DWORD *bits; HDC md = CreateCompatibleDC(NULL); HBITMAP mb = CreateDIBSection(NULL, &bi, 0, (void **)&bits, NULL, 0); for (int i = 0; i < 64 * 64; i++) bits[i] = i % 64 < 32 ? 0 : 0x80400000; HGDIOBJ mo = SelectObject(md, mb); HWND ul = CreateWindowEx(WS_EX_LAYERED, L"Static", L"", WS_POPUP | WS_VISIBLE, 0, 0, 10, 10, NULL, NULL, NULL, NULL); POINT to = { 300, 300 }, zero = { 0, 0 }; SIZE sz = { 64, 64 }; BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA }; UpdateLayeredWindow(ul, NULL, &to, &sz, md, &zero, 0, &bf, ULW_ALPHA); pump(30); HDC sd = GetDC(NULL); const COLORREF c1 = GetPixel(sd, 310, 330), c2 = GetPixel(sd, 350, 330); ReleaseDC(NULL, sd); check("UpdateLayeredWindow trong suốt theo từng điểm", c1 == RGB(58, 90, 120) && abs(GetRValue(c2) - (64 + 29)) < 3 && abs(GetBValue(c2) - 60) < 3); DestroyWindow(ul); SelectObject(md, mo); DeleteObject(mb); DeleteDC(md);
    HWND l = CreateWindowEx(WS_EX_LAYERED, L"Static", L"", WS_POPUP | SS_WHITERECT | WS_VISIBLE, 200, 200, 80, 60, NULL, NULL, NULL, NULL); SetLayeredWindowAttributes(l, 0, 128, LWA_ALPHA); pump(40); dc = GetDC(NULL); const COLORREF px = GetPixel(dc, 240, 230); ReleaseDC(NULL, dc); check("cửa sổ lớp mờ một nửa", abs(GetRValue(px) - (255 + 58) / 2) < 4 && abs(GetBValue(px) - (255 + 120) / 2) < 4); DestroyWindow(l);
}

// ---- MessageBox, hộp chọn tệp: chạy vòng lặp riêng, nên phím được bấm từ luồng khác ----
static DWORD WINAPI presser(void *p) { const int kind = (int)(INT_PTR)p; Sleep(250); if (kind == 0) key(VK_RETURN); else if (kind == 1) { key(VK_TAB); key(VK_RETURN); } else if (kind == 2) key(VK_ESCAPE); else if (kind == 3) chord(VK_MENU, 'K'); else { type(L"thu-dialog.txt"); key(VK_RETURN); } return 0; }
static int press_during(int kind) { HANDLE t = CreateThread(NULL, 0, presser, (void *)(INT_PTR)kind, 0, NULL); int r; if (kind < 4) r = MessageBox(GetForegroundWindow(), L"Lưu ván chơi trước khi thoát?\nMọi tiến trình chưa lưu sẽ mất.", L"Thoát trò chơi", kind == 0 ? MB_OK | MB_ICONINFORMATION : MB_YESNOCANCEL | MB_ICONQUESTION | (kind == 1 ? MB_DEFBUTTON1 : 0)); else { static wchar_t f[MAX_PATH]; f[0] = 0; OPENFILENAME o = { .lStructSize = sizeof(o), .hwndOwner = GetForegroundWindow(), .lpstrFile = f, .nMaxFile = MAX_PATH, .lpstrFilter = L"Văn bản (*.txt)\0*.txt\0Mọi tệp\0*.*\0", .Flags = OFN_FILEMUSTEXIST, .nFilterIndex = 1 }; r = GetOpenFileName(&o); const size_t n = wcslen(f); r = r && n > 14 && !_wcsicmp(f + n - 14, L"thu-dialog.txt") && o.nFileOffset == n - 14 && o.nFileExtension == n - 3; } WaitForSingleObject(t, 3000); CloseHandle(t); return r; }
static void boxes(int real) {
    if (!real) { check("MessageBox tự trả lời khi không có ai bấm", MessageBox(NULL, L"Có tiếp tục không?", L"Tự trả lời", MB_YESNO) == IDYES); return; }
    check("MessageBox: Enter chọn nút mặc định", press_during(0) == IDOK); check("MessageBox: Tab tới nút Không", press_during(1) == IDNO); check("MessageBox: Esc là Hủy", press_during(2) == IDCANCEL); check("MessageBox: Alt+K là Không", press_during(3) == IDNO);
    HANDLE f = CreateFile(L"thu-dialog.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); CloseHandle(f); check("GetOpenFileName: gõ tên rồi Enter", press_during(4)); DeleteFile(L"thu-dialog.txt");
}

static void script(void) { // viết kịch bản theo chỗ thật của các điều khiển
    int f = 40; RECT r; POINT p;
#define CLICK(q) do { p = (q); printf("%d mouse %ld %ld left press\n", f += 10, p.x, p.y); } while (0)
    CLICK(mid(GetDlgItem(dlg, ID_NAME))); printf("%d text Xin chào\n", f += 10); CLICK(mid(GetDlgItem(dlg, ID_TICK))); CLICK(mid(GetDlgItem(dlg, ID_R3)));
    SendDlgItemMessage(dlg, ID_LIST, LB_GETITEMRECT, 3, (LPARAM)&r); MapWindowPoints(GetDlgItem(dlg, ID_LIST), NULL, (POINT *)&r, 2); CLICK(((POINT){ r.left + 20, (r.top + r.bottom) / 2 }));
    CLICK(mid(GetDlgItem(dlg, ID_COMBO))); printf("%d key 0x28 press\n%d key 0x28 press\n%d key 0x0d press\n", f + 10, f + 15, f + 20); f += 20;
    TabCtrl_GetItemRect(GetDlgItem(dlg, ID_TAB), 2, &r); MapWindowPoints(GetDlgItem(dlg, ID_TAB), NULL, (POINT *)&r, 2); CLICK(((POINT){ (r.left + r.right) / 2, (r.top + r.bottom) / 2 })); f += 40; CLICK(mid(GetDlgItem(dlg, IDOK)));
#undef CLICK
}
static wchar_t got[64]; static int got_tick, got_hard, got_list, got_combo, got_tab;
static INT_PTR CALLBACK hand_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_COMMAND && LOWORD(wp) == IDOK) { GetDlgItemText(h, ID_NAME, got, 64); got_tick = (int)IsDlgButtonChecked(h, ID_TICK); got_hard = (int)IsDlgButtonChecked(h, ID_R3); got_list = (int)SendDlgItemMessage(h, ID_LIST, LB_GETCURSEL, 0, 0); got_combo = (int)SendDlgItemMessage(h, ID_COMBO, CB_GETCURSEL, 0, 0); got_tab = TabCtrl_GetCurSel(GetDlgItem(h, ID_TAB)); }
    if (m == WM_INITDIALOG) SetTimer(h, 7, 20000, NULL); else if (m == WM_TIMER) EndDialog(h, -1);
    return form_proc(h, m, wp, lp);
}

static int activated,finished;
static INT_PTR CALLBACK sheet_test_proc(HWND h,UINT m,WPARAM w,LPARAM l) {
    (void)w;
    if (m==WM_NOTIFY) {
        NMHDR *n=(NMHDR *)l;
        if (n->code==PSN_SETACTIVE) {
            activated++;
            PostMessageW(GetParent(h),PSM_PRESSBUTTON,activated==1?PSBTN_NEXT:PSBTN_FINISH,0);
        }
        if (n->code==PSN_WIZFINISH) finished++;
    }
    return FALSE;
}
static void sheet_test(void) {
    DWORD tmpl[6]={WS_CHILD|DS_CONTROL,0,0,160u<<16,100,0};
    PROPSHEETPAGEW p[2]={0};
    for (int i=0;i<2;i++) {
        p[i].dwSize=sizeof p[i]; p[i].dwFlags=PSP_DLGINDIRECT|PSP_USETITLE;
        p[i].pResource=(LPCDLGTEMPLATE)tmpl; p[i].pfnDlgProc=sheet_test_proc;
        p[i].pszTitle=i?L"Two":L"One";
    }
    HPROPSHEETPAGE page=CreatePropertySheetPageW(p);
    check("page handle",page && DestroyPropertySheetPage(page));
    PROPSHEETHEADERW head={0};
    head.dwSize=sizeof head; head.dwFlags=PSH_PROPSHEETPAGE|PSH_WIZARD97;
    head.nPages=2; head.ppsp=p; head.pszCaption=L"Test";
    check("Wizard97",PropertySheetW(&head)==1 && activated==2 && finished==1);
}
int main(int argc, char **argv) {
    SetConsoleOutputCP(CP_UTF8); InitCommonControls(); make_icons();
    const char *mode = argc > 1 ? argv[1] : "";
    if (!strcmp(mode,"sheet")) { sheet_test(); return wrong!=0; }
    if (!strcmp(mode, "viet")) { form(); CreateDialogIndirectParam(NULL, (LPCDLGTEMPLATE)buf, NULL, form_proc, 0); pump(30); script(); return 0; }
    if (!strcmp(mode, "tay")) {
        form(); const INT_PTR r = DialogBoxIndirectParam(NULL, (LPCDLGTEMPLATE)buf, NULL, hand_proc, 0);
        check("kịch bản VIGIL_INPUT bấm được nút Đồng ý", r == IDOK); check("kịch bản gõ chữ", !wcscmp(got, L"Xin chào")); check("kịch bản bấm ô tích, nút tròn, danh sách, hộp sổ xuống, thẻ", got_tick && got_hard && got_list == 3 && got_combo == 2 && got_tab == 2);
        printf("%d mục, %d sai\n", items, wrong); return wrong != 0;
    }
    HWND h = main_window(); t0 = GetTickCount();
    menus(h); templates(h);
    form(); CreateDialogIndirectParam(NULL, (LPCDLGTEMPLATE)buf, h, form_proc, 0); pump(60);
    check("CreateDialogIndirectParam hiện mẫu đơn đủ 19 điều khiển", IsWindowVisible(dlg) && ({ int n = 0; for (HWND k = GetWindow(dlg, GW_CHILD); k; k = GetWindow(k, GW_HWNDNEXT)) n++; n == 19; }));
    controls(); pump(60);
    if (!strcmp(mode, "xem")) { pump(1500); track_step = 0; SetForegroundWindow(h); ShowWindow(dlg, SW_HIDE); SetTimer(h, 8, 60, shot_timer); chord(VK_MENU, 'T'); pump(1500); }
    DestroyWindow(dlg); dlg = NULL; others(h); boxes(!strcmp(mode, "hop"));
    DestroyWindow(h); ImageList_Destroy(icons);
    printf("     mất %lu ms\n%d mục, %d sai\n", (unsigned long)(GetTickCount() - t0), items, wrong);
    return wrong != 0;
}

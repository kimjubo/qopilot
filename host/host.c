/* Qopilot 장치층. Jubo에는 창, 소리, 네트워크가 없어서 여기서만 윈도우를 부른다.
   Jubo의 read_file / write_file 중 이름이 "qo:"로 시작하는 것을 링커(--wrap)로 가로챈다.
   판단은 하지 않는다. 무엇을 그리고 말할지는 전부 src/의 Jubo 코드가 정한다. */
#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <winhttp.h>
#include <mmsystem.h>
#include <wincrypt.h>
#include <sapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t *data; int64_t len, cap; } Vec;
extern void jubo_grow(Vec *v, int64_t need, int64_t size);
extern void __real_jubo_read_file(Vec *out, const uint8_t *p, int64_t n, int32_t line);
extern void __real_jubo_write_file(const uint8_t *p, int64_t n, const uint8_t *d, int64_t dn, int32_t line);

static const GUID IID_Voice = {0x6C44DF74, 0x72B9, 0x4992, {0xA1, 0xEC, 0xEF, 0x99, 0x6E, 0x04, 0x22, 0xD4}};
static const GUID CLSID_Voice = {0x96749377, 0x3391, 0x11D2, {0x9E, 0xE3, 0x00, 0xC0, 0x4F, 0x79, 0x73, 0x96}};

/* ---- 글자 변환 ---- */
static wchar_t *wide(const char *s, int64_t n) {
    int k = MultiByteToWideChar(CP_UTF8, 0, s, (int)n, 0, 0);
    wchar_t *w = calloc((size_t)k + 1, sizeof *w);
    if (k) MultiByteToWideChar(CP_UTF8, 0, s, (int)n, w, k);
    return w;
}
static char *utf8(const wchar_t *w, int *len) {
    int k = WideCharToMultiByte(CP_UTF8, 0, w, -1, 0, 0, 0, 0);
    char *s = calloc((size_t)k + 1, 1);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s, k, 0, 0);
    if (len) *len = k ? k - 1 : 0;
    return s;
}
static void give(Vec *out, const void *p, int64_t n) {
    out->data = 0; out->len = out->cap = 0;
    if (n <= 0) return;
    jubo_grow(out, n, 1);
    memcpy(out->data, p, (size_t)n);
    out->len = n;
}

/* ---- 사건 줄: 창과 일꾼들이 넣고 Jubo가 하나씩 꺼낸다 ---- */
typedef struct Ev { struct Ev *next; int kind; size_t n; char b[]; } Ev;
static CRITICAL_SECTION mu;
static HANDLE wake;
static Ev *head, *tail;
static void emit2(int kind, const char *h, const void *p, size_t n) {
    size_t k = strlen(h);
    Ev *e = malloc(sizeof *e + k + n + 1);
    if (!e) return;
    e->next = 0; e->kind = kind; e->n = k + n;
    memcpy(e->b, h, k);
    if (n) memcpy(e->b + k, p, n);
    EnterCriticalSection(&mu);
    /* 연달아 온 마우스 이동은 마지막 것만 남긴다. */
    if (kind == 1 && tail && tail->kind == 1 && tail->n >= e->n) { memcpy(tail->b, e->b, e->n); tail->n = e->n; free(e); }
    else { if (tail) tail->next = e; else head = e; tail = e; }
    LeaveCriticalSection(&mu);
    SetEvent(wake);
}
static void emit(const char *h) { emit2(0, h, 0, 0); }

/* ---- 창 ---- */
#define WM_TRAY (WM_APP + 1)
#define WM_ASK (WM_APP + 2)
#define WM_ASKOFF (WM_APP + 3)
#define WM_MENU (WM_APP + 4)
#define WM_VOICETYPE (WM_APP + 5)
#define WM_TIP (WM_APP + 6)
#define WM_HELLO (WM_APP + 7)
#define WM_HOTKEYS (WM_APP + 8)
static HWND win[2], ask, edit;
static HANDLE ready;
static HINSTANCE inst;
static HICON icon;
static HFONT ask_font;
static UINT taskbar_made;
static int ask_dpi = 96;
static struct { HDC dc; HBITMAP bmp; void *bits; int w, h; } surf[2];
static CRITICAL_SECTION surf_mu;

static int which(HWND h) { return h == win[1]; }
static void mouse(HWND h, const char *name, int kind, int btn) {
    POINT p; char b[96];
    DWORD m = GetMessagePos();
    p.x = GET_X_LPARAM(m); p.y = GET_Y_LPARAM(m);
    snprintf(b, sizeof b, "%s %d %ld %ld %d\n", name, which(h), p.x, p.y, btn);
    emit2(kind, b, 0, 0);
}
static void tray(DWORD op, const wchar_t *tip) {
    NOTIFYICONDATAW d = {.cbSize = sizeof d, .hWnd = win[0], .uID = 1, .uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP, .uCallbackMessage = WM_TRAY, .hIcon = icon};
    lstrcpynW(d.szTip, tip ? tip : L"Qopilot", 128);
    Shell_NotifyIconW(op, &d);
}
static void show_menu(char *text) {
    HMENU stack[8]; int top = 0;
    stack[0] = CreatePopupMenu();
    for (char *l = text; l && *l;) {
        char *end = strchr(l, '\n');
        if (end) *end = 0;
        char *f = strchr(l, '|'), *t = f ? strchr(f + 1, '|') : 0;
        if (t) {
            wchar_t *w = wide(t + 1, (int64_t)strlen(t + 1));
            if (f[1] == '-') AppendMenuW(stack[top], MF_SEPARATOR, 0, 0);
            else if (f[1] == '>') { if (top < 7) { HMENU s = CreatePopupMenu(); AppendMenuW(stack[top], MF_POPUP, (UINT_PTR)s, w); stack[++top] = s; } }
            else if (f[1] == '<') { if (top) top--; }
            else AppendMenuW(stack[top], MF_STRING | (f[1] == 'c' ? MF_CHECKED : 0) | (f[1] == 'x' ? MF_GRAYED : 0), (UINT_PTR)atoi(l), w);
            free(w);
        }
        l = end ? end + 1 : 0;
    }
    POINT p; GetCursorPos(&p);
    SetForegroundWindow(win[0]);
    int id = TrackPopupMenu(stack[0], TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, win[0], 0);
    PostMessageW(win[0], WM_NULL, 0, 0);
    DestroyMenu(stack[0]);
    char b[32]; snprintf(b, sizeof b, "menu %d\n", id);
    emit(b);
}
static LRESULT CALLBACK pet_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == taskbar_made && taskbar_made && h == win[0]) { tray(NIM_ADD, 0); return 0; }
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_LBUTTONDOWN: SetCapture(h); mouse(h, "down", 0, 0); return 0;
    case WM_LBUTTONDBLCLK: mouse(h, "double", 0, 0); return 0;
    case WM_LBUTTONUP: if (GetCapture() == h) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: mouse(h, "up", 0, 0); return 0;
    case WM_MOUSEMOVE: if (GetCapture() == h) mouse(h, "move", 1, 0); return 0;
    case WM_RBUTTONUP: mouse(h, "right", 0, 1); return 0;
    case WM_MOUSEWHEEL: mouse(h, "wheel", 0, GET_WHEEL_DELTA_WPARAM(w)); return 0;
    case WM_SETCURSOR: SetCursor(LoadCursorW(0, IDC_HAND)); return TRUE;
    case WM_HOTKEY: emit("hot\n"); return 0;
    case WM_HELLO: emit("hello\n"); return 0;
    case WM_TRAY:
        if (l == WM_LBUTTONUP) emit("hello\n");
        if (l == WM_RBUTTONUP) emit("right 0 0 0 1\n");
        return 0;
    case WM_MENU: show_menu((char *)l); free((void *)l); return 0;
    case WM_TIP: tray(NIM_MODIFY, (wchar_t *)l); free((void *)l); return 0;
    /* 단축키는 창을 만든 스레드에서만 걸고 풀 수 있다. */
    case WM_HOTKEYS: if (w) RegisterHotKey(h, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'Q'); else UnregisterHotKey(h, 1); return 0;
    case WM_CLOSE: emit("close\n"); return 0;
    case WM_ENDSESSION: if (w) emit("close\n"); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static int dp(int x) { return MulDiv(x, ask_dpi, 96); }
static void ask_send(void) {
    wchar_t *w = calloc(8001, sizeof *w);
    GetWindowTextW(edit, w, 8000);
    int n; char *s = utf8(w, &n);
    SetWindowTextW(edit, L"");
    emit2(0, "ask\n", s, (size_t)n);
    SecureZeroMemory(w, 8001 * sizeof *w); SecureZeroMemory(s, (size_t)n);
    free(w); free(s);
}
static LRESULT CALLBACK edit_proc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref) {
    (void)id; (void)ref;
    if (m == WM_KEYDOWN && w == VK_RETURN) { ask_send(); return 0; }
    if (m == WM_KEYDOWN && w == VK_ESCAPE) { emit("askoff\n"); return 0; }
    if (m == WM_CHAR && (w == '\r' || w == 27)) return 0;
    return DefSubclassProc(h, m, w, l);
}
static void ask_paint(HDC dc, RECT r) {
    int secret = SendMessageW(edit, EM_GETPASSWORDCHAR, 0, 0) != 0;
    HBRUSH bg = CreateSolidBrush(RGB(255, 255, 255)), pink = CreateSolidBrush(RGB(242, 122, 94)), blue = CreateSolidBrush(RGB(75, 87, 168));
    FillRect(dc, &r, bg);
    HPEN pen = CreatePen(PS_SOLID, dp(2), RGB(74, 58, 92));
    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, 1, 1, r.right - 1, r.bottom - 1, r.bottom, r.bottom);
    int R = dp(15), cy = r.bottom / 2, a = r.right - dp(60), b = r.right - dp(24);
    SelectObject(dc, GetStockObject(NULL_PEN));
    if (!secret) {
        SelectObject(dc, pink); Ellipse(dc, a - R, cy - R, a + R, cy + R);
        SelectObject(dc, GetStockObject(WHITE_BRUSH));
        RoundRect(dc, a - dp(3), cy - dp(9), a + dp(4), cy + dp(3), dp(7), dp(7));
        HPEN wp = CreatePen(PS_SOLID, dp(2), RGB(255, 255, 255));
        SelectObject(dc, wp);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        Arc(dc, a - dp(6), cy - dp(7), a + dp(6), cy + dp(6), a - dp(8), cy, a + dp(8), cy);
        MoveToEx(dc, a, cy + dp(6), 0); LineTo(dc, a, cy + dp(10));
        SelectObject(dc, GetStockObject(NULL_PEN));
        DeleteObject(wp);
    }
    SelectObject(dc, blue); Ellipse(dc, b - R, cy - R, b + R, cy + R);
    SelectObject(dc, GetStockObject(WHITE_BRUSH));
    POINT t[3] = {{b - dp(5), cy - dp(7)}, {b + dp(8), cy}, {b - dp(5), cy + dp(7)}};
    Polygon(dc, t, 3);
    SelectObject(dc, op); SelectObject(dc, ob);
    DeleteObject(bg); DeleteObject(pink); DeleteObject(blue); DeleteObject(pen);
}
typedef struct { int x, y, secret; wchar_t *hint; } Ask;
static LRESULT CALLBACK ask_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ASK: {
        Ask *a = (Ask *)l;
        MONITORINFO mi = {.cbSize = sizeof mi};
        POINT p = {a->x, a->y};
        HMONITOR mon = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
        GetMonitorInfoW(mon, &mi);
        SetWindowPos(h, 0, a->x, a->y, 10, 10, SWP_NOACTIVATE | SWP_NOZORDER);
        ask_dpi = (int)GetDpiForWindow(h);
        if (!ask_dpi) ask_dpi = 96;
        int W = dp(360), H = dp(46);
        int x = max(mi.rcWork.left + 8, min(a->x - W / 2, mi.rcWork.right - W - 8));
        int y = max(mi.rcWork.top + 8, min(a->y, mi.rcWork.bottom - H - 8));
        if (ask_font) DeleteObject(ask_font);
        ask_font = CreateFontW(-dp(15), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Malgun Gothic");
        SendMessageW(edit, WM_SETFONT, (WPARAM)ask_font, TRUE);
        SendMessageW(edit, EM_SETPASSWORDCHAR, a->secret ? 0x25CF : 0, 0);
        SendMessageW(edit, EM_SETCUEBANNER, TRUE, (LPARAM)a->hint);
        SetWindowTextW(edit, L"");
        SetWindowRgn(h, CreateRoundRectRgn(0, 0, W + 1, H + 1, H, H), TRUE);
        SetWindowPos(edit, 0, dp(20), (H - dp(22)) / 2, W - dp(a->secret ? 66 : 104), dp(22), SWP_NOZORDER);
        SetWindowPos(h, HWND_TOPMOST, x, y, W, H, SWP_SHOWWINDOW);
        SetForegroundWindow(h);
        SetFocus(edit);
        InvalidateRect(h, 0, TRUE);
        free(a->hint); free(a);
        return 0;
    }
    case WM_ASKOFF: SetWindowTextW(edit, L""); ShowWindow(h, SW_HIDE); return 0;
    case WM_VOICETYPE: {
        /* 윈도우 음성 입력(Win+H). 키 없이도 한국어를 받아쓴다. */
        SetForegroundWindow(h); SetFocus(edit);
        INPUT i[4] = {{.type = INPUT_KEYBOARD, .ki.wVk = VK_LWIN}, {.type = INPUT_KEYBOARD, .ki.wVk = 'H'}, {.type = INPUT_KEYBOARD, .ki = {'H', 0, KEYEVENTF_KEYUP}}, {.type = INPUT_KEYBOARD, .ki = {VK_LWIN, 0, KEYEVENTF_KEYUP}}};
        SendInput(4, i, sizeof *i);
        return 0;
    }
    case WM_ACTIVATE: if (LOWORD(w) != WA_INACTIVE) SetFocus(edit); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r);
        ask_paint(dc, r); EndPaint(h, &ps); return 0;
    }
    case WM_LBUTTONDOWN: {
        RECT r; GetClientRect(h, &r);
        int x = GET_X_LPARAM(l);
        if (x > r.right - dp(42)) ask_send();
        else if (x > r.right - dp(78) && !SendMessageW(edit, EM_GETPASSWORDCHAR, 0, 0)) emit("askmic\n");
        else { ReleaseCapture(); SendMessageW(h, WM_NCLBUTTONDOWN, HTCAPTION, 0); }
        return 0;
    }
    case WM_CLOSE: emit("askoff\n"); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static DWORD WINAPI gui(void *p) {
    (void)p;
    CoInitializeEx(0, COINIT_APARTMENTTHREADED);
    icon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    WNDCLASSW c = {.style = CS_DBLCLKS, .lpfnWndProc = pet_proc, .hInstance = inst, .lpszClassName = L"QopilotPet", .hIcon = icon};
    RegisterClassW(&c);
    WNDCLASSW d = {.style = CS_DROPSHADOW, .lpfnWndProc = ask_proc, .hInstance = inst, .lpszClassName = L"QopilotAsk", .hIcon = icon, .hCursor = LoadCursorW(0, IDC_ARROW)};
    RegisterClassW(&d);
    taskbar_made = RegisterWindowMessageW(L"TaskbarCreated");
    for (int i = 0; i < 2; i++)
        win[i] = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"QopilotPet", i ? L"Qopilot 말풍선" : L"Qopilot", WS_POPUP, 0, 0, 1, 1, 0, 0, inst, 0);
    ask = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"QopilotAsk", L"Qopilot 대화", WS_POPUP | WS_CLIPCHILDREN, 0, 0, 10, 10, 0, 0, inst, 0);
    edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, ask, 0, inst, 0);
    SendMessageW(edit, EM_SETLIMITTEXT, 7900, 0);
    SetWindowSubclass(edit, edit_proc, 1, 0);
    RegisterHotKey(win[0], 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'Q');
    tray(NIM_ADD, 0);
    SetEvent(ready);
    MSG m;
    while (GetMessageW(&m, 0, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}

/* ---- 그림 올리기 ---- */
static void frame(int i, int x, int y, int w, int h, const uint8_t *px, int64_t n) {
    if (i < 0 || i > 1 || w < 1 || h < 1 || w > 4000 || h > 4000 || n != (int64_t)w * h * 4) return;
    EnterCriticalSection(&surf_mu);
    if (surf[i].w != w || surf[i].h != h) {
        if (surf[i].dc) { DeleteDC(surf[i].dc); DeleteObject(surf[i].bmp); }
        BITMAPINFO b = {.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB}};
        surf[i].dc = CreateCompatibleDC(0);
        surf[i].bmp = CreateDIBSection(surf[i].dc, &b, DIB_RGB_COLORS, &surf[i].bits, 0, 0);
        SelectObject(surf[i].dc, surf[i].bmp);
        surf[i].w = w; surf[i].h = h;
    }
    if (surf[i].bits) {
        memcpy(surf[i].bits, px, (size_t)n);
        POINT at = {x, y}, zero = {0, 0}; SIZE sz = {w, h};
        BLENDFUNCTION f = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(win[i], 0, &at, &sz, surf[i].dc, &zero, 0, &f, ULW_ALPHA);
        if (!IsWindowVisible(win[i])) ShowWindowAsync(win[i], SW_SHOWNOACTIVATE);
    }
    LeaveCriticalSection(&surf_mu);
}
/* 글자를 그려 진하기(0~255)만 돌려준다. 색과 모양은 Jubo가 입힌다. */
static void text_mask(Vec *out, int size, int width, int bold, const char *s, int64_t n) {
    wchar_t *w = wide(s, n);
    HDC dc = CreateCompatibleDC(0);
    HFONT f = CreateFontW(-size, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Malgun Gothic");
    HGDIOBJ of = SelectObject(dc, f);
    RECT r = {0, 0, width, 0};
    UINT fl = DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL | DT_EXPANDTABS;
    DrawTextW(dc, w, -1, &r, fl | DT_CALCRECT);
    int W = min(max((int)r.right, 1), width), H = min(max((int)r.bottom, 1), 12000);
    BITMAPINFO b = {.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB}};
    uint8_t *bits = 0;
    HBITMAP bm = CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void **)&bits, 0, 0);
    char h[64]; int k = snprintf(h, sizeof h, "%d %d\n", W, H);
    out->data = 0; out->len = out->cap = 0;
    jubo_grow(out, k + (int64_t)W * H, 1);
    memcpy(out->data, h, (size_t)k);
    memset(out->data + k, 0, (size_t)W * (size_t)H);
    out->len = k + (int64_t)W * H;
    if (bm) {
        HGDIOBJ ob = SelectObject(dc, bm);
        SetTextColor(dc, RGB(255, 255, 255)); SetBkMode(dc, TRANSPARENT);
        RECT q = {0, 0, W, H};
        DrawTextW(dc, w, -1, &q, fl);
        GdiFlush();
        for (int64_t i = 0; i < (int64_t)W * H; i++) out->data[k + i] = bits[i * 4 + 1];
        SelectObject(dc, ob); DeleteObject(bm);
    }
    SelectObject(dc, of); DeleteObject(f); DeleteDC(dc); free(w);
}

/* ---- 파일과 비밀 ---- */
static wchar_t *place(const char *name, int64_t n) {
    static wchar_t dir[MAX_PATH];
    if (!dir[0]) {
        wchar_t *base = 0;
        SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, 0, &base);
        _snwprintf(dir, MAX_PATH - 1, L"%ls\\Qopilot", base ? base : L".");
        CoTaskMemFree(base);
        CreateDirectoryW(dir, 0);
    }
    /* 저장해 둔 목소리만 voice 폴더에 따로 둔다. */
    const wchar_t *sub = L"";
    if (n > 6 && !memcmp(name, "voice/", 6)) { sub = L"voice\\"; name += 6; n -= 6; }
    wchar_t *w = wide(name, n), *p = calloc(MAX_PATH * 2, sizeof *p);
    for (wchar_t *c = w; *c; c++) if (*c == '\\' || *c == '/' || *c == ':') *c = '_';
    if (*sub) { _snwprintf(p, MAX_PATH * 2 - 1, L"%ls\\voice", dir); CreateDirectoryW(p, 0); }
    _snwprintf(p, MAX_PATH * 2 - 1, L"%ls\\%ls%ls", dir, sub, w);
    free(w);
    return p;
}
static void *load(const char *name, int64_t n, DWORD *size) {
    wchar_t *p = place(name, n);
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    free(p);
    *size = 0;
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD k = GetFileSize(f, 0);
    if (k > (1u << 24)) k = 0;
    void *b = malloc(k + 1);
    ReadFile(f, b, k, size, 0);
    CloseHandle(f);
    return b;
}
static void store(const char *name, int64_t n, const void *d, DWORD dn) {
    wchar_t *p = place(name, n);
    wchar_t tmp[MAX_PATH * 2 + 8];
    _snwprintf(tmp, MAX_PATH * 2 + 7, L"%ls.new", p);
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD k = 0; BOOL ok = WriteFile(f, d, dn, &k, 0) && k == dn;
        CloseHandle(f);
        if (ok) MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING);
    }
    free(p);
}
static void drop(const char *name, int64_t n) { wchar_t *p = place(name, n); DeleteFileW(p); free(p); }

/* ---- HTTPS ---- */
typedef struct { int id, flow; char *text; size_t n; } Job;
/* 접속은 앱이 켜져 있는 동안 하나를 돌려쓴다. 프록시 찾기와 암호 악수를 매번 하지 않기 위해서다. */
static HINTERNET net(void) {
    static HINTERNET s; static LONG lock;
    while (InterlockedCompareExchange(&lock, 1, 0)) Sleep(1);
    if (!s) {
        s = WinHttpOpen(L"Qopilot", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, 0, 0, 0);
        if (!s) s = WinHttpOpen(L"Qopilot", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, 0, 0, 0);
        if (s) WinHttpSetTimeouts(s, 10000, 10000, 30000, 60000);
    }
    InterlockedExchange(&lock, 0);
    return s;
}
/* text를 보내고, 온 만큼 바로 sink에 넘긴다. sink가 0을 주면 그만 받는다. wait는 답을 기다리는 한도(ms, 0이면 보통). */
typedef int (*Sink)(void *to, const char *p, size_t n, DWORD status);
static DWORD http_go(char *text, size_t n, int wait, Sink sink, void *to) {
    char *body = strstr(text, "\n\n"), *line = strchr(text, '\n');
    DWORD status = 0;
    HINTERNET s = 0, c = 0, r = 0;
    if (!body || !line) goto done;
    size_t bn = n - (size_t)(body + 2 - text);
    *body = 0; *line = 0;
    char *url = strchr(text, ' ');
    if (!url) goto done;
    *url++ = 0;
    wchar_t *wu = wide(url, (int64_t)strlen(url)), *wm = wide(text, (int64_t)strlen(text));
    wchar_t host[256] = {0};
    URL_COMPONENTS u = {.dwStructSize = sizeof u, .lpszHostName = host, .dwHostNameLength = 255, .dwUrlPathLength = 1, .dwExtraInfoLength = 1};
    if (!WinHttpCrackUrl(wu, 0, 0, &u)) goto done;
    BOOL tls = u.nScheme == INTERNET_SCHEME_HTTPS;
#ifndef QOPILOT_DEV
    if (!tls) goto done;
#endif
    s = net();
    if (!s) goto done;
    c = WinHttpConnect(s, host, u.nPort, 0);
    if (c) r = WinHttpOpenRequest(c, wm, u.lpszUrlPath, 0, 0, 0, tls ? WINHTTP_FLAG_SECURE : 0);
    if (!r) goto done;
    if (wait) WinHttpSetTimeouts(r, 5000, 5000, 10000, wait);
    if (line + 1 < body) {
        for (char *h = line + 1; h && *h;) {
            char *e = strchr(h, '\n');
            if (e) *e = 0;
            wchar_t *w = wide(h, (int64_t)strlen(h));
            WinHttpAddRequestHeaders(r, w, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
            free(w);
            h = e ? e + 1 : 0;
        }
    }
    if (WinHttpSendRequest(r, 0, 0, bn ? body + 2 : 0, (DWORD)bn, (DWORD)bn, 0) && WinHttpReceiveResponse(r, 0)) {
        DWORD k = sizeof status;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, 0, &status, &k, 0);
        size_t all = 0; char *buf = malloc(65536);
        while (buf) {
            /* 온 만큼만 바로 읽는다. */
            DWORD got = 0, have = 0;
            if (!WinHttpQueryDataAvailable(r, &have)) { status = 0; break; }
            if (!have) break;
            if (have > 65536) have = 65536;
            if (!WinHttpReadData(r, buf, have, &got)) { status = 0; break; }
            if (!got) break;
            all += got;
            if (!sink(to, buf, got, status) || all > (16u << 20)) break;
        }
        free(buf);
    }
done:
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    return status;
}
typedef struct { Job *j; char *out; size_t on; } Got;
static int http_sink(void *to, const char *p, size_t n, DWORD status) {
    Got *g = to;
    if (g->j->flow && status == 200) { char h[32]; snprintf(h, sizeof h, "part %d\n", g->j->id); emit2(0, h, p, n); return 1; }
    char *q = realloc(g->out, g->on + n);
    if (!q) return 0;
    g->out = q; memcpy(q + g->on, p, n); g->on += n;
    return 1;
}
static DWORD WINAPI http_run(void *p) {
    Job *j = p; Got g = {j, 0, 0};
    DWORD status = http_go(j->text, j->n, 0, http_sink, &g);
    if (j->id) {   /* 0은 미리 연결하기 */
        char h[64]; snprintf(h, sizeof h, "http %d %lu\n", j->id, status);
        emit2(0, h, g.out, g.on);
    }
    SecureZeroMemory(j->text, j->n);
    free(g.out); free(j->text); free(j);
    return 0;
}

/* ---- 깃허브 코파일럿 CLI ---- */
/* 앱을 켠 뒤에 설치한 것도 찾도록 PATH를 레지스트리에서 새로 읽어 우리 것에 보탠다. */
static void fresh_path(void) {
    enum { N = 32767 };
    wchar_t *all = calloc(N + 1, sizeof *all), *one = calloc(N + 1, sizeof *one);
    const struct { HKEY k; const wchar_t *sub; } from[] = {{HKEY_CURRENT_USER, L"Environment"}, {HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"}};
    static wchar_t *first;
    if (!first) { first = calloc(N + 1, sizeof *first); GetEnvironmentVariableW(L"PATH", first, N); }
    lstrcpynW(all, first, N);
    for (int i = 0; i < 2; i++) {
        DWORD z = N * sizeof *one;
        /* RegGetValue가 %이름%도 풀어 준다. */
        if (!RegGetValueW(from[i].k, from[i].sub, L"Path", RRF_RT_REG_SZ, 0, one, &z) && wcslen(all) + wcslen(one) + 2 < N) { wcscat(all, L";"); wcscat(all, one); }
    }
    SetEnvironmentVariableW(L"PATH", all);
    free(all); free(one);
}
/* 이름만 같은 창 프로그램(데스크톱 앱)을 고르면 답 없이 매달린다. 콘솔 프로그램인지 파일 머리를 본다. */
static int is_cli(const wchar_t *p) {
    size_t k = wcslen(p);
    if (k > 4 && !_wcsicmp(p + k - 4, L".cmd")) return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0, OPEN_EXISTING, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return 0;
    BYTE b[4096] = {0}; DWORD got = 0;
    int ok = ReadFile(f, b, sizeof b, &got, 0) && got > 64 && b[0] == 'M' && b[1] == 'Z';
    CloseHandle(f);
    DWORD at = 0; if (ok) memcpy(&at, b + 60, 4);
    return ok && at + 0x5E <= got && b[at] == 'P' && b[at + 1] == 'E' && b[at + 0x5C] == 3;
}
static int find_copilot(wchar_t *out) {
    fresh_path();
    SetEnvironmentVariableW(L"COPILOT_AUTO_UPDATE", L"false");   /* 물을 때마다 새 판을 받느라 늦지 않게 */
    static const wchar_t *spots[] = {L"%LOCALAPPDATA%\\GitHubCopilotCLI\\copilot.exe", L"%ProgramFiles%\\GitHubCopilotCLI\\copilot.exe", L"%LOCALAPPDATA%\\Microsoft\\WinGet\\Links\\copilot.exe", L"%ProgramFiles%\\WinGet\\Links\\copilot.exe", L"%APPDATA%\\npm\\copilot.cmd", L"%ProgramFiles%\\nodejs\\copilot.cmd"};
    wchar_t *f;
    /* 현재 폴더는 찾지 않는다. 남이 둔 copilot.exe를 실행하지 않기 위해서다. */
    wchar_t *path = calloc(32768, sizeof *path);
    GetEnvironmentVariableW(L"PATH", path, 32767);
    int ok = 0;
    /* 이름이 같은 다른 코파일럿 앱을 피하려고 CLI가 깔리는 자리를 먼저 본다. */
    for (int i = 0; !ok && i < 6; i++) { ExpandEnvironmentStringsW(spots[i], out, MAX_PATH); ok = is_cli(out); }
    if (!ok) {
        wchar_t pat[MAX_PATH]; WIN32_FIND_DATAW fd;
        ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Microsoft\\WinGet\\Packages\\GitHub.Copilot_*", pat, MAX_PATH);
        HANDLE h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            pat[wcslen(pat) - wcslen(L"GitHub.Copilot_*")] = 0;
            _snwprintf(out, MAX_PATH - 1, L"%ls%ls\\copilot.exe", pat, fd.cFileName); out[MAX_PATH - 1] = 0;
            ok = is_cli(out);
            FindClose(h);
        }
    }
    /* PATH의 폴더를 하나씩 본다. 앞에 다른 코파일럿이 있어도 뒤의 CLI를 찾는다. */
    wchar_t *next = path;
    while (!ok && next) {
        wchar_t *one = next, *semi = wcschr(next, L';');
        if (semi) { *semi = 0; next = semi + 1; } else next = 0;
        if (!*one) continue;
        ok = (SearchPathW(one, L"copilot.exe", 0, MAX_PATH, out, &f) && is_cli(out)) || (SearchPathW(one, L"copilot.cmd", 0, MAX_PATH, out, &f) && is_cli(out));
    }
    free(path);
    return ok;
}
static void command(wchar_t *cmd, size_t n, const wchar_t *exe, const wchar_t *args) {
    size_t k = wcslen(exe);
    if (k > 4 && !_wcsicmp(exe + k - 4, L".cmd")) _snwprintf(cmd, n, L"cmd.exe /d /s /c \"\"%ls\" %ls\"", exe, args);
    else _snwprintf(cmd, n, L"\"%ls\" %ls", exe, args);
    cmd[n - 1] = 0;
}
/* 오류 글은 따로 모은다. 답에 경고가 섞이면 그대로 읽어 버리기 때문이다. */
typedef struct { HANDLE h; char b[8192]; DWORD n; } Errs;
static DWORD WINAPI errs(void *p) {
    Errs *e = p; char t[1024]; DWORD got;
    while (ReadFile(e->h, t, sizeof t, &got, 0) && got) { DWORD k = min(got, (DWORD)sizeof e->b - e->n); memcpy(e->b + e->n, t, k); e->n += k; }
    return 0;
}
typedef struct { HANDLE h; char *b; DWORD n; } Feed;
static DWORD WINAPI feed(void *p) { Feed *f = p; DWORD k; WriteFile(f->h, f->b, f->n, &k, 0); CloseHandle(f->h); return 0; }
static volatile LONG cop_id;   /* 지금 기다리는 질문. 바뀌면 옛 것은 끈다. */
typedef struct { HANDLE p, job; int id; } Watch;
static DWORD WINAPI killer(void *p) {
    Watch *w = p;
    for (int i = 0; i < 600; i++) {
        if (WaitForSingleObject(w->p, 200) != WAIT_TIMEOUT) return 0;
        if (cop_id != w->id) break;
    }
    TerminateJobObject(w->job, 124);
    return 0;
}
static DWORD WINAPI copilot_run(void *p) {
    Job *j = p;
    wchar_t exe[MAX_PATH], cmd[2048];
    char *out = 0; size_t on = 0; DWORD rc = (DWORD)-1;
    if (find_copilot(exe)) {
        /* 묻고 답하기만 시킨다. 파일, 명령, 인터넷 도구는 전부 막는다. 질문은 명령줄이 아니라 표준 입력으로 준다. */
        command(cmd, 2048, exe, L"-s --stream on --reasoning-effort low --no-ask-user --no-color --no-custom-instructions --disable-builtin-mcps --available-tools= --deny-tool=shell --deny-tool=write --deny-tool=read --deny-tool=url --deny-tool=memory");
        SECURITY_ATTRIBUTES sa = {sizeof sa, 0, TRUE};
        HANDLE ir, iw, or_, ow, er, ew;
        CreatePipe(&ir, &iw, &sa, 0); CreatePipe(&or_, &ow, &sa, 0); CreatePipe(&er, &ew, &sa, 0);
        SetHandleInformation(iw, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(or_, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(er, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW si = {.cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = ir, .hStdOutput = ow, .hStdError = ew};
        PROCESS_INFORMATION pi = {0};
        wchar_t *dir = place("empty", 5);
        CreateDirectoryW(dir, 0);
        HANDLE job = CreateJobObjectW(0, 0);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE};
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
        BOOL ok = CreateProcessW(0, cmd, 0, 0, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, 0, dir, &si, &pi);
        free(dir);
        CloseHandle(ir); CloseHandle(ow); CloseHandle(ew);
        if (ok) {
            AssignProcessToJobObject(job, pi.hProcess);
            ResumeThread(pi.hThread);
            Feed f = {iw, j->text, (DWORD)j->n};
            Errs *e = calloc(1, sizeof *e); e->h = er;
            HANDLE t3 = CreateThread(0, 0, errs, e, 0, 0);
            Watch hs = {pi.hProcess, job, j->id};
            HANDLE t1 = CreateThread(0, 0, feed, &f, 0, 0), t2 = CreateThread(0, 0, killer, &hs, 0, 0);
            for (;;) {
                char *q = realloc(out, on + 65536); DWORD got = 0;
                if (!q) break;
                out = q;
                if (!ReadFile(or_, out + on, 65536, &got, 0) || !got) break;
                char ph[32]; snprintf(ph, sizeof ph, "part %d\n", j->id);
                emit2(0, ph, out + on, got);
                on += got;
                if (on > (4u << 20)) { TerminateJobObject(job, 125); break; }
            }
            WaitForSingleObject(t2, INFINITE); WaitForSingleObject(t1, 2000);
            GetExitCodeProcess(pi.hProcess, &rc);
            /* 자식의 자식이 관을 쥐고 있으면 조금만 기다리고 끊는다. */
            if (WaitForSingleObject(t3, 2000) == WAIT_TIMEOUT) { TerminateJobObject(job, 0); WaitForSingleObject(t3, INFINITE); }
            if ((rc || !on) && e->n) { char *q = realloc(out, on + e->n); if (q) { out = q; memcpy(out + on, e->b, e->n); on += e->n; } }
            free(e); CloseHandle(t3);
            CloseHandle(t1); CloseHandle(t2); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
        } else CloseHandle(iw);
        CloseHandle(or_); CloseHandle(er); CloseHandle(job);
    }
    char h[64]; snprintf(h, sizeof h, "copilot %d %d\n", j->id, (int)rc);
    emit2(0, h, out, on);
    free(out); free(j->text); free(j);
    return 0;
}
/* 사용자가 말풍선이나 메뉴에서 설치를 고르면, 보이는 창에서 마이크로소프트 winget으로 깐다. */
static void copilot_install(void) {
    wchar_t cmd[] = L"cmd.exe /d /k where /q winget || start https://github.com/github/copilot-cli/releases/latest & where /q winget && winget install --id GitHub.Copilot -e --source winget && echo. && echo Done. Close this window and click Qopilot to sign in.";
    STARTUPINFOW si = {.cb = sizeof si}; PROCESS_INFORMATION pi;
    if (CreateProcessW(0, cmd, 0, 0, FALSE, CREATE_NEW_CONSOLE, 0, 0, &si, &pi)) { CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
}
static void copilot_login(void) {
    wchar_t exe[MAX_PATH], cmd[2048];
    if (!find_copilot(exe)) { emit("copilot 0 -1\n"); return; }
    STARTUPINFOW si = {.cb = sizeof si}; PROCESS_INFORMATION pi;
    /* 실패하면 까닭을 읽을 수 있게 창을 남긴다. */
    _snwprintf(cmd, 2047, L"cmd.exe /d /s /k \"\"%ls\" login\"", exe); cmd[2047] = 0;
    if (CreateProcessW(0, cmd, 0, 0, FALSE, CREATE_NEW_CONSOLE, 0, 0, &si, &pi)) { CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
}

/* ---- 마이크: 16kHz 한 채널, 0.1초씩 ---- */
static volatile LONG mic_on, mic_gen;
static DWORD WINAPI mic_run(void *p) {
    LONG gen = (LONG)(intptr_t)p;
    enum { N = 6, B = 3200 };
    static char tag[] = "pcm\n";
    HANDLE ev = CreateEventW(0, 0, 0, 0);
    WAVEFORMATEX f = {WAVE_FORMAT_PCM, 1, 16000, 32000, 2, 16, 0};
    HWAVEIN w = 0; WAVEHDR h[N] = {0}; char *mem = malloc(N * B);
    if (waveInOpen(&w, WAVE_MAPPER, &f, (DWORD_PTR)ev, 0, CALLBACK_EVENT)) { emit("nomic\n"); goto out; }
    for (int i = 0; i < N; i++) { h[i].lpData = mem + i * B; h[i].dwBufferLength = B; waveInPrepareHeader(w, &h[i], sizeof h[i]); waveInAddBuffer(w, &h[i], sizeof h[i]); }
    waveInStart(w);
    int i = 0, quiet = 0;
    while (mic_on && mic_gen == gen) {
        if (WaitForSingleObject(ev, 500) == WAIT_TIMEOUT && ++quiet > 8) { emit("nomic\n"); break; }
        while (mic_gen == gen && (h[i].dwFlags & WHDR_DONE)) {
            quiet = 0;
            emit2(0, tag, h[i].lpData, h[i].dwBytesRecorded);
            h[i].dwFlags &= ~(DWORD)WHDR_DONE;
            waveInAddBuffer(w, &h[i], sizeof h[i]);
            i = (i + 1) % N;
        }
    }
    waveInReset(w);
    for (i = 0; i < N; i++) waveInUnprepareHeader(w, &h[i], sizeof h[i]);
    waveInClose(w);
out:
    free(mem); CloseHandle(ev);
    return 0;
}

/* ---- 목소리 ----
   한 줄(Line)은 읽을 글 하나다. 제미나이가 만든 소리(24kHz 16비트 모노)를 받는 대로 틀고, 못 받으면 윈도우 목소리로 읽는다. */
enum { TRIES = 4 };
typedef struct Line {
    struct Line *next; int gen, silent, full, tries; volatile LONG refs, dead;
    wchar_t *xml; char *keep, *req[TRIES]; size_t rn[TRIES];
    CRITICAL_SECTION mu; uint8_t *pcm; size_t n, cap; int rate; volatile int state;   /* 0 받는 중, 1 다 받음, 2 못 받음 */
    char *row; size_t on; ULONGLONG t0, first;
} Line;
static HANDLE say_ev;
static CRITICAL_SECTION say_mu;
static Line *say_line;             /* 읽을 줄 */
static volatile int say_cut;       /* 늘어나면 지금 읽던 것도 멈춘다 */
static void line_free(Line *l) {
    if (InterlockedDecrement(&l->refs)) return;
    for (int i = 0; i < l->tries; i++) { SecureZeroMemory(l->req[i], l->rn[i]); free(l->req[i]); }
    DeleteCriticalSection(&l->mu);
    free(l->xml); free(l->keep); free(l->pcm); free(l->row); free(l);
}
static const char *find(const char *p, size_t n, const char *w) {
    size_t k = strlen(w);
    for (size_t i = 0; i + k <= n; i++) if (p[i] == *w && !memcmp(p + i, w, k)) return p + i;
    return 0;
}
static void line_pcm(Line *l, const uint8_t *p, size_t n) {
    /* WAV로 오면 머리를 뗀다. */
    if (n > 12 && !memcmp(p, "RIFF", 4)) { const char *d = find((const char *)p, min(n, (size_t)4096), "data"); if (d && (size_t)(d - (const char *)p) + 8 <= n) { n -= (size_t)(d - (const char *)p) + 8; p = (const uint8_t *)d + 8; } }
    if (!n) return;
    EnterCriticalSection(&l->mu);
    if (l->n + n > l->cap) { size_t c = (l->n + n) * 2; uint8_t *q = realloc(l->pcm, c); if (q) { l->pcm = q; l->cap = c; } }
    if (l->n + n <= l->cap) { memcpy(l->pcm + l->n, p, n); l->n += n; }
    LeaveCriticalSection(&l->mu);
    if (!l->first) l->first = GetTickCount64();
}
/* 응답 한 줄(data: {...})에서 "data":"base64" 소리만 꺼낸다. 두 가지 API의 모양을 다 받는다. */
static void line_row(Line *l) {
    const char *p = l->row, *e = l->row + l->on;
    /* 끝까지 왔다는 표시가 있을 때만 저장한다. 잘린 소리를 두고두고 쓰지 않기 위해서다. */
    if (find(p, l->on, "interaction.completed") || find(p, l->on, "\"finishReason\"")) l->full = 1;
    if (!find(p, l->on, "\"step.delta\"") && !find(p, l->on, "\"inlineData\"")) return;
    const char *hz = find(p, l->on, "\"sample_rate\"");
    if (!hz) hz = find(p, l->on, "rate=");
    if (hz && !l->n) { while (hz < e && (*hz < '0' || *hz > '9')) hz++; int v = 0; while (hz < e && *hz >= '0' && *hz <= '9' && v < 100000) v = v * 10 + *hz++ - '0'; if (v >= 8000 && v <= 48000) l->rate = v; }
    while ((p = find(p, (size_t)(e - p), "\"data\""))) {
        p += 6;
        while (p < e && (*p == ' ' || *p == ':')) p++;
        if (p >= e || *p != '"') continue;
        uint8_t *o = malloc((size_t)(e - p)); size_t on = 0; uint32_t v = 0; int k = 0;
        if (!o) return;
        for (p++; p < e && *p != '"' && *p != '='; p++) {
            int c = *p, x;
            if (c == '\\') { if (p + 1 < e && p[1] == 'u') break; if (p + 1 < e && p[1] != '/') p++; continue; }
            if (c >= 'A' && c <= 'Z') x = c - 'A'; else if (c >= 'a' && c <= 'z') x = c - 'a' + 26; else if (c >= '0' && c <= '9') x = c - '0' + 52;
            else if (c == '+' || c == '-') x = 62; else if (c == '/' || c == '_') x = 63; else continue;
            v = v << 6 | (uint32_t)x;
            if (++k == 4) { o[on++] = (uint8_t)(v >> 16); o[on++] = (uint8_t)(v >> 8); o[on++] = (uint8_t)v; k = 0; v = 0; }
        }
        if (k == 3) { o[on++] = (uint8_t)(v >> 10); o[on++] = (uint8_t)(v >> 2); } else if (k == 2) o[on++] = (uint8_t)(v >> 4);
        line_pcm(l, o, on);
        free(o);
    }
}
static int line_sink(void *to, const char *p, size_t n, DWORD status) {
    Line *l = to;
    if (l->dead && !*l->keep) return 0;   /* 저장할 소리는 끊겨도 마저 받는다 */
    if (status != 200) return 1;
    if (!l->n && GetTickCount64() - l->t0 > 9000) return 0;
    while (n) {
        const char *nl = memchr(p, '\n', n); size_t k = nl ? (size_t)(nl - p) : n;
        char *q = realloc(l->row, l->on + k + 1);
        if (!q) return 0;
        l->row = q; memcpy(q + l->on, p, k); l->on += k;
        if (nl) { line_row(l); l->on = 0; k++; }
        p += k; n -= k;
    }
    return 1;
}
/* 소리를 받아 온다. 안 되면 다음 방법으로. 결과: voice <번호> <방법> <상태> <첫 소리 ms>, 다 받으면 fed <번호> <됐나> */
static DWORD WINAPI line_run(void *p) {
    Line *l = p; char h[80]; ULONGLONG start = GetTickCount64();
    for (int i = 0; i < l->tries && !l->n && !l->dead && GetTickCount64() - start < 5000; i++) {
        l->t0 = GetTickCount64(); l->on = 0;
        DWORD st = http_go(l->req[i], l->rn[i], 6000, line_sink, l);
        if (st == 200) line_row(l);
        snprintf(h, sizeof h, "voice %d %d %lu %d\n", l->gen, i, st, (int)((l->first ? l->first : GetTickCount64()) - l->t0));
        emit(h);
        if (st == 200 && l->n && l->full && *l->keep) store(l->keep, (int64_t)strlen(l->keep), l->pcm, (DWORD)l->n);
    }
    snprintf(h, sizeof h, "fed %d %d\n", l->gen, l->n > 0);
    emit(h);
    l->state = l->n ? 1 : 2;
    line_free(l);
    return 0;
}
/* 말하는 크기를 입 모양에 맞추라고 알린다. */
static void loud(int v) { char h[32]; snprintf(h, sizeof h, "loud %d\n", v); emit(h); }
/* 스피커는 말하는 동안 열어 둔다. 문장마다 열고 닫으면 사이가 빈다. */
static HWAVEOUT spk; static int spk_rate; static HANDLE spk_ev;
static void spk_off(void) { if (spk) { waveOutReset(spk); waveOutClose(spk); spk = 0; } }
static void play(Line *l, int cut) {
    enum { N = 6, MS = 50, MOST = 48000 / 1000 * MS };
    static short b[N][MOST];
    WAVEHDR h[N] = {0}; size_t at = 0; int in = 0, out = 0, q = 0, going = 0;
    if (!spk_ev) spk_ev = CreateEventW(0, 0, 0, 0);
    if (spk && spk_rate != l->rate) spk_off();
    while (cut == say_cut) {
        int done = l->state; size_t have = l->n - at, step = (size_t)l->rate * MS / 1000 * 2;
        while (q && (h[out].dwFlags & WHDR_DONE)) { q--; out = (out + 1) % N; if (q) loud((int)h[out].dwUser); }
        if (!q) going = 0;
        /* 0.25초치가 모이면 시작한다. 조각이 몰려서 와도 안 끊긴다. */
        if (!going && (have >= step * 5 || (done && have > 1))) going = 1;
        if (going && !spk) {
            WAVEFORMATEX f = {WAVE_FORMAT_PCM, 1, (DWORD)l->rate, (DWORD)l->rate * 2, 2, 16, 0};
            if (waveOutOpen(&spk, WAVE_MAPPER, &f, (DWORD_PTR)spk_ev, 0, CALLBACK_EVENT)) { spk = 0; break; }
            spk_rate = l->rate;
        }
        while (going && q < N && (have >= step || (done && have > 1))) {
            size_t k = min(have, step) & ~(size_t)1; double sum = 0;
            EnterCriticalSection(&l->mu); memcpy(b[in], l->pcm + at, k); LeaveCriticalSection(&l->mu);
            for (size_t i = 0; i < k / 2; i += 4) sum += (double)b[in][i] * b[in][i];
            sum /= (double)(k / 8 + 1);
            /* 크기의 제곱을 0~100으로. 보통 말소리는 50쯤이다. */
            int v = 0; while (v < 100 && (double)v * v * 6400.0 < sum) v++;
            if (h[in].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(spk, &h[in], sizeof h[in]);
            h[in] = (WAVEHDR){.lpData = (LPSTR)b[in], .dwBufferLength = (DWORD)k, .dwUser = (DWORD_PTR)v};
            if (waveOutPrepareHeader(spk, &h[in], sizeof h[in]) || waveOutWrite(spk, &h[in], sizeof h[in])) { at = l->n; break; }
            if (!q) loud(v);
            in = (in + 1) % N; q++; at += k; have -= k;
        }
        if (done && l->n - at < 2 && !q) break;
        WaitForSingleObject(spk_ev, 15);
    }
    if (spk) { if (q) waveOutReset(spk); for (int i = 0; i < N; i++) if (h[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(spk, &h[i], sizeof h[i]); }
    loud(0);
}
static DWORD WINAPI say_run(void *p) {
    (void)p;
    CoInitializeEx(0, COINIT_MULTITHREADED);
    ISpVoice *v = 0;
    CoCreateInstance(&CLSID_Voice, 0, CLSCTX_ALL, &IID_Voice, (void **)&v);
    for (;;) {
        if (WaitForSingleObject(say_ev, spk ? 3000 : INFINITE) == WAIT_TIMEOUT) { spk_off(); continue; }
        for (;;) {
            EnterCriticalSection(&say_mu);
            Line *l = say_line; int cut = say_cut;
            if (l) say_line = l->next;
            LeaveCriticalSection(&say_mu);
            if (!l) break;
            while (!l->state && l->n < 2 && cut == say_cut) Sleep(10);
            if (l->n > 1) play(l, cut);
            else if (cut == say_cut && v && *l->xml && SUCCEEDED(ISpVoice_Speak(v, l->xml, SPF_ASYNC | SPF_IS_XML, 0))) {
                while (ISpVoice_WaitUntilDone(v, 30) == S_FALSE)
                    if (cut != say_cut) { ISpVoice_Speak(v, L"", SPF_ASYNC | SPF_PURGEBEFORESPEAK, 0); break; }
            }
            if (!l->silent && cut == say_cut) { char h[32]; snprintf(h, sizeof h, "spoke %d\n", l->gen); emit(h); }
            l->dead = 1;
            line_free(l);
        }
    }
    return 0;
}
/* 글은 0으로 나뉜다: 윈도우 목소리용 XML, 저장할 이름(없으면 빈 글), 소리를 만들어 달라는 요청들(앞에서부터 해 본다). */
static void say(int gen, int more, const char *d, int64_t dn) {
    Line *l = calloc(1, sizeof *l);
    l->gen = gen; l->silent = !dn; l->refs = 1; l->rate = 24000; l->state = 2;
    InitializeCriticalSection(&l->mu);
    const char *e = d + dn; int part = 0;
    for (const char *p = d; p <= e; part++) {
        const char *q = p; while (q < e && *q) q++;
        size_t k = (size_t)(q - p);
        if (!part) l->xml = wide(p, (int64_t)k);
        else {
            char *t = calloc(k + 1, 1); memcpy(t, p, k);
            if (part == 1) l->keep = t; else if (l->tries < TRIES) { l->rn[l->tries] = k; l->req[l->tries++] = t; } else free(t);
        }
        p = q + 1;
    }
    if (!l->keep) l->keep = calloc(1, 1);
    if (*l->keep) {
        DWORD z; void *b = load(l->keep, (int64_t)strlen(l->keep), &z);
        if (b && z > 1) { l->pcm = b; l->n = l->cap = z; l->state = 1; char h[32]; snprintf(h, sizeof h, "fed %d 1\n", gen); emit(h); } else free(b);
    }
    if (l->tries && l->state == 2) {
        l->state = 0; l->refs = 2;
        HANDLE t = CreateThread(0, 0, line_run, l, 0, 0);
        if (t) CloseHandle(t); else { l->state = 2; l->refs = 1; }
    }
    EnterCriticalSection(&say_mu);
    if (!more) { while (say_line) { Line *x = say_line; say_line = x->next; x->dead = 1; line_free(x); } say_cut++; }
    Line **at = &say_line; while (*at) at = &(*at)->next;
    *at = l;
    LeaveCriticalSection(&say_mu);
    SetEvent(say_ev);
}

/* ---- 업데이트 ---- */
static HANDLE only;                /* 하나만 켜지게 하는 표 */
static DWORD old_pid;              /* 업데이트로 켜졌으면 옛 앱의 번호 */
static const wchar_t ONLY[] = L"Local\\QopilotOnlyOne";
static int sha256(const void *d, size_t n, char *hex) {
    HCRYPTPROV c = 0; HCRYPTHASH h = 0; BYTE b[32]; DWORD z = sizeof b;
    int ok = CryptAcquireContextW(&c, 0, 0, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) && CryptCreateHash(c, CALG_SHA_256, 0, 0, &h)
          && CryptHashData(h, d, (DWORD)n, 0) && CryptGetHashParam(h, HP_HASHVAL, b, &z, 0);
    if (h) CryptDestroyHash(h);
    if (c) CryptReleaseContext(c, 0);
    for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", ok ? b[i] : 0);
    return ok;
}
/* text = 해시 64자 + 새 exe. 확인하고, 자리를 바꾸고, 새 앱이 제대로 켜진 것을 보고 나서 끝난다. 안 켜지면 되돌린다.
   결과: 1 파일이 다름, 2 폴더에 못 씀, 3 새 앱이 안 켜져서 되돌림 */
static DWORD WINAPI update_run(void *p) {
    Job *j = p;
    char hex[65]; const char *exe = j->text + 64; size_t n = j->n - 64;
    wchar_t me[MAX_PATH], new_[MAX_PATH + 8], old[MAX_PATH + 8], cmd[MAX_PATH + 64], name[64];
    const char *bad = "update 1\n";
    if (n < 4096 || memcmp(exe, "MZ", 2) || !sha256(exe, n, hex) || memcmp(hex, j->text, 64)) goto done;
    bad = "update 2\n";
    DWORD k = GetModuleFileNameW(0, me, MAX_PATH);
    if (!k || k >= MAX_PATH) goto done;
    _snwprintf(new_, MAX_PATH + 7, L"%ls.new", me); new_[MAX_PATH + 7] = 0;
    _snwprintf(old, MAX_PATH + 7, L"%ls.old", me); old[MAX_PATH + 7] = 0;
    HANDLE f = CreateFileW(new_, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) goto done;
    BOOL ok = WriteFile(f, exe, (DWORD)n, &k, 0) && k == n && FlushFileBuffers(f);
    CloseHandle(f);
    /* 켜져 있는 exe는 지울 수는 없지만 이름은 바꿀 수 있다. */
    if (!ok || !MoveFileExW(me, old, MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(new_); goto done; }
    if (!MoveFileExW(new_, me, 0)) { MoveFileExW(old, me, 0); DeleteFileW(new_); goto done; }
    bad = "update 3\n";
    _snwprintf(name, 63, L"Local\\QopilotReady-%lu", GetCurrentProcessId()); name[63] = 0;
    HANDLE up[2] = {CreateEventW(0, TRUE, FALSE, name), 0};
    CloseHandle(only); only = 0;
    SendMessageW(win[0], WM_HOTKEYS, 0, 0);
    _snwprintf(cmd, MAX_PATH + 63, L"\"%ls\" --updated %lu", me, GetCurrentProcessId()); cmd[MAX_PATH + 63] = 0;
    STARTUPINFOW si = {.cb = sizeof si}; PROCESS_INFORMATION pi = {0};
    if (CreateProcessW(me, cmd, 0, 0, FALSE, 0, 0, 0, &si, &pi)) {
        up[1] = pi.hProcess;
        if (WaitForMultipleObjects(2, up, FALSE, 30000) == WAIT_OBJECT_0) { tray(NIM_DELETE, 0); ExitProcess(0); }
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    }
    CloseHandle(up[0]);
    MoveFileExW(me, new_, MOVEFILE_REPLACE_EXISTING);
    MoveFileExW(old, me, MOVEFILE_REPLACE_EXISTING);
    DeleteFileW(new_);
    only = CreateMutexW(0, FALSE, ONLY);
    SendMessageW(win[0], WM_HOTKEYS, 1, 0);
done:
    emit(bad);
    free(j->text); free(j);
    return 0;
}
/* 새 앱: 첫 그림까지 그렸다고 알리고, 옛 앱이 끝나면 옛 파일을 지운다. */
static DWORD WINAPI updated_run(void *p) {
    (void)p;
    wchar_t name[64], old[MAX_PATH + 8];
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, old_pid);
    _snwprintf(name, 63, L"Local\\QopilotReady-%lu", old_pid); name[63] = 0;
    HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
    if (e) { SetEvent(e); CloseHandle(e); }
    if (h) { WaitForSingleObject(h, 30000); CloseHandle(h); }
    DWORD k = GetModuleFileNameW(0, old, MAX_PATH);
    if (!k || k >= MAX_PATH) return 0;
    wcscat(old, L".old");
    for (int i = 0; i < 20 && !DeleteFileW(old) && GetLastError() != ERROR_FILE_NOT_FOUND; i++) Sleep(500);
    return 0;
}

/* ---- 시작 ---- */
static const wchar_t RUN[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static void begin(void) {
    static int done;
    if (done) return;
    done = 1;
    inst = GetModuleHandleW(0);
#ifndef QOPILOT_DEV
    SetDllDirectoryW(L"");
#endif
    { const wchar_t *u = wcsstr(GetCommandLineW(), L" --updated "); if (u) old_pid = wcstoul(u + 11, 0, 10); }
    only = CreateMutexW(0, FALSE, ONLY);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND h = FindWindowW(L"QopilotPet", L"Qopilot");
        if (h) PostMessageW(h, WM_HELLO, 0, 0);
        ExitProcess(0);
    }
    InitializeCriticalSection(&mu); InitializeCriticalSection(&surf_mu); InitializeCriticalSection(&say_mu);
    wake = CreateEventW(0, 0, 0, 0); ready = CreateEventW(0, 0, 0, 0); say_ev = CreateEventW(0, 0, 0, 0);
    /* 다른 개발 도구용 깃허브 토큰이 코파일럿 로그인보다 먼저 쓰이면 "정책에 막힘"이 난다. 우리가 켜는 코파일럿에는 안 물려준다. */
    SetEnvironmentVariableW(L"GH_TOKEN", 0); SetEnvironmentVariableW(L"GITHUB_TOKEN", 0);
    /* Jubo가 멈추면 이유가 여기 남는다. */
    wchar_t *log = place("error.txt", 9);
    _wfreopen(log, L"w", stderr);
    free(log);
    CloseHandle(CreateThread(0, 0, gui, 0, 0, 0));
    WaitForSingleObject(ready, INFINITE);
    CloseHandle(CreateThread(0, 0, say_run, 0, 0, 0));
}
static int is(const char *p, int64_t n, const char *name, int64_t *rest) {
    int64_t k = (int64_t)strlen(name);
    if (n < k || memcmp(p, name, (size_t)k)) return 0;
    *rest = k;
    return 1;
}
/* "12/-3/..." 에서 숫자를 차례로 꺼낸다. */
static int nums(const char *p, int64_t n, int *v, int want, int64_t *used) {
    int64_t i = 0; int k = 0;
    while (k < want) {
        int neg = i < n && p[i] == '-'; long long x = 0; int any = 0;
        i += neg;
        while (i < n && p[i] >= '0' && p[i] <= '9' && x < 100000000) { x = x * 10 + p[i++] - '0'; any = 1; }
        if (!any) return 0;
        v[k++] = (int)(neg ? -x : x);
        if (i < n && p[i] == '/') i++;
    }
    if (used) *used = i;
    return 1;
}
static void job(LPTHREAD_START_ROUTINE f, int id, int flow, const uint8_t *d, int64_t n) {
    Job *j = malloc(sizeof *j);
    j->id = id; j->flow = flow; j->n = (size_t)n; j->text = malloc((size_t)n + 1);
    memcpy(j->text, d, (size_t)n); j->text[n] = 0;
    HANDLE t = CreateThread(0, 0, f, j, 0, 0);
    if (t) CloseHandle(t); else { free(j->text); free(j); }
}

void __wrap_jubo_read_file(Vec *out, const uint8_t *p8, int64_t n, int32_t line) {
    const char *p = (const char *)p8; int64_t k, u; int v[4];
    if (n < 3 || memcmp(p, "qo:", 3)) { __real_jubo_read_file(out, p8, n, line); return; }
    begin();
    p += 3; n -= 3;
    give(out, 0, 0);
    if (is(p, n, "wait/", &k)) {
        if (!nums(p + k, n - k, v, 1, 0)) return;
        ULONGLONG end = GetTickCount64() + (ULONGLONG)max(v[0], 0);
        for (;;) {
            EnterCriticalSection(&mu);
            Ev *e = head;
            if (e) { head = e->next; if (!head) tail = 0; }
            LeaveCriticalSection(&mu);
            if (e) { give(out, e->b, (int64_t)e->n); free(e); return; }
            ULONGLONG now = GetTickCount64();
            if (now >= end) return;
            WaitForSingleObject(wake, (DWORD)(end - now));
        }
    }
    if (is(p, n, "text/", &k)) { if (nums(p + k, n - k, v, 3, &u)) text_mask(out, v[0], v[1], v[2], p + k + u, n - k - u); return; }
    if (is(p, n, "file/", &k)) { DWORD s; void *b = load(p + k, n - k, &s); if (b) give(out, b, s); free(b); return; }
    if (is(p, n, "secret/", &k)) {
        DWORD s; void *b = load(p + k, n - k, &s);
        DATA_BLOB in = {s, b}, o = {0};
        if (b && s && CryptUnprotectData(&in, 0, 0, 0, 0, CRYPTPROTECT_UI_FORBIDDEN, &o)) { give(out, o.pbData, o.cbData); SecureZeroMemory(o.pbData, o.cbData); LocalFree(o.pbData); }
        free(b);
        return;
    }
    if (is(p, n, "screen/", &k)) {
        if (!nums(p + k, n - k, v, 2, 0)) return;
        POINT at = {v[0], v[1]}, c = {0};
        GetCursorPos(&c);
        HMONITOR m = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = {.cbSize = sizeof mi};
        GetMonitorInfoW(m, &mi);
        static HRESULT (WINAPI *dpi_of)(HMONITOR, int, UINT *, UINT *); static int tried;
        if (!tried) { tried = 1; HMODULE sh = LoadLibraryExW(L"shcore.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32); if (sh) dpi_of = (void *)GetProcAddress(sh, "GetDpiForMonitor"); }
        UINT dx = 96, dy = 96;
        if (dpi_of) dpi_of(m, 0, &dx, &dy);
        static QUERY_USER_NOTIFICATION_STATE q = QUNS_ACCEPTS_NOTIFICATIONS; static ULONGLONG last;
        if (GetTickCount64() - last > 1000) { last = GetTickCount64(); SHQueryUserNotificationState(&q); }
        int full = q == QUNS_BUSY || q == QUNS_RUNNING_D3D_FULL_SCREEN || q == QUNS_PRESENTATION_MODE;
        char b[200]; int z = snprintf(b, sizeof b, "%ld %ld %u %ld %ld %ld %ld %d", c.x, c.y, dx, mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom, full);
        give(out, b, z);
        return;
    }
    if (is(p, n, "time", &k)) {
        static const char *d[] = {"일", "월", "화", "수", "목", "금", "토"};
        SYSTEMTIME t; GetLocalTime(&t);
        char b[100]; int z = snprintf(b, sizeof b, "%d %d %d %d %d %s", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, d[t.wDayOfWeek % 7]);
        give(out, b, z);
        return;
    }
    if (is(p, n, "updated", &k)) { if (old_pid) give(out, "1", 1); return; }
    if (is(p, n, "autostart", &k)) { DWORD s = 0; if (!RegGetValueW(HKEY_CURRENT_USER, RUN, L"Qopilot", RRF_RT_REG_SZ, 0, 0, &s)) give(out, "1", 1); return; }
#ifdef QOPILOT_DEV
    if (is(p, n, "env/", &k)) { char *b = calloc((size_t)(n - k) + 1, 1); memcpy(b, p + k, (size_t)(n - k)); char *e = getenv(b); if (e) give(out, e, (int64_t)strlen(e)); free(b); return; }
#endif
}

void __wrap_jubo_write_file(const uint8_t *p8, int64_t n, const uint8_t *d, int64_t dn, int32_t line) {
    const char *p = (const char *)p8; int64_t k; int v[5];
    if (n < 3 || memcmp(p, "qo:", 3)) { __real_jubo_write_file(p8, n, d, dn, line); return; }
    begin();
    p += 3; n -= 3;
    if (is(p, n, "frame/", &k)) { if (nums(p + k, n - k, v, 5, 0)) frame(v[0], v[1], v[2], v[3], v[4], d, dn); }
    else if (is(p, n, "move/", &k)) { if (nums(p + k, n - k, v, 3, 0) && v[0] >= 0 && v[0] < 2) SetWindowPos(win[v[0]], 0, v[1], v[2], 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS); }
    else if (is(p, n, "hide/", &k)) { if (nums(p + k, n - k, v, 1, 0) && v[0] >= 0 && v[0] < 2) ShowWindowAsync(win[v[0]], SW_HIDE); }
    else if (is(p, n, "file/", &k)) store(p + k, n - k, d, (DWORD)dn);
    else if (is(p, n, "secret/", &k)) {
        if (!dn) { drop(p + k, n - k); return; }
        DATA_BLOB in = {(DWORD)dn, (BYTE *)d}, o = {0};
        if (CryptProtectData(&in, L"Qopilot", 0, 0, 0, CRYPTPROTECT_UI_FORBIDDEN, &o)) { store(p + k, n - k, o.pbData, o.cbData); LocalFree(o.pbData); }
    }
    else if (is(p, n, "ask/", &k)) {
        if (!nums(p + k, n - k, v, 3, 0)) return;
        Ask *a = malloc(sizeof *a);
        a->x = v[0]; a->y = v[1]; a->secret = v[2]; a->hint = wide((const char *)d, dn);
        PostMessageW(ask, WM_ASK, 0, (LPARAM)a);
    }
    else if (is(p, n, "askoff", &k)) PostMessageW(ask, WM_ASKOFF, 0, 0);
    else if (is(p, n, "voicetype", &k)) PostMessageW(ask, WM_VOICETYPE, 0, 0);
    else if (is(p, n, "menu", &k)) { char *t = malloc((size_t)dn + 1); memcpy(t, d, (size_t)dn); t[dn] = 0; PostMessageW(win[0], WM_MENU, 0, (LPARAM)t); }
    else if (is(p, n, "tip", &k)) PostMessageW(win[0], WM_TIP, 0, (LPARAM)wide((const char *)d, dn));
    else if (is(p, n, "http/", &k)) { if (nums(p + k, n - k, v, 1, 0)) job(http_run, v[0], 0, d, dn); }
    else if (is(p, n, "flow/", &k)) { if (nums(p + k, n - k, v, 1, 0)) job(http_run, v[0], 1, d, dn); }
    else if (is(p, n, "copilot/", &k)) { if (nums(p + k, n - k, v, 1, 0)) { cop_id = v[0]; job(copilot_run, v[0], 0, d, dn); } }
    else if (is(p, n, "copilotoff", &k)) cop_id = 0;
    else if (is(p, n, "install", &k)) copilot_install();
    else if (is(p, n, "login", &k)) copilot_login();
    else if (is(p, n, "mic", &k)) {
        LONG g = InterlockedIncrement(&mic_gen);
        mic_on = dn > 0 && d[0] == '1';
        if (mic_on) { HANDLE t = CreateThread(0, 0, mic_run, (void *)(intptr_t)g, 0, 0); if (t) CloseHandle(t); }
    }
    else if (is(p, n, "say/", &k)) {
        /* say/번호/0: 하던 말을 끊고 새로, say/번호/1: 이어서 */
        if (!nums(p + k, n - k, v, 2, 0)) return;
        say(v[0], v[1], (const char *)d, dn);
    }
    else if (is(p, n, "open", &k)) {
        int64_t z; const char *u = (const char *)d;
        if (!is(u, dn, "https://", &z) && !is(u, dn, "microsoft-edge://?ux=copilot", &z)) return;
        wchar_t *w = wide(u, dn);
        ShellExecuteW(0, L"open", w, 0, 0, SW_SHOWNORMAL);
        free(w);
    }
    else if (is(p, n, "clip", &k)) {
        wchar_t *w = wide((const char *)d, dn); size_t z = (wcslen(w) + 1) * sizeof *w;
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, z);
        if (g) {
            memcpy(GlobalLock(g), w, z); GlobalUnlock(g);
            if (OpenClipboard(0)) { EmptyClipboard(); if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g); CloseClipboard(); } else GlobalFree(g);
        }
        free(w);
    }
    else if (is(p, n, "update", &k)) { if (dn > 64) job(update_run, 0, 0, d, dn); }
    else if (is(p, n, "ready", &k)) { if (old_pid) { HANDLE t = CreateThread(0, 0, updated_run, 0, 0, 0); if (t) CloseHandle(t); } }
    else if (is(p, n, "autostart", &k)) {
        if (dn && d[0] == '1') {
            wchar_t me[MAX_PATH], q[MAX_PATH + 4];
            GetModuleFileNameW(0, me, MAX_PATH);
            _snwprintf(q, MAX_PATH + 3, L"\"%ls\"", me);
            RegSetKeyValueW(HKEY_CURRENT_USER, RUN, L"Qopilot", REG_SZ, q, (DWORD)((wcslen(q) + 1) * sizeof *q));
        } else RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN, L"Qopilot");
    }
    else if (is(p, n, "quit", &k)) { tray(NIM_DELETE, 0); ExitProcess(0); }
}

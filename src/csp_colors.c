/* CSP Custom Colors - loaded as osqp.dll; the real one is renamed osqp_orig.dll.
 *
 * CSP builds its interface palette (77 colours) in one function which ends in
 *     for (id = 1; id < 78; id++) SetUiColor(id, &palette[id]);
 *     RefreshUi();
 * We find that loop by byte pattern, detour SetUiColor in memory and replace
 * the colours the user has customised. No file belonging to CSP is modified.
 */
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <objbase.h>
#include "palette_info.h"

int _fltused = 0;
#define MAXC 128
#define APPNAME L"CSP Custom Colors"

typedef struct { UINT32 r, g, b; } UiColor;            /* 8-bit value repeated 4x */
typedef void (*SetUiColor_t)(int id, const UiColor *c);
typedef void (*RefreshUi_t)(void);

static HINSTANCE g_inst;
static SetUiColor_t g_setOrig;
static RefreshUi_t g_refresh;
static int g_count;                                    /* 78 in CSP 5.x */
static UiColor g_def[MAXC];                            /* what CSP asked for */
static BYTE g_have[MAXC];
static DWORD g_uiThread, g_loadThread;
static HWND g_wnd;
static WCHAR g_ini[MAX_PATH], g_dir[MAX_PATH];

#define UNSET 0xFFFFFFFFu
enum { S_BG, S_TEXT, S_ACCENT, S_N };
static int g_enabled = 1;
static COLORREF g_simple[S_N] = { UNSET, UNSET, UNSET };
static COLORREF g_over[MAXC];
static int g_flashId, g_flashTick;
static int g_grid = 1, g_gridOpacity = 25, g_gridStep = 32;   /* grid behind the canvas: on, %, pixels */
#define STEP_MIN 8
#define STEP_MAX 128

/* ---- compiler support (no C runtime) ---- */
void *memset(void *d, int c, size_t n) { volatile BYTE *p = d; while (n--) *p++ = (BYTE)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { volatile BYTE *p = d; const BYTE *q = s; while (n--) *p++ = *q++; return d; }

/* ---- log ---- */
static BOOL g_logStarted;
static void logmsg(const char *s)
{
    WCHAR p[MAX_PATH]; DWORD w;
    wsprintfW(p, L"%s\\log.txt", g_dir);
    HANDLE h = CreateFileW(p, g_logStarted ? FILE_APPEND_DATA : GENERIC_WRITE, FILE_SHARE_READ, NULL,
                           g_logStarted ? OPEN_ALWAYS : CREATE_ALWAYS, 0, NULL);
    g_logStarted = TRUE;
    if (h == INVALID_HANDLE_VALUE) return;
    WriteFile(h, s, lstrlenA(s), &w, NULL);
    WriteFile(h, "\r\n", 2, &w, NULL);
    CloseHandle(h);
}

/* ---- colour maths ---- */
#define R(c) ((int)GetRValue(c))
#define G(c) ((int)GetGValue(c))
#define B(c) ((int)GetBValue(c))
static int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static int lum(COLORREF c) { return (R(c) * 299 + G(c) * 587 + B(c) * 114) / 1000; }
static COLORREF lerpc(COLORREF a, COLORREF b, int t)   /* t: 0..1000, may overshoot */
{
    return RGB(clamp255(R(a) + (R(b) - R(a)) * t / 1000),
               clamp255(G(a) + (G(b) - G(a)) * t / 1000),
               clamp255(B(a) + (B(b) - B(a)) * t / 1000));
}
/* Give "pick" the same brightness step that CSP's c has relative to its base. */
static COLORREF shade(COLORREF pick, int lc, int lbase)
{
    if (lc <= lbase) return lerpc(RGB(0, 0, 0), pick, lbase ? lc * 1000 / lbase : 1000);
    return lerpc(pick, RGB(255, 255, 255), (lc - lbase) * 1000 / (255 - lbase));
}
static COLORREF toRef(const UiColor *u) { return RGB(u->r >> 24, u->g >> 24, u->b >> 24); }
static UiColor fromRef(COLORREF c)
{
    UiColor u = { R(c) * 0x01010101u, G(c) * 0x01010101u, B(c) * 0x01010101u };
    return u;
}
static COLORREF simpleOr(int s, int id)
{
    return g_simple[s] != UNSET ? g_simple[s] : toRef(&g_def[id]);
}
static COLORREF mapColor(int id)
{
    COLORREF d = toRef(&g_def[id]);
    if (!g_enabled || id < 1 || id >= MAXC) return d;
    if (g_over[id] != UNSET) return g_over[id];
    int kind = id < NINFO ? info[id].kind : K_FIXED;
    COLORREF bg = simpleOr(S_BG, ID_BG), tx = simpleOr(S_TEXT, ID_TEXT), ac = simpleOr(S_ACCENT, ID_ACCENT);
    int lbg = lum(toRef(&g_def[ID_BG])), ltx = lum(toRef(&g_def[ID_TEXT])), lac = lum(toRef(&g_def[ID_ACCENT]));
    int l = lum(d);
    switch (kind) {
    case K_BG:
        return g_simple[S_BG] == UNSET ? d : shade(bg, l, lbg);
    case K_TEXT:
        if (g_simple[S_TEXT] == UNSET && g_simple[S_BG] == UNSET) return d;
        if (ltx == lbg) return tx;
        return lerpc(bg, tx, (l - lbg) * 1000 / (ltx - lbg));
    case K_ACCENT:
        return g_simple[S_ACCENT] == UNSET ? d : shade(ac, l, lac);
    case K_SEL: {                                       /* greyish-blue highlights */
        if (g_simple[S_ACCENT] == UNSET && g_simple[S_BG] == UNSET) return d;
        return lerpc(shade(bg, l, lbg), shade(ac, l, lac), 450);
    }
    }
    return d;
}

/* ---- settings file ---- */
static COLORREF parseHex(const WCHAR *s)
{
    UINT v = 0; int n = 0;
    if (*s == '#') s++;
    for (; *s && *s != ' '; s++, n++) {
        int c = *s, x;
        if (c >= '0' && c <= '9') x = c - '0';
        else if ((c | 32) >= 'a' && (c | 32) <= 'f') x = (c | 32) - 'a' + 10;
        else return UNSET;
        v = v << 4 | x;
    }
    return n == 6 ? RGB(v >> 16 & 255, v >> 8 & 255, v & 255) : UNSET;
}
static const WCHAR *simpleKey[S_N] = { L"Background", L"Text", L"Accent" };
static COLORREF readColor(const WCHAR *sec, const WCHAR *key)
{
    WCHAR b[32]; GetPrivateProfileStringW(sec, key, L"", b, 32, g_ini);
    return *b ? parseHex(b) : UNSET;
}
static void writeColor(const WCHAR *sec, const WCHAR *key, COLORREF c)
{
    WCHAR b[16];
    if (c != UNSET) wsprintfW(b, L"#%02X%02X%02X", R(c), G(c), B(c));
    WritePrivateProfileStringW(sec, key, c == UNSET ? NULL : b, g_ini);
}
static void loadSettings(void)
{
    WCHAR k[8];
    g_enabled = GetPrivateProfileIntW(L"General", L"Enabled", 1, g_ini);
    g_grid = GetPrivateProfileIntW(L"Grid", L"Enabled", 1, g_ini) != 0;
    g_gridOpacity = GetPrivateProfileIntW(L"Grid", L"Opacity", 25, g_ini);
    g_gridStep = GetPrivateProfileIntW(L"Grid", L"Spacing", 32, g_ini);
    if ((UINT)g_gridOpacity > 100) g_gridOpacity = 25;
    if (g_gridStep < STEP_MIN || g_gridStep > STEP_MAX) g_gridStep = 32;
    for (int i = 0; i < S_N; i++) g_simple[i] = readColor(L"General", simpleKey[i]);
    for (int i = 0; i < MAXC; i++) { wsprintfW(k, L"%d", i); g_over[i] = readColor(L"Colors", k); }
}
static void saveSettings(void)
{
    WCHAR k[8];
    WritePrivateProfileStringW(L"General", L"Enabled", g_enabled ? L"1" : L"0", g_ini);
    for (int i = 0; i < S_N; i++) writeColor(L"General", simpleKey[i], g_simple[i]);
    WCHAR v[16];
    WritePrivateProfileStringW(L"Grid", L"Enabled", g_grid ? L"1" : L"0", g_ini);
    wsprintfW(v, L"%d", g_gridOpacity); WritePrivateProfileStringW(L"Grid", L"Opacity", v, g_ini);
    wsprintfW(v, L"%d", g_gridStep); WritePrivateProfileStringW(L"Grid", L"Spacing", v, g_ini);
    WritePrivateProfileStringW(L"Colors", NULL, NULL, g_ini);
    for (int i = 1; i < MAXC; i++) if (g_over[i] != UNSET) { wsprintfW(k, L"%d", i); writeColor(L"Colors", k, g_over[i]); }
}

/* ---- pushing colours into CSP ----
 * The settings window lives on its own thread. CSP is only touched on CSP's UI
 * thread, by a message *sent* to a hidden window there (sent messages arrive
 * even when CSP's own message loop is busy or filtering). */
#define WM_APPLY (WM_APP + 2)
#define WM_OPENUI (WM_APP + 3)
static HWND g_hidden, g_agent;                         /* on CSP's thread / on ours */
static int g_pending;

static BOOL CALLBACK redrawTop(HWND h, LPARAM l)
{
    (void)l;
    RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
    return TRUE;
}
static void doApply(void)
{
    int fl = g_flashId, on = g_flashTick & 1;
    for (int i = 1; i < g_count; i++) if (g_have[i]) {
        UiColor u = fromRef(i == fl && on ? RGB(255, 0, 255) : mapColor(i));
        g_setOrig(i, &u);
    }
    g_refresh();
    EnumThreadWindows(g_uiThread, redrawTop, 0);
}
static void applyAll(void)
{
    if (!__sync_lock_test_and_set(&g_pending, 1)) SendNotifyMessageW(g_hidden, WM_APPLY, 0, 0);
}

static void startUi(void);
static void hookSetUiColor(int id, const UiColor *c)
{
    if (!g_uiThread) { g_uiThread = GetCurrentThreadId(); startUi(); }
    if (id > 0 && id < MAXC) {
        g_def[id] = *c; g_have[id] = 1;
        /* the mapping needs the three base colours, so finish on the last one */
        if (id == g_count - 1) {
            for (int i = 1; i < g_count; i++) if (g_have[i]) { UiColor u = fromRef(mapColor(i)); g_setOrig(i, &u); }
            HWND w = g_wnd;
            if (w) RedrawWindow(w, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
            return;
        }
    }
    g_setOrig(id, c);
}

/* ---- the user's own profiles: one section per profile in profiles.ini ---- */
#define MAXPROF 200
#define NAMELEN 48
#define LASTNAME L"Last unsaved colors"
typedef struct { WCHAR name[NAMELEN + 1]; COLORREF c[S_N]; } Prof;
static Prof g_prof[MAXPROF];
static int g_nprof, g_dirty;
static WCHAR g_pini[MAX_PATH], g_cur[NAMELEN + 1];

static COLORREF readProf(const WCHAR *sec, const WCHAR *key)
{
    WCHAR b[32]; GetPrivateProfileStringW(sec, key, L"", b, 32, g_pini);
    return *b ? parseHex(b) : UNSET;
}
static void writeProf(const WCHAR *sec, const WCHAR *key, COLORREF c)
{
    WCHAR b[16];
    if (c == UNSET) lstrcpyW(b, L"default"); else wsprintfW(b, L"#%02X%02X%02X", R(c), G(c), B(c));
    WritePrivateProfileStringW(sec, key, b, g_pini);
}
static void loadProfiles(void)
{
    static WCHAR names[MAXPROF * (NAMELEN + 2)];
    g_nprof = 0;
    GetPrivateProfileSectionNamesW(names, sizeof names / sizeof *names, g_pini);
    for (WCHAR *n = names; *n && g_nprof < MAXPROF; n += lstrlenW(n) + 1) {
        if (lstrlenW(n) > NAMELEN) continue;
        Prof *p = &g_prof[g_nprof++];
        lstrcpyW(p->name, n);
        for (int i = 0; i < S_N; i++) p->c[i] = readProf(n, simpleKey[i]);
    }
}
static int findProfile(const WCHAR *n)
{
    for (int i = 0; i < g_nprof; i++) if (!lstrcmpiW(g_prof[i].name, n)) return i;
    return -1;
}
static BOOL saveProfile(const WCHAR *n)
{
    WCHAR k[8]; DWORD w;
    HANDLE h = CreateFileW(g_pini, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) { WriteFile(h, "\xFF\xFE", 2, &w, NULL); CloseHandle(h); }   /* Unicode file: any language in names */
    WritePrivateProfileStringW(n, NULL, NULL, g_pini);
    for (int i = 0; i < S_N; i++) writeProf(n, simpleKey[i], g_simple[i]);
    for (int i = 1; i < MAXC; i++) if (g_over[i] != UNSET) { wsprintfW(k, L"%d", i); writeProf(n, k, g_over[i]); }
    loadProfiles();
    return findProfile(n) >= 0;
}

/* ---- settings window ---- */
enum { C_ENABLE = 100, C_SW = 110, C_RST = 120, C_PROF = 130, C_LIST, C_CHANGE, C_RESET1, C_FIND, C_RESETALL, C_FOLDER, C_CLOSE, C_NAME, C_SAVE, C_DELETE, C_GRID = 160, C_OPACITY, C_STEP, C_OPACITYTEXT, C_STEPTEXT };
static HFONT g_font;
static COLORREF g_cust[16];

static int sc(int v) { static int d; if (!d) { HDC h = GetDC(NULL); d = GetDeviceCaps(h, LOGPIXELSY); ReleaseDC(NULL, h); } return MulDiv(v, d, 96); }
static HWND ctl(const WCHAR *cls, const WCHAR *t, DWORD st, int x, int y, int w, int h, int id)
{
    BOOL edge = !lstrcmpW(cls, L"LISTBOX") || !lstrcmpW(cls, L"EDIT");
    HWND c = CreateWindowExW(edge ? WS_EX_CLIENTEDGE : 0, cls, t, WS_CHILD | WS_VISIBLE | st,
                             sc(x), sc(y), sc(w), sc(h), g_wnd, (HMENU)(INT_PTR)id, g_inst, NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    return c;
}
static void saveState(void)
{
    saveSettings();
    WritePrivateProfileStringW(L"General", L"Profile", g_cur, g_ini);
    WritePrivateProfileStringW(L"General", L"Unsaved", g_dirty ? L"1" : L"0", g_ini);
}
static void changed(void)
{
    saveState(); applyAll();
    RedrawWindow(g_wnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
static BOOL pick(COLORREF *c, COLORREF cur)
{
    CHOOSECOLORW cc; memset(&cc, 0, sizeof cc);
    cc.lStructSize = sizeof cc; cc.hwndOwner = g_wnd; cc.lpCustColors = g_cust;
    cc.rgbResult = cur; cc.Flags = CC_RGBINIT | CC_FULLOPEN | CC_ANYCOLOR;
    if (!ChooseColorW(&cc)) return FALSE;
    *c = cc.rgbResult; return TRUE;
}
static int selId(void) { int i = (int)SendDlgItemMessageW(g_wnd, C_LIST, LB_GETCURSEL, 0, 0); return i < 0 ? 0 : i + 1; }
static const int simpleId[S_N] = { ID_BG, ID_TEXT, ID_ACCENT };

/* list order: CSP default, the user's profiles, built-in profiles */
static const WCHAR *itemName(int i, COLORREF *c)
{
    if (i >= 1 && i <= g_nprof) { for (int k = 0; k < S_N; k++) c[k] = g_prof[i - 1].c[k]; return g_prof[i - 1].name; }
    const Preset *p = &presets[i ? i - g_nprof : 0];
    for (int k = 0; k < S_N; k++) { UINT v = p->c[k]; c[k] = v == UNSET ? UNSET : RGB(v >> 16 & 255, v >> 8 & 255, v & 255); }
    return p->name;
}
static void fillProfiles(void)
{
    COLORREF c[S_N]; HWND l = GetDlgItem(g_wnd, C_PROF); int sel = -1;
    int top = (int)SendMessageW(l, LB_GETTOPINDEX, 0, 0);
    SendMessageW(l, WM_SETREDRAW, FALSE, 0);
    SendMessageW(l, LB_RESETCONTENT, 0, 0);
    for (int i = 0; i < g_nprof + NPRESET; i++) {
        const WCHAR *n = itemName(i, c);
        SendMessageW(l, LB_ADDSTRING, 0, (LPARAM)n);
        if (sel < 0 && *g_cur && !lstrcmpiW(n, g_cur)) sel = i;
    }
    SendMessageW(l, LB_SETTOPINDEX, top, 0);
    SendMessageW(l, LB_SETCURSEL, sel, 0);
    SendMessageW(l, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(l, NULL, TRUE);
}
static void selectProfile(int i)
{
    WCHAR k[8], name[NAMELEN + 1]; COLORREF c[S_N];
    if (i < 0 || i >= g_nprof + NPRESET) return;
    BOOL mine = i >= 1 && i <= g_nprof, refill = i != (int)SendDlgItemMessageW(g_wnd, C_PROF, LB_GETCURSEL, 0, 0);
    lstrcpyW(name, itemName(i, c));
    if (g_dirty && lstrcmpiW(name, LASTNAME)) {        /* never lose hand-made colours */
        BOOL any = FALSE;
        for (int j = 0; j < S_N; j++) any |= g_simple[j] != UNSET;
        for (int j = 1; j < MAXC; j++) any |= g_over[j] != UNSET;
        if (any) { saveProfile(LASTNAME); refill = TRUE; }
    }
    for (int j = 0; j < S_N; j++) g_simple[j] = c[j];
    for (int j = 1; j < MAXC; j++) { wsprintfW(k, L"%d", j); g_over[j] = mine ? readProf(name, k) : UNSET; }
    g_dirty = 0; g_enabled = 1; lstrcpyW(g_cur, name);
    CheckDlgButton(g_wnd, C_ENABLE, 1);
    SetDlgItemTextW(g_wnd, C_NAME, mine ? name : L"");
    if (refill) fillProfiles();
    changed();
}
static void edited(void) { g_dirty = 1; changed(); }

static void swatch(HDC h, RECT q, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c); FillRect(h, &q, b); DeleteObject(b);
    FrameRect(h, &q, GetSysColorBrush(COLOR_GRAYTEXT));
}
static void drawItem(DRAWITEMSTRUCT *d)
{
    WCHAR t[96];
    if (d->CtlID >= C_SW && d->CtlID < C_SW + S_N) {
        int s = d->CtlID - C_SW;
        swatch(d->hDC, d->rcItem, simpleOr(s, simpleId[s]));
        if (d->itemState & ODS_FOCUS) { RECT f = d->rcItem; InflateRect(&f, -3, -3); DrawFocusRect(d->hDC, &f); }
        return;
    }
    if ((d->CtlID != C_LIST && d->CtlID != C_PROF) || (int)d->itemID < 0) return;
    int sel = d->itemState & ODS_SELECTED;
    FillRect(d->hDC, &d->rcItem, GetSysColorBrush(sel ? COLOR_HIGHLIGHT : COLOR_WINDOW));
    SetBkMode(d->hDC, TRANSPARENT); SetTextColor(d->hDC, GetSysColor(sel ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
    RECT q = d->rcItem, r = d->rcItem; InflateRect(&q, -sc(3), -sc(2));
    if (d->CtlID == C_PROF) {
        COLORREF c[S_N];
        if ((int)d->itemID >= g_nprof + NPRESET) return;
        const WCHAR *n = itemName(d->itemID, c);
        for (int i = 0; i < S_N; i++) {
            if (c[i] == UNSET) c[i] = toRef(&g_def[simpleId[i]]);
            q.right = q.left + sc(18); swatch(d->hDC, q, c[i]); q.left = q.right;
        }
        r.left = q.right + sc(8); r.right -= sc(4);
        DrawTextW(d->hDC, lum(c[S_BG]) < 128 ? L"dark" : L"light", -1, &r, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
        r.right -= sc(34);
        BOOL mine = (int)d->itemID >= 1 && (int)d->itemID <= g_nprof;
        wsprintfW(t, L"%s%s", n, mine ? L"  (mine)" : L"");
        DrawTextW(d->hDC, t, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        return;
    }
    int id = d->itemID + 1; COLORREF c = mapColor(id);
    q.right = q.left + sc(40); swatch(d->hDC, q, c);
    wsprintfW(t, L"%2d   #%02X%02X%02X   %s%s", id, R(c), G(c), B(c), kindName[id < NINFO ? info[id].kind : K_FIXED],
              g_over[id] != UNSET ? L"   (set by you)" : L"");
    r.left = q.right + sc(8);
    DrawTextW(d->hDC, t, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
}

static void gridLabels(void)
{
    WCHAR t[16];
    wsprintfW(t, L"%d%%", g_gridOpacity); SetDlgItemTextW(g_wnd, C_OPACITYTEXT, t);
    wsprintfW(t, L"%d px", g_gridStep); SetDlgItemTextW(g_wnd, C_STEPTEXT, t);
}
static void slider(int id, int x, int width, int lo, int hi, int pos)
{
    HWND c = ctl(L"SCROLLBAR", L"", SBS_HORZ | WS_TABSTOP, x, 520, width, 18, id);
    SCROLLINFO si = { sizeof si, SIF_RANGE | SIF_PAGE | SIF_POS, lo, hi, 1, pos, 0 };
    SetScrollInfo(c, SB_CTL, &si, TRUE);
}
static void gridScroll(HWND bar, int code, int thumb)
{
    int id = GetDlgCtrlID(bar), *v = id == C_OPACITY ? &g_gridOpacity : &g_gridStep;
    int lo = id == C_OPACITY ? 0 : STEP_MIN, hi = id == C_OPACITY ? 100 : STEP_MAX, n = *v;
    if (id != C_OPACITY && id != C_STEP) return;
    if (code == SB_LINELEFT) n--; else if (code == SB_LINERIGHT) n++;
    else if (code == SB_PAGELEFT) n -= 8; else if (code == SB_PAGERIGHT) n += 8;
    else if (code == SB_THUMBTRACK || code == SB_THUMBPOSITION) n = thumb;
    n = n < lo ? lo : n > hi ? hi : n;
    if (n == *v) return;
    *v = n;
    SetScrollPos(bar, SB_CTL, n, TRUE);
    gridLabels(); saveState(); applyAll();
}
static void create(void)
{
    static const WCHAR *lbl[S_N] = { L"Background", L"Text and icons", L"Accent" };
    const DWORD ls = LBS_OWNERDRAWFIXED | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP;
    /* left: profiles */
    ctl(L"STATIC", L"Profiles (click one to use it)", 0, 14, 14, 300, 18, 0);
    HWND p = ctl(L"LISTBOX", L"", ls | LBS_HASSTRINGS, 14, 34, 300, 380, C_PROF);
    SendMessageW(p, LB_SETITEMHEIGHT, 0, sc(22));
    ctl(L"STATIC", L"Save the current colors as my profile, named:", 0, 14, 424, 300, 18, 0);
    HWND e = ctl(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 14, 444, 300, 24, C_NAME);
    SendMessageW(e, EM_LIMITTEXT, NAMELEN, 0);
    ctl(L"BUTTON", L"Save profile", WS_TABSTOP, 14, 476, 145, 26, C_SAVE);
    ctl(L"BUTTON", L"Delete my profile", WS_TABSTOP, 169, 476, 145, 26, C_DELETE);
    /* right: colours */
    ctl(L"BUTTON", L"Use custom colors", BS_AUTOCHECKBOX | WS_TABSTOP, 334, 12, 200, 20, C_ENABLE);
    CheckDlgButton(g_wnd, C_ENABLE, g_enabled);
    for (int i = 0; i < S_N; i++) {
        ctl(L"STATIC", lbl[i], 0, 334, 46 + i * 32, 105, 18, 0);
        ctl(L"BUTTON", lbl[i], BS_OWNERDRAW | WS_TABSTOP, 444, 42 + i * 32, 140, 24, C_SW + i);
        ctl(L"BUTTON", L"Default", WS_TABSTOP, 594, 42 + i * 32, 80, 24, C_RST + i);
    }
    ctl(L"STATIC", L"Fine-tune single colors (double-click to change):", 0, 334, 146, 340, 18, 0);
    HWND l = ctl(L"LISTBOX", L"", ls, 334, 166, 340, 268, C_LIST);
    SendMessageW(l, LB_SETITEMHEIGHT, 0, sc(22));
    for (int i = 1; i < g_count; i++) SendMessageW(l, LB_ADDSTRING, 0, (LPARAM)L"");
    ctl(L"BUTTON", L"Change...", WS_TABSTOP, 334, 442, 106, 26, C_CHANGE);
    ctl(L"BUTTON", L"Reset this", WS_TABSTOP, 451, 442, 106, 26, C_RESET1);
    ctl(L"BUTTON", L"Flash in CSP", WS_TABSTOP, 568, 442, 106, 26, C_FIND);
    ctl(L"BUTTON", L"Reset all", WS_TABSTOP, 334, 476, 106, 26, C_RESETALL);
    ctl(L"BUTTON", L"Settings folder", WS_TABSTOP, 451, 476, 106, 26, C_FOLDER);
    ctl(L"BUTTON", L"Close", WS_TABSTOP, 568, 476, 106, 26, C_CLOSE);
    ctl(L"BUTTON", L"Grid behind the canvas", BS_AUTOCHECKBOX | WS_TABSTOP, 14, 519, 180, 20, C_GRID);
    CheckDlgButton(g_wnd, C_GRID, g_grid);
    ctl(L"STATIC", L"Opacity", 0, 210, 521, 55, 18, 0);
    slider(C_OPACITY, 268, 140, 0, 100, g_gridOpacity);
    ctl(L"STATIC", L"", 0, 414, 521, 44, 18, C_OPACITYTEXT);
    ctl(L"STATIC", L"Spacing", 0, 466, 521, 55, 18, 0);
    slider(C_STEP, 524, 100, STEP_MIN, STEP_MAX, g_gridStep);
    ctl(L"STATIC", L"", 0, 630, 521, 48, 18, C_STEPTEXT);
    gridLabels();
    loadProfiles();
    if (findProfile(g_cur) >= 0) SetDlgItemTextW(g_wnd, C_NAME, g_cur);
    fillProfiles();
}

static int ask(const WCHAR *t, UINT f) { return MessageBoxW(g_wnd, t, APPNAME, f); }
static void saveClicked(void)
{
    WCHAR n[NAMELEN + 2], m[200], *s = n; int e;
    GetDlgItemTextW(g_wnd, C_NAME, n, NAMELEN + 1);
    while (*s == ' ') s++;
    for (e = lstrlenW(s); e && s[e - 1] == ' '; ) s[--e] = 0;
    for (WCHAR *q = s; *q; q++) if (*q == '[') *q = '('; else if (*q == ']') *q = ')';
    if (!*s) { ask(L"Type a name for the profile first.", MB_ICONINFORMATION); SetFocus(GetDlgItem(g_wnd, C_NAME)); return; }
    for (int i = 0; i < NPRESET; i++) if (!lstrcmpiW(s, presets[i].name)) {
        ask(L"A built-in profile already has this name. Please choose another one.", MB_ICONINFORMATION); return;
    }
    if (findProfile(s) >= 0) {
        wsprintfW(m, L"Replace your profile \"%s\"?", s);
        if (ask(m, MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    } else if (g_nprof >= MAXPROF) { ask(L"There is no room for more profiles. Delete one first.", MB_ICONWARNING); return; }
    if (!saveProfile(s)) { ask(L"The profile could not be saved.", MB_ICONERROR); return; }
    lstrcpyW(g_cur, s); g_dirty = 0;
    fillProfiles(); saveState();
    SendDlgItemMessageW(g_wnd, C_PROF, LB_SETTOPINDEX, 0, 0);
}
static void deleteClicked(void)
{
    WCHAR m[200]; int i = (int)SendDlgItemMessageW(g_wnd, C_PROF, LB_GETCURSEL, 0, 0);
    if (i < 1 || i > g_nprof) { ask(L"Select one of your own profiles first. Built-in profiles cannot be deleted.", MB_ICONINFORMATION); return; }
    wsprintfW(m, L"Delete your profile \"%s\"?", g_prof[i - 1].name);
    if (ask(m, MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    WritePrivateProfileStringW(g_prof[i - 1].name, NULL, NULL, g_pini);
    *g_cur = 0; g_dirty = 1;                           /* colours stay in use, now unsaved */
    SetDlgItemTextW(g_wnd, C_NAME, L"");
    loadProfiles(); fillProfiles(); saveState();
}
static void command(int id, int code)
{
    COLORREF c; int s;
    if (id == C_ENABLE) { g_enabled = IsDlgButtonChecked(g_wnd, C_ENABLE) != 0; changed(); }
    else if (id >= C_SW && id < C_SW + S_N) {
        s = id - C_SW;
        if (pick(&c, simpleOr(s, simpleId[s]))) { g_simple[s] = c; edited(); }
    }
    else if (id >= C_RST && id < C_RST + S_N) { g_simple[id - C_RST] = UNSET; edited(); }
    else if (id == C_GRID) { g_grid = IsDlgButtonChecked(g_wnd, C_GRID) != 0; saveState(); applyAll(); }
    else if (id == C_PROF) { if (code == LBN_SELCHANGE) selectProfile((int)SendDlgItemMessageW(g_wnd, C_PROF, LB_GETCURSEL, 0, 0)); }
    else if ((id == C_LIST && code == LBN_DBLCLK) || id == C_CHANGE) { if ((s = selId()) && pick(&c, mapColor(s))) { g_over[s] = c; edited(); } }
    else if (id == C_RESET1) { if ((s = selId())) { g_over[s] = UNSET; edited(); } }
    else if (id == C_FIND) { if ((s = selId())) { g_flashId = s; g_flashTick = 1; applyAll(); SetTimer(g_wnd, 1, 350, NULL); } }
    else if (id == C_RESETALL) { if (ask(L"Go back to CSP's own colors? Your saved profiles are kept.", MB_YESNO | MB_ICONQUESTION) == IDYES) selectProfile(0); }
    else if (id == C_FOLDER) ShellExecuteW(g_wnd, L"open", g_dir, NULL, NULL, SW_SHOWNORMAL);
    else if (id == C_SAVE || id == IDOK) saveClicked();
    else if (id == C_DELETE) deleteClicked();
    else if (id == C_CLOSE || id == IDCANCEL) DestroyWindow(g_wnd);
}
static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE: g_wnd = h; create(); return 0;
    case WM_DRAWITEM: drawItem((DRAWITEMSTRUCT *)l); return TRUE;
    case WM_COMMAND: command(LOWORD(w), HIWORD(w)); return 0;
    case WM_HSCROLL: gridScroll((HWND)l, LOWORD(w), HIWORD(w)); return 0;
    case WM_TIMER: if (++g_flashTick > 6) { KillTimer(h, 1); g_flashId = 0; } applyAll(); return 0;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY: if (g_flashId) { g_flashId = 0; applyAll(); } g_wnd = NULL; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void openWindow(void)
{
    if (g_wnd) { ShowWindow(g_wnd, SW_RESTORE); SetForegroundWindow(g_wnd); return; }
    static ATOM a;
    if (!a) {
        WNDCLASSW c; memset(&c, 0, sizeof c);
        c.lpfnWndProc = wndProc; c.hInstance = g_inst; c.lpszClassName = L"CspCustomColors";
        c.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW); c.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        a = RegisterClassW(&c);
        g_font = CreateFontW(-sc(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    }
    RECT r = { 0, 0, sc(688), sc(552) };
    DWORD st = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    AdjustWindowRectEx(&r, st, FALSE, WS_EX_TOPMOST);
    /* no owner window: an owner on CSP's thread would tie our mouse input to CSP again */
    HWND w = CreateWindowExW(WS_EX_TOPMOST, L"CspCustomColors", APPNAME, st | WS_VISIBLE, sc(120), sc(120),
                             r.right - r.left, r.bottom - r.top, NULL, NULL, g_inst, NULL);
    char m[96]; wsprintfA(m, "Settings window: %s (error %d)", w ? "opened" : "FAILED", w ? 0 : (int)GetLastError()); logmsg(m);
    if (w) SetForegroundWindow(w);
}

/* ---- our own thread: tray icon, key polling, settings window ---- */
#define WM_TRAY (WM_APP + 1)
static NOTIFYICONDATAW g_nid;
static UINT g_taskbarMsg;

static HICON makeIcon(void)                            /* four colour squares */
{
    UINT32 px[256]; BYTE mask[32];
    static const UINT32 q[4] = { 0xFFE0678D, 0xFF5B9DFF, 0xFF6FBF73, 0xFFF0B040 };
    memset(mask, 0, sizeof mask);
    for (int i = 0; i < 256; i++) px[i] = q[(i / 16 > 7) * 2 + (i % 16 > 7)];
    return CreateIcon(g_inst, 16, 16, 1, 32, mask, (BYTE *)px);
}
static void addTray(void)
{
    char m[64];
    memset(&g_nid, 0, sizeof g_nid);
    g_nid.cbSize = sizeof g_nid; g_nid.hWnd = g_agent; g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon = makeIcon(); lstrcpyW(g_nid.szTip, L"CSP Custom Colors");
    BOOL ok = Shell_NotifyIconW(NIM_ADD, &g_nid);
    wsprintfA(m, "Tray icon: %s (error %d)", ok ? "added" : "FAILED", ok ? 0 : (int)GetLastError()); logmsg(m);
}
static BOOL tapped(int vk) { return (GetAsyncKeyState(vk) & 0x8001) != 0; }   /* down now, or since last look */
static BOOL down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
static void poll(void)
{
    static BOOL was; static int ticks; DWORD pid = 0;
    if (ticks < 1000) ticks++;
    if (ticks == 40) addTray();                        /* about 2 s after start */
    if (ticks == 100 && !GetPrivateProfileIntW(L"General", L"Welcomed", 0, g_ini)) {
        WritePrivateProfileStringW(L"General", L"Welcomed", L"1", g_ini);
        logmsg("First start: opening settings automatically"); openWindow();
    }
    BOOL f12 = tapped(VK_F12), kk = tapped('K');
    BOOL now = down(VK_CONTROL) && down(VK_SHIFT) && (f12 || (down(VK_MENU) && kk));
    if (now && !was) {
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (pid == GetCurrentProcessId()) openWindow();
    }
    was = now;
}
static LRESULT CALLBACK agentProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_TIMER) { poll(); return 0; }
    if (m == WM_OPENUI) { openWindow(); return 0; }
    if (m == WM_TRAY) { if (LOWORD(l) == WM_LBUTTONUP || LOWORD(l) == WM_RBUTTONUP) openWindow(); return 0; }
    if (m == g_taskbarMsg && m) { addTray(); return 0; }
    return DefWindowProcW(h, m, w, l);
}
static DWORD WINAPI agentThread(LPVOID x)
{
    (void)x; MSG m; WNDCLASSW c; memset(&c, 0, sizeof c);
    CoInitializeEx(NULL, 2 /* apartment threaded, for ShellExecute */);
    c.lpfnWndProc = agentProc; c.hInstance = g_inst; c.lpszClassName = L"CspCustomColorsAgent";
    RegisterClassW(&c);
    g_taskbarMsg = RegisterWindowMessageW(L"TaskbarCreated");
    g_agent = CreateWindowExW(WS_EX_TOOLWINDOW, c.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, g_inst, NULL);
    logmsg(g_agent && SetTimer(g_agent, 1, 50, NULL) ? "Own thread: running" : "Own thread: FAILED");
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (g_wnd && IsDialogMessageW(g_wnd, &m)) continue;
        TranslateMessage(&m); DispatchMessageW(&m);
    }
    return 0;
}

#include "grid.h"

/* ---- on CSP's thread ---- */
static LRESULT CALLBACK hiddenProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_APPLY) { __sync_lock_release(&g_pending); doApply(); return 0; }
    return DefWindowProcW(h, m, w, l);
}
static LRESULT CALLBACK msgHook(int n, WPARAM w, LPARAM l)
{
    MSG *m = (MSG *)l;
    if (n == HC_ACTION && (w & PM_REMOVE)) {
        if ((m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN) && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_SHIFT) < 0 &&
            (m->wParam == VK_F12 || (m->wParam == 'K' && GetKeyState(VK_MENU) < 0))) {
            m->message = WM_NULL; m->wParam = 0; m->lParam = 0;
            PostMessageW(g_agent, WM_OPENUI, 0, 0);
        } else if (m->message == WM_QUIT) Shell_NotifyIconW(NIM_DELETE, &g_nid);
    }
    return CallNextHookEx(NULL, n, w, l);
}
static void startUi(void)
{
    char m[128]; WNDCLASSW c; memset(&c, 0, sizeof c);
    c.lpfnWndProc = hiddenProc; c.hInstance = g_inst; c.lpszClassName = L"CspCustomColorsHidden";
    RegisterClassW(&c);
    g_hidden = CreateWindowExW(WS_EX_TOOLWINDOW, c.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, g_inst, NULL);
    HHOOK k = SetWindowsHookExW(WH_GETMESSAGE, msgHook, NULL, g_uiThread);
    wsprintfA(m, "Colors reached: helper window %s, hook %s", g_hidden ? "ok" : "FAILED", k ? "ok" : "FAILED");
    logmsg(m);
    logmsg(installGrid() ? "Grid: ready" : "Grid: not available in this CSP version");
    HANDLE t = CreateThread(NULL, 0, agentThread, NULL, 0, NULL);
    if (t) CloseHandle(t); else logmsg("Own thread: could not start");
}

/* ---- locating and patching ---- */
static BOOL patch(void)
{
    BYTE *base = (BYTE *)GetModuleHandleW(NULL), *t = NULL, *hit = NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt); DWORD n = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!lstrcmpA((char *)s[i].Name, ".text")) { t = base + s[i].VirtualAddress; n = s[i].Misc.VirtualSize; }
    if (!t || n < 64) { logmsg("No code section found - custom colors are off."); return FALSE; }
    static const BYTE a[] = { 0x48,0x03,0xD7,0x8B,0xCB,0xE8 }, b[] = { 0xFF,0xC3,0x48,0x83,0xC7,0x0C,0x83,0xFB };
    for (DWORD i = 0; i < n - 32; i++) {
        BYTE *p = t + i; int k;
        if (*(const UINT32 *)p != 0x8BD70348) continue;
        for (k = 0; k < 6 && p[k] == a[k]; k++); if (k < 6) continue;
        for (k = 0; k < 8 && p[10 + k] == b[k]; k++); if (k < 8) continue;
        if (p[19] != 0x7C || p[21] != 0xE8) continue;
        if (hit) { logmsg("Code pattern is ambiguous in this CSP version - custom colors are off."); return FALSE; }
        hit = p;
    }
    if (!hit) { logmsg("This CSP version is not recognised - custom colors are off."); return FALSE; }
    g_count = hit[18];
    BYTE *f = hit + 10 + *(INT32 *)(hit + 6);
    g_refresh = (RefreshUi_t)(hit + 26 + *(INT32 *)(hit + 22));
    static const BYTE pro[15] = { 0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x20,0x48,0x8B,0xFA,0x8B,0xD9 };
    BOOL ok = f > t && f < t + n && (BYTE *)g_refresh > t && (BYTE *)g_refresh < t + n && g_count > ID_MAX && g_count <= MAXC;
    for (int i = 0; ok && i < 15; i++) ok = f[i] == pro[i];
    if (!ok) { logmsg("The color code changed in this CSP version - custom colors are off."); return FALSE; }

    BYTE *tr = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); DWORD old;
    if (!tr) return FALSE;
    static const BYTE jmp[6] = { 0xFF, 0x25, 0, 0, 0, 0 };
    UINT64 back = (UINT64)(f + 15), to = (UINT64)hookSetUiColor;
    memcpy(tr, f, 15); memcpy(tr + 15, jmp, 6); memcpy(tr + 21, &back, 8);
    if (!VirtualProtect(tr, 4096, PAGE_EXECUTE_READ, &old)) return FALSE;
    g_setOrig = (SetUiColor_t)tr;
    if (!VirtualProtect(f, 15, PAGE_EXECUTE_READWRITE, &old)) { logmsg("Windows blocked the change - custom colors are off."); return FALSE; }
    memcpy(f, jmp, 6); memcpy(f + 6, &to, 8); f[14] = 0x90;
    VirtualProtect(f, 15, old, &old);
    FlushInstructionCache(GetCurrentProcess(), f, 15);
    logmsg("Build 5. OK - custom colors are hooked.");
    return TRUE;
}


BOOL WINAPI DllMain(HINSTANCE inst, DWORD why, LPVOID r)
{
    (void)r;
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    g_inst = inst; g_loadThread = GetCurrentThreadId();
    DisableThreadLibraryCalls(inst);
    WCHAR p[MAX_PATH], *nm = p;
    GetModuleFileNameW(NULL, p, MAX_PATH);
    for (WCHAR *q = p; *q; q++) if (*q == '\\') nm = q + 1;
    if (lstrcmpiW(nm, L"CLIPStudioPaint.exe")) return TRUE;   /* other tools: plain pass-through */
    DWORD n = GetEnvironmentVariableW(L"APPDATA", g_dir, MAX_PATH - 40);
    if (!n || n >= MAX_PATH - 40) return TRUE;
    lstrcatW(g_dir, L"\\CSP Custom Colors");
    CreateDirectoryW(g_dir, NULL);
    wsprintfW(g_ini, L"%s\\colors.ini", g_dir);
    wsprintfW(g_pini, L"%s\\profiles.ini", g_dir);
    for (int i = 0; i < 16; i++) g_cust[i] = RGB(255, 255, 255);
    loadSettings();
    GetPrivateProfileStringW(L"General", L"Profile", L"", g_cur, NAMELEN + 1, g_ini);
    g_dirty = GetPrivateProfileIntW(L"General", L"Unsaved", *g_cur == 0, g_ini);
    patch();
    return TRUE;
}

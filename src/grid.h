/* Grid behind the canvas.
 *
 * CSP paints its main window in tiles (up to 256x256) with StretchDIBits; the
 * area around the canvas has exactly palette colour ID_SURROUND. Grid lines are
 * drawn into a copy of each tile, only over pixels of that colour, so the picture
 * stays clean and nothing CSP owns is changed. Line colour: the background mixed
 * with the text colour, so it follows the palette. */
#define ID_SURROUND 19

typedef int (WINAPI *Stretch_t)(HDC, int, int, int, int, int, int, int, int, const void *, const BITMAPINFO *, UINT, DWORD);
static Stretch_t g_stretch;
static UINT32 *g_copy;                             /* only used on CSP's UI thread */
static SIZE_T g_copySize;                          /* in pixels */

static void copyPixels(void *d, const void *s, SIZE_T n)
{
    n *= 4;
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
}

/* The tile with grid lines, or the tile itself when nothing needs drawing.
 * Lines are placed by window position, so partial repaints join up. */
static const void *withGrid(int x, int y, int w, int h, int xs, int ys, const void *bits, const BITMAPINFOHEADER *bi)
{
    int width = bi->biWidth, height = bi->biHeight < 0 ? -bi->biHeight : bi->biHeight, step = g_gridStep;
    if (x < 0 || y < 0 || xs < 0 || ys < 0 || xs + w > width || ys + h > height) return bits;
    COLORREF k = mapColor(ID_SURROUND), line = lerpc(k, mapColor(ID_TEXT), g_gridOpacity * 10);
    UINT32 ink = (UINT32)R(line) << 16 | (UINT32)G(line) << 8 | (UINT32)B(line);
    SIZE_T size = (SIZE_T)width * height;
    BOOL copied = FALSE;

    for (int dy = 0; dy < h; dy++) {
        int row = bi->biHeight < 0 ? ys + dy : ys + h - 1 - dy;      /* positive height: bottom row first */
        SIZE_T at = (SIZE_T)row * width + xs;
        const UINT32 *p = (const UINT32 *)bits + at;
        int lineRow = (y + dy) % step == 0;
        for (int dx = lineRow ? 0 : (step - x % step) % step; dx < w; dx += lineRow ? 1 : step) {
            int r = (int)(p[dx] >> 16 & 255) - R(k), g = (int)(p[dx] >> 8 & 255) - G(k), b = (int)(p[dx] & 255) - B(k);
            if (r < -1 || r > 1 || g < -1 || g > 1 || b < -1 || b > 1) continue;
            if (!copied) {
                if (size > g_copySize) {
                    if (g_copy) VirtualFree(g_copy, 0, MEM_RELEASE);
                    g_copy = VirtualAlloc(NULL, size * 4, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
                    g_copySize = g_copy ? size : 0;
                    if (!g_copy) return bits;
                }
                copyPixels(g_copy, bits, size);
                copied = TRUE;
            }
            g_copy[at + dx] = (p[dx] & 0xFF000000u) | ink;
        }
    }
    return copied ? (const void *)g_copy : bits;
}

static int WINAPI hookStretch(HDC dc, int x, int y, int w, int h, int xs, int ys, int ws, int hs,
                              const void *bits, const BITMAPINFO *bmi, UINT usage, DWORD rop)
{
    const void *use = bits;
    if (g_grid && g_gridOpacity && g_have[ID_SURROUND] && g_have[ID_TEXT] && GetCurrentThreadId() == g_uiThread &&
        bits && bmi && bmi->bmiHeader.biBitCount == 32 && usage == DIB_RGB_COLORS && w > 0 && h > 0 && w == ws && h == hs &&
        (bmi->bmiHeader.biCompression == BI_RGB || bmi->bmiHeader.biCompression == BI_BITFIELDS))
        use = withGrid(x, y, w, h, xs, ys, bits, &bmi->bmiHeader);
    return g_stretch(dc, x, y, w, h, xs, ys, ws, hs, use, bmi, usage, rop);
}

/* Redirect one entry of the program's import table (in memory). */
static BOOL installGrid(void)
{
    BYTE *base = (BYTE *)GetModuleHandleW(NULL);
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    DWORD rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + rva); rva && d->Name; d++) {
        if (lstrcmpiA((char *)(base + d->Name), "gdi32.dll") || !d->OriginalFirstThunk) continue;
        IMAGE_THUNK_DATA64 *n = (IMAGE_THUNK_DATA64 *)(base + d->OriginalFirstThunk);
        IMAGE_THUNK_DATA64 *a = (IMAGE_THUNK_DATA64 *)(base + d->FirstThunk);
        for (; n->u1.AddressOfData; n++, a++) {
            if (IMAGE_SNAP_BY_ORDINAL64(n->u1.Ordinal)) continue;
            if (lstrcmpA((char *)((IMAGE_IMPORT_BY_NAME *)(base + n->u1.AddressOfData))->Name, "StretchDIBits")) continue;
            DWORD prot;
            if (!VirtualProtect(&a->u1.Function, sizeof(void *), PAGE_READWRITE, &prot)) return FALSE;
            g_stretch = (Stretch_t)a->u1.Function;
            a->u1.Function = (ULONGLONG)hookStretch;
            VirtualProtect(&a->u1.Function, sizeof(void *), prot, &prot);
            return TRUE;
        }
    }
    return FALSE;
}

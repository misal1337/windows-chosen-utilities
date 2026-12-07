// ---------- Windows 11 style dialog (WinUI ContentDialog layout, net-merge acrylic base) ----------
// Borderless acrylic window: title, wrapped body, optional name/size rows, then a footer band with
// two equal buttons (primary on the left). Enter activates the focused button, Esc cancels.
typedef struct {
    HDC mem, scr; HBITMAP memBmp, scrBmp; void* bits; void* scrBits; int w, h;
} Surface;

typedef struct {
    const wchar_t* title; const wchar_t* body; const DlgRow* rows; int nrows;
    const wchar_t* primary; const wchar_t* secondary;
    int focus, hot, press, result;
    BOOL done, keyboard;
    double fade;                      // contents fade in on open and out on close
    RECT btn[2];
    Surface sf;
    const DlgExtra* x;
    int caret, selA;                  // text input
    wchar_t error[200];
    RECT field;
    int itemTop, itemsShown;          // list
    RECT list;
    RECT selAll, selNone;             // checklist only
    RECT bar;                         // the list's scrollbar, when it has more rows than it shows
    int drag;                         // 0 none, 1 dragging the scrollbar thumb, 2 dragging the list itself
    int dragY, dragTop;               // where the drag started, and the first row shown then
    BOOL dragMoved;                   // a press on a row that moved scrolls instead of ticking
    int bodyTop, bodyShown, bodyFull; // scrollBody: how far the body is scrolled, and its visible and whole heights
    RECT toggleRc, toggleRc2, resetRc; // the checklist's own tick boxes and its reset button
} DlgState;

#define DLG_WIDE 560                  // the width of a dialog with a scrolling body
#define DLG_BAR  12                   // room kept right of a scrolling body for its thumb
static BOOL dlgScrolls(const DlgExtra* x) { return x && x->scrollBody; }

#define DLG_CHECK_ROWS 12             // a checklist shows this many rows and scrolls the rest

#define DLG_WIDTH   460
#define DLG_PAD     24
#define DLG_ROW     30
#define DLG_FOOTER  80
#define DLG_FIELD   36
#define DLG_ERROR   44

// the drawing helpers target the global backbuffer, so point them at this dialog while it paints
static void swapSurface(Surface* s) {
    Surface t = { g_memDC, g_scratchDC, g_memBmp, g_scratchBmp, g_bits, g_scratchBits, g_bw, g_bh };
    g_memDC = s->mem; g_scratchDC = s->scr; g_memBmp = s->memBmp; g_scratchBmp = s->scrBmp;
    g_bits = s->bits; g_scratchBits = s->scrBits; g_bw = s->w; g_bh = s->h;
    *s = t;
}

static int measureWrapped(WFont font, const wchar_t* s, int width) {
    if (!s || !*s) return 0;
    s = tr(s);
    IDWriteTextLayout* l = textLayout(font, s, -1, (float)width, 100000.0f);
    if (!l) return 0;
    DWRITE_TEXT_METRICS m; memset(&m, 0, sizeof(m));
    l->lpVtbl->GetMetrics(l, &m);
    comRelease(l);
    return (int)ceil(m.height);
}

static int dlgToggleRows(const DlgExtra* x);
// Room the text input or list takes, for a list showing all its items.
static int dlgExtraHeight(const DlgExtra* x) {
    if (!x) return 0;
    if (x->input) return dp(14) + dp(DLG_FIELD) + dp(DLG_ERROR);
    if (x->checks) return dp(14) + dlgToggleRows(x) + dp(DLG_ROW) + dp(DLG_ROW) * min(x->nItems, DLG_CHECK_ROWS) + dp(8);
    return x->nItems ? dp(14) + dp(DLG_ROW) * x->nItems + dp(8) : 0;
}

static int dlgCheckedCount(const DlgExtra* x) {
    int on = 0;
    for (int i = 0; i < x->nItems; i++) if (x->checks[i]) on++;
    return on;
}
// Ticks or unticks a row; with a limit, one more than it allows is refused and the count line says why
static void dlgToggleItem(HWND h, DlgState* d, int i) {
    if (i < 0 || i >= d->x->nItems) return;
    if (!d->x->checks[i] && d->x->maxChecks > 0 && dlgCheckedCount(d->x) >= d->x->maxChecks) {
        swprintf(d->error, 200, L"Only %d can be ticked. Untick one first.", d->x->maxChecks);
    } else { d->x->checks[i] = !d->x->checks[i]; d->error[0] = 0; }
    InvalidateRect(h, NULL, FALSE);
}
// The checklist's own tick box, above the count row
static int dlgToggleRows(const DlgExtra* x) {
    int n = (x->toggle ? 1 : 0) + (x->toggle2 ? 1 : 0);
    return n ? n * (dp(DLG_ROW) + dp(2)) + dp(4) : 0;
}
static void dlgPaintToggle(DlgState* d, RECT* rc, const wchar_t* text, BOOL on, int left, int right, int y) {
    (void)d;
    *rc = (RECT){ left, y, right, y + dp(DLG_ROW) };
    drawCheckbox(left + dp(10), y + dp(DLG_ROW) / 2, dp(16), on ? 1.0 : 0.0, TRUE);
    RECT t = { left + dp(28), y, right, y + dp(DLG_ROW) };
    drawText(g_fBody, text, t, textRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}
// With a limit: how many are ticked (or why a tick was refused), and the reset button at the right
static void dlgPaintCountRow(DlgState* d, int left, int right, int y) {
    SetRectEmpty(&d->resetRc);
    int rr = right;
    if (d->x->resetText) {
        int w = textWidth(g_fSmall, d->x->resetText) + dp(20);
        d->resetRc = (RECT){ right - w, y, right, y + dp(DLG_ROW) - dp(4) };
        RECT b = d->resetRc;
        Col f = buttonFillCol(), sep = sepCol();
        fillRoundRect(b.left, b.top, b.right, b.bottom, dp(4), f.r, f.g, f.b, f.a);
        strokeRoundRect(b.left, b.top, b.right, b.bottom, dp(4), dp(1), sep.r, sep.g, sep.b, sep.a * (g_dark ? 1.0 : 1.6));
        drawText(g_fSmall, d->x->resetText, b, textRGB(), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        rr = b.left - dp(8);
    }
    wchar_t count[80];
    if (!d->error[0]) swprintf(count, 80, L"%d of %d ticked", dlgCheckedCount(d->x), d->x->maxChecks);
    RECT c = { left, y, rr, y + dp(DLG_ROW) - dp(4) };
    drawText(g_fSmall, d->error[0] ? d->error : count, c, d->error[0] ? (g_dark ? RGB(255, 153, 164) : RGB(196, 43, 28)) : mutedRGB(),
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}
// Which arrow of a reorderable row is at (x, y): -1 up, 1 down, 0 none; *item gets the row
static int dlgItemAt(DlgState* d, int x, int y);
static int dlgArrowAt(DlgState* d, int x, int y, int* item) {
    if (!d->x || !d->x->reorder) return 0;
    int i = dlgItemAt(d, x, y);
    if (i < 0 || x < d->list.right - dp(68) || x > d->list.right - dp(6)) return 0;
    *item = i;
    return x < d->list.right - dp(37) ? -1 : 1;
}
// The size control left of the arrows: -1 on "-", 1 on "+", 0 elsewhere; *item gets the row
#define DLG_SIZE_R (d->x->reorder ? 76 : 8)        // its right edge, in from the list's right
static int dlgSizeAt(DlgState* d, int x, int y, int* item) {
    if (!d->x || !d->x->sizes) return 0;
    int i = dlgItemAt(d, x, y);
    int r = d->list.right - dp(DLG_SIZE_R);
    if (i < 0 || x < r - dp(96) || x > r) return 0;
    *item = i;
    if (x < r - dp(64)) return -1;
    if (x > r - dp(32)) return 1;
    return 0;
}
// The colour swatch left of the size control: TRUE on it, *item gets the row
#define DLG_COLOR_W 34                              // the swatch's slot, in from the size control's left edge
static BOOL dlgColorAt(DlgState* d, int x, int y, int* item) {
    if (!d->x || !d->x->sizes || !d->x->colors) return FALSE;
    int i = dlgItemAt(d, x, y);
    int r = d->list.right - dp(DLG_SIZE_R) - dp(96) - dp(6);
    if (i < 0 || x < r - dp(DLG_COLOR_W - 6) || x > r) return FALSE;
    *item = i;
    return TRUE;
}
// Windows' colour picker for row i, its custom colours kept for this run of the app
static void dlgPickColor(HWND h, DlgState* d, int i) {
    static COLORREF custom[16] = { RGB(255,255,255), RGB(255,255,128), RGB(128,255,255), RGB(255,128,192),
                                   RGB(255,77,107), RGB(128,255,128), RGB(255,192,64), RGB(160,160,255) };
    CHOOSECOLORW cc = { sizeof(cc) };
    cc.hwndOwner = h; cc.rgbResult = d->x->colors[i]; cc.lpCustColors = custom;
    cc.Flags = CC_RGBINIT | CC_FULLOPEN | CC_ANYCOLOR;
    if (ChooseColorW(&cc)) d->x->colors[i] = cc.rgbResult;
    *d->x->pick = i;
    InvalidateRect(h, NULL, FALSE);
}
static void dlgMoveRow(HWND h, DlgState* d, int i, int dir) {
    int j = i + dir;
    if (j < 0 || j >= d->x->nItems) return;
    const wchar_t** it = (const wchar_t**)d->x->items;
    const wchar_t* ts = it[i]; it[i] = it[j]; it[j] = ts;
    BOOL tc = d->x->checks[i]; d->x->checks[i] = d->x->checks[j]; d->x->checks[j] = tc;
    if (d->x->order) { int to = d->x->order[i]; d->x->order[i] = d->x->order[j]; d->x->order[j] = to; }
    if (d->x->sizes) { int ts2 = d->x->sizes[i]; d->x->sizes[i] = d->x->sizes[j]; d->x->sizes[j] = ts2; }
    if (d->x->colors) { COLORREF c = d->x->colors[i]; d->x->colors[i] = d->x->colors[j]; d->x->colors[j] = c; }
    *d->x->pick = j;
    InvalidateRect(h, NULL, FALSE);
}

// Select all and Select none, above a checklist
static void dlgPaintSelectRow(DlgState* d, int left, int y) {
    int n = d->x->nItems, on = 0;
    for (int i = 0; i < n; i++) if (d->x->checks[i]) on++;
    int w1 = textWidth(g_fSmall, L"Select all") + dp(16), w2 = textWidth(g_fSmall, L"Select none") + dp(16);
    d->selAll = (RECT){ left, y, left + w1, y + dp(DLG_ROW) - dp(4) };
    d->selNone = (RECT){ left + w1 + dp(6), y, left + w1 + dp(6) + w2, y + dp(DLG_ROW) - dp(4) };
    Col f = buttonFillCol(), sep = sepCol();
    RECT* rs[2] = { &d->selAll, &d->selNone };
    const wchar_t* ts[2] = { L"Select all", L"Select none" };
    for (int i = 0; i < 2; i++) {
        RECT b = *rs[i];
        fillRoundRect(b.left, b.top, b.right, b.bottom, dp(4), f.r, f.g, f.b, f.a);
        strokeRoundRect(b.left, b.top, b.right, b.bottom, dp(4), dp(1), sep.r, sep.g, sep.b, sep.a * (g_dark ? 1.0 : 1.6));
        drawText(g_fSmall, ts[i], b, textRGB(), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    wchar_t count[48]; swprintf(count, 48, L"%d of %d", on, n);
    RECT c = { d->selNone.right + dp(8), y, d->selNone.right + dp(200), y + dp(DLG_ROW) - dp(4) };
    drawText(g_fSmall, count, c, mutedRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

static void dlgPaintInput(DlgState* d, int left, int right, int y) {
    RECT rc = { left, y, right, y + dp(DLG_FIELD) };
    d->field = rc;
    Col f = g_dark ? (Col){ 255,255,255,0.08 } : (Col){ 255,255,255,0.85 }, s = sepCol();
    fillRoundRect(rc.left, rc.top, rc.right, rc.bottom, dp(4), f.r, f.g, f.b, f.a);
    strokeRoundRect(rc.left, rc.top, rc.right, rc.bottom, dp(4), dp(1), s.r, s.g, s.b, s.a * (g_dark ? 1.0 : 1.6));
    fillAccentRect(rc.left + dp(2), rc.bottom - dp(2), rc.right - dp(2), rc.bottom, 1.0);

    RECT in = { rc.left + dp(10), rc.top, rc.right - dp(10), rc.bottom };
    const wchar_t* t = d->x->input;
    if (d->selA != d->caret) {
        int a = min(d->selA, d->caret), b = max(d->selA, d->caret);
        fillAccentRect(in.left + textWidthN(g_fBody, t, a), rc.top + dp(7), in.left + textWidthN(g_fBody, t, b), rc.bottom - dp(7), 0.45);
    }
    g_trOff = TRUE;      // what's typed
    drawText(g_fBody, t, in, textRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    g_trOff = FALSE;
    int cx = in.left + textWidthN(g_fBody, t, d->caret);
    Col c = textCol();
    fillRect(cx, rc.top + dp(8), cx + max(1, dp(1)), rc.bottom - dp(8), c.r, c.g, c.b, c.a);

    if (d->error[0]) {
        RECT re = { left, rc.bottom + dp(6), right, rc.bottom + dp(DLG_ERROR) };
        drawText(g_fSmall, d->error, re, g_dark ? RGB(255, 153, 164) : RGB(196, 43, 28), DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    }
}

static void dlgPaintList(DlgState* d, int left, int right, int y, int bottom) {
    int rowH = dp(DLG_ROW), n = d->x->nItems;
    d->itemsShown = (bottom - y - dp(8)) / rowH;
    if (d->itemsShown < 1) d->itemsShown = 1;
    if (d->itemsShown > n) d->itemsShown = n;
    if (d->itemTop > n - d->itemsShown) d->itemTop = n - d->itemsShown;
    if (d->itemTop < 0) d->itemTop = 0;
    int pick = *d->x->pick;
    RECT rc = { left, y, right, y + rowH * d->itemsShown + dp(8) };
    d->list = rc;
    Col s = g_dark ? (Col){ 255,255,255, 0.05 } : (Col){ 255,255,255, 0.60 };
    fillRoundRect(rc.left, rc.top, rc.right, rc.bottom, dp(4), s.r, s.g, s.b, s.a);
    for (int i = 0; i < d->itemsShown; i++) {
        int idx = d->itemTop + i, ry = rc.top + dp(4) + i * rowH;
        if (idx == pick) {
            Col h = hoverCol();
            fillRoundRect(rc.left + dp(4), ry + dp(1), rc.right - dp(4), ry + rowH - dp(1), dp(4), h.r, h.g, h.b, h.a * 2.4);
            fillAccent(rc.left + dp(4), ry + dp(7), rc.left + dp(7), ry + rowH - dp(7), dp(1.5), 1.0);
        }
        int tl = rc.left + dp(14);
        if (d->x->checks) {
            drawCheckbox(rc.left + dp(24), ry + rowH / 2, dp(16), d->x->checks[idx] ? 1.0 : 0.0, TRUE);
            tl = rc.left + dp(42);
        }
        RECT t = { tl, ry, rc.right - dp(d->x->reorder ? 76 : 12) - (d->x->sizes ? dp(104) : 0) - (d->x->sizes && d->x->colors ? dp(DLG_COLOR_W) : 0), ry + rowH };
        if (d->x->sizes) {               // "-  20  +", right-aligned before the arrows
            int r = rc.right - dp(DLG_SIZE_R), cy = ry + rowH / 2, v = d->x->sizes[idx];
            Col f = buttonFillCol(), sep = sepCol();
            if (d->x->colors) {          // the reading's colour, as a swatch
                int sr = r - dp(96) - dp(6), sl = sr - dp(DLG_COLOR_W - 6);
                COLORREF c = d->x->colors[idx];
                fillRoundRect(sl, cy - dp(11), sr, cy + dp(11), dp(4), GetRValue(c), GetGValue(c), GetBValue(c), 1.0);
                strokeRoundRect(sl, cy - dp(11), sr, cy + dp(11), dp(4), dp(1), sep.r, sep.g, sep.b, sep.a * (g_dark ? 1.6 : 2.4));
            }
            for (int b = 0; b < 2; b++) {
                int bl = b ? r - dp(30) : r - dp(96), br = bl + dp(28);
                fillRoundRect(bl, cy - dp(11), br, cy + dp(11), dp(4), f.r, f.g, f.b, f.a);
                strokeRoundRect(bl, cy - dp(11), br, cy + dp(11), dp(4), dp(1), sep.r, sep.g, sep.b, sep.a * (g_dark ? 1.0 : 1.6));
                BOOL can = b ? v < d->x->sizeMax : v > d->x->sizeMin;
                drawGlyph(g_fIcon, b ? 0xE710 : 0xE738, (bl + br) / 2, cy, can ? textRGB() : mutedRGB());   // + and -
            }
            wchar_t num[8]; swprintf(num, 8, L"%d", v);
            RECT nr = { r - dp(66), ry, r - dp(32), ry + rowH };
            drawText(g_fSmall, num, nr, textRGB(), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        BOOL dim = d->x->maxChecks > 0 && !d->x->checks[idx] && dlgCheckedCount(d->x) >= d->x->maxChecks;
        drawText(g_fSmall, d->x->items[idx], t, dim ? mutedRGB() : textRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (d->x->reorder) {             // up and down arrows; the first row can't go up, the last can't go down
            int cy = ry + rowH / 2;
            drawGlyph(g_fIcon, 0xE70E, rc.right - dp(52), cy, idx > 0 ? textRGB() : mutedRGB());
            drawGlyph(g_fIcon, 0xE70D, rc.right - dp(22), cy, idx < n - 1 ? textRGB() : mutedRGB());
        }
    }
    SetRectEmpty(&d->bar);
    if (d->itemsShown < n) {               // where the visible part is in the whole list; it can be dragged
        int track = rc.bottom - rc.top - dp(8), th = max(dp(24), track * d->itemsShown / n);
        int ty = rc.top + dp(4) + (track - th) * d->itemTop / (n - d->itemsShown);
        d->bar = (RECT){ rc.right - dp(14), rc.top, rc.right, rc.bottom };
        Col c = textCol();
        BOOL wide = d->drag == 1;
        fillRoundRect(rc.right - dp(wide ? 8 : 6), ty, rc.right - dp(2), ty + th, dp(2), c.r, c.g, c.b, wide ? 0.6 : 0.4);
    }
}

// The first row shown for a scrollbar thumb whose top is at y
static int dlgTopForBar(DlgState* d, int y) {
    int n = d->x->nItems, shown = d->itemsShown;
    if (shown >= n) return 0;
    int track = d->list.bottom - d->list.top - dp(8), th = max(dp(24), track * shown / n);
    int span = track - th;
    if (span <= 0) return 0;
    int top = (int)((long long)(y - th / 2 - d->list.top - dp(4)) * (n - shown) / span + 0.5);   // the thumb centred on y
    return max(0, min(n - shown, top));
}

static void dlgPaint(HWND h, DlgState* d, HDC hdc) {
    RECT rc; GetClientRect(h, &rc);
    int W = rc.right, H = rc.bottom, pad = dp(DLG_PAD);
    swapSurface(&d->sf);
    resizeBackbuffer(W, H);
    memset(g_bits, 0, (size_t)g_bw * g_bh * 4);
    g_needFrame = FALSE;
    g_alphaMul = d->fade;

    if (g_dark) fillRect(0, 0, W, H, 32, 32, 32, 0.745);
    else        fillRect(0, 0, W, H, 243, 243, 243, 0.825);

    int footTop = H - dp(DLG_FOOTER);
    int y = pad;
    RECT rt = { pad, y, W - pad, y + dp(28) };
    drawText(g_fTitle, d->title, rt, textRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    y += dp(28) + dp(12);

    int inner = W - pad * 2;
    int textW = dlgScrolls(d->x) ? inner - dp(DLG_BAR) : inner;
    int bodyH = measureWrapped(g_fBody, d->body, textW), bodyFull = bodyH;
    int rowsH = d->nrows ? dp(DLG_ROW) * d->nrows + dp(8) : 0;
    int maxBody = footTop - y - (rowsH ? rowsH + dp(16) : 0) - dp(16);
    if (d->x && d->x->input) maxBody -= dlgExtraHeight(d->x);
    else if (d->x && d->x->nItems) maxBody -= dp(14) + dp(DLG_ROW) * (d->x->checks ? 2 : 1) + dp(8) + dlgToggleRows(d->x);
    if (bodyH > maxBody) bodyH = maxBody;
    d->bodyShown = bodyH; d->bodyFull = bodyFull;
    if (dlgScrolls(d->x) && bodyFull > bodyH && bodyH > 0) {
        int maxTop = bodyFull - bodyH;
        if (d->bodyTop > maxTop) d->bodyTop = maxTop;
        if (d->bodyTop < 0) d->bodyTop = 0;
        RECT keep = g_textClip; BOOL keepOn = g_textClipOn;
        g_textClip = (RECT){ pad, y, pad + textW, y + bodyH }; g_textClipOn = TRUE;
        RECT rs = { pad, y - d->bodyTop, pad + textW, y - d->bodyTop + bodyFull };
        drawText(g_fBody, d->body, rs, textRGB(), DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        g_textClip = keep; g_textClipOn = keepOn;
        int th = max(dp(24), (int)((long long)bodyH * bodyH / bodyFull));   // where the visible part is in the whole text
        int ty = y + (int)((long long)(bodyH - th) * d->bodyTop / maxTop);
        Col c = textCol();
        fillRoundRect(W - pad - dp(4), ty, W - pad, ty + th, dp(2), c.r, c.g, c.b, 0.4);
    } else {
        RECT rb = { pad, y, pad + textW, y + bodyH };
        drawText(g_fBody, d->body, rb, textRGB(), DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    }
    y += bodyH;

    if (d->nrows) {
        y += dp(16);
        Col s = g_dark ? (Col){ 255,255,255, 0.05 } : (Col){ 255,255,255, 0.60 };
        fillRoundRect(pad, y, W - pad, y + rowsH, dp(4), s.r, s.g, s.b, s.a);
        int ry = y + dp(4);
        for (int i = 0; i < d->nrows; i++, ry += dp(DLG_ROW)) {
            RECT l = { pad + dp(12), ry, W - pad - dp(112), ry + dp(DLG_ROW) };
            RECT r = { W - pad - dp(110), ry, W - pad - dp(12), ry + dp(DLG_ROW) };
            drawText(g_fBody, d->rows[i].left, l, textRGB(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            drawText(g_fBody, d->rows[i].right, r, mutedRGB(), DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }

    if (d->x && d->x->input) dlgPaintInput(d, pad, W - pad, y + dp(14));
    else if (d->x && d->x->checks) {
        int cy = y + dp(14);
        if (d->x->toggle) { dlgPaintToggle(d, &d->toggleRc, d->x->toggleText, *d->x->toggle, pad, W - pad, cy); cy += dp(DLG_ROW) + dp(2); }
        if (d->x->toggle2) { dlgPaintToggle(d, &d->toggleRc2, d->x->toggleText2, *d->x->toggle2, pad, W - pad, cy); cy += dp(DLG_ROW) + dp(2); }
        if (d->x->toggle || d->x->toggle2) cy += dp(4);
        if (d->x->maxChecks > 0) dlgPaintCountRow(d, pad, W - pad, cy);
        else dlgPaintSelectRow(d, pad, cy);
        dlgPaintList(d, pad, W - pad, cy + dp(DLG_ROW), footTop - dp(8));
    }
    else if (d->x && d->x->nItems) dlgPaintList(d, pad, W - pad, y + dp(14), footTop - dp(8));

    // footer band and buttons
    if (g_dark) fillRect(0, footTop, W, H, 0, 0, 0, 0.14);
    else        fillRect(0, footTop, W, H, 0, 0, 0, 0.03);
    Col sep = sepCol();
    fillRect(0, footTop, W, footTop + 1, sep.r, sep.g, sep.b, sep.a);

    int gap = dp(8), bh = dp(32), bw = (inner - gap) / 2, by = footTop + (dp(DLG_FOOTER) - bh) / 2;
    if (d->secondary) {
        d->btn[0] = (RECT){ pad, by, pad + bw, by + bh };
        d->btn[1] = (RECT){ W - pad - bw, by, W - pad, by + bh };
    } else {
        d->btn[0] = (RECT){ W - pad - bw, by, W - pad, by + bh };
        SetRectEmpty(&d->btn[1]);
    }
    for (int i = 0; i < (d->secondary ? 2 : 1); i++) {
        RECT b = d->btn[i];
        BOOL pressed = (d->press == i && d->hot == i);
        double bv = anim(ANIM_DLG + i, d->hot == i);
        if (i == 0) {
            fillAccent(b.left, b.top, b.right, b.bottom, dp(4), 1.0);
            if (bv > 0) fillRoundRect(b.left, b.top, b.right, b.bottom, dp(4), 255, 255, 255, (pressed ? 0.02 : 0.10) * bv);
        } else {
            Col f = buttonFillCol();
            fillRoundRect(b.left, b.top, b.right, b.bottom, dp(4), f.r, f.g, f.b, f.a);
            fillHover(b.left, b.top, b.right, b.bottom, dp(4), (pressed ? 0.8 : 2) * bv);
            strokeRoundRect(b.left, b.top, b.right, b.bottom, dp(4), dp(1), sep.r, sep.g, sep.b, sep.a * (g_dark ? 1.0 : 1.6));
        }
        if (d->keyboard && d->focus == i) {
            Col t = textCol();
            strokeRoundRect(b.left - dp(2), b.top - dp(2), b.right + dp(2), b.bottom + dp(2), dp(6), dp(2), t.r, t.g, t.b, t.a);
        }
        drawText(g_fBody, i == 0 ? d->primary : d->secondary, b, i == 0 ? RGB(255,255,255) : textRGB(),
                 DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    g_alphaMul = 1.0;
    BitBlt(hdc, 0, 0, W, H, g_memDC, 0, 0, SRCCOPY);
    swapSurface(&d->sf);
    if (g_needFrame) SetTimer(h, 1, 16, NULL); else KillTimer(h, 1);
}

static int dlgHitButton(DlgState* d, int x, int y) {
    POINT p = { x, y };
    if (PtInRect(&d->btn[0], p)) return 0;
    if (d->secondary && PtInRect(&d->btn[1], p)) return 1;
    return -1;
}

static void dlgFinish(HWND h, DlgState* d, int result) {
    if (result && d->x && d->x->check && !d->x->check(d->x->input, d->error, 200)) {
        d->selA = 0; d->caret = (int)wcslen(d->x->input);      // ready to be typed over
        InvalidateRect(h, NULL, FALSE);
        return;
    }
    d->result = result; d->done = TRUE;
}

// Replaces the selection with n characters of s.
static void dlgInsert(HWND h, DlgState* d, const wchar_t* s, int n) {
    wchar_t* t = d->x->input;
    int a = min(d->selA, d->caret), b = max(d->selA, d->caret), len = (int)wcslen(t);
    if (n > d->x->inputCch - 1 - (len - (b - a))) n = d->x->inputCch - 1 - (len - (b - a));
    if (n < 0) n = 0;
    memmove(t + a + n, t + b, (len - b + 1) * sizeof(wchar_t));
    memcpy(t + a, s, n * sizeof(wchar_t));
    d->caret = d->selA = a + n;
    d->error[0] = 0;
    InvalidateRect(h, NULL, FALSE);
}

static void dlgPaste(HWND h, DlgState* d) {
    if (!OpenClipboard(h)) return;
    HANDLE c = GetClipboardData(CF_UNICODETEXT);
    const wchar_t* p = c ? (const wchar_t*)GlobalLock(c) : NULL;
    if (p) {
        int n = 0;
        while (p[n] && p[n] != L'\r' && p[n] != L'\n') n++;     // one line
        dlgInsert(h, d, p, n);
        GlobalUnlock(c);
    }
    CloseClipboard();
}

// TRUE if the text input used this key.
static BOOL dlgEditKey(HWND h, DlgState* d, WPARAM key) {
    int len = (int)wcslen(d->x->input);
    BOOL shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0;
    int to = d->caret;
    switch (key) {
    case VK_LEFT:  to = d->selA != d->caret && !shift ? min(d->selA, d->caret) : max(0, d->caret - 1); break;
    case VK_RIGHT: to = d->selA != d->caret && !shift ? max(d->selA, d->caret) : min(len, d->caret + 1); break;
    case VK_HOME:  to = 0; break;
    case VK_END:   to = len; break;
    case VK_BACK:
    case VK_DELETE:
        if (d->selA == d->caret) {
            if (key == VK_BACK && d->caret > 0) d->selA = d->caret - 1;
            else if (key == VK_DELETE && d->caret < len) d->selA = d->caret + 1;
            else return TRUE;
        }
        dlgInsert(h, d, L"", 0);
        return TRUE;
    case 'A': if (!ctrl) return FALSE; d->selA = 0; d->caret = len; InvalidateRect(h, NULL, FALSE); return TRUE;
    case 'V': if (!ctrl) return FALSE; dlgPaste(h, d); return TRUE;
    default: return FALSE;
    }
    d->caret = to;
    if (!shift) d->selA = to;
    InvalidateRect(h, NULL, FALSE);
    return TRUE;
}

static int dlgItemAt(DlgState* d, int x, int y) {
    POINT p = { x, y };
    if (!d->x || !d->x->nItems || !PtInRect(&d->list, p)) return -1;
    int i = (y - d->list.top - dp(4)) / dp(DLG_ROW);
    if (i < 0 || i >= d->itemsShown) return -1;
    return d->itemTop + i;
}

static void dlgMovePick(HWND h, DlgState* d, int to) {
    if (to < 0) to = 0;
    if (to >= d->x->nItems) to = d->x->nItems - 1;
    *d->x->pick = to;
    if (to < d->itemTop) d->itemTop = to;
    else if (d->itemsShown && to >= d->itemTop + d->itemsShown) d->itemTop = to - d->itemsShown + 1;
    InvalidateRect(h, NULL, FALSE);
}

static LRESULT CALLBACK DlgProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    DlgState* d = (DlgState*)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (m) {
    case WM_NCCREATE:
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
        break;
    case WM_NCCALCSIZE:
        if (w) return 0;              // no title bar: the client area fills the rounded frame
        break;
    case WM_NCHITTEST: {              // drag the dialog anywhere except on its buttons
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(h, &p);
        if (d && (PtInRect(&d->field, p) || PtInRect(&d->list, p) || PtInRect(&d->selAll, p) || PtInRect(&d->selNone, p) ||
                  PtInRect(&d->toggleRc, p) || PtInRect(&d->toggleRc2, p) || PtInRect(&d->resetRc, p))) return HTCLIENT;
        return (d && dlgHitButton(d, p.x, p.y) != -1) ? HTCLIENT : HTCAPTION;
    }
    case WM_SETCURSOR:
        if (d && d->x && d->x->input && LOWORD(l) == HTCLIENT) {
            POINT p; GetCursorPos(&p); ScreenToClient(h, &p);
            if (PtInRect(&d->field, p)) { SetCursor(LoadCursor(NULL, IDC_IBEAM)); return TRUE; }
        }
        break;
    case WM_CHAR:
        if (d && d->x && d->x->input && w >= 32 && w != 127) {
            wchar_t c = (wchar_t)w;
            dlgInsert(h, d, &c, 1);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (d && dlgScrolls(d->x)) {
            d->bodyTop -= GET_WHEEL_DELTA_WPARAM(w) * dp(60) / WHEEL_DELTA;   // the painter keeps it in range
            InvalidateRect(h, NULL, FALSE);
        } else if (d && d->x && d->x->nItems) {
            d->itemTop += GET_WHEEL_DELTA_WPARAM(w) > 0 ? -1 : 1;       // the painter keeps it in range
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_TIMER:
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC hdc = BeginPaint(h, &ps);
        dlgPaint(h, d, hdc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (d->drag) {
            int y = GET_Y_LPARAM(l), top = d->itemTop;
            if (d->drag == 1) top = dlgTopForBar(d, y);
            else {
                int dy = y - d->dragY;
                if (abs(dy) > dp(4)) d->dragMoved = TRUE;
                if (d->dragMoved) top = d->dragTop - dy / dp(DLG_ROW);
            }
            if (top != d->itemTop) { d->itemTop = top; InvalidateRect(h, NULL, FALSE); }    // the painter keeps it in range
            return 0;
        }
        int hot = dlgHitButton(d, GET_X_LPARAM(l), GET_Y_LPARAM(l));
        if (hot != d->hot) { d->hot = hot; InvalidateRect(h, NULL, FALSE); }
        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, h, 0 };
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        d->hot = -1; InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_CAPTURECHANGED:
        if (d && d->drag) { d->drag = 0; InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_LBUTTONDOWN: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        if (d->x && d->x->input && PtInRect(&d->field, p)) {     // put the caret at the nearest character
            const wchar_t* t = d->x->input;
            int at = 0, len = (int)wcslen(t), px = p.x - d->field.left - dp(10);
            while (at < len && textWidthN(g_fBody, t, at + 1) <= px + dp(3)) at++;
            d->caret = d->selA = at;
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        if (d->x && d->x->toggle && PtInRect(&d->toggleRc, p)) {
            *d->x->toggle = !*d->x->toggle;
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        if (d->x && d->x->toggle2 && PtInRect(&d->toggleRc2, p)) {
            *d->x->toggle2 = !*d->x->toggle2;
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        if (d->x && d->x->resetText && PtInRect(&d->resetRc, p)) { d->result = 2; d->done = TRUE; return 0; }
        {
            int row = -1, dir = dlgArrowAt(d, p.x, p.y, &row);
            if (dir) { dlgMoveRow(h, d, row, dir); return 0; }
            if (dlgColorAt(d, p.x, p.y, &row)) { dlgPickColor(h, d, row); return 0; }
            int sz = dlgSizeAt(d, p.x, p.y, &row);
            if (sz) {
                int v = d->x->sizes[row] + sz;
                if (v >= d->x->sizeMin && v <= d->x->sizeMax) d->x->sizes[row] = v;
                *d->x->pick = row;
                InvalidateRect(h, NULL, FALSE);
                return 0;
            }
            if (d->x && d->x->sizes && dlgItemAt(d, p.x, p.y) >= 0 &&
                p.x >= d->list.right - dp(DLG_SIZE_R) - dp(96) && p.x <= d->list.right - dp(DLG_SIZE_R)) return 0;   // the number itself
        }
        if (d->x && d->x->checks && (PtInRect(&d->selAll, p) || PtInRect(&d->selNone, p))) {
            BOOL on = PtInRect(&d->selAll, p);
            for (int i = 0; i < d->x->nItems; i++) d->x->checks[i] = on;
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        if (d->x && d->x->nItems && PtInRect(&d->bar, p)) {      // the scrollbar: jump there, then follow the mouse
            d->drag = 1;
            d->itemTop = dlgTopForBar(d, p.y);
            SetCapture(h);
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        int item = dlgItemAt(d, p.x, p.y);
        if (item >= 0) {                  // a row: dragging scrolls the list; a click without moving picks or ticks it
            d->drag = 2; d->dragY = p.y; d->dragTop = d->itemTop; d->dragMoved = FALSE;
            SetCapture(h);
            if (!d->x->checks) dlgMovePick(h, d, item);
            return 0;
        }
        d->press = dlgHitButton(d, GET_X_LPARAM(l), GET_Y_LPARAM(l));
        SetCapture(h);
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (d->drag) {
            if (d->drag == 2 && !d->dragMoved && d->x->checks) {
                int item = dlgItemAt(d, GET_X_LPARAM(l), GET_Y_LPARAM(l));
                if (item >= 0) { dlgToggleItem(h, d, item); dlgMovePick(h, d, item); }
            }
            d->drag = 0;
            ReleaseCapture();
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        int b = dlgHitButton(d, GET_X_LPARAM(l), GET_Y_LPARAM(l));
        ReleaseCapture();
        if (b != -1 && b == d->press) dlgFinish(h, d, b == 0);
        d->press = -1;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_KEYDOWN:
        if (d->x && d->x->input && dlgEditKey(h, d, w)) return 0;
        if (dlgScrolls(d->x) && (w == VK_UP || w == VK_DOWN || w == VK_PRIOR || w == VK_NEXT || w == VK_HOME || w == VK_END)) {
            int page = max(dp(40), d->bodyShown - dp(40));
            if (w == VK_UP) d->bodyTop -= dp(40);
            else if (w == VK_DOWN) d->bodyTop += dp(40);
            else if (w == VK_PRIOR) d->bodyTop -= page;
            else if (w == VK_NEXT) d->bodyTop += page;
            else if (w == VK_HOME) d->bodyTop = 0;
            else d->bodyTop = d->bodyFull;
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        if (d->x && d->x->nItems && (w == VK_UP || w == VK_DOWN)) {
            dlgMovePick(h, d, *d->x->pick + (w == VK_UP ? -1 : 1));
            return 0;
        }
        if (d->x && d->x->checks && w == VK_SPACE) {          // Space ticks the row, Enter still confirms
            dlgToggleItem(h, d, *d->x->pick);
            return 0;
        }
        if (w == VK_RETURN || (w == VK_SPACE && !(d->x && d->x->input))) dlgFinish(h, d, d->focus == 0);
        else if (w == VK_ESCAPE) { d->result = 0; d->done = TRUE; }
        else if ((w == VK_TAB || w == VK_LEFT || w == VK_RIGHT) && d->secondary) {
            d->focus = !d->focus; d->keyboard = TRUE; InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    case WM_SYSKEYDOWN:               // no system menu (it would draw a caption button), so handle Alt+F4
        if (w == VK_F4) { d->result = 0; d->done = TRUE; return 0; }
        break;
    case WM_CLOSE:
        d->result = 0; d->done = TRUE;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static int showDialogEx(HWND owner, const wchar_t* title, const wchar_t* body,
                        const DlgRow* rows, int nrows,
                        const wchar_t* primary, const wchar_t* secondary, int focusBtn, const DlgExtra* extra) {
    static BOOL registered = FALSE;
    if (!registered) {
        WNDCLASSW wc = {0};
        wc.lpfnWndProc = DlgProc;
        wc.hInstance = g_inst;
        wc.lpszClassName = L"WCU_Dialog";
        wc.hIcon = LoadIconW(g_inst, MAKEINTRESOURCEW(1));
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClassW(&wc);
        registered = TRUE;
    }
    DlgState d = {0};
    d.title = title; d.body = body; d.rows = rows; d.nrows = nrows;
    d.primary = primary; d.secondary = secondary;
    d.focus = secondary ? focusBtn : 0; d.hot = -1; d.press = -1;
    d.x = extra;
    if (extra && extra->input) d.caret = (int)wcslen(extra->input);    // starts with it all selected
    if (extra && extra->nItems) d.itemTop = *extra->pick;              // the painter pulls this back into range

    // size to the content, clamped to the screen (the footer stays reachable, long bodies clip)
    int W = dp(dlgScrolls(extra) || (extra && extra->sizes) ? DLG_WIDE : DLG_WIDTH), pad = dp(DLG_PAD);
    int H = pad + dp(28) + dp(12) + measureWrapped(g_fBody, body, W - pad * 2 - (dlgScrolls(extra) ? dp(DLG_BAR) : 0))
          + (nrows ? dp(16) + dp(DLG_ROW) * nrows + dp(8) : 0) + dlgExtraHeight(extra) + dp(24) + dp(DLG_FOOTER);
    // A minimized window is at -32000,-32000: the dialog would open off the screen with the window disabled behind
    // it, so the app looks hung.
    if (owner && IsIconic(owner)) ShowWindow(owner, SW_RESTORE);
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    MONITORINFO mi = { sizeof(mi) };
    if (owner && GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi)) wa = mi.rcWork;
    RECT cr = wa;
    if (owner && !IsIconic(owner)) GetWindowRect(owner, &cr);
    if (H > (wa.bottom - wa.top) - dp(48)) H = (wa.bottom - wa.top) - dp(48);
    if (dlgScrolls(extra) && H > (wa.bottom - wa.top) * 3 / 4) H = (wa.bottom - wa.top) * 3 / 4;   // long text scrolls instead
    int x = cr.left + ((cr.right - cr.left) - W) / 2;
    int y = cr.top + ((cr.bottom - cr.top) - H) / 2;
    x = max(wa.left, min(x, wa.right - W));      // always wholly on the window's monitor
    y = max(wa.top, min(y, wa.bottom - H));

    g_dlgDepth++;
    if (owner) { InvalidateRect(owner, NULL, FALSE); EnableWindow(owner, FALSE); }
    HWND h = CreateWindowExW(owner ? 0 : WS_EX_APPWINDOW, L"WCU_Dialog", title,
                             WS_POPUP | WS_CAPTION, x, y, W, H, owner, NULL, g_inst, &d);
    BOOL dark = g_dark;
    DwmSetWindowAttribute(h, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    int backdrop = 3;                 // DWMSBT_TRANSIENTWINDOW: acrylic, as Windows 11 flyouts use
    DwmSetWindowAttribute(h, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
    int corner = WCU_DWMWCP_ROUND;
    DwmSetWindowAttribute(h, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    MARGINS mg = { -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(h, &mg);
    SetWindowPos(h, NULL, x, y, W, H, SWP_NOZORDER | SWP_FRAMECHANGED);
    d.fade = 0;
    ShowWindow(h, SW_SHOW);
    SetForegroundWindow(h);

    // fade the contents in (120 ms) while staying responsive
    ULONGLONG fadeStart = GetTickCount64();
    SetTimer(h, 2, 16, NULL);

    MSG msg;
    while (!d.done) {
        BOOL r = GetMessageW(&msg, NULL, 0, 0);
        if (r <= 0) { if (r == 0) PostQuitMessage((int)msg.wParam); break; }
        TranslateMessage(&msg); DispatchMessageW(&msg);
        if (d.fade < 1) {
            d.fade = (double)(GetTickCount64() - fadeStart) / 120.0;
            if (d.fade >= 1) { d.fade = 1; KillTimer(h, 2); }
            InvalidateRect(h, NULL, FALSE);
        }
    }
    KillTimer(h, 2);

    // ...and out (90 ms) before it closes
    double fromFade = d.fade;
    fadeStart = GetTickCount64();
    for (;;) {
        double t = (double)(GetTickCount64() - fadeStart) / 90.0;
        d.fade = fromFade * (1 - t);
        if (t >= 1) break;
        InvalidateRect(h, NULL, FALSE);
        UpdateWindow(h);
        Sleep(10);
    }

    g_dlgDepth--;
    if (owner) { EnableWindow(owner, TRUE); SetForegroundWindow(owner); InvalidateRect(owner, NULL, FALSE); }
    DestroyWindow(h);
    if (d.sf.mem) { DeleteObject(d.sf.memBmp); DeleteDC(d.sf.mem); }
    if (d.sf.scr) { DeleteObject(d.sf.scrBmp); DeleteDC(d.sf.scr); }
    return d.result;
}

static int showDialog(HWND owner, const wchar_t* title, const wchar_t* body,
                      const DlgRow* rows, int nrows,
                      const wchar_t* primary, const wchar_t* secondary, int focusBtn) {
    return showDialogEx(owner, title, body, rows, nrows, primary, secondary, focusBtn, NULL);
}

static void okDialog(const wchar_t* title, const wchar_t* body) { showDialog(g_hwnd, title, body, NULL, 0, L"OK", NULL, 0); }

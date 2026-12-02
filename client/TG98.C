/*
 * TG98 - Telegram para Windows 98.
 * Fala HTTP simples com a ponte gateway.py, que conversa com o Telegram.
 * C89 + Win32 ANSI + GDI + Winsock 1.1. Compila no Open Watcom (wcl386 -cc)
 * e no GCC 3.4 do Dev-C++ (gcc -x c).
 *
 * Configuracao em TG98.INI, ao lado do EXE:
 *   [tg98]
 *   host=192.168.1.10
 *   port=9870
 *   key=...
 */
#include <windows.h>
#include <winsock.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APP_TITLE   "TG98"
#define APP_VERSION "1.3"
#define WM_TG_EVENT (WM_APP + 1)
#define WM_TG_STATE (WM_APP + 2)
#define WM_TG_TRAY  (WM_APP + 3)
#define WM_TG_PHOTO (WM_APP + 4)
#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A
#endif

#define IDI_TG98    1
#define IDC_LIST    101
#define IDC_CHAT    102
#define IDC_INPUT   103
#define IDC_SEND    104
#define IDC_EMOJI   105
#define IDB_EMOJI   2
#define IDB_EMOJIM  3
#define IDM_REFRESH 201
#define IDM_ABOUT   202
#define IDM_EXIT    203
#define IDM_COPY    204

#define MAX_DIALOGS 100
#define MAX_MSGS    200

#include "EMOJI.H"

/* medidas da janela */
#define LEFT_W      240
#define HEAD_H      44
#define INPUT_H     54
#define STATUS_H    20
#define ROW_H       48

/* cores no estilo do Telegram (funcionam em 16 bits; em 256 cores o Windows aproxima) */
#define C_BLUE      RGB(0x51, 0x7D, 0xA2)
#define C_BLUE_SEL  RGB(0x41, 0x9F, 0xD9)
#define C_BADGE     RGB(0x4D, 0xA3, 0xE0)
#define C_MUTED     RGB(0xA8, 0xB2, 0xBA)
#define C_CHAT_BG   RGB(0xD7, 0xE3, 0xEC)
#define C_BUBBLE_IN RGB(0xFF, 0xFF, 0xFF)
#define C_BUBBLE_OUT RGB(0xEF, 0xFD, 0xDE)
#define C_TIME_IN   RGB(0xA0, 0xAC, 0xB6)
#define C_TIME_OUT  RGB(0x6C, 0xB3, 0x5E)
#define C_TEXT      RGB(0x00, 0x00, 0x00)
#define C_GRAY      RGB(0x8A, 0x96, 0xA0)
#define C_LINE      RGB(0xDA, 0xE1, 0xE7)
#define C_WHITE     RGB(0xFF, 0xFF, 0xFF)

typedef struct {
    char id[24];
    int unread;
    int muted;
    char title[64];
    char when[16];
    char preview[96];
} DIALOG;

typedef struct {
    int out;
    char when[16];
    char sender[48];
    char *text;
    char id[16];
    int pw, ph;         /* tamanho da foto que a ponte manda (0 = sem foto) */
    int dw, dh;         /* tamanho em que a foto aparece no balao */
    int y, h, w;        /* posicao no painel, altura total, largura do balao */
} CHATMSG;

/* fotos recebidas: a ponte manda BMP de 8 bits; ficam aqui entre uma recarga e outra da conversa */
enum { PH_LOADING = 1, PH_OK, PH_FAIL };
typedef struct {
    char chat[24], id[16];
    int state;
    char *data;                 /* BMP inteiro; bmi e bits apontam para dentro */
    BITMAPINFO *bmi;
    const char *bits;
} PHOTO;
typedef struct {
    char chat[24], id[16];
    char *data;
    int len;
} PHOTO_JOB;
#define MAX_PHOTOS 32

static HINSTANCE g_inst;
static HWND g_main, g_list, g_chat, g_input, g_send, g_emoji_btn, g_picker;
static HFONT g_font, g_bold, g_small, g_big, g_avatar;
static HBRUSH g_white_brush, g_chat_brush;
static HICON g_icon, g_icon_small;
static WNDPROC g_input_proc;
static char g_host[128] = "192.168.1.10";
static int g_port = 9870;
static char g_key[80] = "";
static DIALOG g_dialogs[MAX_DIALOGS];
static int g_count = 0;
static char g_cur[24] = "";
static char g_cur_title[64] = "";
static char g_subtitle[96] = "";
static char g_status[160] = "Conectando...";
static char g_me[64] = "";
static int g_online = 0;
static CHATMSG g_msgs[MAX_MSGS];
static int g_nmsgs = 0;
static int g_total_h = 0;
static int g_scroll = 0;
static int g_chat_w = 0, g_chat_h = 0;
static int g_tray = 0;
static int g_new = 0;          /* mensagens novas desde a ultima vez que a janela foi vista */
static volatile int g_quit = 0;
static HDC g_emo_dc, g_emom_dc;    /* folha de emojis e mascara (1 = transparente) */
static int g_pick_hot = -1;
static PHOTO g_photos[MAX_PHOTOS];
static int g_photo_next = 0, g_photo_busy = 0;
static HWND g_viewer;
static char *g_view_data;
static BITMAPINFO *g_view_bmi;
static const char *g_view_bits;

static const COLORREF g_palette[8] = {
    RGB(0xE1, 0x70, 0x76), RGB(0x7B, 0xC8, 0x62), RGB(0xE5, 0xA6, 0x4E), RGB(0x65, 0xAA, 0xDD),
    RGB(0xA6, 0x95, 0xE7), RGB(0xEE, 0x7A, 0xAE), RGB(0x6E, 0xC9, 0xCB), RGB(0xFA, 0xA7, 0x74)
};

/* ------------------------------------------------------------------ util */

static char *xstrdup(const char *s)
{
    char *p = (char *)malloc(strlen(s) + 1);
    if (p) strcpy(p, s);
    return p;
}

static void copyz(char *dst, const char *src, int size)
{
    int len;
    strncpy(dst, src ? src : "", size - 1);
    dst[size - 1] = '\0';
    /* nao deixa um emoji (0x1E + 2 caracteres) cortado no fim */
    len = (int)strlen(dst);
    if (len >= 1 && dst[len - 1] == '\x1e') dst[len - 1] = '\0';
    else if (len >= 2 && dst[len - 2] == '\x1e') dst[len - 2] = '\0';
}

/* Divide a linha em campos separados por TAB (altera a linha). */
static int split_tabs(char *line, char **fields, int max)
{
    int n = 0;
    char *p = line;
    if (!line) return 0;
    fields[n++] = p;
    while (*p && n < max) {
        if (*p == '\t') {
            *p = '\0';
            fields[n++] = p + 1;
        }
        p++;
    }
    return n;
}

/* Proxima linha terminada em CRLF ou LF; devolve NULL no fim. */
static char *next_line(char **cursor)
{
    char *start = *cursor, *p;
    if (!start || !*start) return NULL;
    p = start;
    while (*p && *p != '\n') p++;
    if (*p == '\n') {
        if (p > start && p[-1] == '\r') p[-1] = '\0';
        *p = '\0';
        *cursor = p + 1;
    } else {
        *cursor = p;
    }
    return start;
}

static unsigned hash_text(const char *s)
{
    unsigned h = 5381;
    while (*s) h = h * 33 + (unsigned char)*s++;
    return h;
}

/* Iniciais de "Grupo do Futebol" = "GF". */
static void initials(const char *name, char *out)
{
    int n = 0, word = 1;
    while (*name && n < 2) {
        unsigned char c = (unsigned char)*name;
        if (c == ' ' || c == '-' || c == '(') {
            word = 1;
        } else if (word && (IsCharAlphaNumeric((char)c))) {
            out[n++] = (char)c;
            word = 0;
        } else {
            word = 0;
        }
        name++;
    }
    if (n == 0) out[n++] = '?';
    out[n] = '\0';
    CharUpper(out);
}

static void set_status(const char *text)
{
    RECT r;
    copyz(g_status, text, sizeof(g_status));
    if (!g_main) return;
    GetClientRect(g_main, &r);
    r.top = r.bottom - STATUS_H;
    InvalidateRect(g_main, &r, FALSE);
}

static void invalidate_header(void)
{
    RECT r;
    GetClientRect(g_main, &r);
    r.bottom = HEAD_H;
    InvalidateRect(g_main, &r, FALSE);
}

static HFONT make_font(int height, int weight, const char *face)
{
    return CreateFont(height, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                      CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
}

static void fill_rect(HDC dc, int l, int t, int r, int b, COLORREF color)
{
    RECT rc;
    HBRUSH brush = CreateSolidBrush(color);
    SetRect(&rc, l, t, r, b);
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
}

static void round_box(HDC dc, int l, int t, int r, int b, int radius, COLORREF fill, COLORREF border)
{
    HBRUSH brush = CreateSolidBrush(fill), oldb;
    HPEN pen = CreatePen(PS_SOLID, 1, border), oldp;
    oldb = (HBRUSH)SelectObject(dc, brush);
    oldp = (HPEN)SelectObject(dc, pen);
    RoundRect(dc, l, t, r, b, radius, radius);
    SelectObject(dc, oldb);
    SelectObject(dc, oldp);
    DeleteObject(brush);
    DeleteObject(pen);
}

static void text_at(HDC dc, HFONT font, COLORREF color, RECT *r, const char *text, UINT flags)
{
    HFONT old = (HFONT)SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawText(dc, text, -1, r, flags | DT_NOPREFIX);
    SelectObject(dc, old);
}

/* ------------------------------------------------------------------ emojis */

/*
 * A ponte manda cada emoji como 0x1E + 2 caracteres ('0' + n / 64, '0' + n % 64), onde n e a linha
 * dele em emoji.txt. Aqui ele vira uma imagem 16x16 da folha EMOJI.BMP.
 */
#define EMOJI_W (EMOJI_SIZE + 1)
#define PICK_COLS 16
#define PICK_CELL 22

/* Se p comeca um emoji, devolve o numero dele (EMOJI_N = desconhecido); senao -1. */
static int emoji_at(const char *p)
{
    const unsigned char *u = (const unsigned char *)p;
    int n;
    if (u[0] != 0x1E) return -1;
    if (u[1] < 0x30 || u[1] >= 0x70 || u[2] < 0x30 || u[2] >= 0x70) return -1;
    n = (u[1] - 0x30) * 64 + (u[2] - 0x30);
    return n < EMOJI_N ? n : EMOJI_N;
}

static void load_emoji(void)
{
    HDC screen = GetDC(NULL);
    HBITMAP color = LoadBitmap(g_inst, MAKEINTRESOURCE(IDB_EMOJI));
    HBITMAP mask = LoadBitmap(g_inst, MAKEINTRESOURCE(IDB_EMOJIM));
    if (color && mask) {
        g_emo_dc = CreateCompatibleDC(screen);
        g_emom_dc = CreateCompatibleDC(screen);
        SelectObject(g_emo_dc, color);
        SelectObject(g_emom_dc, mask);
    }
    ReleaseDC(NULL, screen);
}

static void draw_emoji(HDC dc, int x, int y, int n)
{
    int sx, sy;
    COLORREF oldbk, oldfg;
    if (n >= EMOJI_N || !g_emo_dc) {
        RECT r;
        SetRect(&r, x, y, x + EMOJI_SIZE, y + EMOJI_SIZE);
        DrawText(dc, "*", 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return;
    }
    sx = (n % EMOJI_COLS) * EMOJI_SIZE;
    sy = (n / EMOJI_COLS) * EMOJI_SIZE;
    /* mascara monocromatica: 1 vira a cor de fundo (branco), 0 vira a do texto (preto) */
    oldbk = SetBkColor(dc, RGB(255, 255, 255));
    oldfg = SetTextColor(dc, RGB(0, 0, 0));
    BitBlt(dc, x, y, EMOJI_SIZE, EMOJI_SIZE, g_emom_dc, sx, sy, SRCAND);
    BitBlt(dc, x, y, EMOJI_SIZE, EMOJI_SIZE, g_emo_dc, sx, sy, SRCPAINT);
    SetBkColor(dc, oldbk);
    SetTextColor(dc, oldfg);
}

static int has_emoji(const char *s)
{
    for (; *s; s++) if (emoji_at(s) >= 0) return 1;
    return 0;
}

/* tamanho em bytes da unidade em p: 3 para um emoji, 1 para o resto */
#define UNIT(p) (emoji_at(p) >= 0 ? 3 : 1)

/* Largura de len bytes de texto com emojis. */
static int piece_width(HDC dc, const char *s, int len)
{
    int w = 0, i = 0, start = 0;
    SIZE sz;
    while (i < len) {
        if (emoji_at(s + i) >= 0) {
            if (i > start) {
                GetTextExtentPoint32(dc, s + start, i - start, &sz);
                w += sz.cx;
            }
            w += EMOJI_W;
            i += 3;
            start = i;
        } else {
            i++;
        }
    }
    if (i > start) {
        GetTextExtentPoint32(dc, s + start, i - start, &sz);
        w += sz.cx;
    }
    return w;
}

/* Desenha len bytes numa linha de altura lh; devolve a largura. */
static int piece_draw(HDC dc, int x, int y, int lh, int th, const char *s, int len)
{
    int x0 = x, i = 0, start = 0, n;
    SIZE sz;
    while (i <= len) {
        n = i < len ? emoji_at(s + i) : -2;
        if (n == -1) {
            i++;
            continue;
        }
        if (i > start) {
            TextOut(dc, x, y + (lh - th) / 2, s + start, i - start);
            GetTextExtentPoint32(dc, s + start, i - start, &sz);
            x += sz.cx;
        }
        if (n == -2) break;
        draw_emoji(dc, x, y + (lh - EMOJI_SIZE) / 2, n);
        x += EMOJI_W;
        i += 3;
        start = i;
    }
    return x - x0;
}

static int is_break(char c)
{
    return c == '\r' || c == '\n' || c == '\x1f';
}

/*
 * Texto com emojis quebrando linhas em maxw (como DT_WORDBREAK). Com draw = 0 so mede.
 * Devolve a altura; em *width a largura da linha mais comprida.
 */
static int rich_wrap(HDC dc, const char *text, int left, int top, int maxw, int draw, int *width)
{
    TEXTMETRIC tm;
    const char *p = text, *sp, *w;
    int x = 0, y = 0, widest = 0, lh, th, spw, ww;
    GetTextMetrics(dc, &tm);
    th = tm.tmHeight;
    lh = th > EMOJI_SIZE ? th : EMOJI_SIZE;
    while (*p) {
        if (*p == '\r') {
            p++;
            continue;
        }
        if (is_break(*p)) {
            y += lh;
            x = 0;
            p++;
            continue;
        }
        sp = p;
        while (*p == ' ') p++;
        w = p;
        while (*p && *p != ' ' && !is_break(*p)) p += UNIT(p);
        spw = piece_width(dc, sp, (int)(w - sp));
        ww = piece_width(dc, w, (int)(p - w));
        if (x > 0 && x + spw + ww > maxw) {      /* a palavra vai para a linha seguinte */
            y += lh;
            x = 0;
            spw = 0;
        }
        if (ww > maxw) {                          /* palavra maior que a linha: quebra onde couber */
            const char *q = w;
            x += spw;
            while (q < p) {
                int u = UNIT(q), uw = piece_width(dc, q, u);
                if (x > 0 && x + uw > maxw) {
                    if (x > widest) widest = x;
                    y += lh;
                    x = 0;
                }
                if (draw) piece_draw(dc, left + x, top + y, lh, th, q, u);
                x += uw;
                q += u;
            }
        } else {
            if (draw) piece_draw(dc, left + x + spw, top + y, lh, th, w, (int)(p - w));
            x += spw + ww;
        }
        if (x > widest) widest = x;
    }
    if (width) *width = widest;
    return y + lh;
}

/* Uma linha com emojis, cortada com "..." se nao couber. */
static void rich_line(HDC dc, const char *text, RECT *r)
{
    TEXTMETRIC tm;
    const char *p;
    int maxw = r->right - r->left, ellw, x = 0, lh, th, y;
    char line[512], *q = line;
    for (p = text; *p && q < line + sizeof(line) - 1; p++) *q++ = is_break(*p) ? ' ' : *p;
    *q = '\0';
    GetTextMetrics(dc, &tm);
    th = tm.tmHeight;
    lh = th > EMOJI_SIZE ? th : EMOJI_SIZE;
    y = r->top + (r->bottom - r->top - lh) / 2;
    if (y < r->top - 1) y = r->top - 1;
    if (piece_width(dc, line, (int)strlen(line)) <= maxw) {
        piece_draw(dc, r->left, y, lh, th, line, (int)strlen(line));
        return;
    }
    ellw = piece_width(dc, "...", 3);
    for (p = line; *p; p += UNIT(p)) {
        int uw = piece_width(dc, p, UNIT(p));
        if (x + uw > maxw - ellw) break;
        x += uw;
    }
    x = piece_draw(dc, r->left, y, lh, th, line, (int)(p - line));
    piece_draw(dc, r->left + x, y, lh, th, "...", 3);
}

/* text_at que entende emojis; sem emojis usa o DrawText de sempre. */
static void rich_at(HDC dc, HFONT font, COLORREF color, RECT *r, const char *text, UINT flags)
{
    HFONT old;
    if (!has_emoji(text)) {
        text_at(dc, font, color, r, text, flags);
        return;
    }
    old = (HFONT)SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    if (flags & DT_WORDBREAK) rich_wrap(dc, text, r->left, r->top, r->right - r->left, 1, NULL);
    else rich_line(dc, text, r);
    SelectObject(dc, old);
}

/* Copia trocando os emojis por :nome: (area de transferencia, dica da bandeja). */
static char *emoji_to_names(const char *text)
{
    const char *p;
    char *out, *q;
    int size = 1, n;
    for (p = text; *p; p++) size += emoji_at(p) >= 0 ? 24 : 1;
    out = (char *)malloc(size);
    if (!out) return NULL;
    for (p = text, q = out; *p;) {
        n = emoji_at(p);
        if (n < 0) {
            *q++ = *p++;
            continue;
        }
        q += sprintf(q, ":%s:", n < EMOJI_N ? EMOJI_NAME[n] : "emoji");
        p += 3;
    }
    *q = '\0';
    return out;
}

/* ------------------------------------------------------------------ escolha de emoji */

#define PICK_ROWS ((EMOJI_N + PICK_COLS - 1) / PICK_COLS)
#define PICK_BAR  22

static void paint_picker(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT r;
    int i, x, y;
    char name[48];
    GetClientRect(hwnd, &r);
    fill_rect(dc, 0, 0, r.right, r.bottom, C_WHITE);
    for (i = 0; i < EMOJI_N; i++) {
        x = (i % PICK_COLS) * PICK_CELL;
        y = (i / PICK_COLS) * PICK_CELL;
        if (i == g_pick_hot) round_box(dc, x + 1, y + 1, x + PICK_CELL - 1, y + PICK_CELL - 1, 6, RGB(0xDD, 0xEB, 0xF6), RGB(0xA9, 0xCB, 0xE6));
        draw_emoji(dc, x + (PICK_CELL - EMOJI_SIZE) / 2, y + (PICK_CELL - EMOJI_SIZE) / 2, i);
    }
    y = PICK_ROWS * PICK_CELL;
    fill_rect(dc, 0, y, r.right, r.bottom, GetSysColor(COLOR_BTNFACE));
    fill_rect(dc, 0, y, r.right, y + 1, GetSysColor(COLOR_BTNSHADOW));
    if (g_pick_hot >= 0) sprintf(name, ":%s:", EMOJI_NAME[g_pick_hot]);
    else strcpy(name, "Escolha um emoji (Esc fecha)");
    SetRect(&r, 8, y + 1, r.right - 8, r.bottom);
    text_at(dc, g_font, GetSysColor(COLOR_BTNTEXT), &r, name, DT_SINGLELINE | DT_VCENTER);
    EndPaint(hwnd, &ps);
}

static int picker_hit(int x, int y)
{
    int i;
    if (x < 0 || y < 0 || x >= PICK_COLS * PICK_CELL || y >= PICK_ROWS * PICK_CELL) return -1;
    i = (y / PICK_CELL) * PICK_COLS + x / PICK_CELL;
    return i < EMOJI_N ? i : -1;
}

static LRESULT CALLBACK picker_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT:
        paint_picker(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE: {
        int hot = picker_hit((short)LOWORD(lp), (short)HIWORD(lp));
        if (hot != g_pick_hot) {
            g_pick_hot = hot;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        int i = picker_hit((short)LOWORD(lp), (short)HIWORD(lp));
        if (i >= 0) {
            char code[48];
            sprintf(code, ":%s:", EMOJI_NAME[i]);
            ShowWindow(hwnd, SW_HIDE);
            SendMessage(g_input, EM_REPLACESEL, TRUE, (LPARAM)code);
            SetFocus(g_input);
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            ShowWindow(hwnd, SW_HIDE);
            SetFocus(g_input);
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) ShowWindow(hwnd, SW_HIDE);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static void toggle_picker(void)
{
    RECT b, rc;
    int w, h;
    if (IsWindowVisible(g_picker)) {
        ShowWindow(g_picker, SW_HIDE);
        return;
    }
    SetRect(&rc, 0, 0, PICK_COLS * PICK_CELL, PICK_ROWS * PICK_CELL + PICK_BAR);
    AdjustWindowRectEx(&rc, WS_POPUP | WS_BORDER, FALSE, WS_EX_TOOLWINDOW);
    w = rc.right - rc.left;
    h = rc.bottom - rc.top;
    GetWindowRect(g_emoji_btn, &b);
    g_pick_hot = -1;
    SetWindowPos(g_picker, HWND_TOP, b.right - w, b.top - h - 4 > 0 ? b.top - h - 4 : 0, w, h, SWP_SHOWWINDOW);
    SetFocus(g_picker);
}

static void draw_emoji_button(const DRAWITEMSTRUCT *di)
{
    RECT r = di->rcItem;
    int down = (di->itemState & ODS_SELECTED) != 0;
    fill_rect(di->hDC, r.left, r.top, r.right, r.bottom, C_WHITE);
    if (down) round_box(di->hDC, r.left, r.top, r.right, r.bottom, 10, RGB(0xDD, 0xEB, 0xF6), RGB(0xA9, 0xCB, 0xE6));
    draw_emoji(di->hDC, (r.left + r.right - EMOJI_SIZE) / 2 + down, (r.top + r.bottom - EMOJI_SIZE) / 2 + down, 0);
}

static void draw_avatar(HDC dc, int x, int y, int size, const char *seed, const char *name)
{
    char ini[4];
    RECT r;
    HBRUSH brush = CreateSolidBrush(g_palette[hash_text(seed) % 8]), oldb;
    HPEN oldp = (HPEN)SelectObject(dc, GetStockObject(NULL_PEN));
    oldb = (HBRUSH)SelectObject(dc, brush);
    Ellipse(dc, x, y, x + size + 1, y + size + 1);
    SelectObject(dc, oldb);
    SelectObject(dc, oldp);
    DeleteObject(brush);
    initials(name, ini);
    SetRect(&r, x, y, x + size, y + size);
    text_at(dc, g_avatar, C_WHITE, &r, ini, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* ------------------------------------------------------------------ HTTP */

/*
 * Faz um pedido HTTP/1.0 a ponte. Devolve o corpo (malloc, o chamador libera) ou NULL.
 * timeout em segundos.
 */
static char *http_n(const char *method, const char *path, const char *body, int timeout, int *out_len)
{
    SOCKET s;
    struct sockaddr_in addr;
    struct hostent *he;
    unsigned long ip;
    char head[512];
    char *buf, *bodyp;
    int cap = 8192, len = 0, n, bodylen = body ? (int)strlen(body) : 0;
    int ms = timeout * 1000;

    ip = inet_addr(g_host);
    if (ip == INADDR_NONE) {
        he = gethostbyname(g_host);
        if (!he) return NULL;
        memcpy(&ip, he->h_addr_list[0], 4);
    }
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) return NULL;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof(ms));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof(ms));
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)g_port);
    addr.sin_addr.s_addr = ip;
    if (connect(s, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        closesocket(s);
        return NULL;
    }
    sprintf(head, "%s %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: TG98/" APP_VERSION "\r\nContent-Length: %d\r\n\r\n",
            method, path, g_host, bodylen);
    if (send(s, head, (int)strlen(head), 0) <= 0 || (bodylen && send(s, body, bodylen, 0) <= 0)) {
        closesocket(s);
        return NULL;
    }
    buf = (char *)malloc(cap + 1);
    if (!buf) {
        closesocket(s);
        return NULL;
    }
    for (;;) {
        if (len == cap) {
            char *bigger;
            cap *= 2;
            bigger = (char *)realloc(buf, cap + 1);
            if (!bigger) break;
            buf = bigger;
        }
        n = recv(s, buf + len, cap - len, 0);
        if (n <= 0) break;
        len += n;
    }
    closesocket(s);
    buf[len] = '\0';
    bodyp = strstr(buf, "\r\n\r\n");
    if (!bodyp) {
        free(buf);
        return NULL;
    }
    bodyp += 4;
    len -= (int)(bodyp - buf);
    memmove(buf, bodyp, len);
    buf[len] = '\0';
    if (out_len) *out_len = len;
    return buf;
}

static char *http(const char *method, const char *path, const char *body, int timeout)
{
    return http_n(method, path, body, timeout, NULL);
}

/* Monta "/rota?k=CHAVE&..." */
static void make_path(char *out, const char *route, const char *extra)
{
    sprintf(out, "/%s?k=%s&e=1%s%s", route, g_key, extra && *extra ? "&" : "", extra ? extra : "");
}

/* ------------------------------------------------------------------ fotos */

/* Confere um BMP de 8 ou 24 bits vindo da ponte e acha o cabecalho e os pixels. */
static int parse_bmp(char *data, int len, BITMAPINFO **bmi, const char **bits)
{
    const BITMAPFILEHEADER *fh = (const BITMAPFILEHEADER *)data;
    const BITMAPINFOHEADER *ih = (const BITMAPINFOHEADER *)(data + sizeof(BITMAPFILEHEADER));
    if (!data || len <= (int)(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER))) return 0;
    if (data[0] != 'B' || data[1] != 'M' || ih->biSize < sizeof(BITMAPINFOHEADER)) return 0;
    if ((ih->biBitCount != 8 && ih->biBitCount != 24) || (long)fh->bfOffBits >= len) return 0;
    *bmi = (BITMAPINFO *)ih;
    *bits = data + fh->bfOffBits;
    return 1;
}

static PHOTO *find_photo(const char *chat, const char *id)
{
    int i;
    for (i = 0; i < MAX_PHOTOS; i++)
        if (g_photos[i].state && !strcmp(g_photos[i].id, id) && !strcmp(g_photos[i].chat, chat)) return &g_photos[i];
    return NULL;
}

static DWORD WINAPI photo_thread(LPVOID arg)
{
    PHOTO_JOB *job = (PHOTO_JOB *)arg;
    char path[200], extra[80];
    sprintf(extra, "chat=%s&msg=%s", job->chat, job->id);
    make_path(path, "photo", extra);
    job->data = http_n("GET", path, NULL, 30, &job->len);
    PostMessage(g_main, WM_TG_PHOTO, 0, (LPARAM)job);
    return 0;
}

/* Pede uma foto por vez; quando ela chega o painel redesenha e pede a proxima que estiver na tela. */
static void photo_request(const CHATMSG *m)
{
    PHOTO *ph;
    PHOTO_JOB *job;
    HANDLE th;
    DWORD tid;
    if (g_photo_busy || find_photo(g_cur, m->id)) return;
    job = (PHOTO_JOB *)calloc(1, sizeof(PHOTO_JOB));
    if (!job) return;
    ph = &g_photos[g_photo_next];
    g_photo_next = (g_photo_next + 1) % MAX_PHOTOS;
    free(ph->data);
    memset(ph, 0, sizeof(*ph));
    copyz(ph->chat, g_cur, sizeof(ph->chat));
    copyz(ph->id, m->id, sizeof(ph->id));
    ph->state = PH_LOADING;
    copyz(job->chat, ph->chat, sizeof(job->chat));
    copyz(job->id, ph->id, sizeof(job->id));
    th = CreateThread(NULL, 0, photo_thread, job, 0, &tid);
    if (!th) {
        ph->state = PH_FAIL;
        free(job);
        return;
    }
    CloseHandle(th);
    g_photo_busy = 1;
}

static void on_photo(PHOTO_JOB *job)
{
    PHOTO *ph = find_photo(job->chat, job->id);
    g_photo_busy = 0;
    if (ph && ph->state == PH_LOADING) {
        if (parse_bmp(job->data, job->len, &ph->bmi, &ph->bits)) {
            ph->data = job->data;
            job->data = NULL;
            ph->state = PH_OK;
        } else ph->state = PH_FAIL;
    }
    free(job->data);
    free(job);
    InvalidateRect(g_chat, NULL, FALSE);
}

static void paint_viewer(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT r;
    GetClientRect(hwnd, &r);
    if (g_view_bmi) {
        LONG h = g_view_bmi->bmiHeader.biHeight;
        if (h < 0) h = -h;
        SetStretchBltMode(dc, COLORONCOLOR);
        StretchDIBits(dc, 0, 0, r.right, r.bottom, 0, 0, g_view_bmi->bmiHeader.biWidth, h, g_view_bits, g_view_bmi,
                      DIB_RGB_COLORS, SRCCOPY);
    }
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK viewer_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT:
        paint_viewer(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONUP:
        DestroyWindow(hwnd);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE || wp == VK_RETURN || wp == VK_SPACE) DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        free(g_view_data);
        g_view_data = NULL;
        g_view_bmi = NULL;
        g_viewer = NULL;
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

/* Duplo clique numa foto: busca a versao grande (ate 640x480) e mostra numa janela propria. */
static void open_viewer(const CHATMSG *m)
{
    char path[200], extra[80], title[96], *data;
    int len = 0, w, h;
    HCURSOR old;
    BITMAPINFO *bmi;
    const char *bits;
    RECT r;
    sprintf(extra, "chat=%s&msg=%s&big=1", g_cur, m->id);
    make_path(path, "photo", extra);
    set_status("Buscando a foto grande...");
    old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    data = http_n("GET", path, NULL, 40, &len);
    SetCursor(old);
    if (!parse_bmp(data, len, &bmi, &bits)) {
        free(data);
        set_status("N\xe3o deu para baixar a foto.");
        return;
    }
    if (g_viewer) DestroyWindow(g_viewer);
    g_view_data = data;
    g_view_bmi = bmi;
    g_view_bits = bits;
    w = bmi->bmiHeader.biWidth;
    h = bmi->bmiHeader.biHeight < 0 ? -bmi->bmiHeader.biHeight : bmi->bmiHeader.biHeight;
    SetRect(&r, 0, 0, w, h);
    AdjustWindowRectEx(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_TOOLWINDOW);
    sprintf(title, "Foto%s%.60s  (clique ou Esc fecha)", m->out ? "" : " de ", m->out ? "" : m->sender);
    g_viewer = CreateWindowEx(WS_EX_TOOLWINDOW, "TG98Foto", title, WS_POPUP | WS_CAPTION | WS_SYSMENU,
                              CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, g_main, NULL, g_inst, NULL);
    if (!g_viewer) {
        free(g_view_data);
        g_view_data = NULL;
        g_view_bmi = NULL;
        return;
    }
    {
        RECT mr;
        GetWindowRect(g_main, &mr);
        SetWindowPos(g_viewer, NULL, mr.left + (mr.right - mr.left - (r.right - r.left)) / 2,
                     mr.top + (mr.bottom - mr.top - (r.bottom - r.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }
    ShowWindow(g_viewer, SW_SHOW);
    set_status("Clique na foto ou aperte Esc para fechar.");
}

/* ------------------------------------------------------------------ bandeja */

static void tray_update(const char *tip, int alert)
{
    NOTIFYICONDATA nid;
    memset(&nid, 0, sizeof(nid));
    /* tamanho da versao 1 da estrutura: o shell do 98 nao aceita as maiores */
    nid.cbSize = (DWORD)((char *)&nid.szTip - (char *)&nid) + 64;
    nid.hWnd = g_main;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    nid.uCallbackMessage = WM_TG_TRAY;
    nid.hIcon = alert ? LoadIcon(NULL, IDI_EXCLAMATION) : g_icon_small;
    copyz(nid.szTip, tip, 64);
    Shell_NotifyIcon(g_tray ? NIM_MODIFY : NIM_ADD, &nid);
    g_tray = 1;
}

static void tray_remove(void)
{
    NOTIFYICONDATA nid;
    if (!g_tray) return;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = (DWORD)((char *)&nid.szTip - (char *)&nid) + 64;
    nid.hWnd = g_main;
    nid.uID = 1;
    Shell_NotifyIcon(NIM_DELETE, &nid);
    g_tray = 0;
}

static void update_title(void)
{
    char title[96];
    if (g_new > 0) sprintf(title, "%s - %d nova%s", APP_TITLE, g_new, g_new > 1 ? "s" : "");
    else strcpy(title, APP_TITLE " - Telegram para Windows 98");
    SetWindowText(g_main, title);
}

/* ------------------------------------------------------------------ painel de mensagens */

static void free_msgs(void)
{
    int i;
    for (i = 0; i < g_nmsgs; i++) free(g_msgs[i].text);
    g_nmsgs = 0;
}

static int show_sender(const CHATMSG *m)
{
    return !m->out && m->sender[0] && strcmp(m->sender, g_cur_title) != 0;
}

/* Calcula altura e largura de cada balao para a largura atual do painel. */
static void layout_chat(void)
{
    HDC dc;
    HFONT old;
    RECT r;
    int i, y = 10, maxw, w;
    if (!g_chat) return;
    maxw = g_chat_w * 72 / 100;
    if (maxw < 120) maxw = 120;
    dc = GetDC(g_chat);
    old = (HFONT)SelectObject(dc, g_font);
    for (i = 0; i < g_nmsgs; i++) {
        CHATMSG *m = &g_msgs[i];
        SetRect(&r, 0, 0, maxw - 20, 0);
        SelectObject(dc, g_font);
        if (m->pw && !m->text[0])
            r.bottom = r.right = 0;     /* foto sem legenda */
        else if (has_emoji(m->text))
            r.bottom = rich_wrap(dc, m->text, 0, 0, maxw - 20, 0, (int *)&r.right);
        else
            DrawText(dc, m->text[0] ? m->text : " ", -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS);
        w = r.right + 20;
        m->h = r.bottom + 26;           /* margens + linha da hora */
        if (m->pw) {
            m->dw = m->pw;
            m->dh = m->ph;
            if (m->dw > maxw - 12) {    /* janela estreita: encolhe a foto */
                m->dh = m->dh * (maxw - 12) / m->dw;
                m->dw = maxw - 12;
            }
            if (m->dw + 12 > w) w = m->dw + 12;
            m->h += m->dh + (r.bottom ? 6 : 0);
        }
        if (show_sender(m)) {
            RECT n;
            SetRect(&n, 0, 0, maxw, 0);
            SelectObject(dc, g_bold);
            DrawText(dc, m->sender, -1, &n, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            if (has_emoji(m->sender)) n.right = piece_width(dc, m->sender, (int)strlen(m->sender));
            if (n.right + 20 > w) w = n.right + 20;
            m->h += 16;
        }
        if (w < 76) w = 76;
        if (w > maxw) w = maxw;
        m->w = w;
        m->y = y;
        y += m->h + 6;
    }
    SelectObject(dc, old);
    ReleaseDC(g_chat, dc);
    g_total_h = y + 4;
}

static void update_scroll(void)
{
    SCROLLINFO si;
    int max_scroll = g_total_h - g_chat_h;
    if (max_scroll < 0) max_scroll = 0;
    if (g_scroll > max_scroll) g_scroll = max_scroll;
    if (g_scroll < 0) g_scroll = 0;
    memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = g_total_h > 0 ? g_total_h - 1 : 0;
    si.nPage = g_chat_h;
    si.nPos = g_scroll;
    SetScrollInfo(g_chat, SB_VERT, &si, TRUE);
}

static void scroll_to_bottom(void)
{
    g_scroll = g_total_h;
    update_scroll();
    InvalidateRect(g_chat, NULL, FALSE);
}

static void paint_bubble(HDC dc, const CHATMSG *m, int top)
{
    RECT r;
    int left = m->out ? g_chat_w - m->w - 12 : 12;
    int y = top + 8;
    COLORREF fill = m->out ? C_BUBBLE_OUT : C_BUBBLE_IN;
    round_box(dc, left, top, left + m->w, top + m->h, 14, fill, m->out ? RGB(0xD3, 0xEC, 0xBD) : RGB(0xC9, 0xD5, 0xDE));
    if (show_sender(m)) {
        SetRect(&r, left + 10, y, left + m->w - 10, y + 16);
        rich_at(dc, g_bold, g_palette[hash_text(m->sender) % 8], &r, m->sender, DT_SINGLELINE | DT_END_ELLIPSIS);
        y += 16;
    }
    if (m->pw) {
        PHOTO *ph = find_photo(g_cur, m->id);
        int px = left + (m->w - m->dw) / 2;
        if (!ph) {
            photo_request(m);
            ph = find_photo(g_cur, m->id);
        }
        if (ph && ph->state == PH_OK) {
            LONG bh = ph->bmi->bmiHeader.biHeight;
            if (bh < 0) bh = -bh;
            SetStretchBltMode(dc, COLORONCOLOR);
            StretchDIBits(dc, px, y, m->dw, m->dh, 0, 0, ph->bmi->bmiHeader.biWidth, bh, ph->bits, ph->bmi,
                          DIB_RGB_COLORS, SRCCOPY);
        } else {
            fill_rect(dc, px, y, px + m->dw, y + m->dh, m->out ? RGB(0xDC, 0xEE, 0xC8) : RGB(0xE4, 0xEA, 0xEF));
            SetRect(&r, px, y, px + m->dw, y + m->dh);
            text_at(dc, g_font, C_GRAY, &r, ph && ph->state == PH_FAIL ? "foto indispon\xedvel" : "carregando foto...",
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        y += m->dh + 6;
    }
    SetRect(&r, left + 10, y, left + m->w - 10, top + m->h - 16);
    rich_at(dc, g_font, C_TEXT, &r, m->text, DT_WORDBREAK | DT_EXPANDTABS);
    SetRect(&r, left + 10, top + m->h - 17, left + m->w - 9, top + m->h - 3);
    text_at(dc, g_small, m->out ? C_TIME_OUT : C_TIME_IN, &r, m->when, DT_RIGHT | DT_SINGLELINE);
}

static void paint_chat(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps), mem;
    HBITMAP bmp, oldbmp;
    RECT r;
    int i;
    GetClientRect(hwnd, &r);
    /* desenha num bitmap e copia de uma vez, sem piscar */
    mem = CreateCompatibleDC(dc);
    bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
    oldbmp = (HBITMAP)SelectObject(mem, bmp);
    FillRect(mem, &r, g_chat_brush);
    if (g_nmsgs == 0) {
        const char *hint = g_cur[0] ? "Nenhuma mensagem ainda" : "Escolha uma conversa para come\xe7\x61r";
        SIZE sz;
        HFONT old = (HFONT)SelectObject(mem, g_font);
        GetTextExtentPoint32(mem, hint, (int)strlen(hint), &sz);
        SelectObject(mem, old);
        round_box(mem, (r.right - sz.cx) / 2 - 12, r.bottom / 2 - 12, (r.right + sz.cx) / 2 + 12, r.bottom / 2 + 12, 22,
                  RGB(0x8F, 0xA6, 0xB8), RGB(0x8F, 0xA6, 0xB8));
        SetRect(&r, 0, r.bottom / 2 - 12, r.right, r.bottom / 2 + 12);
        text_at(mem, g_font, C_WHITE, &r, hint, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        GetClientRect(hwnd, &r);
    }
    for (i = 0; i < g_nmsgs; i++) {
        int top = g_msgs[i].y - g_scroll;
        if (top + g_msgs[i].h < ps.rcPaint.top || top > ps.rcPaint.bottom) continue;
        paint_bubble(mem, &g_msgs[i], top);
    }
    BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldbmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

static int msg_at(int y)
{
    int i;
    y += g_scroll;
    for (i = 0; i < g_nmsgs; i++)
        if (y >= g_msgs[i].y && y < g_msgs[i].y + g_msgs[i].h) return i;
    return -1;
}

static void copy_text(const char *raw)
{
    HGLOBAL mem;
    char *p, *text = emoji_to_names(raw);
    if (!text) return;
    if (!OpenClipboard(g_main)) {
        free(text);
        return;
    }
    EmptyClipboard();
    mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, strlen(text) + 1);
    if (mem) {
        p = (char *)GlobalLock(mem);
        strcpy(p, text);
        GlobalUnlock(mem);
        SetClipboardData(CF_TEXT, mem);
    }
    CloseClipboard();
    free(text);
    set_status("Mensagem copiada para a \xe1rea de transfer\xeancia.");
}

static LRESULT CALLBACK chat_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    int old = g_scroll;
    switch (msg) {
    case WM_PAINT:
        paint_chat(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE: {
        int at_bottom = g_scroll + g_chat_h >= g_total_h - 4;
        g_chat_w = LOWORD(lp);
        g_chat_h = HIWORD(lp);
        layout_chat();
        if (at_bottom) g_scroll = g_total_h;
        update_scroll();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_VSCROLL:
        switch (LOWORD(wp)) {
        case SB_LINEUP: g_scroll -= 24; break;
        case SB_LINEDOWN: g_scroll += 24; break;
        case SB_PAGEUP: g_scroll -= g_chat_h - 30; break;
        case SB_PAGEDOWN: g_scroll += g_chat_h - 30; break;
        case SB_TOP: g_scroll = 0; break;
        case SB_BOTTOM: g_scroll = g_total_h; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: g_scroll = HIWORD(wp); break;
        }
        break;
    case WM_MOUSEWHEEL:
        g_scroll -= ((short)HIWORD(wp)) / 120 * 60;
        break;
    case WM_KEYDOWN:
        if (wp == VK_PRIOR) g_scroll -= g_chat_h - 30;
        else if (wp == VK_NEXT) g_scroll += g_chat_h - 30;
        else if (wp == VK_HOME) g_scroll = 0;
        else if (wp == VK_END) g_scroll = g_total_h;
        else return 0;
        break;
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        return 0;
    case WM_LBUTTONDBLCLK: {
        int i = msg_at(HIWORD(lp));
        if (i >= 0 && g_msgs[i].pw) open_viewer(&g_msgs[i]);
        else if (i >= 0) copy_text(g_msgs[i].text);
        return 0;
    }
    default:
        return DefWindowProc(hwnd, msg, wp, lp);
    }
    update_scroll();
    if (g_scroll != old) InvalidateRect(hwnd, NULL, FALSE);
    return 0;
}

/* ------------------------------------------------------------------ conversas */

static void fill_list(void)
{
    int i, sel = -1;
    SendMessage(g_list, WM_SETREDRAW, FALSE, 0);
    SendMessage(g_list, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < g_count; i++) {
        SendMessage(g_list, LB_ADDSTRING, 0, (LPARAM)i);
        if (strcmp(g_dialogs[i].id, g_cur) == 0) sel = i;
    }
    if (sel >= 0) SendMessage(g_list, LB_SETCURSEL, sel, 0);
    SendMessage(g_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_list, NULL, TRUE);
}

static void draw_dialog(const DRAWITEMSTRUCT *di)
{
    HDC dc = di->hDC;
    RECT r = di->rcItem, t;
    DIALOG *d;
    int sel = (di->itemState & ODS_SELECTED) != 0;
    COLORREF fg = sel ? C_WHITE : C_TEXT, sub = sel ? RGB(0xE4, 0xF1, 0xFA) : C_GRAY;
    int badge_w = 0;
    char num[12];
    if ((int)di->itemID < 0 || (int)di->itemID >= g_count) return;
    d = &g_dialogs[di->itemID];
    fill_rect(dc, r.left, r.top, r.right, r.bottom, sel ? C_BLUE_SEL : C_WHITE);
    draw_avatar(dc, r.left + 8, r.top + 6, 36, d->id, d->title);
    /* hora */
    SetRect(&t, r.left + 52, r.top + 7, r.right - 8, r.top + 23);
    text_at(dc, g_small, sub, &t, d->when, DT_RIGHT | DT_SINGLELINE);
    /* nome */
    SetRect(&t, r.left + 52, r.top + 6, r.right - 46, r.top + 24);
    rich_at(dc, g_bold, fg, &t, d->title, DT_SINGLELINE | DT_END_ELLIPSIS);
    /* contador de nao lidas */
    if (d->unread > 0) {
        SIZE sz;
        HFONT old = (HFONT)SelectObject(dc, g_bold);
        sprintf(num, "%d", d->unread > 999 ? 999 : d->unread);
        GetTextExtentPoint32(dc, num, (int)strlen(num), &sz);
        SelectObject(dc, old);
        badge_w = sz.cx + 12;
        if (badge_w < 20) badge_w = 20;
        round_box(dc, r.right - 8 - badge_w, r.top + 26, r.right - 8, r.top + 44, 18,
                  sel ? C_WHITE : (d->muted ? C_MUTED : C_BADGE), sel ? C_WHITE : (d->muted ? C_MUTED : C_BADGE));
        SetRect(&t, r.right - 8 - badge_w, r.top + 26, r.right - 8, r.top + 44);
        text_at(dc, g_bold, sel ? C_BLUE_SEL : C_WHITE, &t, num, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        badge_w += 6;
    }
    /* previa */
    SetRect(&t, r.left + 52, r.top + 27, r.right - 8 - badge_w, r.top + 44);
    rich_at(dc, g_font, sub, &t, d->preview, DT_SINGLELINE | DT_END_ELLIPSIS);
    if (!sel) {
        fill_rect(dc, r.left + 52, r.bottom - 1, r.right, r.bottom, C_LINE);
    }
}

static void load_dialogs(void)
{
    char path[256], *resp, *cursor, *line, *f[8];
    int n;
    HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    make_path(path, "dialogs", "n=60");
    resp = http("GET", path, NULL, 30);
    SetCursor(old);
    if (!resp) {
        set_status("Sem conex\xe3o com a ponte do Telegram. Confira o TG98.INI e a rede.");
        return;
    }
    cursor = resp;
    line = next_line(&cursor);
    if (!line || strncmp(line, "OK", 2) != 0) {
        char msg[256];
        sprintf(msg, "Erro da ponte: %.200s", line ? line : "(vazio)");
        set_status(msg);
        free(resp);
        return;
    }
    g_count = 0;
    while ((line = next_line(&cursor)) != NULL && g_count < MAX_DIALOGS) {
        n = split_tabs(line, f, 8);
        if (n < 6) continue;
        copyz(g_dialogs[g_count].id, f[0], sizeof(g_dialogs[0].id));
        g_dialogs[g_count].unread = atoi(f[1]);
        g_dialogs[g_count].muted = atoi(f[2]);
        copyz(g_dialogs[g_count].title, f[3], sizeof(g_dialogs[0].title));
        copyz(g_dialogs[g_count].when, f[4], sizeof(g_dialogs[0].when));
        copyz(g_dialogs[g_count].preview, f[5], sizeof(g_dialogs[0].preview));
        {   /* a previa vem com 0x1F no lugar das quebras de linha */
            char *p;
            for (p = g_dialogs[g_count].preview; *p; p++) if (*p == '\x1f') *p = ' ';
        }
        g_count++;
    }
    free(resp);
    fill_list();
}

static int find_dialog(const char *id)
{
    int i;
    for (i = 0; i < g_count; i++)
        if (strcmp(g_dialogs[i].id, id) == 0) return i;
    return -1;
}

/* Copia o texto trocando 0x1F por CRLF. */
static char *convert_text(const char *text)
{
    int extra = 0;
    const char *p;
    char *out, *q;
    for (p = text; *p; p++) if (*p == '\x1f') extra++;
    out = (char *)malloc(strlen(text) + extra + 1);
    if (!out) return NULL;
    for (p = text, q = out; *p; p++) {
        if (*p == '\x1f') {
            *q++ = '\r';
            *q++ = '\n';
        } else {
            *q++ = *p;
        }
    }
    *q = '\0';
    return out;
}

static void load_messages(void)
{
    char path[256], extra[96], *resp, *cursor, *line, *f[6], status[160];
    int n, idx;
    HCURSOR old;
    if (!g_cur[0]) return;
    sprintf(extra, "chat=%s&n=40&read=1&p=1", g_cur);
    make_path(path, "messages", extra);
    old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    resp = http("GET", path, NULL, 30);
    SetCursor(old);
    if (!resp) {
        set_status("Sem conex\xe3o com a ponte do Telegram.");
        return;
    }
    cursor = resp;
    line = next_line(&cursor);
    if (!line || strncmp(line, "OK", 2) != 0) {
        sprintf(status, "Erro: %.140s", line ? line : "(vazio)");
        set_status(status);
        free(resp);
        return;
    }
    free_msgs();
    while ((line = next_line(&cursor)) != NULL && g_nmsgs < MAX_MSGS) {
        CHATMSG *m = &g_msgs[g_nmsgs];
        n = split_tabs(line, f, 6);
        if (n < 5) continue;
        m->text = convert_text(f[4]);
        if (!m->text) break;
        m->out = atoi(f[2]);
        copyz(m->id, f[0], sizeof(m->id));
        m->pw = m->ph = 0;
        if (n >= 6 && sscanf(f[5], "%dx%d", &m->pw, &m->ph) != 2) m->pw = m->ph = 0;
        if (m->pw <= 0 || m->ph <= 0 || m->pw > 640 || m->ph > 480) m->pw = m->ph = 0;
        copyz(m->when, f[1], sizeof(m->when));
        copyz(m->sender, f[3], sizeof(m->sender));
        g_nmsgs++;
    }
    free(resp);
    idx = find_dialog(g_cur);
    if (idx >= 0) g_dialogs[idx].unread = 0;
    sprintf(g_subtitle, "%d mensage%s", g_nmsgs, g_nmsgs == 1 ? "m" : "ns");
    invalidate_header();
    set_status("Enter envia, Shift+Enter quebra a linha. O sorriso escolhe um emoji. Duplo clique copia (ou amplia a foto).");
    fill_list();
    layout_chat();
    scroll_to_bottom();
}

static void send_message(void)
{
    char path[256], extra[64], *text, *resp;
    int len;
    if (!g_cur[0]) {
        set_status("Escolha uma conversa na lista.");
        return;
    }
    len = GetWindowTextLength(g_input);
    if (len <= 0) return;
    text = (char *)malloc(len + 1);
    if (!text) return;
    GetWindowText(g_input, text, len + 1);
    sprintf(extra, "chat=%s", g_cur);
    make_path(path, "send", extra);
    resp = http("POST", path, text, 30);
    free(text);
    if (resp && strncmp(resp, "OK", 2) == 0) {
        SetWindowText(g_input, "");
        load_messages();
    } else {
        set_status("N\xe3o consegui enviar. A ponte do Telegram respondeu?");
    }
    if (resp) free(resp);
    SetFocus(g_input);
}

/* ------------------------------------------------------------------ escuta */

/* Thread que espera mensagens novas (/poll) e avisa a janela. */
static DWORD WINAPI poll_thread(LPVOID unused)
{
    char path[256], extra[64], *resp, *cursor, *line, *f[3];
    long seq = 0;
    int online = -1;
    (void)unused;
    while (!g_quit) {
        sprintf(extra, "since=%ld&wait=25", seq);
        make_path(path, "poll", extra);
        resp = http("GET", path, NULL, 45);
        if (!resp || strncmp(resp, "OK", 2) != 0) {
            if (online != 0) PostMessage(g_main, WM_TG_STATE, 0, 0);
            online = 0;
            if (resp) free(resp);
            Sleep(5000);
            continue;
        }
        if (online != 1) PostMessage(g_main, WM_TG_STATE, 1, 0);
        online = 1;
        cursor = resp;
        line = next_line(&cursor);
        if (split_tabs(line, f, 3) >= 2) {
            long now = atol(f[1]);
            int first = (seq == 0);
            seq = now;
            while ((line = next_line(&cursor)) != NULL)
                if (!first) PostMessage(g_main, WM_TG_EVENT, 0, (LPARAM)xstrdup(line));
        }
        free(resp);
    }
    return 0;
}

static void on_event(char *line)
{
    char *f[7], tip[64];
    int n, idx, out, muted, foreground;
    n = split_tabs(line, f, 7);
    if (n < 7) return;
    out = atoi(f[2]);
    muted = atoi(f[3]);
    foreground = (GetForegroundWindow() == g_main) && IsWindowVisible(g_main) && !IsIconic(g_main);
    if (strcmp(f[1], g_cur) == 0 && foreground) {
        load_messages();
        return;
    }
    idx = find_dialog(f[1]);
    if (idx < 0) {
        load_dialogs();
        idx = find_dialog(f[1]);
    } else {
        if (!out) g_dialogs[idx].unread++;
        copyz(g_dialogs[idx].preview, f[6], sizeof(g_dialogs[idx].preview));
        {
            char *p;
            for (p = g_dialogs[idx].preview; *p; p++) if (*p == '\x1f') *p = ' ';
        }
        fill_list();
    }
    if (strcmp(f[1], g_cur) == 0) load_messages();
    if (out || muted) return;
    g_new++;
    update_title();
    {
        char *who = emoji_to_names(f[5][0] ? f[5] : f[4]), *what = emoji_to_names(f[6]);
        _snprintf(tip, sizeof(tip) - 1, "%s: %s", who ? who : "", what ? what : "");
        tip[sizeof(tip) - 1] = '\0';
        if (who) free(who);
        if (what) free(what);
    }
    tray_update(tip, 1);
    if (!foreground) {
        FlashWindow(g_main, TRUE);
        MessageBeep(MB_ICONASTERISK);
    }
}

/* ------------------------------------------------------------------ janela */

static LRESULT CALLBACK input_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && wp == VK_RETURN && !(GetKeyState(VK_SHIFT) & 0x8000)) {
        send_message();
        return 0;
    }
    if (msg == WM_CHAR && wp == '\r' && !(GetKeyState(VK_SHIFT) & 0x8000)) return 0;
    return CallWindowProc(g_input_proc, hwnd, msg, wp, lp);
}

static void layout(int w, int h)
{
    int right = w - LEFT_W - 1;
    MoveWindow(g_list, 0, HEAD_H, LEFT_W, h - HEAD_H - STATUS_H, TRUE);
    MoveWindow(g_chat, LEFT_W + 1, HEAD_H, right, h - HEAD_H - INPUT_H - STATUS_H, TRUE);
    MoveWindow(g_input, LEFT_W + 12, h - STATUS_H - INPUT_H + 10, right - 154, INPUT_H - 20, TRUE);
    MoveWindow(g_emoji_btn, w - 134, h - STATUS_H - INPUT_H + 11, 32, INPUT_H - 22, TRUE);
    MoveWindow(g_send, w - 98, h - STATUS_H - INPUT_H + 11, 86, INPUT_H - 22, TRUE);
}

static void paint_main(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT r, t;
    char line[128];
    GetClientRect(hwnd, &r);
    /* cabecalho da esquerda: azul com o nome do programa */
    fill_rect(dc, 0, 0, LEFT_W, HEAD_H, C_BLUE);
    DrawIconEx(dc, 10, (HEAD_H - 24) / 2, g_icon, 24, 24, 0, NULL, DI_NORMAL);
    SetRect(&t, 42, 6, LEFT_W - 8, 24);
    text_at(dc, g_big, C_WHITE, &t, "Telegram 98", DT_SINGLELINE);
    if (g_online) sprintf(line, "conectado como %.40s", g_me);
    else strcpy(line, "conectando...");
    if (has_emoji(line)) {
        char *plain = emoji_to_names(line);
        if (plain) {
            copyz(line, plain, sizeof(line));
            free(plain);
        }
    }
    SetRect(&t, 42, 24, LEFT_W - 8, 40);
    text_at(dc, g_small, RGB(0xD5, 0xE4, 0xF0), &t, line, DT_SINGLELINE | DT_END_ELLIPSIS);
    /* cabecalho da direita: conversa aberta */
    fill_rect(dc, LEFT_W, 0, r.right, HEAD_H - 1, C_WHITE);
    fill_rect(dc, LEFT_W, HEAD_H - 1, r.right, HEAD_H, C_LINE);
    fill_rect(dc, LEFT_W, 0, LEFT_W + 1, r.bottom - STATUS_H, C_LINE);
    if (g_cur[0]) {
        draw_avatar(dc, LEFT_W + 12, 6, 32, g_cur, g_cur_title);
        SetRect(&t, LEFT_W + 54, 6, r.right - 10, 24);
        rich_at(dc, g_bold, C_TEXT, &t, g_cur_title, DT_SINGLELINE | DT_END_ELLIPSIS);
        SetRect(&t, LEFT_W + 54, 24, r.right - 10, 40);
        text_at(dc, g_small, C_GRAY, &t, g_subtitle, DT_SINGLELINE);
    } else {
        SetRect(&t, LEFT_W + 14, 0, r.right - 10, HEAD_H);
        text_at(dc, g_font, C_GRAY, &t, "Nenhuma conversa aberta", DT_SINGLELINE | DT_VCENTER);
    }
    /* faixa da digitacao */
    fill_rect(dc, LEFT_W + 1, r.bottom - STATUS_H - INPUT_H, r.right, r.bottom - STATUS_H, C_WHITE);
    fill_rect(dc, LEFT_W + 1, r.bottom - STATUS_H - INPUT_H, r.right, r.bottom - STATUS_H - INPUT_H + 1, C_LINE);
    /* barra de status */
    fill_rect(dc, 0, r.bottom - STATUS_H, r.right, r.bottom, GetSysColor(COLOR_BTNFACE));
    fill_rect(dc, 0, r.bottom - STATUS_H, r.right, r.bottom - STATUS_H + 1, GetSysColor(COLOR_BTNSHADOW));
    SetRect(&t, 8, r.bottom - STATUS_H + 1, r.right - 8, r.bottom);
    text_at(dc, g_font, GetSysColor(COLOR_BTNTEXT), &t, g_status, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    EndPaint(hwnd, &ps);
}

static void draw_send_button(const DRAWITEMSTRUCT *di)
{
    RECT r = di->rcItem;
    int down = (di->itemState & ODS_SELECTED) != 0;
    COLORREF c = down ? RGB(0x3A, 0x86, 0xC4) : C_BADGE;
    fill_rect(di->hDC, r.left, r.top, r.right, r.bottom, C_WHITE);
    round_box(di->hDC, r.left, r.top, r.right, r.bottom, 10, c, c);
    if (down) OffsetRect(&r, 1, 1);
    text_at(di->hDC, g_bold, C_WHITE, &r, "Enviar", DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (di->itemState & ODS_FOCUS) {
        InflateRect(&r, -4, -4);
        DrawFocusRect(di->hDC, &r);
    }
}

static HWND child(const char *cls, const char *text, DWORD style, DWORD ex, int id)
{
    HWND h = CreateWindowEx(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10,
                            g_main, (HMENU)id, g_inst, NULL);
    SendMessage(h, WM_SETFONT, (WPARAM)g_font, TRUE);
    return h;
}

static void restore_window(void)
{
    ShowWindow(g_main, SW_SHOW);
    ShowWindow(g_main, SW_RESTORE);
    SetForegroundWindow(g_main);
    g_new = 0;
    update_title();
    tray_update(APP_TITLE " - Telegram", 0);
    if (g_cur[0]) load_messages();
}

static void open_dialog(int sel)
{
    if (sel < 0 || sel >= g_count) return;
    copyz(g_cur, g_dialogs[sel].id, sizeof(g_cur));
    copyz(g_cur_title, g_dialogs[sel].title, sizeof(g_cur_title));
    g_subtitle[0] = '\0';
    free_msgs();
    InvalidateRect(g_chat, NULL, FALSE);
    invalidate_header();
    load_messages();
    SetFocus(g_input);
}

static LRESULT CALLBACK main_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        HMENU bar = CreateMenu(), menu = CreatePopupMenu();
        g_main = hwnd;
        g_list = child("LISTBOX", "", WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED, 0, IDC_LIST);
        g_chat = child("TG98Chat", "", WS_VSCROLL | WS_TABSTOP, 0, IDC_CHAT);
        g_input = child("EDIT", "", WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | WS_TABSTOP | WS_BORDER, 0, IDC_INPUT);
        g_send = child("BUTTON", "Enviar", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEND);
        g_emoji_btn = child("BUTTON", "Emoji", BS_OWNERDRAW, 0, IDC_EMOJI);
        g_picker = CreateWindowEx(WS_EX_TOOLWINDOW, "TG98Emoji", "Emoji", WS_POPUP | WS_BORDER, 0, 0, 10, 10,
                                  hwnd, NULL, g_inst, NULL);
        SendMessage(g_input, EM_LIMITTEXT, 4000, 0);
        g_input_proc = (WNDPROC)SetWindowLong(g_input, GWL_WNDPROC, (LONG)input_proc);
        AppendMenu(menu, MF_STRING, IDM_REFRESH, "&Atualizar\tF5");
        AppendMenu(menu, MF_STRING, IDM_COPY, "&Copiar conversa");
        AppendMenu(menu, MF_STRING, IDM_ABOUT, "&Sobre o TG98");
        AppendMenu(menu, MF_SEPARATOR, 0, NULL);
        AppendMenu(menu, MF_STRING, IDM_EXIT, "Sai&r");
        AppendMenu(bar, MF_POPUP, (UINT)menu, "&Telegram");
        SetMenu(hwnd, bar);
        tray_update(APP_TITLE " - Telegram", 0);
        return 0;
    }
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT *mi = (MEASUREITEMSTRUCT *)lp;
        if (mi->CtlID == IDC_LIST) mi->itemHeight = ROW_H;
        return TRUE;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *di = (DRAWITEMSTRUCT *)lp;
        if (di->CtlID == IDC_LIST) draw_dialog(di);
        else if (di->CtlID == IDC_SEND) draw_send_button(di);
        else if (di->CtlID == IDC_EMOJI) draw_emoji_button(di);
        return TRUE;
    }
    case WM_CTLCOLORLISTBOX:
        return (LRESULT)g_white_brush;
    case WM_PAINT:
        paint_main(hwnd);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = 560;
        mm->ptMinTrackSize.y = 380;
        return 0;
    }
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) {
            ShowWindow(hwnd, SW_HIDE);   /* fica so na bandeja */
            return 0;
        }
        layout(LOWORD(lp), HIWORD(lp));
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE && g_new) {
            g_new = 0;
            update_title();
            tray_update(APP_TITLE " - Telegram", 0);
        }
        break;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_LIST:
            if (HIWORD(wp) == LBN_SELCHANGE)
                open_dialog((int)SendMessage(g_list, LB_GETCURSEL, 0, 0));
            return 0;
        case IDC_SEND:
            send_message();
            return 0;
        case IDC_EMOJI:
            toggle_picker();
            return 0;
        case IDM_REFRESH:
            load_dialogs();
            load_messages();
            return 0;
        case IDM_COPY: {
            int i, size = 1;
            char *all;
            for (i = 0; i < g_nmsgs; i++) size += (int)strlen(g_msgs[i].text) + 80;
            all = (char *)malloc(size);
            if (!all) return 0;
            all[0] = '\0';
            for (i = 0; i < g_nmsgs; i++) {
                sprintf(all + strlen(all), "[%s] %s: ", g_msgs[i].when, g_msgs[i].out ? "Voc\xea" : g_msgs[i].sender);
                strcat(all, g_msgs[i].text);
                strcat(all, "\r\n");
            }
            copy_text(all);
            set_status("Conversa copiada para a \xe1rea de transfer\xeancia.");
            free(all);
            return 0;
        }
        case IDM_ABOUT:
            MessageBox(hwnd, "TG98 " APP_VERSION " - Telegram para Windows 98\n\n"
                       "As mensagens passam por uma ponte (gateway.py)\n"
                       "que fala com o Telegram pela sua conta.\n\n"
                       "Enter envia, Shift+Enter quebra a linha.\n"
                       "Duplo clique num bal\xe3o copia a mensagem;\n"
                       "numa foto, abre a foto grande.\n"
                       "Minimizar deixa o TG98 s\xf3 na bandeja.\n"
                       "O bot\xe3o do sorriso escolhe um emoji (vai como :nome:).\n\n"
                       "Emojis: Twemoji (CC-BY 4.0), github.com/jdecked/twemoji\n\n"
                       "\xa9 Copyright Eliel9012 2026", APP_TITLE, MB_ICONINFORMATION);
            return 0;
        case IDM_EXIT:
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_TG_PHOTO:
        on_photo((PHOTO_JOB *)lp);
        return 0;
    case WM_TG_EVENT:
        if (lp) {
            on_event((char *)lp);
            free((void *)lp);
        }
        return 0;
    case WM_TG_STATE:
        if (wp) {
            char path[160], *resp, *cursor, *line, *f[3];
            make_path(path, "ping", "");
            resp = http("GET", path, NULL, 15);
            if (resp) {
                cursor = resp;
                line = next_line(&cursor);
                if (line && split_tabs(line, f, 3) >= 2 && strcmp(f[0], "OK") == 0) {
                    copyz(g_me, f[1], sizeof(g_me));
                    g_online = 1;
                    set_status("Pronto. Escolha uma conversa \xe0 esquerda.");
                    invalidate_header();
                }
                free(resp);
            }
            if (g_count == 0) load_dialogs();
        } else {
            g_online = 0;
            invalidate_header();
            set_status("Sem conex\xe3o com a ponte do Telegram. Tentando de novo...");
        }
        return 0;
    case WM_TG_TRAY:
        if (lp == WM_LBUTTONDBLCLK || lp == WM_LBUTTONUP) restore_window();
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_quit = 1;
        tray_remove();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static void read_config(void)
{
    char ini[MAX_PATH], *slash;
    GetModuleFileName(NULL, ini, MAX_PATH);
    slash = strrchr(ini, '\\');
    if (slash) strcpy(slash + 1, "TG98.INI");
    else strcpy(ini, "TG98.INI");
    GetPrivateProfileString("tg98", "host", g_host, g_host, sizeof(g_host), ini);
    g_port = GetPrivateProfileInt("tg98", "port", g_port, ini);
    GetPrivateProfileString("tg98", "key", "", g_key, sizeof(g_key), ini);
}

static void make_fonts(void)
{
    /* MS Sans Serif: a fonte de sistema do Windows 9x (bitmap em 8, 10 e 12 pt) */
    g_font = make_font(-11, FW_NORMAL, "MS Sans Serif");
    g_bold = make_font(-11, FW_BOLD, "MS Sans Serif");
    g_small = make_font(-11, FW_NORMAL, "MS Sans Serif");
    g_big = make_font(-16, FW_BOLD, "MS Sans Serif");
    g_avatar = make_font(-13, FW_BOLD, "MS Sans Serif");
}

/* Janela inicial cabe na tela (o CF-27 tem 800x600): no maximo 90% da area util, centralizada.
 * Maximizar continua no botao da barra de titulo. */
static void fit_window(int *x, int *y, int *w, int *h)
{
    RECT wa;
    int aw, ah;

    if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0)) {
        wa.left = wa.top = 0;
        wa.right = GetSystemMetrics(SM_CXSCREEN);
        wa.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    aw = wa.right - wa.left;
    ah = wa.bottom - wa.top;
    if (*w > aw * 9 / 10) *w = aw * 9 / 10;
    if (*h > ah * 9 / 10) *h = ah * 9 / 10;
    if (*w < 320) *w = 320;
    if (*h < 240) *h = 240;
    *x = wa.left + (aw - *w) / 2;
    *y = wa.top + (ah - *h) / 2;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    WSADATA wsa;
    MSG msg;
    HACCEL accel;
    ACCEL keys[1];
    DWORD tid;
    HWND other;
    int win_x, win_y, win_w = 760, win_h = 520;
    (void)prev;
    (void)cmd;

    other = FindWindow("TG98Main", NULL);
    if (other) {                    /* ja aberto: traz para a frente */
        ShowWindow(other, SW_SHOW);
        ShowWindow(other, SW_RESTORE);
        SetForegroundWindow(other);
        return 0;
    }
    g_inst = inst;
    read_config();
    if (!g_key[0]) {
        MessageBox(NULL, "Falta a chave (key=) no TG98.INI, ao lado do TG98.EXE.", APP_TITLE, MB_ICONSTOP);
        return 1;
    }
    if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0) {
        MessageBox(NULL, "O Winsock n\xe3o iniciou.", APP_TITLE, MB_ICONSTOP);
        return 1;
    }
    make_fonts();
    load_emoji();
    g_white_brush = CreateSolidBrush(C_WHITE);
    g_chat_brush = CreateSolidBrush(C_CHAT_BG);
    g_icon = (HICON)LoadImage(inst, MAKEINTRESOURCE(IDI_TG98), IMAGE_ICON, 32, 32, 0);
    g_icon_small = (HICON)LoadImage(inst, MAKEINTRESOURCE(IDI_TG98), IMAGE_ICON, 16, 16, 0);
    if (!g_icon) g_icon = LoadIcon(NULL, IDI_APPLICATION);
    if (!g_icon_small) g_icon_small = g_icon;

    memset(&wc, 0, sizeof(wc));
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = chat_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "TG98Chat";
    RegisterClass(&wc);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = picker_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "TG98Emoji";
    RegisterClass(&wc);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = viewer_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "TG98Foto";
    RegisterClass(&wc);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = main_proc;
    wc.hInstance = inst;
    wc.hIcon = g_icon;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = NULL;
    wc.lpszClassName = "TG98Main";
    RegisterClass(&wc);
    fit_window(&win_x, &win_y, &win_w, &win_h);
    CreateWindow("TG98Main", APP_TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, win_x, win_y, win_w, win_h,
                 NULL, NULL, inst, NULL);
    update_title();
    ShowWindow(g_main, show);
    UpdateWindow(g_main);
    keys[0].fVirt = FVIRTKEY;
    keys[0].key = VK_F5;
    keys[0].cmd = IDM_REFRESH;
    accel = CreateAcceleratorTable(keys, 1);
    CreateThread(NULL, 0, poll_thread, NULL, 0, &tid);
    while (GetMessage(&msg, NULL, 0, 0)) {
        if (!TranslateAccelerator(g_main, accel, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }
    WSACleanup();
    return 0;
}

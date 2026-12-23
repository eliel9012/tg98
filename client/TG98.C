/*
 * TG98 - mensageiro do Telegram para Windows 95, 98, ME e NT 4.0.
 * Fala HTTP simples com a ponte gateway.py, que conversa com o Telegram.
 * C89 + Win32 ANSI + GDI + COMCTL32 + Winsock 1.1. Compila no Open Watcom (wcl386 -cc), no GCC 3.4 do Dev-C++
 * (gcc -x c) e, para o Windows NT PowerPC, com ntppc/build.sh.
 *
 * A janela nunca espera a rede: cada pedido vira um JOB numa fila, uma thread faz o HTTP e devolve o resultado
 * por mensagem (WM_TG_DONE). So a janela mexe nos dados da tela.
 *
 * Configuracao em TG98.INI, ao lado do EXE (ou em Arquivo > Configurar conexao):
 *   [tg98]
 *   host=192.168.1.10
 *   port=9870
 *   key=...
 */
#include <windows.h>
#include <winsock.h>
#include <shellapi.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APP_TITLE   "TG98"
#define APP_VERSION "2.0"
#ifdef _M_PPC
#define APP_SYSTEM   "Windows NT 4.0 PowerPC"
#define APP_COMPILER "Feito com GCC."
#else
#define APP_SYSTEM   "Windows 95, 98, ME e NT 4.0"
#define APP_COMPILER "Feito com Open Watcom C."
#endif

#define WM_TG_EVENT (WM_APP + 1)     /* mensagem nova: lParam = linha do /poll */
#define WM_TG_STATE (WM_APP + 2)     /* wParam: 0 sem ponte, 1 ligou, 2 algo mudou */
#define WM_TG_TRAY  (WM_APP + 3)
#define WM_TG_DONE  (WM_APP + 4)     /* lParam = JOB pronto */
#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A
#endif
#ifndef TBSTYLE_FLAT
#define TBSTYLE_FLAT 0x0800
#endif

#define IDI_TG98    1
#define IDB_EMOJI   2
#define IDB_EMOJIM  3
#define IDB_TOOLS   4
#define IDB_SIGNS   5

#define IDC_LIST    101
#define IDC_CHAT    102
#define IDC_INPUT   103
#define IDC_SEND    104
#define IDC_EMOJI   105
#define IDC_FIND    106
#define IDC_BAR     107
#define IDC_STATUS  108
#define IDC_HOST    111
#define IDC_PORT    112
#define IDC_KEY     113

#define IDM_REFRESH 201
#define IDM_ABOUT   202
#define IDM_EXIT    203
#define IDM_COPYALL 204
#define IDM_COPY    205
#define IDM_FIND    206
#define IDM_CONFIG  207
#define IDM_NEXT    208
#define IDM_CLOSE   209
#define IDM_OLDER   210
#define IDM_PHOTO   211
#define IDM_OPEN    212
#define IDM_BAR     220              /* daqui a IDM_LAST: opcoes liga/desliga, na ordem de g_opt */
#define IDM_STATUS  221
#define IDM_PREVIEW 222
#define IDM_UNREAD  223
#define IDM_SOUND   224
#define IDM_TRAY    225
#define IDM_LAST    225

#define TIMER_OPEN  1                /* setas na lista: so abre a conversa quando elas param */
#define TIMER_LIST  2                /* confere a lista com a ponte um pouco depois de mensagens novas */
#define TIMER_SEEN  3                /* a janela veio para a frente */

#define MAX_DIALOGS 100
#define MAX_MSGS    220
#define MAX_PEND    16
#define MAX_PHOTOS  32

#include "EMOJI.H"

/* medidas */
#define GAP       4
#define HEAD_H    24
#define FIND_H    21
#define INPUT_H   46
#define TIME_W    40
#define LINK_H    20
#define SIGN      16

enum { SIGN_PERSON, SIGN_GROUP, SIGN_NOTES, SIGN_ON, SIGN_OFF };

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
    int pend;                        /* 0 = veio da ponte; senao o numero do envio ainda sem resposta */
    char day[8], when[24];           /* "22/12" (vazio = hoje) e "18:30" */
    char sender[48];
    char *text;
    char id[16];
    int pw, ph;                      /* tamanho da foto que a ponte manda (0 = sem foto) */
    int dw, dh;                      /* tamanho em que ela aparece */
    int y, h;                        /* posicao no papel e altura total */
    int sep, head;                   /* comeca um dia? mostra "Fulano diz:"? */
} CHATMSG;

/* o que foi enviado e a ponte ainda nao confirmou */
typedef struct {
    int serial;
    char chat[24];
    char *text;
} PEND;

typedef struct DRAFT {
    struct DRAFT *next;
    char chat[24];
    char *text;
} DRAFT;

/* fotos recebidas: a ponte manda BMP de 8 bits; ficam aqui entre uma recarga e outra da conversa */
enum { PH_LOADING = 1, PH_OK, PH_FAIL };
typedef struct {
    char chat[24], id[16];
    int state;
    char *data;                      /* bmi e bits apontam para dentro */
    BITMAPINFO *bmi;
    const char *bits;
} PHOTO;

enum { JOB_PING, JOB_DIALOGS, JOB_MESSAGES, JOB_SEND, JOB_PHOTO, JOB_BIG };
typedef struct JOB {
    struct JOB *next;
    int kind, serial, timeout, read;
    char chat[24], id[16], who[48];
    char path[300];
    char *body;
    char *data;                      /* resposta (NULL = a ponte nao respondeu) */
    int len;
} JOB;

typedef struct {
    HANDLE count;                    /* semaforo: quantos JOBs entraram */
    JOB *first;
} QUEUE;

typedef struct {
    char host[128];
    int port;
    char key[80];
} CONFIG;

static HINSTANCE g_inst;
static HWND g_main, g_list, g_chat, g_input, g_send, g_emoji_btn, g_find, g_picker, g_bar, g_statusbar, g_viewer;
static HFONT g_font, g_bold;
static HICON g_icon, g_icon_small;
static HPALETTE g_pal;               /* so em telas de 256 cores */
static WNDPROC g_input_proc, g_list_proc, g_find_proc;
static CRITICAL_SECTION g_lock;      /* protege g_cfg, as filas e g_poll_sock */
static CONFIG g_cfg = { "192.168.1.10", 9870, "" };
static QUEUE g_queue[2];             /* 0 = texto, 1 = fotos: foto lenta nao segura mensagem */
static SOCKET g_poll_sock = INVALID_SOCKET;
static volatile int g_quit = 0;
static char g_ini[MAX_PATH];
static int g_opt[6] = { 1, 1, 1, 0, 1, 1 };       /* barra, status, previa, so nao lidas, som, bandeja */
static const char *const OPT_NAME[6] = { "toolbar", "statusbar", "preview", "unreadonly", "sound", "tray" };
#define OPT(id) g_opt[(id) - IDM_BAR]

static DIALOG g_dialogs[MAX_DIALOGS];
static int g_count = 0;
static int g_order[MAX_DIALOGS], g_shown = 0;     /* conversas que passam pela busca */
static char g_filter[40] = "";
static int g_key_sel = 0;
static char g_cur[24] = "", g_cur_title[64] = "";
static char g_me[64] = "";
static int g_online = -1;            /* -1 = ainda tentando */
static CHATMSG g_msgs[MAX_MSGS];
static int g_nmsgs = 0;
static int g_want = 40;              /* quantas mensagens pedir */
static int g_loaded = 0;             /* a conversa aberta ja chegou? */
static int g_stale = 0;              /* chegou mensagem dela com a janela atras */
static int g_mark = -1;              /* mensagem marcada */
static int g_total_h = 0, g_scroll = 0, g_chat_w = 0, g_chat_h = 0;
static PEND g_pend[MAX_PEND];
static int g_serial = 0;
static DRAFT *g_drafts;
static PHOTO g_photos[MAX_PHOTOS];
static int g_photo_next = 0, g_photo_busy = 0;
static char *g_view_data;
static BITMAPINFO *g_view_bmi;
static const char *g_view_bits;
static int g_tray = 0, g_new = 0;    /* g_new: mensagens novas desde a ultima vez que a janela foi vista */
static int g_left = 200, g_drag = 0;
static RECT g_head;
static HDC g_emo_dc, g_emom_dc, g_sign_dc, g_signm_dc;   /* folhas de imagens e mascaras (1 = transparente) */
static int g_pick_hot = 0;

static void load_messages(void);
static void load_dialogs(void);
static void open_dialog(int index, int focus);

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
/* ------------------------------------------------------------------ texto e emojis */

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
    HBITMAP color = (HBITMAP)LoadImage(g_inst, MAKEINTRESOURCE(IDB_EMOJI), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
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

/* altura de uma linha de texto na fonte escolhida em dc */
static int text_line(HDC dc)
{
    TEXTMETRIC tm;
    GetTextMetrics(dc, &tm);
    return tm.tmHeight;
}

static int text_h(HDC dc, HFONT font)
{
    HFONT old = (HFONT)SelectObject(dc, font);
    int h = text_line(dc);
    SelectObject(dc, old);
    return h;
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
    lh = th > EMOJI_SIZE || !has_emoji(text) ? th : EMOJI_SIZE;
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
    if (!has_emoji(text) && !(flags & DT_WORDBREAK)) {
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
/* ------------------------------------------------------------------ paleta, figuras e barra de status */

/* Em 256 cores cada desenho usa a paleta de meio-tom: emojis e fotos ficam com as cores certas. */
static void use_palette(HDC dc)
{
    if (!g_pal) return;
    SelectPalette(dc, g_pal, FALSE);
    RealizePalette(dc);
}

/* Desenho sem piscar: pinta num bitmap e copia de uma vez. */
typedef struct {
    PAINTSTRUCT ps;
    HDC dc, mem;
    HBITMAP bmp, old;
    int w, h;
} BUFFER;

static HDC buffer_begin(HWND hwnd, BUFFER *b)
{
    RECT r;
    b->dc = BeginPaint(hwnd, &b->ps);
    use_palette(b->dc);
    GetClientRect(hwnd, &r);
    b->w = r.right;
    b->h = r.bottom;
    b->mem = CreateCompatibleDC(b->dc);
    b->bmp = CreateCompatibleBitmap(b->dc, r.right > 0 ? r.right : 1, r.bottom > 0 ? r.bottom : 1);
    b->old = (HBITMAP)SelectObject(b->mem, b->bmp);
    use_palette(b->mem);
    return b->mem;
}

static void buffer_end(HWND hwnd, BUFFER *b)
{
    BitBlt(b->dc, 0, 0, b->w, b->h, b->mem, 0, 0, SRCCOPY);
    if (g_pal) SelectPalette(b->mem, (HPALETTE)GetStockObject(DEFAULT_PALETTE), TRUE);
    SelectObject(b->mem, b->old);
    DeleteObject(b->bmp);
    DeleteDC(b->mem);
    if (g_pal) SelectPalette(b->dc, (HPALETTE)GetStockObject(DEFAULT_PALETTE), TRUE);
    EndPaint(hwnd, &b->ps);
}

/* SINAIS.BMP tem fundo cinza: tira dele uma mascara e deixa o fundo preto, como nos emojis. */
static void load_signs(void)
{
    HBITMAP color = (HBITMAP)LoadImage(g_inst, MAKEINTRESOURCE(IDB_SIGNS), IMAGE_BITMAP, 0, 0, 0), mask;
    HDC screen;
    BITMAP bm;
    if (!color) return;
    GetObject(color, sizeof(bm), &bm);
    screen = GetDC(NULL);
    g_sign_dc = CreateCompatibleDC(screen);
    g_signm_dc = CreateCompatibleDC(screen);
    ReleaseDC(NULL, screen);
    mask = CreateBitmap(bm.bmWidth, bm.bmHeight, 1, 1, NULL);
    SelectObject(g_sign_dc, color);
    SelectObject(g_signm_dc, mask);
    SetBkColor(g_sign_dc, GetPixel(g_sign_dc, 0, 0));
    BitBlt(g_signm_dc, 0, 0, bm.bmWidth, bm.bmHeight, g_sign_dc, 0, 0, SRCCOPY);
    SetBkColor(g_sign_dc, RGB(0, 0, 0));
    SetTextColor(g_sign_dc, RGB(255, 255, 255));
    BitBlt(g_sign_dc, 0, 0, bm.bmWidth, bm.bmHeight, g_signm_dc, 0, 0, SRCAND);
}

static void draw_sign(HDC dc, int x, int y, int n)
{
    COLORREF bk, fg;
    if (!g_sign_dc) return;
    bk = SetBkColor(dc, RGB(255, 255, 255));
    fg = SetTextColor(dc, RGB(0, 0, 0));
    BitBlt(dc, x, y, SIGN, SIGN, g_signm_dc, n * SIGN, 0, SRCAND);
    BitBlt(dc, x, y, SIGN, SIGN, g_sign_dc, n * SIGN, 0, SRCPAINT);
    SetBkColor(dc, bk);
    SetTextColor(dc, fg);
}

static void set_status(const char *text)
{
    if (g_statusbar) SendMessage(g_statusbar, SB_SETTEXT, 0, (LPARAM)text);
}

/* As duas divisoes da direita: quantas nao lidas e o estado da ponte. */
static void update_counts(void)
{
    char text[64];
    int i, chats = 0;
    for (i = 0; i < g_count; i++) if (g_dialogs[i].unread > 0) chats++;
    if (!chats) strcpy(text, " Nada novo");
    else sprintf(text, " %d n\343o lida%s", chats, chats > 1 ? "s" : "");
    SendMessage(g_statusbar, SB_SETTEXT, 1, (LPARAM)text);
    SendMessage(g_statusbar, SB_SETTEXT, 2 | SBT_OWNERDRAW, 0);
    SendMessage(g_bar, TB_ENABLEBUTTON, IDM_NEXT, MAKELONG(chats > 0, 0));
}

static int kind_of(const DIALOG *d)
{
    if (d->id[0] == '-') return SIGN_GROUP;
    if (!strcmp(d->title, "Saved Messages") || !strcmp(d->title, "Mensagens salvas")) return SIGN_NOTES;
    return SIGN_PERSON;
}

/* minuscula e sem acento (windows-1252), para a busca */
static char fold(char c)
{
    static const char from[] = "\340\341\342\343\344\345\347\350\351\352\353\354\355\356\357\361\362\363\364\365\366\371\372\373\374\375", to[] = "aaaaaaceeeeiiiinooooouuuuy";
    const char *p;
    unsigned char u = (unsigned char)c;
    if ((u >= 'A' && u <= 'Z') || (u >= 0xC0 && u <= 0xDE && u != 0xD7)) u += 32;
    p = u ? strchr(from, (char)u) : NULL;
    return p ? to[p - from] : (char)u;
}

static int contains(const char *text, const char *find)
{
    int i;
    if (!*find) return 1;
    for (; *text; text++) {
        for (i = 0; find[i] && text[i] && fold(text[i]) == fold(find[i]); i++) ;
        if (!find[i]) return 1;
    }
    return 0;
}

/* O contrario de emoji_to_names: ":joinha:" vira a figura (mensagens que acabaram de sair). */
static char *names_to_emoji(const char *text)
{
    char *out = (char *)malloc(strlen(text) * 2 + 1), *q = out;
    int i, n;
    if (!out) return NULL;
    while (*text) {
        if (*text == ':') {
            for (i = 0; i < EMOJI_N; i++) {
                n = (int)strlen(EMOJI_NAME[i]);
                if (!strncmp(text + 1, EMOJI_NAME[i], n) && text[n + 1] == ':') break;
            }
            if (i < EMOJI_N) {
                *q++ = '\036';
                *q++ = (char)('0' + i / 64);
                *q++ = (char)('0' + i % 64);
                text += n + 2;
                continue;
            }
        }
        *q++ = *text++;
    }
    *q = '\0';
    return out;
}

/* Titulo de janela nao desenha emoji: vai o nome. */
static void plain_text(const char *text, char *out, int size)
{
    char *p = emoji_to_names(text);
    copyz(out, p ? p : text, size);
    free(p);
}

/* ------------------------------------------------------------------ rede: HTTP, filas e escuta */

/*
 * Faz um pedido HTTP/1.0 a ponte. Devolve o corpo (malloc, o chamador libera) ou NULL. Roda so nas threads.
 * watch != NULL guarda ali o socket, para outra thread poder fecha-lo.
 */
static char *http(const char *method, const char *path, const char *body, int timeout, int *out_len, SOCKET *watch)
{
    CONFIG cfg;
    SOCKET s;
    struct sockaddr_in addr;
    struct hostent *he;
    unsigned long ip;
    char *head, *buf, *start;
    int cap = 8192, len = 0, n, bodylen = body ? (int)strlen(body) : 0, sent = 0, ms = timeout * 1000;

    if (out_len) *out_len = 0;
    EnterCriticalSection(&g_lock);
    cfg = g_cfg;
    LeaveCriticalSection(&g_lock);
    ip = inet_addr(cfg.host);
    if (ip == INADDR_NONE) {
        he = gethostbyname(cfg.host);
        if (!he) return NULL;
        memcpy(&ip, he->h_addr_list[0], 4);
    }
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) return NULL;
    if (watch) {
        EnterCriticalSection(&g_lock);
        *watch = s;
        LeaveCriticalSection(&g_lock);
    }
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof(ms));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof(ms));
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)cfg.port);
    addr.sin_addr.s_addr = ip;
    buf = (char *)malloc(cap + 1);
    head = (char *)malloc(strlen(path) + 400);
    if (!buf || !head || connect(s, (struct sockaddr *)&addr, sizeof(addr)) != 0) goto fail;
    sprintf(head, "%s %s&k=%s&e=1 HTTP/1.0\r\nHost: %s\r\nUser-Agent: TG98/" APP_VERSION "\r\nContent-Length: %d\r\n\r\n",
            method, path, cfg.key, cfg.host, bodylen);
    if (send(s, head, (int)strlen(head), 0) <= 0) goto fail;
    while (sent < bodylen) {
        n = send(s, body + sent, bodylen - sent, 0);
        if (n <= 0) goto fail;
        sent += n;
    }
    for (;;) {
        if (len == cap) {
            char *bigger = (char *)realloc(buf, cap * 2 + 1);
            if (!bigger) goto fail;
            buf = bigger;
            cap *= 2;
        }
        n = recv(s, buf + len, cap - len, 0);
        if (n < 0) goto fail;                     /* tempo esgotado no meio: resposta pela metade nao serve */
        if (n == 0) break;
        len += n;
    }
    buf[len] = '\0';
    start = strstr(buf, "\r\n\r\n");
    if (!start) goto fail;
    start += 4;
    len -= (int)(start - buf);
    memmove(buf, start, len);
    buf[len] = '\0';
    if (out_len) *out_len = len;
    goto done;
fail:
    free(buf);
    buf = NULL;
done:
    free(head);
    if (watch) {
        EnterCriticalSection(&g_lock);
        if (*watch == s) *watch = INVALID_SOCKET;
        else s = INVALID_SOCKET;                  /* ja fecharam por fora */
        LeaveCriticalSection(&g_lock);
    }
    if (s != INVALID_SOCKET) closesocket(s);
    return buf;
}

static void free_job(JOB *job)
{
    free(job->body);
    free(job->data);
    free(job);
}

static JOB *new_job(int kind, const char *chat, int timeout)
{
    JOB *job = (JOB *)calloc(1, sizeof(JOB));
    if (!job) return NULL;
    job->kind = kind;
    job->timeout = timeout;
    copyz(job->chat, chat, sizeof(job->chat));
    return job;
}

/* Poe o pedido no fim da fila. replace: um pedido igual que ainda nao saiu perde o sentido. */
static void queue_job(JOB *job, int replace)
{
    QUEUE *q = &g_queue[job->kind >= JOB_PHOTO];
    JOB **p, *dead;
    EnterCriticalSection(&g_lock);
    p = &q->first;
    while (*p) {
        if (replace && (*p)->kind == job->kind) {
            dead = *p;
            *p = dead->next;
            free_job(dead);
        } else p = &(*p)->next;
    }
    *p = job;
    LeaveCriticalSection(&g_lock);
    ReleaseSemaphore(q->count, 1, NULL);
}

static DWORD WINAPI worker_thread(LPVOID arg)
{
    QUEUE *q = (QUEUE *)arg;
    JOB *job;
    while (!g_quit) {
        WaitForSingleObject(q->count, INFINITE);
        EnterCriticalSection(&g_lock);
        job = q->first;
        if (job) q->first = job->next;
        LeaveCriticalSection(&g_lock);
        if (!job) continue;
        job->next = NULL;
        job->data = http(job->body ? "POST" : "GET", job->path, job->body, job->timeout, &job->len, NULL);
        if (g_quit || !PostMessage(g_main, WM_TG_DONE, 0, (LPARAM)job)) free_job(job);
    }
    return 0;
}

/* Espera mensagens novas (/poll) e avisa a janela. */
static DWORD WINAPI poll_thread(LPVOID unused)
{
    char path[80], *resp, *cursor, *line, *f[3], *copy;
    long seq = 0, now;
    int online = -1, zero = 0;
    (void)unused;
    while (!g_quit) {
        /* sem conexao, a primeira escuta volta logo: a janela fica sabendo na hora que a ponte voltou */
        sprintf(path, "/poll?since=%ld&wait=%d", seq, online == 1 ? 25 : 1);
        resp = http("GET", path, NULL, 45, NULL, &g_poll_sock);
        if (g_quit) break;
        if (!resp || strncmp(resp, "OK", 2) != 0) {
            if (online != 0) PostMessage(g_main, WM_TG_STATE, 0, (LPARAM)(resp ? 1 : 0));
            online = 0;
            free(resp);
            Sleep(5000);
            continue;
        }
        if (online != 1) PostMessage(g_main, WM_TG_STATE, 1, 0);
        online = 1;
        cursor = resp;
        line = next_line(&cursor);
        if (split_tabs(line, f, 3) >= 2) {
            now = atoi(f[1]);
            if (now > 0 && seq == 0 && zero) PostMessage(g_main, WM_TG_STATE, 2, 0);
            zero = now == 0;
            while (seq > 0 && (line = next_line(&cursor)) != NULL) {
                copy = xstrdup(line);
                if (copy && !PostMessage(g_main, WM_TG_EVENT, 0, (LPARAM)copy)) free(copy);
            }
            seq = now;
        }
        free(resp);
        /* ponte recem-ligada: com seq 0 ela responde na hora, sem esperar */
        if (seq == 0) Sleep(2000);
    }
    return 0;
}

/* Trocou o endereco ou a chave: larga a escuta antiga, que recomeca com os dados novos. */
static void reconnect(void)
{
    EnterCriticalSection(&g_lock);
    if (g_poll_sock != INVALID_SOCKET) closesocket(g_poll_sock);
    g_poll_sock = INVALID_SOCKET;
    LeaveCriticalSection(&g_lock);
}

/* ------------------------------------------------------------------ fotos */

static unsigned long le32(const char *p)
{
    const unsigned char *u = (const unsigned char *)p;
    return u[0] | (unsigned long)u[1] << 8 | (unsigned long)u[2] << 16 | (unsigned long)u[3] << 24;
}

#define BMP_HEAD 14

/* Confere um BMP de 8 ou 24 bits vindo da ponte. Encosta o cabecalho no comeco do bloco: em endereco multiplo de 4,
 * como o Windows espera (no PowerPC faz diferenca). */
static int parse_bmp(char *data, int len, BITMAPINFO **bmi, const char **bits)
{
    BITMAPINFOHEADER *ih = (BITMAPINFOHEADER *)data;
    long off, h, stride, colors;
    if (!data || len <= BMP_HEAD + (int)sizeof(BITMAPINFOHEADER) || data[0] != 'B' || data[1] != 'M') return 0;
    off = (long)le32(data + 10) - BMP_HEAD;
    len -= BMP_HEAD;
    memmove(data, data + BMP_HEAD, len);
    if (ih->biSize != sizeof(BITMAPINFOHEADER) || ih->biCompression != BI_RGB) return 0;
    if (ih->biBitCount != 8 && ih->biBitCount != 24) return 0;
    h = ih->biHeight < 0 ? -ih->biHeight : ih->biHeight;
    if (ih->biWidth <= 0 || ih->biWidth > 2000 || h <= 0 || h > 2000) return 0;
    colors = ih->biBitCount == 8 ? (ih->biClrUsed ? (long)ih->biClrUsed : 256) : 0;
    stride = (ih->biWidth * ih->biBitCount + 31) / 32 * 4;
    if (colors > 256 || off < (long)sizeof(BITMAPINFOHEADER) + colors * 4 || off > len || stride * h > len - off) return 0;
    *bmi = (BITMAPINFO *)ih;
    *bits = data + off;
    return 1;
}

static int bmp_h(const BITMAPINFO *bmi)
{
    return (int)(bmi->bmiHeader.biHeight < 0 ? -bmi->bmiHeader.biHeight : bmi->bmiHeader.biHeight);
}

static PHOTO *find_photo(const char *chat, const char *id)
{
    int i;
    for (i = 0; i < MAX_PHOTOS; i++)
        if (g_photos[i].state && !strcmp(g_photos[i].id, id) && !strcmp(g_photos[i].chat, chat)) return &g_photos[i];
    return NULL;
}

/* Pede uma foto por vez; quando ela chega o painel redesenha e pede a proxima que estiver na tela. */
static void photo_request(const CHATMSG *m)
{
    PHOTO *ph;
    JOB *job;
    if (g_photo_busy || !m->id[0] || find_photo(g_cur, m->id)) return;
    job = new_job(JOB_PHOTO, g_cur, 30);
    if (!job) return;
    ph = &g_photos[g_photo_next];
    g_photo_next = (g_photo_next + 1) % MAX_PHOTOS;
    free(ph->data);
    memset(ph, 0, sizeof(*ph));
    copyz(ph->chat, g_cur, sizeof(ph->chat));
    copyz(ph->id, m->id, sizeof(ph->id));
    ph->state = PH_LOADING;
    copyz(job->id, m->id, sizeof(job->id));
    sprintf(job->path, "/photo?chat=%s&msg=%s", job->chat, job->id);
    g_photo_busy = 1;
    queue_job(job, 0);
}

static void on_photo(JOB *job)
{
    PHOTO *ph = find_photo(job->chat, job->id);
    g_photo_busy = 0;
    if (ph && ph->state == PH_LOADING) {
        ph->state = PH_FAIL;
        if (parse_bmp(job->data, job->len, &ph->bmi, &ph->bits)) {
            ph->data = job->data;
            job->data = NULL;
            ph->state = PH_OK;
        }
    }
    InvalidateRect(g_chat, NULL, FALSE);
}

static void draw_bmp(HDC dc, int x, int y, int w, int h, const BITMAPINFO *bmi, const char *bits)
{
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchDIBits(dc, x, y, w, h, 0, 0, bmi->bmiHeader.biWidth, bmp_h(bmi), bits, bmi, DIB_RGB_COLORS, SRCCOPY);
}

static LRESULT CALLBACK viewer_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        RECT r;
        HDC dc = BeginPaint(hwnd, &ps);
        use_palette(dc);
        GetClientRect(hwnd, &r);
        if (g_view_bmi) draw_bmp(dc, 0, 0, r.right, r.bottom, g_view_bmi, g_view_bits);
        EndPaint(hwnd, &ps);
        return 0;
    }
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

/* Centraliza sobre a janela principal, sem sair da area de trabalho. */
static void center(HWND hwnd, int w, int h)
{
    RECT m, wa;
    int x, y;
    if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0)) SetRect(&wa, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    if (g_main && IsWindowVisible(g_main) && !IsIconic(g_main)) GetWindowRect(g_main, &m);
    else m = wa;
    x = m.left + (m.right - m.left - w) / 2;
    y = m.top + (m.bottom - m.top - h) / 2;
    if (x + w > wa.right) x = wa.right - w;
    if (y + h > wa.bottom) y = wa.bottom - h;
    if (x < wa.left) x = wa.left;
    if (y < wa.top) y = wa.top;
    SetWindowPos(hwnd, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

/* Duplo clique numa foto: busca a versao grande (ate 640x480), que abre em janela propria quando chega. */
static void ask_big(const CHATMSG *m)
{
    JOB *job = new_job(JOB_BIG, g_cur, 40);
    if (!job) return;
    copyz(job->id, m->id, sizeof(job->id));
    plain_text(m->out ? "" : m->sender, job->who, sizeof(job->who));
    sprintf(job->path, "/photo?chat=%s&msg=%s&big=1", job->chat, job->id);
    queue_job(job, 1);
    set_status("Buscando a foto grande...");
}

static void on_big(JOB *job)
{
    RECT r, wa;
    BITMAPINFO *bmi;
    const char *bits;
    char title[96];
    int w, h, maxw, maxh;
    if (!parse_bmp(job->data, job->len, &bmi, &bits)) {
        set_status("N\343o deu para baixar a foto.");
        return;
    }
    if (g_viewer) DestroyWindow(g_viewer);
    g_view_data = job->data;
    job->data = NULL;
    g_view_bmi = bmi;
    g_view_bits = bits;
    w = (int)bmi->bmiHeader.biWidth;
    h = bmp_h(bmi);
    if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0)) SetRect(&wa, 0, 0, 640, 452);
    maxw = wa.right - wa.left - 12;                 /* a foto inteira tem de caber numa tela de 640x480 */
    maxh = wa.bottom - wa.top - 32;
    if (w > maxw) { h = h * maxw / w; w = maxw; }
    if (h > maxh) { w = w * maxh / h; h = maxh; }
    SetRect(&r, 0, 0, w, h);
    AdjustWindowRectEx(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, 0);
    sprintf(title, "Foto%s%.40s", job->who[0] ? " de " : "", job->who);
    g_viewer = CreateWindowEx(0, "TG98Foto", title, WS_POPUP | WS_CAPTION | WS_SYSMENU, 0, 0, 10, 10, g_main, NULL, g_inst, NULL);
    if (!g_viewer) return;
    center(g_viewer, r.right - r.left, r.bottom - r.top);
    ShowWindow(g_viewer, SW_SHOW);
    set_status("Clique na foto ou aperte Esc para fechar.");
}

/* ------------------------------------------------------------------ bandeja */

static void tray_data(NOTIFYICONDATA *nid)
{
    memset(nid, 0, sizeof(*nid));
    /* tamanho da versao 1 da estrutura: o shell do 98 nao aceita as maiores */
    nid->cbSize = (DWORD)((char *)&nid->szTip - (char *)nid) + 64;
    nid->hWnd = g_main;
    nid->uID = 1;
}

static void tray_update(const char *tip, int alert)
{
    NOTIFYICONDATA nid;
    tray_data(&nid);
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
    tray_data(&nid);
    Shell_NotifyIcon(NIM_DELETE, &nid);
    g_tray = 0;
}

static void update_title(void)
{
    char title[140], name[80];
    const char *s;
    char *p = name;
    for (s = g_cur_title; *s && p < name + sizeof(name) - 1; s += *s == '\036' && s[1] && s[2] ? 3 : 1)
        if (*s != '\036') *p++ = *s;             /* a barra de titulo nao desenha emoji */
    while (p > name && p[-1] == ' ') p--;
    *p = '\0';
    if (g_new > 0) sprintf(title, "(%d) ", g_new);
    else title[0] = '\0';
    sprintf(title + strlen(title), "%s%s%s", g_cur[0] ? name : "", g_cur[0] ? " - " : "", APP_TITLE);
    SetWindowText(g_main, title);
}

static int in_front(void)
{
    return GetForegroundWindow() == g_main && IsWindowVisible(g_main) && !IsIconic(g_main);
}

/* ------------------------------------------------------------------ papel da conversa */

#define TEXT_L 16                    /* recuo do texto */

static void free_msgs(void)
{
    int i;
    for (i = 0; i < g_nmsgs; i++) free(g_msgs[i].text);
    g_nmsgs = 0;
    g_mark = -1;
}

static int older_link(void)
{
    return g_loaded && g_want < 200 && g_nmsgs >= g_want;
}

/* Calcula a posicao de cada mensagem para a largura atual. */
static void layout_chat(void)
{
    HDC dc;
    HFONT old;
    int i, y = 4, maxw = g_chat_w - TEXT_L - TIME_W - 12, line;
    if (!g_chat) return;
    if (maxw < 80) maxw = 80;
    dc = GetDC(g_chat);
    old = (HFONT)SelectObject(dc, g_font);
    line = text_line(dc);
    if (older_link()) y += LINK_H;
    for (i = 0; i < g_nmsgs; i++) {
        CHATMSG *m = &g_msgs[i], *p = i ? m - 1 : NULL;
        m->sep = p ? strcmp(m->day, p->day) != 0 : m->day[0] != '\0';
        m->head = !p || m->sep || p->out != m->out || strcmp(p->sender, m->sender) != 0;
        m->y = y;
        m->h = 2;
        if (m->sep) m->h += LINK_H;
        if (m->head) m->h += 5 + (has_emoji(m->sender) ? EMOJI_SIZE : line) + 1;
        if (m->pw) {
            m->dw = m->pw;
            m->dh = m->ph;
            if (m->dw > maxw - 4) {              /* janela estreita: encolhe a foto */
                m->dh = m->dh * (maxw - 4) / m->dw;
                m->dw = maxw - 4;
            }
            m->h += m->dh + 8;
        }
        if (m->text[0] || !m->pw) m->h += rich_wrap(dc, m->text, 0, 0, maxw, 0, NULL);
        y += m->h;
    }
    SelectObject(dc, old);
    ReleaseDC(g_chat, dc);
    g_total_h = y + 6;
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
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
    si.nMax = g_total_h > 0 ? g_total_h - 1 : 0;
    si.nPage = g_chat_h;
    si.nPos = g_scroll;
    SetScrollInfo(g_chat, SB_VERT, &si, TRUE);
}

static int at_bottom(void)
{
    return g_scroll + g_chat_h >= g_total_h - 8;
}

static int light_window(void)
{
    COLORREF c = GetSysColor(COLOR_WINDOW);
    return GetRValue(c) + GetGValue(c) + GetBValue(c) > 384;
}

/* Cor do nome: as escuras da paleta do Windows, que existem em qualquer modo de video. */
static COLORREF name_color(const CHATMSG *m)
{
    static const COLORREF color[6] = { RGB(128, 0, 0), RGB(0, 128, 0), RGB(128, 0, 128), RGB(0, 128, 128), RGB(128, 128, 0), RGB(255, 0, 0) };
    unsigned h = 5381;
    const char *s;
    if (!light_window()) return GetSysColor(COLOR_WINDOWTEXT);
    if (m->out) return RGB(0, 0, 128);
    for (s = m->sender; *s; s++) h = h * 33 + (unsigned char)*s;
    return color[h % 6];
}

/* "---- texto ----" no meio da largura */
static void paint_rule(HDC dc, int y, const char *text, COLORREF color)
{
    RECT r;
    SIZE sz;
    HFONT old = (HFONT)SelectObject(dc, g_font);
    int mid = y + LINK_H / 2, x;
    GetTextExtentPoint32(dc, text, (int)strlen(text), &sz);
    SelectObject(dc, old);
    x = (g_chat_w - sz.cx) / 2;
    fill_rect(dc, 6, mid, x - 6, mid + 1, GetSysColor(COLOR_BTNFACE));
    fill_rect(dc, x + sz.cx + 6, mid, g_chat_w - 6, mid + 1, GetSysColor(COLOR_BTNFACE));
    SetRect(&r, x, y, x + sz.cx + 1, y + LINK_H);
    text_at(dc, g_font, color, &r, text, DT_SINGLELINE | DT_VCENTER);
}

static void paint_photo(HDC dc, const CHATMSG *m, int x, int y)
{
    PHOTO *ph = find_photo(g_cur, m->id);
    RECT r;
    if (!ph) {
        photo_request(m);
        ph = find_photo(g_cur, m->id);
    }
    SetRect(&r, x, y, x + m->dw + 4, y + m->dh + 4);
    DrawEdge(dc, &r, EDGE_SUNKEN, BF_RECT);
    InflateRect(&r, -2, -2);
    if (ph && ph->state == PH_OK) {
        draw_bmp(dc, r.left, r.top, m->dw, m->dh, ph->bmi, ph->bits);
        return;
    }
    FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
    text_at(dc, g_font, GetSysColor(COLOR_BTNTEXT), &r, ph && ph->state == PH_FAIL ? "Foto indispon\355vel" : "Carregando a foto...",
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void paint_msg(HDC dc, const CHATMSG *m, int y, int marked, int focus)
{
    RECT r;
    char line[80];
    int bottom = y + m->h, first;
    if (m->sep) {
        paint_rule(dc, y, m->day[0] ? m->day : "Hoje", GetSysColor(COLOR_WINDOWTEXT));
        y += LINK_H;
    }
    if (m->head) {
        int h = has_emoji(m->sender) ? EMOJI_SIZE : text_h(dc, g_bold);
        y += 5;
        if (m->out) strcpy(line, "Voc\352 diz:");
        else sprintf(line, "%.60s diz:", m->sender[0] ? m->sender : g_cur_title);
        SetRect(&r, 6, y, g_chat_w - 8, y + h);
        rich_at(dc, g_bold, name_color(m), &r, line, DT_SINGLELINE | DT_END_ELLIPSIS);
        y += h + 1;
    }
    first = y;
    if (marked) fill_rect(dc, TEXT_L - 6, y, g_chat_w - 4, bottom, GetSysColor(COLOR_HIGHLIGHT));
    if (m->pw) {
        paint_photo(dc, m, TEXT_L, y + 2);
        y += m->dh + 8;
    }
    SetRect(&r, TEXT_L, y + 1, g_chat_w - TIME_W - 12, bottom);
    if (r.right < TEXT_L + 80) r.right = TEXT_L + 80;
    rich_at(dc, g_font, GetSysColor(marked ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT), &r, m->text, DT_WORDBREAK);
    SetRect(&r, g_chat_w - TIME_W - 8, first + 1, g_chat_w - 8, first + 18);
    text_at(dc, g_font, GetSysColor(marked ? COLOR_HIGHLIGHTTEXT : COLOR_GRAYTEXT), &r, m->pend ? "..." : m->when, DT_RIGHT | DT_SINGLELINE);
    if (marked && focus) {
        SetRect(&r, TEXT_L - 6, first, g_chat_w - 4, bottom);
        SetTextColor(dc, RGB(0, 0, 0));
        SetBkColor(dc, RGB(255, 255, 255));
        DrawFocusRect(dc, &r);
    }
}

static void paint_chat(HWND hwnd)
{
    BUFFER b;
    HDC dc = buffer_begin(hwnd, &b);
    RECT r;
    int i, top, focus = GetFocus() == hwnd;
    SetRect(&r, 0, 0, b.w, b.h);
    FillRect(dc, &r, GetSysColorBrush(g_cur[0] ? COLOR_WINDOW : COLOR_BTNFACE));
    if (!g_cur[0]) {
        DrawIconEx(dc, b.w / 2 - 16, b.h / 2 - 48, g_icon, 32, 32, 0, NULL, DI_NORMAL);
        SetRect(&r, 10, b.h / 2 - 4, b.w - 10, b.h / 2 + 60);
        text_at(dc, g_font, GetSysColor(COLOR_BTNTEXT), &r,
                g_online == 0 ? "Sem conex\343o com a ponte do Telegram.\nConfira o endere\347o em Arquivo > Configurar conex\343o."
                : g_online < 0 ? "Conectando \340 ponte do Telegram..." : "Escolha uma conversa na lista \340 esquerda.", DT_CENTER | DT_WORDBREAK);
    } else if (!g_nmsgs) {
        SetRect(&r, 10, 12, b.w - 10, 60);
        text_at(dc, g_font, GetSysColor(COLOR_WINDOWTEXT), &r, g_loaded ? "Nenhuma mensagem ainda." : "Abrindo a conversa...", DT_CENTER | DT_WORDBREAK);
    }
    if (older_link()) paint_rule(dc, 2 - g_scroll, "Mostrar mensagens anteriores", light_window() ? RGB(0, 0, 255) : GetSysColor(COLOR_WINDOWTEXT));
    for (i = 0; i < g_nmsgs; i++) {
        top = g_msgs[i].y - g_scroll;
        if (top + g_msgs[i].h < 0 || top > b.h) continue;
        paint_msg(dc, &g_msgs[i], top, i == g_mark, focus);
    }
    buffer_end(hwnd, &b);
}

static int msg_at(int y)
{
    int i;
    y += g_scroll;
    for (i = 0; i < g_nmsgs; i++)
        if (y >= g_msgs[i].y && y < g_msgs[i].y + g_msgs[i].h) return i;
    return -1;
}

static void mark(int i, int show)
{
    if (i < -1 || i >= g_nmsgs) return;
    g_mark = i;
    if (show && i >= 0) {
        if (g_msgs[i].y < g_scroll) g_scroll = g_msgs[i].y;
        else if (g_msgs[i].y + g_msgs[i].h > g_scroll + g_chat_h) g_scroll = g_msgs[i].y + g_msgs[i].h - g_chat_h;
        update_scroll();
    }
    InvalidateRect(g_chat, NULL, FALSE);
}

static int copy_text(const char *raw)
{
    HGLOBAL mem;
    char *text = emoji_to_names(raw);
    int ok = 0;
    if (!text) return 0;
    if (OpenClipboard(g_main)) {
        EmptyClipboard();
        mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, strlen(text) + 1);
        if (mem) {
            strcpy((char *)GlobalLock(mem), text);
            GlobalUnlock(mem);
            ok = SetClipboardData(CF_TEXT, mem) != NULL;
        }
        CloseClipboard();
    }
    free(text);
    return ok;
}

static void copy_marked(void)
{
    if (g_mark < 0) set_status("Clique numa mensagem para marcar o que copiar.");
    else if (copy_text(g_msgs[g_mark].text)) set_status("Mensagem copiada para a \341rea de transfer\352ncia.");
}

static void copy_all(void)
{
    int i, size = 1;
    char *all, *p;
    for (i = 0; i < g_nmsgs; i++) size += (int)strlen(g_msgs[i].text) + 120;
    all = p = (char *)malloc(size);
    if (!all) return;
    *p = '\0';
    for (i = 0; i < g_nmsgs; i++) {
        const CHATMSG *m = &g_msgs[i];
        p += sprintf(p, "[%s%s%s] %s: ", m->day, m->day[0] ? " " : "", m->when, m->out ? "Voc\352" : m->sender);
        strcpy(p, m->text[0] ? m->text : "[foto]");
        strcat(p, "\r\n");
        p += strlen(p);
    }
    if (g_nmsgs && copy_text(all)) set_status("Conversa copiada para a \341rea de transfer\352ncia.");
    free(all);
}

static void open_marked(void)
{
    if (g_mark < 0) return;
    if (g_msgs[g_mark].pw) ask_big(&g_msgs[g_mark]);
    else copy_marked();
}

static void show_older(void)
{
    if (!older_link()) return;
    g_want = g_want < 120 ? g_want + 80 : 200;
    set_status("Buscando mensagens anteriores...");
    load_messages();
}

static void chat_menu(int x, int y)
{
    HMENU menu = CreatePopupMenu();
    int photo = g_mark >= 0 && g_msgs[g_mark].pw;
    AppendMenu(menu, MF_STRING | (g_mark < 0 ? MF_GRAYED : 0), IDM_COPY, "&Copiar mensagem\tCtrl+C");
    AppendMenu(menu, MF_STRING | (photo ? 0 : MF_GRAYED), IDM_PHOTO, "&Abrir foto\tEnter");
    AppendMenu(menu, MF_SEPARATOR, 0, NULL);
    AppendMenu(menu, MF_STRING | (g_nmsgs ? 0 : MF_GRAYED), IDM_COPYALL, "Copiar conversa &inteira");
    AppendMenu(menu, MF_STRING | (older_link() ? 0 : MF_GRAYED), IDM_OLDER, "&Mensagens anteriores");
    TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_RIGHTBUTTON, x, y, 0, g_main, NULL);
    DestroyMenu(menu);
}

static LRESULT CALLBACK chat_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    int old = g_scroll, i;
    POINT pt;
    switch (msg) {
    case WM_PAINT:
        paint_chat(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_SIZE:
        i = at_bottom();
        g_chat_w = LOWORD(lp);
        g_chat_h = HIWORD(lp);
        layout_chat();
        if (i) g_scroll = g_total_h;
        update_scroll();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_VSCROLL:
        switch (LOWORD(wp)) {
        case SB_LINEUP: g_scroll -= 24; break;
        case SB_LINEDOWN: g_scroll += 24; break;
        case SB_PAGEUP: g_scroll -= g_chat_h - 30; break;
        case SB_PAGEDOWN: g_scroll += g_chat_h - 30; break;
        case SB_TOP: g_scroll = 0; break;
        case SB_BOTTOM: g_scroll = g_total_h; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: {
            SCROLLINFO si;                          /* HIWORD(wp) so tem 16 bits */
            si.cbSize = sizeof(si);
            si.fMask = SIF_TRACKPOS;
            g_scroll = GetScrollInfo(hwnd, SB_VERT, &si) ? si.nTrackPos : (int)HIWORD(wp);
            break;
        }
        }
        break;
    case WM_MOUSEWHEEL:
        g_scroll -= (short)HIWORD(wp) * 60 / 120;
        break;
    case WM_KEYDOWN:
        if (wp == VK_PRIOR) g_scroll -= g_chat_h - 30;
        else if (wp == VK_NEXT) g_scroll += g_chat_h - 30;
        else if (wp == VK_HOME) g_scroll = 0;
        else if (wp == VK_END) g_scroll = g_total_h;
        else if (wp == VK_UP) mark(g_mark < 0 ? g_nmsgs - 1 : g_mark > 0 ? g_mark - 1 : 0, 1);
        else if (wp == VK_DOWN) mark(g_mark < 0 ? g_nmsgs - 1 : g_mark < g_nmsgs - 1 ? g_mark + 1 : g_mark, 1);
        else return 0;
        break;
    case WM_CHAR:                                   /* comecou a digitar com o foco aqui: vai para a caixa de texto */
        if (wp >= ' ' && g_cur[0]) {
            SetFocus(g_input);
            SendMessage(g_input, WM_CHAR, wp, lp);
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
        SetFocus(hwnd);
        i = (short)HIWORD(lp);
        if (older_link() && i + g_scroll < LINK_H + 4) {
            if (msg == WM_LBUTTONDOWN) show_older();
            return 0;
        }
        mark(msg_at(i), 0);
        return 0;
    case WM_RBUTTONUP:
        pt.x = (short)LOWORD(lp);
        pt.y = (short)HIWORD(lp);
        ClientToScreen(hwnd, &pt);
        if (g_cur[0]) chat_menu(pt.x, pt.y);
        return 0;
    case WM_LBUTTONDBLCLK:
        open_marked();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && older_link()) {
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            if (pt.y + g_scroll < LINK_H + 4) {
                SetCursor(LoadCursor(NULL, IDC_UPARROW));
                return TRUE;
            }
        }
        return DefWindowProc(hwnd, msg, wp, lp);
    default:
        return DefWindowProc(hwnd, msg, wp, lp);
    }
    update_scroll();
    if (g_scroll != old) InvalidateRect(hwnd, NULL, FALSE);
    return 0;
}

/* ------------------------------------------------------------------ escolha de emoji */

#define PICK_COLS 16
#define PICK_CELL 22
#define PICK_ROWS ((EMOJI_N + PICK_COLS - 1) / PICK_COLS)
#define PICK_BAR  20

static void paint_picker(HWND hwnd)
{
    BUFFER b;
    HDC dc = buffer_begin(hwnd, &b);
    RECT r;
    int i, x, y;
    char name[48];
    SetRect(&r, 0, 0, b.w, b.h);
    FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
    for (i = 0; i < EMOJI_N; i++) {
        x = (i % PICK_COLS) * PICK_CELL;
        y = (i / PICK_COLS) * PICK_CELL;
        if (i == g_pick_hot) {
            SetRect(&r, x, y, x + PICK_CELL, y + PICK_CELL);
            DrawEdge(dc, &r, BDR_RAISEDINNER, BF_RECT);
        }
        draw_emoji(dc, x + (PICK_CELL - EMOJI_SIZE) / 2, y + (PICK_CELL - EMOJI_SIZE) / 2, i);
    }
    y = PICK_ROWS * PICK_CELL;
    SetRect(&r, 0, y, b.w, y + 2);
    DrawEdge(dc, &r, EDGE_ETCHED, BF_TOP);
    sprintf(name, ":%s:", EMOJI_NAME[g_pick_hot]);
    SetRect(&r, 6, y + 2, b.w - 6, b.h);
    text_at(dc, g_font, GetSysColor(COLOR_BTNTEXT), &r, name, DT_SINGLELINE | DT_VCENTER);
    text_at(dc, g_font, GetSysColor(COLOR_BTNTEXT), &r, "Enter p\365e no texto, Esc fecha", DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    buffer_end(hwnd, &b);
}

static int picker_hit(LPARAM lp)
{
    int x = (short)LOWORD(lp), y = (short)HIWORD(lp), i;
    if (x < 0 || y < 0 || x >= PICK_COLS * PICK_CELL || y >= PICK_ROWS * PICK_CELL) return -1;
    i = (y / PICK_CELL) * PICK_COLS + x / PICK_CELL;
    return i < EMOJI_N ? i : -1;
}

static void picker_done(int i)
{
    char code[48];
    ShowWindow(g_picker, SW_HIDE);
    if (i >= 0) {
        sprintf(code, ":%s:", EMOJI_NAME[i]);
        SendMessage(g_input, EM_REPLACESEL, TRUE, (LPARAM)code);
    }
    SetActiveWindow(g_main);
    SetFocus(g_input);
}

static LRESULT CALLBACK picker_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    int i = g_pick_hot;
    switch (msg) {
    case WM_PAINT:
        paint_picker(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE:
        i = picker_hit(lp);
        break;
    case WM_LBUTTONUP:
        if (picker_hit(lp) >= 0) picker_done(picker_hit(lp));
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) picker_done(-1);
        else if (wp == VK_RETURN || wp == VK_SPACE) picker_done(g_pick_hot);
        else if (wp == VK_LEFT) i--;
        else if (wp == VK_RIGHT) i++;
        else if (wp == VK_UP) i -= PICK_COLS;
        else if (wp == VK_DOWN) i += PICK_COLS;
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) ShowWindow(hwnd, SW_HIDE);
        return 0;
    case WM_CLOSE:                                    /* Alt+F4 so esconde */
        picker_done(-1);
        return 0;
    default:
        return DefWindowProc(hwnd, msg, wp, lp);
    }
    if (i >= 0 && i < EMOJI_N && i != g_pick_hot) {
        g_pick_hot = i;
        InvalidateRect(hwnd, NULL, FALSE);
    }
    return 0;
}

static void open_picker(void)
{
    RECT b, rc, wa;
    int w, h, x, y;
    if (!g_cur[0]) return;
    SetRect(&rc, 0, 0, PICK_COLS * PICK_CELL, PICK_ROWS * PICK_CELL + PICK_BAR);
    AdjustWindowRectEx(&rc, WS_POPUP | WS_DLGFRAME, FALSE, WS_EX_TOOLWINDOW);
    w = rc.right - rc.left;
    h = rc.bottom - rc.top;
    GetWindowRect(g_emoji_btn, &b);
    if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0)) SetRect(&wa, 0, 0, 640, 480);
    x = b.right - w;
    y = b.top - h - 2;
    if (x < wa.left) x = wa.left;
    if (y < wa.top) y = wa.top;
    SetWindowPos(g_picker, HWND_TOP, x, y, w, h, SWP_SHOWWINDOW);
    SetFocus(g_picker);
}

/* ------------------------------------------------------------------ conversas */

static int row_h(void)
{
    return OPT(IDM_PREVIEW) ? 36 : 20;
}

static int find_dialog(const char *id)
{
    int i;
    for (i = 0; i < g_count; i++)
        if (strcmp(g_dialogs[i].id, id) == 0) return i;
    return -1;
}

/* Refaz a lista com o que passa pela busca, sem perder a rolagem. */
static void fill_list(void)
{
    int i, sel = -1, top = (int)SendMessage(g_list, LB_GETTOPINDEX, 0, 0);
    SendMessage(g_list, WM_SETREDRAW, FALSE, 0);
    SendMessage(g_list, LB_RESETCONTENT, 0, 0);
    g_shown = 0;
    for (i = 0; i < g_count; i++) {
        DIALOG *d = &g_dialogs[i];
        if (!contains(d->title, g_filter)) continue;
        if (OPT(IDM_UNREAD) && !d->unread && strcmp(d->id, g_cur)) continue;
        if (strcmp(d->id, g_cur) == 0) sel = g_shown;
        g_order[g_shown++] = i;
        SendMessage(g_list, LB_ADDSTRING, 0, (LPARAM)i);
    }
    if (sel >= 0) SendMessage(g_list, LB_SETCURSEL, sel, 0);
    SendMessage(g_list, LB_SETTOPINDEX, top, 0);
    SendMessage(g_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_list, NULL, TRUE);
    update_counts();
}

static void draw_dialog(const DRAWITEMSTRUCT *di)
{
    BUFFER b;
    HDC dc;
    RECT r;
    SIZE sz;
    DIALOG *d;
    HFONT old;
    char title[96];
    int sel = (di->itemState & ODS_SELECTED) != 0, w = di->rcItem.right - di->rcItem.left, h = di->rcItem.bottom - di->rcItem.top;
    COLORREF fg = GetSysColor(sel ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT), sub = GetSysColor(sel ? COLOR_HIGHLIGHTTEXT : COLOR_GRAYTEXT);
    if ((int)di->itemID < 0 || (int)di->itemID >= g_shown || w <= 0) return;
    d = &g_dialogs[g_order[di->itemID]];
    /* linha montada fora da tela: a lista muda a cada mensagem e nao pode piscar */
    b.dc = di->hDC;
    dc = CreateCompatibleDC(b.dc);
    b.bmp = CreateCompatibleBitmap(b.dc, w, h);
    b.old = (HBITMAP)SelectObject(dc, b.bmp);
    use_palette(dc);
    SetRect(&r, 0, 0, w, h);
    FillRect(dc, &r, GetSysColorBrush(sel ? COLOR_HIGHLIGHT : COLOR_WINDOW));
    draw_sign(dc, 4, 2, kind_of(d));
    old = (HFONT)SelectObject(dc, g_font);
    GetTextExtentPoint32(dc, d->when, (int)strlen(d->when), &sz);
    SelectObject(dc, old);
    SetRect(&r, 0, 2, w - 4, 18);
    text_at(dc, g_font, sub, &r, d->when, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    if (d->unread > 0) sprintf(title, "(%d) %s", d->unread, d->title);
    else strcpy(title, d->title);
    SetRect(&r, 24, 2, w - 10 - sz.cx, 18);
    rich_at(dc, d->unread > 0 && !d->muted ? g_bold : g_font, fg, &r, title, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    if (OPT(IDM_PREVIEW)) {
        SetRect(&r, 24, 18, w - 4, 34);
        rich_at(dc, g_font, sub, &r, d->preview, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    }
    if (di->itemState & ODS_FOCUS) {
        SetRect(&r, 0, 0, w, h);
        SetTextColor(dc, RGB(0, 0, 0));
        SetBkColor(dc, RGB(255, 255, 255));
        DrawFocusRect(dc, &r);
    }
    use_palette(b.dc);
    BitBlt(b.dc, di->rcItem.left, di->rcItem.top, w, h, dc, 0, 0, SRCCOPY);
    if (g_pal) SelectPalette(dc, (HPALETTE)GetStockObject(DEFAULT_PALETTE), TRUE);
    SelectObject(dc, b.old);
    DeleteObject(b.bmp);
    DeleteDC(dc);
}

static void one_line(char *text)
{
    for (; *text; text++) if (*text == '\037') *text = ' ';
}

static void load_dialogs(void)
{
    JOB *job = new_job(JOB_DIALOGS, "", 30);
    if (!job) return;
    strcpy(job->path, "/dialogs?n=60");
    queue_job(job, 1);
}

/* A primeira linha da resposta tem de ser OK; se nao for, conta o motivo na barra de status. */
static int reply_ok(char *data, char **cursor)
{
    char *line, *f[2], msg[200];
    if (!data) {
        set_status("Sem resposta da ponte do Telegram.");
        return 0;
    }
    *cursor = data;
    line = next_line(cursor);
    if (line && !strncmp(line, "OK", 2)) return 1;
    sprintf(msg, "A ponte respondeu: %.150s", split_tabs(line, f, 2) > 1 ? f[1] : "(resposta estranha)");
    set_status(msg);
    return 0;
}

static void on_dialogs(JOB *job)
{
    char *cursor, *line, *f[8];
    DIALOG *d;
    int first = g_count == 0;
    if (!reply_ok(job->data, &cursor)) return;
    g_count = 0;
    while ((line = next_line(&cursor)) != NULL && g_count < MAX_DIALOGS) {
        if (split_tabs(line, f, 8) < 6) continue;
        d = &g_dialogs[g_count++];
        copyz(d->id, f[0], sizeof(d->id));
        d->unread = atoi(f[1]);
        d->muted = atoi(f[2]);
        copyz(d->title, f[3], sizeof(d->title));
        copyz(d->when, f[4], sizeof(d->when));
        if (strchr(d->when, ' ')) *strchr(d->when, ' ') = '\0';      /* de outro dia: basta a data */
        copyz(d->preview, f[5], sizeof(d->preview));
        one_line(d->preview);
        if (in_front() && !g_stale && strcmp(d->id, g_cur) == 0) d->unread = 0;    /* esta aberta na tela */
    }
    fill_list();
    if (first && !g_cur[0]) set_status("Pronto. Escolha uma conversa.");
}

/* Copia o texto trocando 0x1F por CRLF. */
static char *convert_text(const char *text)
{
    int extra = 0;
    const char *p;
    char *out, *q;
    for (p = text; *p; p++) if (*p == '\037') extra++;
    out = (char *)malloc(strlen(text) + extra + 1);
    if (!out) return NULL;
    for (p = text, q = out; *p; p++) {
        if (*p == '\037') {
            *q++ = '\r';
            *q++ = '\n';
        } else *q++ = *p;
    }
    *q = '\0';
    return out;
}

static void load_messages(void)
{
    JOB *job;
    if (!g_cur[0]) return;
    job = new_job(JOB_MESSAGES, g_cur, 30);
    if (!job) return;
    job->read = in_front();                          /* so conta como lida se a janela esta a vista */
    if (!job->read) g_stale = 1;
    sprintf(job->path, "/messages?chat=%s&n=%d&read=%d&p=1", g_cur, g_want, job->read);
    queue_job(job, 1);
}

static void parse_size(const char *s, int *w, int *h)
{
    *w = atoi(s);
    s = strchr(s, 'x');
    *h = s ? atoi(s + 1) : 0;
    if (*w <= 0 || *h <= 0 || *w > 640 || *h > 480) *w = *h = 0;
}

/* Os envios sem resposta aparecem no fim da conversa, com "..." no lugar da hora. */
static void add_pending(void)
{
    int i;
    CHATMSG *m;
    while (g_nmsgs && g_msgs[g_nmsgs - 1].pend) free(g_msgs[--g_nmsgs].text);
    for (i = 0; i < MAX_PEND && g_nmsgs < MAX_MSGS; i++) {
        if (!g_pend[i].serial || strcmp(g_pend[i].chat, g_cur)) continue;
        m = &g_msgs[g_nmsgs];
        memset(m, 0, sizeof(*m));
        m->text = names_to_emoji(g_pend[i].text);
        if (!m->text) return;
        m->out = 1;
        m->pend = g_pend[i].serial;
        strcpy(m->sender, "Eu");
        g_nmsgs++;
    }
}

static void on_messages(JOB *job)
{
    char *cursor, *line, *f[6], *p, keep[16], marked[16];
    CHATMSG *m;
    int n, i, bottom = !g_loaded || at_bottom(), offset = 0, below;
    if (strcmp(job->chat, g_cur)) return;            /* a conversa ja e outra */
    if (!reply_ok(job->data, &cursor)) return;
    /* guarda o que esta no alto do papel: quem le o historico nao e puxado para o fim */
    keep[0] = marked[0] = '\0';
    i = msg_at(0);
    if (i >= 0) {
        strcpy(keep, g_msgs[i].id);
        offset = g_scroll - g_msgs[i].y;
    } else if (g_nmsgs) strcpy(keep, g_msgs[0].id);
    if (g_mark >= 0) strcpy(marked, g_msgs[g_mark].id);
    below = g_nmsgs;
    free_msgs();
    while ((line = next_line(&cursor)) != NULL && g_nmsgs < MAX_MSGS - MAX_PEND) {
        n = split_tabs(line, f, 6);
        if (n < 5) continue;
        m = &g_msgs[g_nmsgs];
        memset(m, 0, sizeof(*m));
        m->text = convert_text(f[4]);
        if (!m->text) break;
        copyz(m->id, f[0], sizeof(m->id));
        m->out = atoi(f[2]);
        if (n >= 6) parse_size(f[5], &m->pw, &m->ph);
        p = strchr(f[1], ' ');                       /* "22/12 18:30" ou, hoje, so "18:30" */
        if (p) {
            *p = '\0';
            copyz(m->day, f[1], sizeof(m->day));
            copyz(m->when, p + 1, sizeof(m->when));
        } else copyz(m->when, f[1], sizeof(m->when));
        copyz(m->sender, f[3], sizeof(m->sender));
        g_nmsgs++;
    }
    add_pending();
    if (!g_loaded) set_status("Enter envia; Shift+Enter muda de linha.");
    else if (!bottom && g_nmsgs != below) set_status("H\341 mensagens novas no fim da conversa.");
    else set_status("");
    g_loaded = 1;
    layout_chat();
    if (bottom) g_scroll = g_total_h;
    for (i = 0; i < g_nmsgs; i++) {
        if (!bottom && keep[0] && !strcmp(g_msgs[i].id, keep)) g_scroll = g_msgs[i].y + offset;
        if (marked[0] && !strcmp(g_msgs[i].id, marked)) g_mark = i;
    }
    update_scroll();
    InvalidateRect(g_chat, NULL, FALSE);
    i = find_dialog(g_cur);
    if (job->read) {
        g_stale = 0;
        if (i >= 0 && g_dialogs[i].unread) {
            g_dialogs[i].unread = 0;
            fill_list();
        }
    }
}

/* ------------------------------------------------------------------ escrever */

static char *input_text(void)
{
    int len = GetWindowTextLength(g_input);
    char *text = (char *)malloc(len + 1);
    if (!text) return NULL;
    GetWindowText(g_input, text, len + 1);
    text[len] = '\0';
    return text;
}

static int blank(const char *s)
{
    while (*s == ' ' || *s == '\r' || *s == '\n' || *s == '\t') s++;
    return !*s;
}

/* Cada conversa tem o seu rascunho: trocar de conversa nao leva o texto para outra pessoa. */
static void save_draft(const char *chat, const char *text)
{
    DRAFT **p, *d;
    for (p = &g_drafts; *p && strcmp((*p)->chat, chat); p = &(*p)->next) ;
    d = *p;
    if (d) {
        *p = d->next;
        free(d->text);
        free(d);
    }
    if (blank(text) || !chat[0]) return;
    d = (DRAFT *)calloc(1, sizeof(DRAFT));
    if (!d) return;
    copyz(d->chat, chat, sizeof(d->chat));
    d->text = xstrdup(text);
    d->next = g_drafts;
    g_drafts = d;
}

static const char *find_draft(const char *chat)
{
    DRAFT *d;
    for (d = g_drafts; d; d = d->next) if (!strcmp(d->chat, chat)) return d->text ? d->text : "";
    return "";
}

static void update_send(void)
{
    int on = g_cur[0] && GetWindowTextLength(g_input) > 0;
    if (!IsWindowEnabled(g_send) != !on) EnableWindow(g_send, on);
}

static void refresh_pending(void)
{
    int bottom = at_bottom();
    if (!g_loaded) return;
    add_pending();
    layout_chat();
    if (bottom) g_scroll = g_total_h;
    update_scroll();
    InvalidateRect(g_chat, NULL, FALSE);
}

static void send_message(void)
{
    JOB *job;
    char *text;
    int i;
    if (!g_cur[0]) return;
    text = input_text();
    if (!text) return;
    for (i = 0; i < MAX_PEND && g_pend[i].serial; i++) ;
    if (blank(text) || i == MAX_PEND) {
        if (i == MAX_PEND) set_status("Ainda h\341 mensagens esperando a ponte.");
        free(text);
        return;
    }
    job = new_job(JOB_SEND, g_cur, 30);
    if (!job) {
        free(text);
        return;
    }
    job->serial = ++g_serial;
    job->body = text;
    sprintf(job->path, "/send?chat=%s", g_cur);
    g_pend[i].serial = job->serial;
    copyz(g_pend[i].chat, g_cur, sizeof(g_pend[i].chat));
    g_pend[i].text = xstrdup(text);
    queue_job(job, 0);
    SetWindowText(g_input, "");
    update_send();                                   /* o Windows nao avisa quando o proprio programa muda o texto */
    save_draft(g_cur, "");
    g_scroll = g_total_h;                            /* quem escreve quer ver o fim */
    refresh_pending();
    set_status("Enviando...");
}

static void on_sent(JOB *job)
{
    int i, ok = job->data && !strncmp(job->data, "OK", 2), here = !strcmp(job->chat, g_cur);
    char *text, *both;
    const char *now;
    for (i = 0; i < MAX_PEND; i++) {
        if (g_pend[i].serial != job->serial) continue;
        g_pend[i].serial = 0;
        free(g_pend[i].text);
        g_pend[i].text = NULL;
    }
    if (ok) {
        if (here) load_messages();                   /* o "..." fica ate a lista nova chegar */
        SetTimer(g_main, TIMER_LIST, 1500, NULL);
        return;
    }
    /* nao foi: devolve o texto, sem apagar o que a pessoa escreveu depois */
    text = here ? input_text() : NULL;
    now = here ? (text ? text : "") : find_draft(job->chat);
    both = (char *)malloc(strlen(job->body) + strlen(now) + 3);
    if (both) {
        strcpy(both, job->body);
        if (!blank(now)) {
            strcat(both, "\r\n");
            strcat(both, now);
        }
        if (here) {
            SetWindowText(g_input, both);
            update_send();
            SendMessage(g_input, EM_SETSEL, 32000, 32000);
        } else save_draft(job->chat, both);
        free(both);
    }
    free(text);
    refresh_pending();
    if (!job->data) set_status("A mensagem n\343o foi enviada: a ponte n\343o respondeu. O texto voltou para a caixa.");
    else {
        char *cursor;
        reply_ok(job->data, &cursor);
    }
    MessageBeep(MB_ICONEXCLAMATION);
}

static void invalidate_header(void)
{
    InvalidateRect(g_main, &g_head, FALSE);
}

/* Abre a conversa de g_dialogs[index] (-1 = fecha a que esta aberta). */
static void open_dialog(int index, int focus)
{
    char *text;
    const char *id = index >= 0 ? g_dialogs[index].id : "";
    KillTimer(g_main, TIMER_OPEN);
    if (index >= g_count) return;
    if (strcmp(id, g_cur) != 0) {
        text = input_text();
        if (text) save_draft(g_cur, text);
        free(text);
        copyz(g_cur, id, sizeof(g_cur));
        copyz(g_cur_title, index >= 0 ? g_dialogs[index].title : "", sizeof(g_cur_title));
        free_msgs();
        g_loaded = g_stale = 0;
        g_want = 40;
        g_scroll = 0;
        layout_chat();
        update_scroll();
        EnableWindow(g_input, g_cur[0] != 0);
        EnableWindow(g_emoji_btn, g_cur[0] != 0);
        SendMessage(g_bar, TB_ENABLEBUTTON, IDC_EMOJI, MAKELONG(g_cur[0] != 0, 0));
        SendMessage(g_bar, TB_ENABLEBUTTON, IDM_COPYALL, MAKELONG(g_cur[0] != 0, 0));
        SetWindowText(g_input, find_draft(g_cur));
        SendMessage(g_input, EM_SETSEL, 32000, 32000);
        update_send();
        update_title();
        invalidate_header();
        InvalidateRect(g_chat, NULL, FALSE);
        if (g_cur[0]) set_status("Abrindo a conversa...");
        else {
            set_status("");
            fill_list();
        }
        load_messages();
    }
    if (focus) SetFocus(g_cur[0] ? g_input : g_list);
}

static void open_selected(int focus)
{
    int sel = (int)SendMessage(g_list, LB_GETCURSEL, 0, 0);
    if (sel >= 0 && sel < g_shown) open_dialog(g_order[sel], focus);
}

/* A proxima conversa com mensagens nao lidas, depois da que esta aberta. */
static void next_unread(void)
{
    int i, start = find_dialog(g_cur), k;
    for (i = 1; i <= g_count; i++) {
        k = (start + i) % g_count;
        if (g_dialogs[k].unread > 0) {
            open_dialog(k, 1);
            fill_list();
            return;
        }
    }
    set_status("Nenhuma conversa com mensagens n\343o lidas.");
}

static void on_event(char *line)
{
    char *f[7], tip[64], who[40], what[60];
    int n, idx, out, muted, front = in_front(), here;
    DIALOG d;
    SYSTEMTIME now;
    n = split_tabs(line, f, 7);
    if (n < 7) return;
    out = atoi(f[2]);
    muted = atoi(f[3]);
    here = strcmp(f[1], g_cur) == 0;
    idx = find_dialog(f[1]);
    if (idx >= 0) {                                  /* sobe para o alto da lista, como no Telegram */
        d = g_dialogs[idx];
        if (!out && !(here && front)) d.unread++;
        copyz(d.preview, f[6], sizeof(d.preview));
        one_line(d.preview);
        GetLocalTime(&now);
        sprintf(d.when, "%02d:%02d", now.wHour, now.wMinute);
        memmove(&g_dialogs[1], &g_dialogs[0], idx * sizeof(DIALOG));
        g_dialogs[0] = d;
        fill_list();
    }
    SetTimer(g_main, TIMER_LIST, idx < 0 ? 200 : 20000, NULL);     /* depois confere com a ponte (fixadas, contagem) */
    if (here) load_messages();
    if (out || muted || (here && front)) return;
    plain_text(f[5][0] ? f[5] : f[4], who, sizeof(who));
    plain_text(f[6], what, sizeof(what));
    one_line(what);
    if (!front) {
        g_new++;
        update_title();
        sprintf(tip, "%.24s: %.34s", who, what);
        tray_update(tip, 1);
        FlashWindow(g_main, TRUE);
    }
    if (OPT(IDM_SOUND)) MessageBeep(MB_ICONASTERISK);
}

static void on_done(JOB *job)
{
    char *cursor, *line, *f[3];
    switch (job->kind) {
    case JOB_PING:
        if (job->data) {
            cursor = job->data;
            line = next_line(&cursor);
            if (line && split_tabs(line, f, 3) >= 2 && !strcmp(f[0], "OK")) plain_text(f[1], g_me, sizeof(g_me));
        }
        invalidate_header();
        break;
    case JOB_DIALOGS:  on_dialogs(job); break;
    case JOB_MESSAGES: on_messages(job); break;
    case JOB_SEND:     on_sent(job); break;
    case JOB_PHOTO:    on_photo(job); break;
    case JOB_BIG:      on_big(job); break;
    }
    free_job(job);
}

static void on_state(int state, int answered)
{
    JOB *job;
    int was = g_online;
    if (state == 0) {
        g_online = 0;
        set_status(answered ? "A ponte recusou o pedido. Confira a chave em Arquivo > Configurar conex\343o."
                            : "Sem conex\343o com a ponte do Telegram. Tentando de novo...");
    } else {
        g_online = 1;
        if (state == 1) {
            job = new_job(JOB_PING, "", 15);
            if (job) {
                strcpy(job->path, "/ping?");
                queue_job(job, 1);
            }
            if (was != 1) set_status("Conectado.");
        }
        load_dialogs();
        load_messages();                             /* o que chegou enquanto estava sem ponte */
    }
    invalidate_header();
    InvalidateRect(g_chat, NULL, FALSE);
    update_counts();
}

/* ------------------------------------------------------------------ janelas de Configurar e Sobre */

static int g_modal_done;

static HWND label(HWND parent, const char *text, int x, int y, int w, int h, HFONT font)
{
    HWND c = CreateWindow("STATIC", text, WS_CHILD | WS_VISIBLE | SS_NOPREFIX, x, y, w, h, parent, (HMENU)-1, g_inst, NULL);
    SendMessage(c, WM_SETFONT, (WPARAM)font, FALSE);
    return c;
}

static HWND control(HWND parent, const char *cls, const char *text, DWORD style, int x, int y, int w, int h, int id)
{
    HWND c = CreateWindowEx(strcmp(cls, "EDIT") ? 0 : WS_EX_CLIENTEDGE, cls, text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style,
                            x, y, w, h, parent, (HMENU)id, g_inst, NULL);
    SendMessage(c, WM_SETFONT, (WPARAM)g_font, FALSE);
    return c;
}

static int save_config(HWND hwnd)
{
    CONFIG cfg;
    char port[12];
    GetDlgItemText(hwnd, IDC_HOST, cfg.host, sizeof(cfg.host));
    GetDlgItemText(hwnd, IDC_PORT, port, sizeof(port));
    GetDlgItemText(hwnd, IDC_KEY, cfg.key, sizeof(cfg.key));
    cfg.port = atoi(port);
    if (!cfg.host[0] || strchr(cfg.host, ' ') || cfg.port <= 0 || cfg.port > 65535 || !cfg.key[0] || strpbrk(cfg.key, " &?#%")) {
        MessageBox(hwnd, "Preencha o endere\347o, a porta e a chave.\nA chave n\343o pode ter espa\347o nem os sinais & ? # %.", APP_TITLE, MB_ICONEXCLAMATION);
        return 0;
    }
    EnterCriticalSection(&g_lock);
    g_cfg = cfg;
    LeaveCriticalSection(&g_lock);
    sprintf(port, "%d", cfg.port);
    if (!WritePrivateProfileString("tg98", "host", cfg.host, g_ini) || !WritePrivateProfileString("tg98", "port", port, g_ini)
        || !WritePrivateProfileString("tg98", "key", cfg.key, g_ini))
        MessageBox(hwnd, "N\343o consegui gravar o TG98.INI. A configura\347\343o vale s\363 at\351 fechar o programa.", APP_TITLE, MB_ICONEXCLAMATION);
    return 1;
}

static LRESULT CALLBACK dialog_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL) g_modal_done = 1;
        else if (LOWORD(wp) == IDOK && (!GetDlgItem(hwnd, IDC_HOST) || save_config(hwnd))) g_modal_done = 2;
        return 0;
    case WM_CLOSE:
        g_modal_done = 1;
        return 0;
    case DM_GETDEFID:
        return MAKELONG(IDOK, DC_HASDEFID);
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static HWND dialog(const char *title, int w, int h)
{
    RECT r;
    HWND hwnd;
    SetRect(&r, 0, 0, w, h);
    AdjustWindowRectEx(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_DLGFRAME, FALSE, WS_EX_DLGMODALFRAME);
    hwnd = CreateWindowEx(WS_EX_DLGMODALFRAME, "TG98Dialog", title, WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_DLGFRAME,
                          0, 0, 10, 10, g_main, NULL, g_inst, NULL);
    if (hwnd) center(hwnd, r.right - r.left, r.bottom - r.top);
    return hwnd;
}

/* Roda a janela ate fechar; devolve 1 se foi com OK. */
static int run_dialog(HWND hwnd, HWND focus)
{
    MSG msg;
    g_modal_done = 0;
    if (g_main) EnableWindow(g_main, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    SetFocus(focus);
    while (!g_modal_done && GetMessage(&msg, NULL, 0, 0) > 0) {
        if (IsDialogMessage(hwnd, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    if (!g_modal_done) PostQuitMessage(0);            /* o Windows esta fechando */
    if (g_main) EnableWindow(g_main, TRUE);
    DestroyWindow(hwnd);
    if (g_main) SetFocus(g_cur[0] ? g_input : g_list);
    return g_modal_done == 2;
}

static int ask_config(void)
{
    HWND d = dialog("Configurar conex\343o", 330, 178), first;
    char port[12];
    if (!d) return 0;
    label(d, "O TG98 fala com o Telegram por uma ponte (gateway.py), que roda em outro computador da sua rede.", 12, 10, 306, 28, g_font);
    label(d, "Endere\347o:", 12, 51, 70, 14, g_font);
    first = control(d, "EDIT", g_cfg.host, ES_AUTOHSCROLL, 84, 47, 234, 21, IDC_HOST);
    label(d, "Porta:", 12, 77, 70, 14, g_font);
    sprintf(port, "%d", g_cfg.port);
    control(d, "EDIT", port, ES_AUTOHSCROLL | ES_NUMBER, 84, 73, 60, 21, IDC_PORT);
    label(d, "Chave:", 12, 103, 70, 14, g_font);
    control(d, "EDIT", g_cfg.key, ES_AUTOHSCROLL | ES_PASSWORD, 84, 99, 234, 21, IDC_KEY);
    label(d, "A mesma de KEY= no tg98.env da ponte.", 84, 124, 234, 14, g_font);
    SendDlgItemMessage(d, IDC_HOST, EM_LIMITTEXT, sizeof(g_cfg.host) - 1, 0);
    SendDlgItemMessage(d, IDC_PORT, EM_LIMITTEXT, 5, 0);
    SendDlgItemMessage(d, IDC_KEY, EM_LIMITTEXT, sizeof(g_cfg.key) - 1, 0);
    control(d, "BUTTON", "OK", BS_DEFPUSHBUTTON, 162, 146, 75, 23, IDOK);
    control(d, "BUTTON", "Cancelar", 0, 243, 146, 75, 23, IDCANCEL);
    return run_dialog(d, first);
}

static void about(void)
{
    HWND d = dialog("Sobre o TG98", 330, 232), c;
    if (!d) return;
    c = CreateWindow("STATIC", NULL, WS_CHILD | WS_VISIBLE | SS_ICON, 14, 14, 32, 32, d, (HMENU)-1, g_inst, NULL);
    SendMessage(c, STM_SETICON, (WPARAM)g_icon, 0);
    label(d, "TG98 vers\343o " APP_VERSION, 60, 14, 258, 14, g_bold);
    label(d, "Mensageiro do Telegram para " APP_SYSTEM ".", 60, 30, 258, 28, g_font);
    label(d, "As mensagens passam por uma ponte (gateway.py), que fala com o Telegram pela sua conta.", 60, 64, 258, 28, g_font);
    label(d, "O TG98 n\343o \351 um produto do Telegram.", 60, 98, 258, 14, g_font);
    label(d, "Emojis: Twemoji (CC-BY 4.0),\ngithub.com/jdecked/twemoji", 60, 118, 258, 28, g_font);
    label(d, APP_COMPILER, 60, 152, 258, 14, g_font);
    label(d, "\251 Copyright Eliel9012 2026", 60, 170, 258, 14, g_bold);
    CreateWindow("STATIC", NULL, WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ, 12, 191, 306, 2, d, (HMENU)-1, g_inst, NULL);
    run_dialog(d, control(d, "BUTTON", "OK", BS_DEFPUSHBUTTON, 243, 200, 75, 23, IDOK));
}

/* ------------------------------------------------------------------ janela principal */

static LRESULT CALLBACK input_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && wp == VK_RETURN && GetKeyState(VK_SHIFT) >= 0) {
        send_message();
        return 0;
    }
    if (msg == WM_CHAR && wp == '\r' && GetKeyState(VK_SHIFT) >= 0) return 0;
    if (msg == WM_GETDLGCODE) {                       /* Tab sai da caixa; Enter e setas sao dela */
        MSG *m = (MSG *)lp;
        LRESULT code = CallWindowProc(g_input_proc, hwnd, msg, wp, lp);
        if (m && (m->message == WM_KEYDOWN || m->message == WM_CHAR) && (m->wParam == VK_TAB || m->wParam == VK_ESCAPE))
            code &= ~(DLGC_WANTALLKEYS | DLGC_WANTTAB);
        return code;
    }
    return CallWindowProc(g_input_proc, hwnd, msg, wp, lp);
}

/* Sabe se a conversa foi escolhida com as setas ou com o mouse: a seta espera um pouco antes de abrir. */
static LRESULT CALLBACK list_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT res;
    if (msg != WM_KEYDOWN && msg != WM_CHAR) return CallWindowProc(g_list_proc, hwnd, msg, wp, lp);
    g_key_sel = 1;
    res = CallWindowProc(g_list_proc, hwnd, msg, wp, lp);
    g_key_sel = 0;
    return res;
}

static LRESULT CALLBACK find_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && (wp == VK_DOWN || wp == VK_UP)) {
        SetFocus(g_list);
        if (SendMessage(g_list, LB_GETCURSEL, 0, 0) == LB_ERR && g_shown) {
            SendMessage(g_list, LB_SETCURSEL, 0, 0);
            SetTimer(g_main, TIMER_OPEN, 400, NULL);
        }
        return 0;
    }
    return CallWindowProc(g_find_proc, hwnd, msg, wp, lp);
}

static void place(HWND hwnd, int x, int y, int w, int h)
{
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    SetWindowPos(hwnd, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
}

static int bar_height(HWND hwnd, int on)
{
    RECT r;
    if (!on) return 0;
    GetWindowRect(hwnd, &r);
    return r.bottom - r.top;
}

static void layout(void)
{
    RECT r;
    int w, h, top, bottom, x, parts[3], find_w = 52;
    if (!g_chat || !g_statusbar) return;
    SendMessage(g_bar, TB_AUTOSIZE, 0, 0);
    SendMessage(g_statusbar, WM_SIZE, 0, 0);
    GetClientRect(g_main, &r);
    w = r.right;
    h = r.bottom;
    parts[2] = w;
    parts[1] = w - 130;
    parts[0] = w - 220;
    SendMessage(g_statusbar, SB_SETPARTS, 3, (LPARAM)parts);
    top = bar_height(g_bar, OPT(IDM_BAR)) + (OPT(IDM_BAR) ? 2 : GAP);
    bottom = h - bar_height(g_statusbar, OPT(IDM_STATUS)) - GAP;
    if (g_left > w - 260) g_left = w - 260;
    if (g_left < 130) g_left = 130;
    x = g_left + GAP;                                 /* a divisoria e o vao entre as duas partes */
    place(g_find, GAP + find_w, top, g_left - GAP - find_w, FIND_H);
    place(g_list, GAP, top + FIND_H + GAP, g_left - GAP, bottom - top - FIND_H - GAP);
    SetRect(&g_head, x, top, w - GAP, top + HEAD_H);
    place(g_chat, x, top + HEAD_H, w - GAP - x, bottom - INPUT_H - GAP - top - HEAD_H);
    place(g_input, x, bottom - INPUT_H, w - GAP - x - 80, INPUT_H);
    place(g_send, w - GAP - 76, bottom - INPUT_H, 76, 22);
    place(g_emoji_btn, w - GAP - 76, bottom - 22, 76, 22);
}

static void paint_main(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps), mem;
    HBITMAP bmp, old;
    RECT r, t;
    char line[64];
    int i, w = g_head.right - g_head.left;
    COLORREF fg = GetSysColor(COLOR_BTNTEXT);
    GetClientRect(hwnd, &r);
    ExcludeClipRect(dc, g_head.left, g_head.top, g_head.right, g_head.bottom);
    FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
    SetRect(&t, GAP + 2, g_head.top, GAP + 52, g_head.top + FIND_H);
    text_at(dc, g_font, fg, &t, "Localizar", DT_SINGLELINE | DT_VCENTER);
    SelectClipRgn(dc, NULL);
    /* cabecalho da conversa */
    if (w > 0) {
        mem = CreateCompatibleDC(dc);
        use_palette(dc);
        bmp = CreateCompatibleBitmap(dc, w, HEAD_H);
        old = (HBITMAP)SelectObject(mem, bmp);
        use_palette(mem);
        SetRect(&t, 0, 0, w, HEAD_H);
        FillRect(mem, &t, GetSysColorBrush(COLOR_BTNFACE));
        i = find_dialog(g_cur);
        if (g_cur[0]) {
            draw_sign(mem, 2, 3, i >= 0 ? kind_of(&g_dialogs[i]) : SIGN_PERSON);
            SetRect(&t, 24, 2, w - 4, HEAD_H - 3);
            rich_at(mem, g_bold, fg, &t, g_cur_title, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        } else {
            if (g_me[0] && g_online == 1) sprintf(line, "Conectado como %.40s", g_me);
            else strcpy(line, g_online == 0 ? "Sem conex\343o" : "Conectando...");
            SetRect(&t, 4, 2, w - 4, HEAD_H - 3);
            text_at(mem, g_font, fg, &t, line, DT_SINGLELINE | DT_VCENTER);
        }
        BitBlt(dc, g_head.left, g_head.top, w, HEAD_H, mem, 0, 0, SRCCOPY);
        if (g_pal) SelectPalette(mem, (HPALETTE)GetStockObject(DEFAULT_PALETTE), TRUE);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
    }
    if (g_pal) SelectPalette(dc, (HPALETTE)GetStockObject(DEFAULT_PALETTE), TRUE);
    EndPaint(hwnd, &ps);
}

static void draw_status(const DRAWITEMSTRUCT *di)
{
    RECT r = di->rcItem;
    draw_sign(di->hDC, r.left + 2, (r.top + r.bottom - SIGN) / 2, g_online == 1 ? SIGN_ON : SIGN_OFF);
    r.left += 22;
    text_at(di->hDC, g_font, GetSysColor(COLOR_BTNTEXT), &r, g_online == 1 ? "Conectado" : g_online == 0 ? "Sem conex\343o" : "Conectando...",
            DT_SINGLELINE | DT_VCENTER);
}

static HWND child(const char *cls, const char *text, DWORD style, DWORD ex, int id)
{
    HWND h = CreateWindowEx(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g_main, (HMENU)id, g_inst, NULL);
    SendMessage(h, WM_SETFONT, (WPARAM)g_font, TRUE);
    return h;
}

static const struct { int cmd, state; const char *text, *tip; } TOOL[6] = {
    { IDM_REFRESH, TBSTATE_ENABLED, "Atualizar", "Buscar as conversas de novo (F5)" },
    { IDM_NEXT, 0, "N\343o lida", "Ir para a pr\363xima conversa n\343o lida (F6)" },
    { IDM_COPYALL, 0, "Copiar", "Copiar a conversa inteira" },
    { IDC_EMOJI, 0, "Emoji", "Escolher um emoji (Ctrl+E)" },
    { IDM_CONFIG, TBSTATE_ENABLED, "Conex\343o", "Configurar a ponte do Telegram" },
    { IDM_ABOUT, TBSTATE_ENABLED, "Sobre", "Sobre o TG98 (F1)" }
};

static void create_toolbar(void)
{
    TBBUTTON b;
    TBADDBITMAP image;
    char text[24];
    int i;
    g_bar = CreateWindowEx(0, TOOLBARCLASSNAME, NULL, WS_CHILD | (OPT(IDM_BAR) ? WS_VISIBLE : 0) | TBSTYLE_TOOLTIPS | TBSTYLE_FLAT,
                           0, 0, 0, 0, g_main, (HMENU)IDC_BAR, g_inst, NULL);
    SendMessage(g_bar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    SendMessage(g_bar, WM_SETFONT, (WPARAM)g_font, FALSE);
    SendMessage(g_bar, TB_SETBITMAPSIZE, 0, MAKELONG(20, 20));
    image.hInst = NULL;
    image.nID = (UINT)LoadImage(g_inst, MAKEINTRESOURCE(IDB_TOOLS), IMAGE_BITMAP, 0, 0, LR_LOADMAP3DCOLORS);
    SendMessage(g_bar, TB_ADDBITMAP, 6, (LPARAM)&image);
    for (i = 0; i < 6; i++) {
        memset(&b, 0, sizeof(b));
        if (i == 4) {
            b.fsStyle = TBSTYLE_SEP;
            SendMessage(g_bar, TB_ADDBUTTONS, 1, (LPARAM)&b);
        }
        memset(text, 0, sizeof(text));                /* TB_ADDSTRING quer dois zeros no fim */
        strcpy(text, TOOL[i].text);
        b.iBitmap = i;
        b.idCommand = TOOL[i].cmd;
        b.fsState = (BYTE)TOOL[i].state;
        b.fsStyle = TBSTYLE_BUTTON;
        b.iString = SendMessage(g_bar, TB_ADDSTRING, 0, (LPARAM)text);
        SendMessage(g_bar, TB_ADDBUTTONS, 1, (LPARAM)&b);
    }
    SendMessage(g_bar, TB_AUTOSIZE, 0, 0);
}

static void add_item(HMENU menu, int id, const char *text)
{
    if (id) AppendMenu(menu, MF_STRING, id, text);
    else AppendMenu(menu, MF_SEPARATOR, 0, NULL);
}

static HMENU create_menu(void)
{
    static const struct { int id; const char *text; } item[] = {
        { -1, "&Arquivo" }, { IDM_REFRESH, "&Atualizar\tF5" }, { IDM_CONFIG, "&Configurar conex\343o..." }, { 0, NULL }, { IDM_EXIT, "Sai&r\tAlt+F4" },
        { -1, "&Editar" }, { IDM_COPY, "&Copiar mensagem\tCtrl+C" }, { IDM_COPYALL, "Copiar conversa &inteira" }, { 0, NULL },
        { IDM_FIND, "&Localizar conversa\tCtrl+F" }, { IDC_EMOJI, "Inserir &emoji...\tCtrl+E" },
        { -1, "E&xibir" }, { IDM_BAR, "Barra de &ferramentas" }, { IDM_STATUS, "Barra de &status" }, { 0, NULL },
        { IDM_PREVIEW, "&Pr\351via das mensagens" }, { IDM_UNREAD, "S\363 conversas &n\343o lidas" },
        { -1, "&Conversa" }, { IDM_NEXT, "Pr\363xima &n\343o lida\tF6" }, { IDM_OLDER, "Mensagens &anteriores" }, { IDM_PHOTO, "Abrir f&oto" },
        { 0, NULL }, { IDM_CLOSE, "&Fechar conversa\tEsc" },
        { -1, "&Op\347\365es" }, { IDM_SOUND, "Avisar com &som" }, { IDM_TRAY, "&Minimizar para perto do rel\363gio" },
        { -1, "Aj&uda" }, { IDM_ABOUT, "&Sobre o TG98\tF1" }
    };
    HMENU bar = CreateMenu(), menu = NULL;
    int i;
    for (i = 0; i < (int)(sizeof(item) / sizeof(item[0])); i++) {
        if (item[i].id == -1) {
            menu = CreatePopupMenu();
            AppendMenu(bar, MF_POPUP, (UINT)menu, item[i].text);
        } else add_item(menu, item[i].id, item[i].text);
    }
    return bar;
}

static void enable(HMENU menu, int id, int on)
{
    EnableMenuItem(menu, id, MF_BYCOMMAND | (on ? MF_ENABLED : MF_GRAYED));
}

static void update_menu(HMENU menu)
{
    int i, unread = 0;
    for (i = 0; i < g_count; i++) if (g_dialogs[i].unread > 0) unread = 1;
    for (i = IDM_BAR; i <= IDM_LAST; i++) CheckMenuItem(menu, i, MF_BYCOMMAND | (OPT(i) ? MF_CHECKED : MF_UNCHECKED));
    enable(menu, IDM_COPY, g_mark >= 0 || GetFocus() == g_input);
    enable(menu, IDM_COPYALL, g_nmsgs > 0);
    enable(menu, IDC_EMOJI, g_cur[0]);
    enable(menu, IDM_CLOSE, g_cur[0]);
    enable(menu, IDM_NEXT, unread);
    enable(menu, IDM_OLDER, older_link());
    enable(menu, IDM_PHOTO, g_mark >= 0 && g_msgs[g_mark].pw);
}

static void set_option(int id)
{
    OPT(id) = !OPT(id);
    if (id == IDM_BAR) ShowWindow(g_bar, OPT(id) ? SW_SHOW : SW_HIDE);
    if (id == IDM_STATUS) ShowWindow(g_statusbar, OPT(id) ? SW_SHOW : SW_HIDE);
    if (id == IDM_BAR || id == IDM_STATUS) {
        layout();
        InvalidateRect(g_main, NULL, TRUE);
    }
    if (id == IDM_PREVIEW) SendMessage(g_list, LB_SETITEMHEIGHT, 0, row_h());
    if (id == IDM_PREVIEW || id == IDM_UNREAD) fill_list();
}

static void seen(void)
{
    if (g_new) {
        g_new = 0;
        update_title();
        tray_update("TG98", 0);
    }
    if (g_stale) load_messages();
}

static void restore_window(void)
{
    ShowWindow(g_main, SW_SHOW);
    if (IsIconic(g_main)) ShowWindow(g_main, SW_RESTORE);
    SetForegroundWindow(g_main);
    seen();
}

static void tray_menu(void)
{
    HMENU menu = CreatePopupMenu();
    POINT pt;
    add_item(menu, IDM_OPEN, "&Abrir o TG98");
    AppendMenu(menu, MF_STRING | (OPT(IDM_SOUND) ? MF_CHECKED : 0), IDM_SOUND, "Avisar com &som");
    add_item(menu, 0, NULL);
    add_item(menu, IDM_EXIT, "Sai&r");
    SetMenuDefaultItem(menu, IDM_OPEN, FALSE);
    GetCursorPos(&pt);
    SetForegroundWindow(g_main);                      /* sem isto o menu nao fecha ao clicar fora */
    TrackPopupMenu(menu, TPM_RIGHTALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_main, NULL);
    PostMessage(g_main, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

static void write_int(const char *name, int v)
{
    char text[16];
    sprintf(text, "%d", v);
    WritePrivateProfileString("janela", name, text, g_ini);
}

static void save_window(void)
{
    WINDOWPLACEMENT wp;
    int i;
    wp.length = sizeof(wp);
    if (GetWindowPlacement(g_main, &wp)) {
        write_int("x", wp.rcNormalPosition.left);
        write_int("y", wp.rcNormalPosition.top);
        write_int("w", wp.rcNormalPosition.right - wp.rcNormalPosition.left);
        write_int("h", wp.rcNormalPosition.bottom - wp.rcNormalPosition.top);
        write_int("max", wp.showCmd == SW_SHOWMAXIMIZED || (wp.flags & WPF_RESTORETOMAXIMIZED) != 0);
    }
    write_int("lista", g_left);
    for (i = 0; i < 6; i++) write_int(OPT_NAME[i], g_opt[i]);
}

static void command(int id, int code)
{
    if (id >= IDM_BAR && id <= IDM_LAST) {
        set_option(id);
        return;
    }
    switch (id) {
    case IDC_LIST:
        if (code == LBN_DBLCLK) open_selected(1);
        else if (code == LBN_SELCHANGE) {
            if (g_key_sel) SetTimer(g_main, TIMER_OPEN, 400, NULL);
            else open_selected(1);
        }
        break;
    case IDC_FIND:
        if (code == EN_CHANGE) {
            GetWindowText(g_find, g_filter, sizeof(g_filter));
            fill_list();
            SendMessage(g_list, LB_SETTOPINDEX, 0, 0);
        }
        break;
    case IDC_INPUT:
        if (code == EN_CHANGE) update_send();
        break;
    case IDC_SEND:
        send_message();
        if (g_cur[0]) SetFocus(g_input);
        break;
    case IDC_EMOJI: open_picker(); break;
    case IDOK:                                        /* Enter fora da caixa de texto */
        if (GetFocus() == g_chat) open_marked();
        else if (GetFocus() == g_find && g_shown) {
            if (SendMessage(g_list, LB_GETCURSEL, 0, 0) == LB_ERR) SendMessage(g_list, LB_SETCURSEL, 0, 0);
            open_selected(1);
        } else if (GetFocus() == g_list) open_selected(1);
        break;
    case IDCANCEL:                                    /* Esc: primeiro limpa a busca, depois fecha a conversa */
        if (g_filter[0]) SetWindowText(g_find, "");
        else open_dialog(-1, 1);
        break;
    case IDM_CLOSE: open_dialog(-1, 1); break;
    case IDM_REFRESH:
        set_status("Atualizando...");
        load_dialogs();
        load_messages();
        break;
    case IDM_COPY:
        if (GetFocus() == g_input || GetFocus() == g_find) SendMessage(GetFocus(), WM_COPY, 0, 0);
        else copy_marked();
        break;
    case IDM_COPYALL: copy_all(); break;
    case IDM_FIND:
        SetFocus(g_find);
        SendMessage(g_find, EM_SETSEL, 0, -1);
        break;
    case IDM_CONFIG:
        if (ask_config()) {
            g_online = -1;
            open_dialog(-1, 1);
            g_count = 0;
            fill_list();
            update_counts();
            invalidate_header();
            InvalidateRect(g_chat, NULL, FALSE);
            set_status("Conectando...");
            reconnect();
        }
        break;
    case IDM_NEXT:  next_unread(); break;
    case IDM_OLDER: show_older(); break;
    case IDM_PHOTO: open_marked(); break;
    case IDM_OPEN:  restore_window(); break;
    case IDM_ABOUT: about(); break;
    case IDM_EXIT:  DestroyWindow(g_main); break;
    }
}

static void create_children(void)
{
    create_toolbar();
    g_find = child("EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, IDC_FIND);
    g_list = child("LISTBOX", "", WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_DISABLENOSCROLL,
                   WS_EX_CLIENTEDGE, IDC_LIST);
    g_chat = child("TG98Chat", "", WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, IDC_CHAT);
    g_input = child("EDIT", "", WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | WS_TABSTOP | WS_DISABLED, WS_EX_CLIENTEDGE, IDC_INPUT);
    g_send = child("BUTTON", "En&viar", BS_PUSHBUTTON | WS_TABSTOP | WS_DISABLED, 0, IDC_SEND);
    g_emoji_btn = child("BUTTON", "E&moji...", BS_PUSHBUTTON | WS_TABSTOP | WS_DISABLED, 0, IDC_EMOJI);
    g_statusbar = child(STATUSCLASSNAME, "", 0, 0, IDC_STATUS);
    if (!OPT(IDM_STATUS)) ShowWindow(g_statusbar, SW_HIDE);
    g_picker = CreateWindowEx(WS_EX_TOOLWINDOW, "TG98Emoji", "Emoji", WS_POPUP | WS_DLGFRAME, 0, 0, 10, 10, g_main, NULL, g_inst, NULL);
    SendMessage(g_find, EM_LIMITTEXT, sizeof(g_filter) - 1, 0);
    SendMessage(g_input, EM_LIMITTEXT, 4000, 0);
    g_input_proc = (WNDPROC)SetWindowLong(g_input, GWL_WNDPROC, (LONG)input_proc);
    g_list_proc = (WNDPROC)SetWindowLong(g_list, GWL_WNDPROC, (LONG)list_proc);
    g_find_proc = (WNDPROC)SetWindowLong(g_find, GWL_WNDPROC, (LONG)find_proc);
    SetMenu(g_main, create_menu());
    tray_update("TG98", 0);
}

static int on_divider(int x, int y)
{
    return x >= g_left && x < g_left + GAP && y > g_head.top;
}

static LRESULT CALLBACK main_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    POINT pt;
    switch (msg) {
    case WM_CREATE:
        g_main = hwnd;
        create_children();
        return 0;
    case WM_MEASUREITEM:
        if (((MEASUREITEMSTRUCT *)lp)->CtlID == IDC_LIST) ((MEASUREITEMSTRUCT *)lp)->itemHeight = row_h();
        return TRUE;
    case WM_DRAWITEM:
        if (wp == IDC_LIST) draw_dialog((DRAWITEMSTRUCT *)lp);
        else if (wp == IDC_STATUS) draw_status((DRAWITEMSTRUCT *)lp);
        return TRUE;
    case WM_NOTIFY:
        if (((NMHDR *)lp)->code == TTN_NEEDTEXT) {
            TOOLTIPTEXT *t = (TOOLTIPTEXT *)lp;
            int i;
            for (i = 0; i < 6; i++) if (TOOL[i].cmd == (int)t->hdr.idFrom) t->lpszText = (char *)TOOL[i].tip;
        }
        return 0;
    case WM_INITMENUPOPUP:
        if (!HIWORD(lp)) update_menu(GetMenu(hwnd));
        return 0;
    case WM_PAINT:
        paint_main(hwnd);
        return 0;
    case WM_ERASEBKGND:
        if (WindowFromDC((HDC)wp) != hwnd) {          /* a barra de ferramentas pede o fundo dela a esta janela */
            RECT r;
            GetClipBox((HDC)wp, &r);
            FillRect((HDC)wp, &r, GetSysColorBrush(COLOR_BTNFACE));
        }
        return 1;
    case WM_QUERYNEWPALETTE:
    case WM_PALETTECHANGED:
        if (g_pal && (HWND)wp != hwnd) {
            InvalidateRect(g_chat, NULL, FALSE);
            InvalidateRect(g_list, NULL, FALSE);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return g_pal != NULL;
    case WM_SYSCOLORCHANGE:
        SendMessage(g_bar, msg, wp, lp);
        SendMessage(g_statusbar, msg, wp, lp);
        InvalidateRect(hwnd, NULL, TRUE);
        InvalidateRect(g_chat, NULL, FALSE);
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)lp)->ptMinTrackSize.x = 440;
        ((MINMAXINFO *)lp)->ptMinTrackSize.y = 300;
        return 0;
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) {
            if (OPT(IDM_TRAY)) ShowWindow(hwnd, SW_HIDE);         /* fica so perto do relogio */
            return 0;
        }
        layout();
        /* pinta ja: se chegam muitas mensagens juntas, o WM_PAINT comum fica para o fim da fila */
        RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        return 0;
    case WM_SETCURSOR:
        if ((HWND)wp == hwnd && LOWORD(lp) == HTCLIENT) {
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            if (on_divider(pt.x, pt.y)) {
                SetCursor(LoadCursor(NULL, IDC_SIZEWE));
                return TRUE;
            }
        }
        break;
    case WM_LBUTTONDOWN:
        if (on_divider((short)LOWORD(lp), (short)HIWORD(lp))) {
            g_drag = 1;
            SetCapture(hwnd);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (g_drag && (short)LOWORD(lp) - 2 != g_left) {
            g_left = (short)LOWORD(lp) - 2;
            layout();
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (g_drag) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        g_drag = 0;
        return 0;
    case WM_MOUSEWHEEL:                               /* a roda rola a conversa, com o foco em qualquer lugar */
        if (GetFocus() != g_chat) return SendMessage(g_chat, msg, wp, lp);
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE && !HIWORD(wp)) {
            SetTimer(hwnd, TIMER_SEEN, 50, NULL);            /* so depois a janela esta mesmo na frente */
        }
        break;
    case WM_SETFOCUS:
        SetFocus(g_cur[0] ? g_input : g_list);
        return 0;
    case WM_TIMER:
        KillTimer(hwnd, wp);
        if (wp == TIMER_OPEN) open_selected(0);
        else if (wp == TIMER_LIST) load_dialogs();
        else if (in_front()) seen();
        return 0;
    case WM_COMMAND:
        command(LOWORD(wp), HIWORD(wp));
        return 0;
    case WM_TG_DONE:
        on_done((JOB *)lp);
        return 0;
    case WM_TG_EVENT:
        on_event((char *)lp);
        free((void *)lp);
        return 0;
    case WM_TG_STATE:
        on_state((int)wp, (int)lp);
        return 0;
    case WM_TG_TRAY:
        if (lp == WM_LBUTTONUP) restore_window();
        else if (lp == WM_RBUTTONUP) tray_menu();
        return 0;
    case WM_ENDSESSION:
        if (wp) save_window();
        return 0;
    case WM_DESTROY:
        g_quit = 1;
        save_window();
        tray_remove();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static int read_int(const char *name, int def)
{
    char text[16];
    GetPrivateProfileString("janela", name, "", text, sizeof(text), g_ini);     /* o ...Int nao le negativo no 95 */
    return text[0] ? atoi(text) : def;
}

static void read_config(void)
{
    char *slash;
    int i;
    GetModuleFileName(NULL, g_ini, MAX_PATH - 10);
    slash = strrchr(g_ini, '\\');
    strcpy(slash ? slash + 1 : g_ini, "TG98.INI");
    GetPrivateProfileString("tg98", "host", g_cfg.host, g_cfg.host, sizeof(g_cfg.host), g_ini);
    g_cfg.port = GetPrivateProfileInt("tg98", "port", g_cfg.port, g_ini);
    GetPrivateProfileString("tg98", "key", "", g_cfg.key, sizeof(g_cfg.key), g_ini);
    if (!strcmp(g_cfg.key, "CHANGE_ME")) g_cfg.key[0] = '\0';                    /* INI de exemplo */
    for (i = 0; i < 6; i++) g_opt[i] = read_int(OPT_NAME[i], g_opt[i]) != 0;
    g_left = read_int("lista", g_left);
}

/* Janela no lugar em que ficou da ultima vez; na primeira, centralizada. Sempre dentro da tela. */
static void window_rect(RECT *r)
{
    RECT wa;
    int w = read_int("w", 640), h = read_int("h", 460), aw, ah;
    if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0)) SetRect(&wa, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    aw = wa.right - wa.left;
    ah = wa.bottom - wa.top;
    if (w > aw) w = aw;
    if (h > ah) h = ah;
    r->left = read_int("x", (aw - w) / 2);
    r->top = read_int("y", (ah - h) / 2);
    if (r->left + w > aw) r->left = aw - w;
    if (r->top + h > ah) r->top = ah - h;
    if (r->left < 0) r->left = 0;
    if (r->top < 0) r->top = 0;
    r->right = w;
    r->bottom = h;
}

static void register_class(const char *name, WNDPROC proc, UINT style, HBRUSH brush)
{
    WNDCLASS wc;
    memset(&wc, 0, sizeof(wc));
    wc.style = style;
    wc.lpfnWndProc = proc;
    wc.hInstance = g_inst;
    wc.hIcon = g_icon;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = brush;
    wc.lpszClassName = name;
    RegisterClass(&wc);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WSADATA wsa;
    MSG msg;
    HACCEL accel;
    ACCEL keys[6];
    DWORD tid;
    HWND other;
    HDC dc;
    RECT r;
    int i;
    static const int KEY[6][3] = {
        { FVIRTKEY, VK_F5, IDM_REFRESH }, { FVIRTKEY, VK_F6, IDM_NEXT }, { FVIRTKEY, VK_F1, IDM_ABOUT },
        { FVIRTKEY | FCONTROL, 'F', IDM_FIND }, { FVIRTKEY | FCONTROL, 'E', IDC_EMOJI }, { FVIRTKEY | FCONTROL, 'C', IDM_COPY }
    };
    (void)prev;
    (void)cmd;

    other = FindWindow("TG98Main", NULL);
    if (other) {                                      /* ja aberto: traz para a frente */
        PostMessage(other, WM_COMMAND, IDM_OPEN, 0);
        SetForegroundWindow(other);
        return 0;
    }
    g_inst = inst;
    InitializeCriticalSection(&g_lock);
    InitCommonControls();
    read_config();
    if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0) {
        MessageBox(NULL, "O Winsock n\343o iniciou. O protocolo TCP/IP est\341 instalado?", APP_TITLE, MB_ICONSTOP);
        return 1;
    }
    /* MS Sans Serif: a fonte de sistema da epoca (bitmap em 8, 10 e 12 pt) */
    g_font = make_font(-11, FW_NORMAL, "MS Sans Serif");
    g_bold = make_font(-11, FW_BOLD, "MS Sans Serif");
    dc = GetDC(NULL);
    if (GetDeviceCaps(dc, RASTERCAPS) & RC_PALETTE) g_pal = CreateHalftonePalette(dc);
    ReleaseDC(NULL, dc);
    load_emoji();
    load_signs();
    g_icon = LoadIcon(inst, MAKEINTRESOURCE(IDI_TG98));
    g_icon_small = (HICON)LoadImage(inst, MAKEINTRESOURCE(IDI_TG98), IMAGE_ICON, 16, 16, 0);
    if (!g_icon_small) g_icon_small = g_icon;
    register_class("TG98Chat", chat_proc, CS_DBLCLKS, NULL);
    register_class("TG98Emoji", picker_proc, 0, NULL);
    register_class("TG98Foto", viewer_proc, 0, NULL);
    register_class("TG98Dialog", dialog_proc, 0, (HBRUSH)(COLOR_BTNFACE + 1));
    register_class("TG98Main", main_proc, 0, NULL);
    if (!g_cfg.key[0] && !ask_config()) return 1;     /* primeira vez: pede o endereco e a chave */
    for (i = 0; i < 2; i++) g_queue[i].count = CreateSemaphore(NULL, 0, 0x7FFF, NULL);

    window_rect(&r);
    CreateWindow("TG98Main", APP_TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, r.left, r.top, r.right, r.bottom, NULL, NULL, inst, NULL);
    if (!g_main) return 1;
    SendMessage(g_main, WM_SETICON, ICON_SMALL, (LPARAM)g_icon_small);
    update_title();
    update_counts();
    set_status("Conectando...");
    ShowWindow(g_main, (show == SW_SHOWNORMAL || show == SW_SHOWDEFAULT) && read_int("max", 0) ? SW_SHOWMAXIMIZED : show);
    UpdateWindow(g_main);
    for (i = 0; i < 6; i++) {
        keys[i].fVirt = (BYTE)KEY[i][0];
        keys[i].key = (WORD)KEY[i][1];
        keys[i].cmd = (WORD)KEY[i][2];
    }
    accel = CreateAcceleratorTable(keys, 6);
    CloseHandle(CreateThread(NULL, 0, worker_thread, &g_queue[0], 0, &tid));
    CloseHandle(CreateThread(NULL, 0, worker_thread, &g_queue[1], 0, &tid));
    CloseHandle(CreateThread(NULL, 0, poll_thread, NULL, 0, &tid));
    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        if (TranslateAccelerator(g_main, accel, &msg)) continue;
        if ((msg.hwnd == g_main || IsChild(g_main, msg.hwnd)) && IsDialogMessage(g_main, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return 0;
}

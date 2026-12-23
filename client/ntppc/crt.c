/* crt.c: a biblioteca de C do porte para Windows NT PowerPC, só com o que o TG98.C usa, e a entrada do programa.
 * É incluído pelo main.c, porque todas as funções precisam dividir o mesmo TOC. */

size_t strlen(const char *s)
{
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
        if (!*a) break;
    }
    return 0;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}

int stricmp(const char *a, const char *b)
{
    int x, y;
    do {
        x = (unsigned char)*a++;
        y = (unsigned char)*b++;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
    } while (x && x == y);
    return x - y;
}

char *strcpy(char *to, const char *from)
{
    char *p = to;
    while ((*p++ = *from++) != 0) ;
    return to;
}

char *strncpy(char *to, const char *from, size_t n)
{
    size_t i;
    for (i = 0; i < n && from[i]; i++) to[i] = from[i];
    for (; i < n; i++) to[i] = 0;
    return to;
}

char *strcat(char *to, const char *from)
{
    strcpy(to + strlen(to), from);
    return to;
}

char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c) return (char *)s;
        if (!*s) return NULL;
    }
}

char *strrchr(const char *s, int c)
{
    const char *found = NULL;
    for (;; s++) {
        if (*s == (char)c) found = s;
        if (!*s) return (char *)found;
    }
}

char *strpbrk(const char *s, const char *set)
{
    for (; *s; s++) if (strchr(set, *s)) return (char *)s;
    return NULL;
}

char *strstr(const char *s, const char *find)
{
    size_t n = strlen(find);
    for (;; s++) {
        if (!strncmp(s, find, n)) return (char *)s;
        if (!*s) return NULL;
    }
}

static void move(char *to, const char *from, size_t n)
{
    if (to <= from) while (n--) *to++ = *from++;
    else while (n--) to[n] = from[n];
}

void *memmove(void *to, const void *from, size_t n)
{
    move(to, from, n);
    return to;
}

void *memcpy(void *to, const void *from, size_t n)
{
    move(to, from, n);
    return to;
}

void *memset(void *to, int c, size_t n)
{
    char *p = to;
    while (n--) *p++ = (char)c;
    return to;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    for (; n; n--, x++, y++)
        if (*x != *y) return *x - *y;
    return 0;
}

void *malloc(size_t n) { return HeapAlloc(GetProcessHeap(), 0, n ? n : 1); }
void *calloc(size_t n, size_t size) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n * size != 0 ? n * size : 1); }
void *realloc(void *p, size_t n) { return p ? HeapReAlloc(GetProcessHeap(), 0, p, n ? n : 1) : malloc(n); }
void free(void *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }

/* shell sort: poucas centenas de itens */
void qsort(void *base, size_t n, size_t size, int (*compare)(const void *, const void *))
{
    char *a = base, t;
    size_t gap, i, j, k;
    for (gap = n / 2; gap; gap /= 2)
        for (i = gap; i < n; i++)
            for (j = i; j >= gap && compare(a + (j - gap) * size, a + j * size) > 0; j -= gap)
                for (k = 0; k < size; k++) {
                    t = a[(j - gap) * size + k];
                    a[(j - gap) * size + k] = a[j * size + k];
                    a[j * size + k] = t;
                }
}

/* ------------------------------------------------------------------ números */

int abs(int v) { return v < 0 ? -v : v; }
double fabs(double v) { return v < 0 ? -v : v; }

/* os valores do programa (coordenadas, ângulos, pés) cabem num int */
double floor(double v)
{
    double whole = (int)v;
    return whole > v ? whole - 1 : whole;
}

double fmod(double a, double b) { return a - b * (int)(a / b); }

/* série de Taylor depois de trazer o ângulo para -pi/4..pi/4: erro abaixo de 1e-12 */
static double sine(double v, int quarter)
{
    const double half_pi = 1.57079632679489661923;
    double n = floor(v / half_pi + 0.5), x = v - n * half_pi, q = x * x, r;
    quarter += (int)n;
    if (quarter & 1)
        r = 1 - q / 2 * (1 - q / 12 * (1 - q / 30 * (1 - q / 56 * (1 - q / 90 * (1 - q / 132 * (1 - q / 182))))));
    else
        r = x * (1 - q / 6 * (1 - q / 20 * (1 - q / 42 * (1 - q / 72 * (1 - q / 110 * (1 - q / 156))))));
    return quarter & 2 ? -r : r;
}

double sin(double v) { return sine(v, 0); }
double cos(double v) { return sine(v, 1); }

double atof(const char *s)
{
    double v = 0, scale = 1;
    int neg = 0, exp = 0, eneg = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-' || *s == '+') neg = *s++ == '-';
    for (; *s >= '0' && *s <= '9'; s++) v = v * 10 + (*s - '0');
    if (*s == '.')
        for (s++; *s >= '0' && *s <= '9'; s++) {
            v = v * 10 + (*s - '0');
            scale *= 10;
        }
    v /= scale;
    if (*s == 'e' || *s == 'E') {
        s++;
        if (*s == '-' || *s == '+') eneg = *s++ == '-';
        for (; *s >= '0' && *s <= '9' && exp < 300; s++) exp = exp * 10 + (*s - '0');
        for (; exp; exp--) v = eneg ? v / 10 : v * 10;
    }
    return neg ? -v : v;
}

int atoi(const char *s)
{
    int v = 0, neg = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-' || *s == '+') neg = *s++ == '-';
    for (; *s >= '0' && *s <= '9'; s++) v = v * 10 + (*s - '0');
    return neg ? -v : v;
}

/* %d %s %c %% e %f (com menos de 2 bilhões), com zero à esquerda, largura e precisão: o que o programa pede */
static int digits(char *out, unsigned v, int min)
{
    char t[12];
    int n = 0, i;
    do t[n++] = (char)('0' + v % 10); while ((v /= 10) != 0);
    while (n < min && n < (int)sizeof(t)) t[n++] = '0';
    for (i = 0; i < n; i++) out[i] = t[n - 1 - i];
    return n;
}

int sprintf(char *out, const char *f, ...)
{
    char *o = out, t[48];
    va_list ap;
    va_start(ap, f);
    for (; *f; f++) {
        int zero = 0, width = 0, prec = -1, n = 0, neg = 0;
        const char *s = t;
        if (*f != '%') {
            *o++ = *f;
            continue;
        }
        f++;
        if (*f == '0') zero = 1, f++;
        while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
        if (*f == '.')
            for (f++, prec = 0; *f >= '0' && *f <= '9'; f++) prec = prec * 10 + (*f - '0');
        if (*f == 'l') f++;
        switch (*f) {
        case 'd': {
            int v = va_arg(ap, int);
            neg = v < 0;
            n = digits(t, neg ? 0u - (unsigned)v : (unsigned)v, 1);
            break;
        }
        case 'f': {
            double v = va_arg(ap, double);
            unsigned scale = 1, whole, part;
            int i;
            if (prec < 0) prec = 6;
            for (i = 0; i < prec; i++) scale *= 10;
            neg = v < 0;
            if (neg) v = -v;
            whole = (unsigned)(int)v;
            part = (unsigned)(int)((v - whole) * scale + 0.5);
            if (part >= scale) whole++, part -= scale;
            n = digits(t, whole, 1);
            if (prec) {
                t[n++] = '.';
                n += digits(t + n, part, prec);
            }
            break;
        }
        case 's':
            s = va_arg(ap, const char *);
            while ((prec < 0 || n < prec) && s[n]) n++;
            zero = 0;
            break;
        case 'c':
            t[0] = (char)va_arg(ap, int);
            n = 1;
            break;
        default:
            t[0] = *f;
            n = 1;
        }
        if (neg && zero) *o++ = '-';
        for (width -= n + neg; width > 0; width--) *o++ = zero ? '0' : ' ';
        if (neg && !zero) *o++ = '-';
        while (n--) *o++ = *s++;
    }
    va_end(ap);
    *o = 0;
    return (int)(o - out);
}

/* ------------------------------------------------------------------ entrada */

void ProgramEntry(void)
{
    STARTUPINFO si;
    char *line = GetCommandLine();
    if (*line == '"') {
        for (line++; *line && *line != '"'; line++) ;
        if (*line) line++;
    } else
        while (*line && *line != ' ') line++;
    while (*line == ' ') line++;
    si.dwFlags = 0;
    GetStartupInfo(&si);
    ExitProcess((UINT)WinMain(GetModuleHandle(NULL), NULL, line, si.dwFlags & STARTF_USESHOWWINDOW ? si.wShowWindow : SW_SHOWDEFAULT));
}

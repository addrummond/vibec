#include "cc.h"

Token *tok;
// Tokens, symbols and trees share one lifetime per translation unit.
typedef struct Arena Arena;

struct Arena {
    Arena *prev;
    size_t space;
    char *cursor;
};

static Arena *arena;
static int in_unit;

void begin_unit(void) {
    in_unit = 1;
}

void end_unit(void) {
    while (arena) {
        Arena *prev = arena->prev;
        free(arena);
        arena = prev;
    }
    in_unit = 0;
}

static void *zeroed(size_t n) {
    void *p = calloc(1, n);
    if (!p) {
        perror("calloc");
        exit(1);
    }
    return p;
}

void *alloc(size_t n) {
    if (!in_unit)
        return zeroed(n);
    n = (n + 7) & ~7UL;
    if (!arena || arena->space < n) {
        size_t bytes = n > 65536 ? n : 65536;
        Arena *a = zeroed(sizeof(Arena) + bytes);
        a->space = bytes;
        a->cursor = (char *)(a + 1);
        a->prev = arena;
        arena = a;
    }
    char *p = arena->cursor;
    arena->space -= n;
    arena->cursor += n;
    return p;
}

char *format(char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char *s = alloc(n + 1);
    va_start(ap, fmt);
    vsnprintf(s, n + 1, fmt, ap);
    va_end(ap);
    return s;
}

void error(Token *t, char *fmt, ...) {
    va_list ap;
    if (t)
        fprintf(stderr, "%s:%d: error near '%s': ", t->file, t->line, t->s);
    else
        fprintf(stderr, "krc: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    exit(1);
}

int eq(char *a, char *b) {
    return strcmp(a, b) == 0;
}

static char *slice(char *p, int n) {
    char *s = alloc(n + 1);
    memcpy(s, p, n);
    return s;
}

static char *escape(char *p, int *v) {
    char *names = "abfnrtv", *codes = "\a\b\f\n\r\t\v";
    char *q = strchr(names, *p);
    if (q && *p) {
        *v = codes[q - names];
        return p + 1;
    }
    if (*p == 'x' && isxdigit(p[1])) {
        *v = strtoul(p + 1, &q, 16);
        return q;
    }
    if (*p >= '0' && *p <= '7') {
        *v = 0;
        for (int i = 0; i < 3 && *p >= '0' && *p <= '7'; i++)
            *v = *v * 8 + *p++ - '0';
        return p;
    }
    *v = *p;
    return p + 1;
}

static char *number(Token *t, char *p) {
    char *q;
    int hex = p[0] == '0' && (p[1] == 'x' || p[1] == 'X');
    unsigned long v = strtoul(p, &q, 0);
    if (*q == '.' || (!hex && (*q == 'e' || *q == 'E')) || (hex && (*q == 'p' || *q == 'P'))) {
        t->real = strtod(p, &q);
        t->type = tdouble;
        if (*q == 'f' || *q == 'F') {
            t->type = tfloat;
            q++;
        } else if (*q == 'L' || *q == 'l')
            q++;
    } else {
        int u = 0, l = 0;
        while (*q == 'u' || *q == 'U' || *q == 'l' || *q == 'L') {
            if (*q == 'u' || *q == 'U')
                u = 1;
            else
                l = 1;
            q++;
        }
        if (v > LONG_MAX)
            u = 1;
        if (!l && *p == '0' && v > INT_MAX && v <= UINT_MAX)
            u = 1;
        if (l || v > (u ? UINT_MAX : INT_MAX))
            t->type = u ? tulong : tlong;
        else
            t->type = u ? tuint : tint;
        t->val = v;
    }
    return q;
}

static char *ops[] = {"<<=", ">>=", "...", "++", "--", "->", "&&", "||", "==", "!=", "<=", ">=",
                      "<<",  ">>",  "+=",  "-=", "*=", "/=", "%=", "&=", "|=", "^=", NULL};

void lex(FILE *in) {
    Token head, *last = &head;
    char *buf = NULL, *file = "<input>";
    size_t cap = 0;
    int line = 0;
    while (getline(&buf, &cap, in) >= 0) {
        char *p = buf;
        line++;
        if (*p == '#') {
            if (isdigit(p[2])) {
                line = strtol(p + 2, &p, 10) - 1;
                char *s = strchr(p, '"');
                if (s && strchr(s + 1, '"'))
                    file = slice(s + 1, strchr(s + 1, '"') - s - 1);
            }
            continue;
        }
        while (*p) {
            if (isspace((unsigned char)*p)) {
                p++;
                continue;
            }
            Token *t = alloc(sizeof(Token));
            last = last->next = t;
            t->file = file;
            t->line = line;
            char *start = p;
            if (isalpha(*p) || *p == '_') {
                t->kind = ID;
                while (isalnum(*p) || *p == '_')
                    p++;
            } else if (isdigit(*p) || (*p == '.' && isdigit(p[1]))) {
                t->kind = NUM;
                p = number(t, p);
            } else if (*p == '"' || *p == '\'') {
                int quote = *p++;
                char *end = p;
                while (*end && *end != quote) {
                    if (*end == '\\' && end[1])
                        end++;
                    end++;
                }
                if (!*end)
                    error(NULL, "%s:%d: unterminated literal", file, line);
                t->bytes = alloc(end - p + 1);
                while (p < end) {
                    int v = *p++;
                    if (v == '\\')
                        p = escape(p, &v);
                    t->bytes[t->len++] = v;
                    t->val = t->val * 256 + (unsigned char)v;
                }
                p++;
                t->kind = quote == '"' ? STR : NUM;
                t->type = tint;
                if (quote == '\'' && t->len == 1)
                    t->val = (signed char)t->val;
            } else {
                t->kind = *p;
                int i = 0;
                while (ops[i] && strncmp(p, ops[i], strlen(ops[i])))
                    i++;
                p += ops[i] ? strlen(ops[i]) : 1;
            }
            t->s = slice(start, p - start);
        }
    }
    last = last->next = alloc(sizeof(Token));
    last->kind = END;
    last->s = "<eof>";
    last->line = line;
    last->file = file;
    tok = head.next;
    free(buf);
}

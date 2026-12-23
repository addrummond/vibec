#include "macho.h"

typedef struct Label Label;

struct Label {
    char *name;
    int section, offset, global, index;
    Label *next;
};

typedef struct Fix Fix;

struct Fix {
    Label *label;
    int offset, kind;
    Fix *next;
};

typedef struct {
    Buffer bytes, relocs;
    Fix *fix;
    int align;
} Part;

static Part parts[3];
static int section, line;
static char *file;
static Label *labels[4096];

static void bad(char *s) {
    error(NULL, "%s:%d: invalid or unsupported assembly: %s", file, line, s);
}

static Label *lookup(char *s) {
    unsigned h = 0;
    if (!*s)
        bad(s);
    for (char *p = s; *p; p++) {
        if (!isalnum(*p) && !strchr("_.$", *p))
            bad(s);
        h = (h * 31 + *p) % 4096;
    }
    for (Label *l = labels[h]; l; l = l->next)
        if (eq(l->name, s))
            return l;
    Label *l = alloc(sizeof(Label));
    l->name = format("%s", s);
    l->next = labels[h];
    return labels[h] = l;
}

static void fixup(char *name, int kind) {
    Part *p = &parts[section];
    Fix *f = alloc(sizeof(Fix));
    f->label = lookup(name);
    f->offset = p->bytes.n;
    f->kind = kind;
    f->next = p->fix;
    p->fix = f;
}

// Templates name the bit fields for registers (D, N, M) and immediates.
// Only the operand forms emitted by arm.c are needed.
typedef struct {
    char *pattern;
    U32 bits;
} Opcode;

static Opcode ops[] = {
    {"str xD,[sp,#-16]!", 0xf81f0fe0},
    {"ldr xD,[sp],#16", 0xf84107e0},
    {"stp x29,x30,[sp,#-16]!", 0xa9bf7bfd},
    {"ldp x29,x30,[sp],#16", 0xa8c17bfd},
    {"mov x29,sp", 0x910003fd},
    {"mov sp,x29", 0x910003bf},
    {"stur x8,[x29,#-8]", 0xf81f83a8},
    {"ldur x1,[x29,#-8]", 0xf85f83a1},
    {"ret", 0xd65f03c0},
    {"blr xN", 0xd63f0000},
    {"mov wD,#V", 0x52800000},
    {"mov xD,#V", 0xd2800000},
    {"movk xD,#V,lsl #K", 0xf2800000},
    {"mov xD,xM", 0xaa0003e0},
    {"mov wD,wM", 0x2a0003e0},
    {"add A,P,#I", 0x91000000},
    {"sub A,P,#I", 0xd1000000},
    {"subs A,P,#I", 0xf1000000},
    {"add xD,xN,xM", 0x8b000000},
    {"sub xD,xN,xM", 0xcb000000},
    {"add A,sp,xM", 0x8b2063e0},
    {"sub A,sp,xM", 0xcb2063e0},
    {"cmp xN,xM", 0xeb00001f},
    {"cmp xN,#I", 0xf100001f},
    {"ldrb wD,[xN,xM]", 0x38606800},
    {"strb wD,[xN,xM]", 0x38206800},
    {"strb wzr,[x0],#1", 0x3800141f},
    {"orr xD,xN,xM,lsl #S", 0xaa000000},
    {"and xD,xN,xM", 0x8a000000},
    {"orr xD,xN,xM", 0xaa000000},
    {"eor xD,xN,xM", 0xca000000},
    {"eor xD,xN,#0x8000000000000000", 0xd2410000},
    {"eor wD,wN,#0x80000000", 0x52010000},
    {"mul xD,xN,xM", 0x9b007c00},
    {"msub x0,x2,x0,x1", 0x9b008440},
    {"udiv xD,xN,xM", 0x9ac00800},
    {"sdiv xD,xN,xM", 0x9ac00c00},
    {"lsl xD,xN,xM", 0x9ac02000},
    {"lsr xD,xN,xM", 0x9ac02400},
    {"asr xD,xN,xM", 0x9ac02800},
    {"neg xD,xM", 0xcb0003e0},
    {"mvn xD,xM", 0xaa2003e0},
    {"sxtb xD,wN", 0x93401c00},
    {"sxth xD,wN", 0x93403c00},
    {"sxtw xD,wN", 0x93407c00},
    {"uxtb xD,wN", 0x53001c00},
    {"uxth xD,wN", 0x53003c00},
    {"sbfm xD,xN,#R,#S", 0x93400000},
    {"ubfm xD,xN,#R,#S", 0xd3400000},
    {"bfi xD,xN,#B,#W", 0xb3400000},
    {"fmov dD,xN", 0x9e670000},
    {"fmov xD,dN", 0x9e660000},
    {"fmov sD,wN", 0x1e270000},
    {"fmov wD,sN", 0x1e260000},
    {"fcvt sD,dN", 0x1e624000},
    {"fcvt dD,sN", 0x1e22c000},
    {"fcvtzs xD,FN", 0x9e380000},
    {"fcvtzu xD,FN", 0x9e390000},
    {"scvtf FD,xN", 0x9e220000},
    {"ucvtf FD,xN", 0x9e230000},
    {"fmul FD,FN,FM", 0x1e200800},
    {"fdiv FD,FN,FM", 0x1e201800},
    {"fadd FD,FN,FM", 0x1e202800},
    {"fsub FD,FN,FM", 0x1e203800},
    {"fcmp FN,FM", 0x1e202000},
    {"fcmp FN,#0.0", 0x1e202008},
    {NULL, 0},
};

// A and P allow sp in the destination and first source fields.
// F selects the precision shared by all floating-point operands.
typedef struct {
    char key;
    int shift, max;
} Encoding;

static Encoding fields[] = {{'D', 0, 31},  {'N', 5, 31},    {'M', 16, 31}, {'A', 0, 30},
                            {'P', 5, 30},  {'V', 5, 65535}, {'K', 21, 48}, {'I', 10, 4095},
                            {'R', 16, 63}, {'S', 10, 63},   {'B', 16, 63}, {'W', 10, 64},
                            {0, 0, 0}};

static int match(char *p, char *s, U32 *word) {
    int fp = 0, bit = 0;
    for (; *p; p++) {
        if (*p == 'F') {
            if ((*s != 'd' && *s != 's') || (fp && fp != *s))
                return 0;
            fp = *s++;
            if (fp == 'd')
                *word |= 1 << 22;
            continue;
        }
        if (*p < 'A' || *p > 'Z') {
            if (*s++ != *p)
                return 0;
            continue;
        }
        Encoding *field = fields;
        while (field->key && field->key != *p)
            field++;
        if (!field->key)
            error(NULL, "invalid instruction template");
        if (*p == 'A' || *p == 'P') {
            if (!strncmp(s, "sp", 2)) {
                s += 2;
                *word |= 31U << field->shift;
                continue;
            }
            if (*s++ != 'x')
                return 0;
        }
        if (!isdigit(*s))
            return 0;
        U64 v = strtoul(s, &s, 10);
        if (v > (U64)field->max)
            return 0;
        if (*p == 'K') {
            if (v % 16)
                return 0;
            v /= 16;
        } else if (*p == 'B') {
            bit = v;
            v = -v & 63;
        } else if (*p == 'W') {
            if (!v || bit + v > 64)
                return 0;
            v--;
        }
        *word |= v << field->shift;
    }
    return !*s;
}

static U32 memory(char *s) {
    int load = !strncmp(s, "ldr", 3);
    char *p = s + 3;
    int small = *p == 'b' || *p == 'h';
    int scale = *p == 'h' ? 1 : 0;
    if (small)
        p++;
    if (*p++ != ' ' || !*p || !strchr(small ? "w" : "wxsd", *p))
        bad(s);
    int fp = *p == 's' || *p == 'd';
    if (!small)
        scale = *p == 'x' || *p == 'd' ? 3 : 2;
    p++;
    if (!isdigit(*p))
        bad(s);
    U64 d = strtoul(p, &p, 10);
    if (strncmp(p, ",[x", 3) || !isdigit(p[3]))
        bad(s);
    p += 3;
    U64 n = strtoul(p, &p, 10), off = 0;
    if (!strncmp(p, ",#", 2) && isdigit(p[2]))
        off = strtoul(p + 2, &p, 10);
    if (!eq(p, "]") || d > 31 || n > 30 || off % (1 << scale) || (off >> scale) > 4095)
        bad(s);
    return 0x39000000 | (U32)scale << 30 | fp << 26 | load << 22 | (off >> scale) << 10 | n << 5 |
           d;
}

enum { LOCAL26 = 100, LOCAL19 };

static U32 instruction(char *s) {
    if (!strncmp(s, "bl ", 3)) {
        fixup(s + 3, BRANCH26);
        return 0x94000000;
    }
    if (!strncmp(s, "b ", 2)) {
        fixup(s + 2, LOCAL26);
        return 0x14000000;
    }
    if (!strncmp(s, "b.eq ", 5) || !strncmp(s, "b.ne ", 5)) {
        fixup(s + 5, LOCAL19);
        return 0x54000000 | (s[2] == 'n');
    }
    if (!strncmp(s, "cbnz x10,", 9)) {
        fixup(s + 9, LOCAL19);
        return 0xb500000a;
    }
    if (!strncmp(s, "cset x0,", 8)) {
        static char *conds[] = {"eq", "ne", "hs", "lo", "mi", "pl", "vs",
                                "vc", "hi", "ls", "ge", "lt", "gt", "le"};
        for (int i = 0; i < 14; i++)
            if (eq(s + 8, conds[i]))
                return 0x9a9f07e0 | (i ^ 1) << 12;
    }
    char *at = strchr(s, '@');
    if (at) {
        if (!strncmp(s, "adrp x0,", 8) && (eq(at, "@PAGE") || eq(at, "@GOTPAGE"))) {
            *at = 0;
            fixup(s + 8, at[1] == 'G' ? GOTPAGE : PAGE21);
            return 0x90000000;
        }
        if (!strncmp(s, "add x0,x0,", 10) && eq(at, "@PAGEOFF")) {
            *at = 0;
            fixup(s + 10, PAGEOFF12);
            return 0x91000000;
        }
        if (!strncmp(s, "ldr x0,[x0,", 11) && eq(at, "@GOTPAGEOFF]")) {
            *at = 0;
            fixup(s + 11, GOTOFF);
            return 0xf9400000;
        }
    }
    for (Opcode *op = ops; op->pattern; op++) {
        U32 word = op->bits;
        if (op->pattern[0] == s[0] && match(op->pattern, s, &word))
            return word;
    }
    if (!strncmp(s, "ldr", 3) || !strncmp(s, "str", 3))
        return memory(s);
    bad(s);
    return 0;
}

static long number(char **s) {
    char *start = *s;
    long v = strtol(start, s, 0);
    if (*s == start)
        bad(start);
    return v;
}

static void statement(char *s) {
    char *q = s;
    for (char *p = s; *p && strncmp(p, "//", 2); p++) {
        if (!isspace(*p))
            *q++ = *p;
        else if (q != s && q[-1] != ',' && q[-1] != ' ')
            *q++ = ' ';
    }
    if (q != s && q[-1] == ' ')
        q--;
    *q = 0;
    if (!*s)
        return;
    Part *part = &parts[section];
    Buffer *b = &part->bytes;
    if (eq(s, ".text"))
        section = 1;
    else if (eq(s, ".data"))
        section = 2;
    else if (!strncmp(s, ".globl ", 7))
        lookup(s + 7)->global = 1;
    else if (q[-1] == ':') {
        q[-1] = 0;
        Label *l = lookup(s);
        if (l->section)
            bad(s);
        l->section = section;
        l->offset = b->n;
    } else if (!strncmp(s, ".p2align ", 9)) {
        char *p = s + 9;
        long n = number(&p);
        if (*p || n < 0 || n > 14)
            bad(s);
        if (part->align < n)
            part->align = n;
        pad(b, 1 << n);
    } else if (!strncmp(s, ".space ", 7)) {
        char *p = s + 7;
        long n = number(&p);
        if (*p || n < 0 || n > INT_MAX)
            bad(s);
        append(b, NULL, n);
    } else if (!strncmp(s, ".byte ", 6)) {
        char *p = s + 6;
        for (;;) {
            long v = number(&p);
            if (v < -128 || v > 255)
                bad(s);
            append(b, &v, 1);
            if (!*p)
                break;
            if (*p++ != ',')
                bad(s);
        }
    } else if (!strncmp(s, ".quad ", 6)) {
        char *p = s + 6;
        long v = 0;
        if (isdigit(*p) || *p == '-' || *p == '+')
            v = number(&p);
        else {
            p += strcspn(p, "+-");
            char *end = p;
            if (*p)
                v = number(&p);
            *end = 0;
            fixup(s + 6, POINTER64);
        }
        if (*p)
            bad(s);
        append(b, &v, 8);
    } else {
        if (section != 1 || b->n % 4)
            bad(s);
        U32 word = instruction(s);
        append(b, &word, 4);
    }
}

static void resolve(Part *p, Byte *code) {
    for (Fix *f = p->fix; f; f = f->next) {
        Label *l = f->label;
        int k = f->kind;
        if (k == LOCAL26 || k == LOCAL19) {
            int delta = l->offset - f->offset;
            int limit = 1 << (k == LOCAL26 ? 27 : 20);
            if (l->section != 1 || delta % 4 || delta < -limit || delta >= limit)
                error(NULL, "invalid branch target %s", l->name);
            U32 *word = (U32 *)(code + f->offset);
            *word |= k == LOCAL26 ? (delta / 4 & 0x3ffffff) : (delta / 4 & 0x7ffff) << 5;
        } else {
            int relative = k == BRANCH26 || k == PAGE21 || k == GOTPAGE;
            int width = k == POINTER64 ? 3 : 2;
            Reloc r = {f->offset, l->index | relative << 24 | width << 25 | 1 << 27 | (U32)k << 28};
            append(&p->relocs, &r, sizeof(r));
        }
    }
}

static void object(char *dest) {
    Buffer b = {0}, names = {0}, symbols = {0};
    int cmds = sizeof(Segment) + 2 * sizeof(Section) + 24 + sizeof(Symtab) + 80;
    Header h = {MAGIC64, ARM64_CPU, 0, 1, 4, cmds, 0, 0};
    append(&b, &h, sizeof(h));
    append(&b, NULL, cmds);
    Section sec[2] = {0};
    Segment seg = {0};
    seg.cmd = SEGMENT64;
    seg.size = sizeof(seg) + sizeof(sec);
    seg.count = 2;
    seg.maxprot = seg.prot = 7;
    seg.offset = b.n;
    for (int i = 0; i < 2; i++) {
        Part *p = &parts[i + 1];
        Section *a = &sec[i];
        strcpy(a->name, i ? "__data" : "__text");
        strcpy(a->segment, i ? "__DATA" : "__TEXT");
        a->flags = i ? 0 : INSTRUCTIONS;
        a->align = p->align;
        a->addr = alignup(b.n - seg.offset, 1 << p->align);
        append(&b, NULL, seg.offset + a->addr - b.n);
        a->size = p->bytes.n;
        a->offset = append(&b, p->bytes.p, p->bytes.n);
    }
    seg.bytes = seg.vmsize = b.n - seg.offset;
    pad(&b, 8);
    U32 dyn[20] = {DYSYMTAB, 80};
    append(&names, NULL, 1);
    for (int group = 0; group < 3; group++) {
        dyn[2 + group * 2] = symbols.n / sizeof(Nlist);
        for (int j = 0; j < 4096; j++)
            for (Label *l = labels[j]; l; l = l->next) {
                if (group != (l->section ? l->global : 2))
                    continue;
                Nlist n = {0};
                n.name = append(&names, l->name, strlen(l->name) + 1);
                n.type = l->section ? 14 + l->global : 1;
                n.section = l->section;
                if (l->section)
                    n.value = sec[l->section - 1].addr + l->offset;
                l->index = append(&symbols, &n, sizeof(n)) / sizeof(n);
                dyn[3 + group * 2]++;
            }
    }
    for (int i = 0; i < 2; i++) {
        Part *p = &parts[i + 1];
        resolve(p, b.p + sec[i].offset);
        sec[i].count = p->relocs.n / sizeof(Reloc);
        if (sec[i].count)
            sec[i].reloc = append(&b, p->relocs.p, p->relocs.n);
        free(p->bytes.p);
        free(p->relocs.p);
    }
    pad(&names, 8);
    Symtab st = {SYMTAB, sizeof(st), b.n, symbols.n / sizeof(Nlist), b.n + symbols.n, names.n};
    append(&b, symbols.p, symbols.n);
    append(&b, names.p, names.n);
    U32 build[] = {BUILD_VERSION, 24, 1, 0xb0000, 0xb0000, 0};
    b.n = sizeof(h);
    append(&b, &seg, sizeof(seg));
    append(&b, sec, sizeof(sec));
    append(&b, build, sizeof(build));
    append(&b, &st, sizeof(st));
    append(&b, dyn, sizeof(dyn));
    b.n = st.strings + st.bytes;
    save(&b, dest, 0);
    free(b.p);
    free(symbols.p);
    free(names.p);
}

void assemble(char *path, char *dest) {
    FILE *in = fopen(path, "r");
    if (!in)
        error(NULL, "cannot read %s", path);
    begin_unit();
    file = path;
    line = 0;
    memset(parts, 0, sizeof(parts));
    memset(labels, 0, sizeof(labels));
    section = 1;
    parts[1].align = 2;
    char *s = NULL;
    size_t size = 0;
    while (getline(&s, &size, in) >= 0) {
        line++;
        statement(s);
    }
    if (ferror(in))
        error(NULL, "cannot read %s", path);
    free(s);
    fclose(in);
    object(dest);
    end_unit();
}

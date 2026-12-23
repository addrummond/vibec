#include "macho.h"
#include <unistd.h>
int access(const char *, int);

// All addresses below are file offsets until an absolute pointer is written.
// __TEXT begins at BASE and __DATA follows at a 16 KiB boundary.
#define BASE 0x100000000UL
#define PAGE 16384
#define SYSTEM "/usr/lib/libSystem.B.dylib"

void *dlopen(const char *, int);
void *dlsym(void *, const char *);
Byte *CC_SHA256(const void *, unsigned, Byte *);

typedef struct Symbol Symbol;
typedef struct Input Input;

typedef struct {
    Section *section;
    int text, offset;
} Piece;

struct Symbol {
    char *name;
    Piece *piece;
    int offset, got, stub, ordinal, needed;
    Symbol *next, *next_got;
};

struct Input {
    char *path;
    Byte *p;
    int size, count;
    Piece sections[256];
    Symtab *tab;
    Nlist *names;
    Symbol **symbols;
    Input *next;
};

static Symbol *link_symbols[4096];
static Input *inputs;
static Symbol *got_symbols;
static Buffer code, data, rebase, bind;
static int data_start;
static char *libraries[16];
static void *handles[16];
static int library_count;

static int add_library(char *path, void *handle) {
    for (int i = 1; i <= library_count; i++)
        if (eq(libraries[i], path))
            return i;
    if (library_count == 15)
        error(NULL, "too many dynamic libraries");
    libraries[++library_count] = path;
    handles[library_count] = handle;
    return library_count;
}

static Symbol *symbol(char *name) {
    unsigned h = 0;
    for (char *p = name; *p; p++)
        h = (h * 31 + *p) % 4096;
    for (Symbol *s = link_symbols[h]; s; s = s->next)
        if (eq(s->name, name))
            return s;
    Symbol *s = alloc(sizeof(Symbol));
    s->name = name;
    s->next = link_symbols[h];
    return link_symbols[h] = s;
}

static void *range(Input *in, U64 off, U64 size) {
    if (off > (U64)in->size || size > (U64)in->size - off)
        error(NULL, "%s: truncated Mach-O object", in->path);
    return in->p + off;
}

static char *name_at(Input *in, Nlist *n) {
    Symtab *t = in->tab;
    if (n->name >= t->bytes || !memchr(in->p + t->strings + n->name, 0, t->bytes - n->name))
        error(NULL, "%s: invalid symbol name", in->path);
    return (char *)in->p + t->strings + n->name;
}

static Input *read_object(char *path, Byte *p, int size) {
    Input *in = alloc(sizeof(Input));
    in->path = path;
    in->p = p;
    in->size = size;
    Header *h = range(in, 0, sizeof(Header));
    int dylib = h->kind == 6;
    char *install = path;
    if (h->magic != MAGIC64 || (!dylib && h->kind != 1) || h->cpu != ARM64_CPU)
        error(NULL, "%s: expected an arm64 Mach-O object", path);
    U64 pos = sizeof(Header);
    for (U32 i = 0; i < h->count; i++) {
        U32 *cmd = range(in, pos, 8);
        range(in, pos, cmd[1]);
        if (cmd[1] < 8 || cmd[1] % 8)
            error(NULL, "%s: invalid load command", path);
        if (dylib && *cmd == 13 && cmd[1] >= 24) {
            if (cmd[2] >= cmd[1] || !memchr(p + pos + cmd[2], 0, cmd[1] - cmd[2]))
                error(NULL, "%s: invalid install name", path);
            install = (char *)p + pos + cmd[2];
        } else if (!dylib && *cmd == SEGMENT64) {
            Segment *seg = range(in, pos, sizeof(Segment));
            if (seg->count > 255U - in->count ||
                sizeof(Segment) + seg->count * sizeof(Section) > cmd[1])
                error(NULL, "%s: invalid sections", path);
            Section *a = (Section *)(seg + 1);
            for (U32 j = 0; j < seg->count; j++, a++) {
                Piece *piece = &in->sections[++in->count];
                if (!strncmp(a->segment, "__LD", 16) || !strncmp(a->segment, "__DWARF", 16) ||
                    !strncmp(a->name, "__eh_frame", 16))
                    continue;
                if (a->align > 14 || a->size > 1 << 29 || (a->flags & 255) > 5)
                    error(NULL, "%s: unsupported section %.16s", path, a->name);
                piece->section = a;
                piece->text = (a->flags & INSTRUCTIONS) != 0;
                range(in, a->reloc, a->count * sizeof(Reloc));
            }
        } else if (*cmd == SYMTAB) {
            Symtab *t = range(in, pos, sizeof(Symtab));
            in->tab = t;
            in->names = range(in, t->symbols, t->count * sizeof(Nlist));
            range(in, t->strings, t->bytes);
        }
        pos += cmd[1];
    }
    if (!in->tab)
        error(NULL, "%s: missing symbol table", path);
    // Inspect user libraries as files. Loading them here would run initializers.
    if (dylib) {
        int ordinal = add_library(install, NULL);
        for (U32 i = 0; i < in->tab->count; i++) {
            Nlist *n = &in->names[i];
            if (n->type == 15) {
                Symbol *s = symbol(name_at(in, n));
                if (!s->ordinal)
                    s->ordinal = ordinal;
            }
        }
        return NULL;
    }
    return in;
}

static void include_object(Input *in) {
    in->next = inputs;
    inputs = in;
    for (int i = 1; i <= in->count; i++) {
        Piece *piece = &in->sections[i];
        Section *a = piece->section;
        if (!a)
            continue;
        Buffer *b = piece->text ? &code : &data;
        pad(b, 1 << a->align);
        void *bytes = (a->flags & 255) == 1 ? NULL : range(in, a->offset, a->size);
        piece->offset = append(b, bytes, a->size);
    }
    in->symbols = alloc(in->tab->count * sizeof(Symbol *));
    for (U32 i = 0; i < in->tab->count; i++) {
        Nlist *n = &in->names[i];
        char *name = name_at(in, n);
        Symbol *s = n->type & 1 ? symbol(name) : alloc(sizeof(Symbol));
        in->symbols[i] = s;
        s->name = name;
        if ((n->type & 14) == 0 && !n->value) {
            s->needed = 1;
            continue;
        }
        if ((n->type & 14) != 14 || !n->section || n->section > in->count)
            error(NULL, "%s: unsupported symbol %s", in->path, name);
        Piece *piece = &in->sections[n->section];
        if (!piece->section)
            continue;
        if (s->piece)
            error(NULL, "duplicate symbol %s in %s", name, in->path);
        U64 off = n->value - piece->section->addr;
        if (off > piece->section->size)
            error(NULL, "%s: invalid symbol %s", in->path, name);
        s->piece = piece;
        s->offset = off;
    }
}

static int address(Symbol *s) {
    return s->piece->offset + s->offset + (s->piece->text ? 0 : data_start);
}

static void byte(Buffer *b, int v) {
    Byte c = v;
    append(b, &c, 1);
}

static void uleb(Buffer *b, U64 v) {
    while (v >= 128) {
        byte(b, v | 128);
        v >>= 7;
    }
    byte(b, v);
}

// dyld applies the ASLR slide to local pointers and fills imported ones.
// Segment index 2 is __DATA, following __PAGEZERO and __TEXT.
static void pointer(int off, Symbol *s, long addend) {
    if (s->piece) {
        U64 value = BASE + address(s) + addend;
        memcpy(data.p + off, &value, 8);
        byte(&rebase, 0x22);
        uleb(&rebase, off);
        byte(&rebase, 0x51);
    } else {
        if (addend)
            error(NULL, "unsupported import addend for %s", s->name);
        byte(&bind, 0x10 | s->ordinal);
        byte(&bind, 0x40);
        append(&bind, s->name, strlen(s->name) + 1);
        byte(&bind, 0x72);
        uleb(&bind, off);
        byte(&bind, 0x90);
    }
}

static U32 page_bits(int pc, int target) {
    U32 delta = (target >> 12) - (pc >> 12);
    return (delta & 3) << 29 | ((delta >> 2) & 0x7ffff) << 5;
}

// First allocate GOT slots and call stubs. Once __TEXT has its final
// size, a second pass can resolve references across the segment boundary.
static void relocate(Input *in, Piece *piece, int layout) {
    Section *a = piece->section;
    Reloc *rs = (Reloc *)(in->p + a->reloc);
    long addend = 0;
    for (U32 j = 0; j < a->count; j++) {
        Reloc r = rs[j];
        int k = r.info >> 28, idx = r.info & 0xffffff;
        if (k == ADDEND) {
            addend = idx >= 0x800000 ? idx - 0x1000000 : idx;
            continue;
        }
        if (!(r.info & (1 << 27)) || (U32)idx >= in->tab->count || k > GOTOFF || k == DIFFERENCE ||
            ((r.info >> 25) & 3) != (k == POINTER64 ? 3U : 2U) ||
            (U64)r.offset + (k == POINTER64 ? 8 : 4) > a->size)
            error(NULL, "%s: unsupported or invalid relocation %d", in->path, k);
        Symbol *s = in->symbols[idx];
        int got = k == GOTPAGE || k == GOTOFF;
        int stub = k == BRANCH26 && !s->piece;
        if (!s->piece && !s->ordinal)
            error(NULL, "undefined symbol %s", s->name);
        if (layout) {
            if ((got || stub) && !s->got) {
                pad(&data, 8);
                s->got = append(&data, NULL, 8);
                s->next_got = got_symbols;
                got_symbols = s;
            }
            if (stub && !s->stub)
                s->stub = append(&code, NULL, 12);
            continue;
        }
        int off = piece->offset + r.offset;
        if (k == POINTER64 && !piece->text) {
            long value;
            memcpy(&value, data.p + off, 8);
            pointer(off, s, value + addend);
        } else {
            if (!piece->text || off % 4 || k == POINTER64 || (!s->piece && !stub && !got))
                error(NULL, "unsupported reference to %s", s->name);
            U32 *word = (U32 *)(code.p + off);
            int target = (got ? data_start + s->got : stub ? s->stub : address(s)) + addend;
            if (k == BRANCH26) {
                int delta = target - off;
                if (delta % 4 || delta < -(1 << 27) || delta >= 1 << 27)
                    error(NULL, "branch out of range: %s", s->name);
                *word |= delta / 4 & 0x3ffffff;
            } else if (k == PAGE21 || k == GOTPAGE)
                *word |= page_bits(off, target);
            else {
                int scale = (*word & 0x3b000000) == 0x39000000 ? *word >> 30 : 0;
                if ((*word & 0x3f800000) == 0x3d800000)
                    scale = 4;
                if (target % (1 << scale))
                    error(NULL, "misaligned reference to %s", s->name);
                *word |= ((target & 4095) >> scale) << 10;
            }
        }
        addend = 0;
    }
}

static void relocate_all(int layout) {
    for (Input *in = inputs; in; in = in->next)
        for (int i = 1; i <= in->count; i++)
            if (in->sections[i].section)
                relocate(in, &in->sections[i], layout);
}

static void imports(void) {
    for (int i = 0; i < 4096; i++)
        for (Symbol *s = link_symbols[i]; s; s = s->next)
            if (!s->piece && s->needed && !s->ordinal) {
                for (int j = 1; j <= library_count; j++)
                    if (handles[j] && *s->name == '_' && dlsym(handles[j], s->name + 1)) {
                        s->ordinal = j;
                        break;
                    }
                if (!s->ordinal)
                    error(NULL, "undefined symbol %s", s->name);
            }
}

static void got_entries(void) {
    for (Symbol *s = got_symbols; s; s = s->next_got) {
        pointer(s->got, s, 0);
        // Imported direct calls jump through an ADRP/LDR/BR stub using x16.
        if (s->stub) {
            int slot = data_start + s->got;
            U32 *w = (U32 *)(code.p + s->stub);
            w[0] = 0x90000010 | page_bits(s->stub, slot);
            w[1] = 0xf9400210 | ((slot & 4095) >> 3) << 10;
            w[2] = 0xd61f0200;
        }
    }
}

static void segment(Buffer *cmd, char *name, char *section, U64 addr, U64 size, int off, int bytes,
                    int prot, int skip) {
    Segment seg = {0};
    seg.cmd = SEGMENT64;
    seg.size = sizeof(seg) + (section ? sizeof(Section) : 0);
    strcpy(seg.name, name);
    seg.addr = addr;
    seg.vmsize = size;
    seg.offset = off;
    seg.bytes = bytes;
    seg.maxprot = seg.prot = prot;
    seg.count = section != NULL;
    append(cmd, &seg, sizeof(seg));
    if (section) {
        Section a = {0};
        strcpy(a.name, section);
        strcpy(a.segment, name);
        a.addr = addr + skip;
        a.offset = off + skip;
        a.size = bytes - skip;
        a.flags = prot == 5 ? INSTRUCTIONS : 0;
        a.align = prot == 5 ? 2 : 3;
        append(cmd, &a, sizeof(a));
    }
}

// Code signing blobs are big endian. The ad hoc CodeDirectory contains
// one SHA-256 digest per 4 KiB of the file preceding LC_CODE_SIGNATURE's data.
static void be32(Byte *p, U32 v) {
    for (int i = 0; i < 4; i++)
        p[i] = v >> (24 - i * 8);
}

static void sign_image(Buffer *image, int size) {
    int limit = image->n;
    append(image, NULL, size);
    Byte *blob = image->p + limit;
    be32(blob, 0xfade0cc0);
    be32(blob + 4, size);
    be32(blob + 8, 1);
    be32(blob + 16, 20);
    Byte *dir = blob + 20;
    be32(dir, 0xfade0c02);
    be32(dir + 4, size - 20);
    be32(dir + 8, 0x20400);
    be32(dir + 12, 0x20002);
    be32(dir + 16, 92);
    be32(dir + 20, 88);
    be32(dir + 28, (limit + 4095) / 4096);
    be32(dir + 32, limit);
    dir[36] = 32;
    dir[37] = 2;
    dir[39] = 12;
    be32(dir + 76, data_start);
    be32(dir + 84, 1);
    strcpy((char *)dir + 88, "krc");
    for (int i = 0; i < limit; i += 4096)
        CC_SHA256(image->p + i, limit - i < 4096 ? limit - i : 4096, dir + 92 + i / 4096 * 32);
}

static void executable_symbols(Symtab *st, U32 *dyn) {
    Buffer names = {0};
    append(&names, NULL, 1);
    st->symbols = code.n;
    for (int group = 0; group < 2; group++) {
        dyn[4 + group * 2] = st->count;
        for (int i = 0; i < 4096; i++)
            for (Symbol *s = link_symbols[i]; s; s = s->next) {
                if (group == 0 ? !s->piece : s->piece || !s->needed)
                    continue;
                Nlist n = {0};
                n.name = append(&names, s->name, strlen(s->name) + 1);
                if (s->piece) {
                    n.type = 15;
                    n.section = s->piece->text ? 1 : 2;
                    n.value = BASE + address(s);
                } else {
                    n.type = 1;
                    n.desc = s->ordinal << 8;
                }
                append(&code, &n, sizeof(n));
                st->count++;
                dyn[5 + group * 2]++;
            }
    }
    pad(&names, 8);
    st->strings = append(&code, names.p, names.n);
    st->bytes = names.n;
    free(names.p);
}

static void executable(char *dest, int entry) {
    Buffer cmds = {0};
    pad(&data, PAGE);
    append(&code, data.p, data.n);
    int linkedit = code.n;
    byte(&rebase, 0);
    byte(&bind, 0);
    pad(&rebase, 8);
    pad(&bind, 8);
    U32 info[12] = {0x80000022, 48, code.n, rebase.n, code.n + rebase.n, bind.n};
    append(&code, rebase.p, rebase.n);
    append(&code, bind.p, bind.n);
    Symtab st = {SYMTAB, sizeof(st), 0, 0, 0, 0};
    U32 dyn[20] = {DYSYMTAB, 80};
    executable_symbols(&st, dyn);
    pad(&code, 16);
    int sigsize = 112 + 32 * ((code.n + 4095) / 4096);
    int bytes = code.n + sigsize - linkedit;
    segment(&cmds, "__PAGEZERO", NULL, 0, BASE, 0, 0, 0, 0);
    segment(&cmds, "__TEXT", "__text", BASE, data_start, 0, data_start, 5, PAGE);
    segment(&cmds, "__DATA", "__data", BASE + data_start, data.n, data_start, data.n, 3, 0);
    segment(&cmds, "__LINKEDIT", NULL, BASE + linkedit, alignup(bytes, PAGE), linkedit, bytes, 1,
            0);
    append(&cmds, info, sizeof(info));
    append(&cmds, &st, sizeof(st));
    append(&cmds, dyn, sizeof(dyn));
    U32 dyld[] = {14, 32, 12};
    append(&cmds, dyld, sizeof(dyld));
    append(&cmds, "/usr/lib/dyld", 14);
    pad(&cmds, 8);
    U32 build[] = {BUILD_VERSION, 24, 1, 0xb0000, 0xb0000, 0};
    append(&cmds, build, sizeof(build));
    U32 maincmd[] = {0x80000028, 24, entry, 0, 0, 0};
    append(&cmds, maincmd, sizeof(maincmd));
    for (int i = 1; i <= library_count; i++) {
        int len = strlen(libraries[i]) + 1;
        U32 lib[] = {12, alignup(24 + len, 8), 24, 2, 0x10000, 0x10000};
        append(&cmds, lib, sizeof(lib));
        append(&cmds, libraries[i], len);
        pad(&cmds, 8);
    }
    U32 sig[] = {29, 16, code.n, sigsize};
    append(&cmds, sig, sizeof(sig));
    Header h = {MAGIC64, ARM64_CPU, 0, 2, 11 + library_count, cmds.n, 0x200085, 0};
    if (cmds.n + sizeof(h) > PAGE)
        error(NULL, "too many load commands");
    memcpy(code.p, &h, sizeof(h));
    memcpy(code.p + sizeof(h), cmds.p, cmds.n);
    sign_image(&code, sigsize);
    save(&code, dest, 1);
}

static void load(char *path);

// Search an archive to a fixed point: extracting a member can introduce
// references to earlier members, including ones in a different archive.
static Input *members;

static long archive_number(char *path, char *field, int width) {
    char buf[16] = {0};
    memcpy(buf, field, width);
    char *end;
    long n = strtol(buf, &end, 10);
    if (end == buf || (*end && *end != ' '))
        error(NULL, "%s: invalid archive header", path);
    return n;
}

static void archive(char *path, Byte *p, int size) {
    for (int pos = 8; pos < size;) {
        if (size - pos < 60 || memcmp(p + pos + 58, "`\n", 2))
            error(NULL, "%s: invalid archive header", path);
        char *name = (char *)p + pos;
        long len = archive_number(path, name + 48, 10);
        pos += 60;
        if (len < 0 || len > size - pos)
            error(NULL, "%s: invalid archive member size", path);
        int start = pos;
        pos += len + (len & 1);
        if (!strncmp(name, "#1/", 3)) {
            long n = archive_number(path, name + 3, 13);
            if (n < 1 || n > len)
                error(NULL, "%s: invalid archive member name", path);
            name = (char *)p + start;
            start += n;
            len -= n;
        }
        if (*name == '/' || (len >= 9 && !strncmp(name, "__.SYMDEF", 9)))
            continue;
        Input *in = read_object(path, p + start, len);
        if (!in)
            error(NULL, "dynamic library in archive %s", path);
        in->next = members;
        members = in;
    }
}

static void extract(void) {
    int changed = 1;
    while (changed) {
        changed = 0;
        Input **cursor = &members;
        while (*cursor) {
            Input *in = *cursor;
            int take = 0;
            for (U32 i = 0; i < in->tab->count; i++) {
                Nlist *n = &in->names[i];
                if ((n->type & 15) == 15) {
                    Symbol *s = symbol(name_at(in, n));
                    if (s->needed && !s->piece) {
                        take = 1;
                        break;
                    }
                }
            }
            if (take) {
                *cursor = in->next;
                include_object(in);
                changed = 1;
            } else
                cursor = &in->next;
        }
    }
}

static void library(char *name, char **paths, int count) {
    for (int i = 0; i < count; i++) {
        if (strncmp(paths[i], "-L", 2))
            continue;
        char *base = format("%s/lib%s", paths[i] + 2, name);
        char *path = format("%s.dylib", base);
        if (access(path, 0))
            path = format("%s.a", base);
        if (!access(path, 0)) {
            load(path);
            return;
        }
    }
    if (eq(name, "System") || eq(name, "m") || eq(name, "c") || eq(name, "pthread") ||
        eq(name, "dl"))
        return;
    if (strchr(name, '/') || !*name)
        error(NULL, "invalid library name %s", name);
    char *path = format("/usr/lib/lib%s.dylib", name);
    void *handle = dlopen(path, 1);
    if (!handle)
        error(NULL, "library not found: -l%s", name);
    add_library(path, handle);
}

static void load(char *path) {
    FILE *f = fopen(path, "rb");
    if (!f || fseek(f, 0, SEEK_END))
        error(NULL, "cannot open %s", path);
    long size = ftell(f);
    if (size < 0 || size > 1 << 29)
        error(NULL, "invalid file size: %s", path);
    rewind(f);
    Byte *p = alloc(size);
    if (fread(p, 1, size, f) != (size_t)size)
        error(NULL, "cannot read %s", path);
    fclose(f);
    if (size >= 8 && !memcmp(p, "!<arch>\n", 8))
        archive(path, p, size);
    else {
        Input *in = read_object(path, p, size);
        if (in)
            include_object(in);
    }
}

void link_objects(char **paths, int count, char *dest) {
    append(&code, NULL, PAGE);
    append(&data, NULL, 8);
    add_library(SYSTEM, dlopen(SYSTEM, 1));
    Symbol *main_sym = symbol("_main");
    main_sym->needed = 1;
    for (int i = 0; i < count; i++) {
        if (!strncmp(paths[i], "-l", 2))
            library(paths[i] + 2, paths, count);
        else if (strncmp(paths[i], "-L", 2))
            load(paths[i]);
    }
    extract();
    if (!main_sym->piece || !main_sym->piece->text || main_sym->offset % 4 ||
        (U64)main_sym->offset + 4 > main_sym->piece->section->size)
        error(NULL, "missing main function");
    imports();
    pad(&code, 4);
    relocate_all(1);
    pad(&code, PAGE);
    data_start = code.n;
    byte(&rebase, 0x11);
    byte(&bind, 0x51);
    relocate_all(0);
    got_entries();
    executable(dest, address(main_sym));
}

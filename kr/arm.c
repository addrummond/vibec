#include "cc.h"

FILE *out;
static int retlabel, vaoff;
static void gen(Node *n);

static void emit(char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(out, fmt, ap);
    va_end(ap);
    fputc('\n', out);
}

static void mark(int id) {
    emit("L%d:", id);
}

static void jump(int id) {
    emit("b L%d", id);
}

static void imm(int r, unsigned long v) {
    emit("mov x%d, #%lu", r, v & 65535);
    for (int i = 16; i < 64; i += 16)
        if ((v >> i) & 65535)
            emit("movk x%d, #%lu, lsl #%d", r, (v >> i) & 65535, i);
}

static void offset(char *dst, char *src, int off) {
    char *op = off < 0 ? "sub" : "add";
    if (off < 0)
        off = -off;
    if (off < 4096)
        emit("%s %s, %s, #%d", op, dst, src, off);
    else {
        imm(15, off);
        emit("%s %s, %s, x15", op, dst, src);
    }
}

// Scalar results are in x0, including IEEE bit patterns. Aggregates use addresses.
static void push(void) {
    emit("str x0, [sp, #-16]!");
}

static void pop(int r) {
    emit("ldr x%d, [sp], #16", r);
}

static char *fpreg(Type *t) {
    return t->size == 4 ? "s" : "d";
}

static char *gp(Type *t) {
    return t->size == 4 ? "w" : "x";
}

static void tofp(Type *t, int r) {
    emit("fmov %s%d, %s%d", fpreg(t), r, gp(t), r);
}

static void fromfp(Type *t) {
    emit("fmov %s0, %s0", gp(t), fpreg(t));
}

static void extend(Type *t) {
    if (t->kind != INT || t->size == 8)
        return;
    if (t->size == 4 && t->uns)
        emit("mov w0, w0");
    else
        emit("%s x0, w0", t->size == 4   ? "sxtw"
                          : t->size == 2 ? (t->uns ? "uxth" : "sxth")
                                         : (t->uns ? "uxtb" : "sxtb"));
}

static void convert(Type *a, Type *b) {
    if (a == b || b == tvoid)
        return;
    if (floating(a)) {
        tofp(a, 0);
        if (floating(b)) {
            emit("fcvt %s0, %s0", fpreg(b), fpreg(a));
            fromfp(b);
        } else {
            emit("fcvtz%s x0, %s0", b->uns ? "u" : "s", fpreg(a));
            extend(b);
        }
    } else if (floating(b)) {
        emit("%scvtf %s0, x0", a->uns ? "u" : "s", fpreg(b));
        fromfp(b);
    } else
        extend(b);
}

static void test(Type *t) {
    if (floating(t)) {
        tofp(t, 0);
        emit("fcmp %s0, #0.0", fpreg(t));
    } else
        emit("cmp x0, #0");
}

static void branch(Node *n, int id, int yes) {
    gen(n);
    test(n->type);
    emit("b.%s L%d", yes ? "ne" : "eq", id);
}

static void addr(Node *n) {
    if (n->kind == VAR) {
        Sym *s = n->sym;
        if (s->local)
            offset("x0", "x29", -s->offset);
        else if (s->internal) {
            emit("adrp x0, %s@PAGE", s->label);
            emit("add x0, x0, %s@PAGEOFF", s->label);
        } else {
            emit("adrp x0, %s@GOTPAGE", s->label);
            emit("ldr x0, [x0, %s@GOTPAGEOFF]", s->label);
        }
    } else if (n->kind == DEREF)
        gen(n->a);
    else if (n->kind == MEMBER) {
        gen(n->a);
        offset("x0", "x0", n->field->off);
    } else
        error(n->tok, "expected lvalue");
}

static char *width(int size) {
    return size == 1 ? "b" : size == 2 ? "h" : "";
}

static char *reg(int size) {
    return size == 8 ? "x" : "w";
}

static void extract(Field *f) {
    emit("%sbfm x0, x0, #%d, #%d", f->type->uns ? "u" : "s", f->bit, f->bit + f->width - 1);
}

static void load(Node *n) {
    Type *t = n->type;
    if (aggregate(t) || t->kind == ARRAY || t->kind == FUNC)
        return;
    emit("ldr%s %s0, [x0]", width(t->size), reg(t->size));
    if (n->field && n->field->width)
        extract(n->field);
    else
        extend(t);
}

// Copy exactly size bytes from x0 to x1. No calls, so incoming argument registers survive.
static void copy(int size) {
    int id = ++serial;
    imm(10, size);
    mark(id);
    emit("sub x10, x10, #1\nldrb w11, [x0, x10]\nstrb w11, [x1, x10]\ncbnz x10, L%d", id);
    emit("mov x0, x1");
}

static void store(Type *t, Field *f) {
    if (aggregate(t)) {
        copy(t->size);
        return;
    }
    if (f && f->width) {
        emit("ldr%s %s2, [x1]", width(t->size), reg(t->size));
        emit("bfi x2, x0, #%d, #%d\nmov x0, x2", f->bit, f->width);
    }
    emit("str%s %s0, [x1]", width(t->size), reg(t->size));
    if (f && f->width)
        extract(f);
}

static void arithmetic(char *op, Type *t) {
    int fp = floating(t), u = t->uns;
    char *r = fpreg(t);
    if (fp) {
        tofp(t, 0);
        tofp(t, 1);
    }
    char *ins = NULL;
    if (eq(op, "+"))
        ins = "add";
    if (eq(op, "-"))
        ins = "sub";
    if (eq(op, "*"))
        ins = "mul";
    if (eq(op, "/"))
        ins = fp ? "div" : u ? "udiv" : "sdiv";
    if (eq(op, "&"))
        ins = "and";
    if (eq(op, "^"))
        ins = "eor";
    if (eq(op, "|"))
        ins = "orr";
    if (eq(op, "<<"))
        ins = "lsl";
    if (eq(op, ">>"))
        ins = u ? "lsr" : "asr";
    if (ins) {
        if (fp) {
            emit("f%s %s0, %s1, %s0", ins, r, r, r);
            fromfp(t);
        } else
            emit("%s x0, x1, x0", ins);
    } else if (eq(op, "%")) {
        emit("%sdiv x2, x1, x0\nmsub x0, x2, x0, x1", u ? "u" : "s");
    } else {
        if (fp)
            emit("fcmp %s1, %s0", r, r);
        else
            emit("cmp x1, x0");
        char *cc = eq(op, "==")   ? "eq"
                   : eq(op, "!=") ? "ne"
                   : eq(op, "<")  ? (fp  ? "mi"
                                     : u ? "lo"
                                         : "lt")
                   : eq(op, "<=") ? (fp  ? "ls"
                                     : u ? "ls"
                                         : "le")
                   : eq(op, ">")  ? (u ? "hi" : "gt")
                                  : (u ? "hs" : "ge");
        emit("cset x0, %s", cc);
        return;
    }
    extend(t);
}

// Apple AArch64 passes homogeneous floating aggregates in SIMD registers.
static Type *homogeneous(Type *t) {
    if (floating(t))
        return t;
    if (t->kind == ARRAY)
        return homogeneous(t->base);
    if (!aggregate(t))
        return NULL;
    Type *base = NULL;
    for (Field *f = t->fields; f; f = f->next) {
        Type *b = homogeneous(f->type);
        if (!b || (base && b != base))
            return NULL;
        base = b;
    }
    return base;
}
typedef struct Arg Arg;

struct Arg {
    Type *t, *fp;
    int indirect, count, first, stack, slot, temp;
    Arg *next;
};

typedef struct {
    int g, f, stack;
} Layout;

static Arg *classify(Type *t) {
    Arg *a = alloc(sizeof(Arg));
    a->t = t;
    a->fp = homogeneous(t);
    if (a->fp && t->size > 4 * a->fp->size)
        a->fp = NULL;
    a->indirect = !a->fp && t->size > 16;
    a->count = a->indirect ? 1 : a->fp ? t->size / a->fp->size : (t->size + 7) / 8;
    return a;
}

static Arg *place(Layout *l, Type *t, int vararg) {
    Arg *a = classify(t);
    int *r = a->fp ? &l->f : &l->g;
    if (!vararg && *r + a->count <= 8) {
        a->first = *r;
        *r += a->count;
    } else {
        if (!vararg)
            *r = 8;
        a->stack = 1;
        a->slot = alignup(l->stack, vararg || a->indirect ? 8 : t->align);
        int size = a->indirect ? 8 : t->size;
        l->stack = a->slot + (vararg ? alignup(size, 8) : size);
    }
    return a;
}

static void transfer(Arg *a, int load) {
    for (int j = 0; j < a->count; j++) {
        // The final word of a small aggregate may end at a page boundary.
        int remaining = a->t->size - j * 8;
        if (load && !a->fp && aggregate(a->t) && remaining < 8) {
            int dst = a->first + j;
            emit("mov x%d, #0", dst);
            for (int i = 0; i < remaining; i++) {
                emit("ldrb w10, [x9, #%d]", j * 8 + i);
                emit("orr x%d, x%d, x10, lsl #%d", dst, dst, i * 8);
            }
            continue;
        }
        char *r = a->fp ? fpreg(a->fp) : "x";
        emit("%s %s%d, [x9, #%d]", load ? "ldr" : "str", r, a->first + j,
             j * (a->fp ? a->fp->size : 8));
    }
}

static void invoke(Node *n) {
    Type *ft = n->a->type;
    if (ft->kind == PTR)
        ft = ft->base;
    Layout l = {0};
    int fixed = ft->fixed;
    Arg *args = NULL, **tail = &args;
    for (Node *b = n->b; b; b = b->next) {
        *tail = place(&l, b->type, ft->variadic && fixed <= 0);
        tail = &(*tail)->next;
        fixed--;
    }
    // Evaluate into spill slots before filling registers, so nested calls are safe.
    int fun = alignup(l.stack, 8), size = fun + 8;
    for (Arg *a = args; a; a = a->next) {
        if (!a->stack) {
            a->slot = size;
            size += a->indirect ? 8 : alignup(a->t->size, 8);
        }
        if (a->indirect) {
            a->temp = size;
            size += alignup(a->t->size, 8);
        }
    }
    size = alignup(size, 16);
    offset("sp", "sp", -size);
    gen(n->a);
    offset("x9", "sp", fun);
    emit("str x0, [x9]");
    Arg *a = args;
    for (Node *b = n->b; b; b = b->next) {
        gen(b);
        if (a->indirect) {
            offset("x1", "sp", a->temp);
            copy(a->t->size);
        }
        offset("x1", "sp", a->slot);
        if (a->indirect || (!a->stack && !a->fp && !aggregate(a->t)))
            emit("str x0, [x1]");
        else
            store(a->t, NULL);
        a = a->next;
    }
    for (a = args; a; a = a->next)
        if (!a->stack) {
            offset("x9", "sp", a->slot);
            transfer(a, 1);
        }
    Arg *ret = classify(n->type);
    if (ret->indirect)
        offset("x8", "x29", -n->sym->offset);
    offset("x9", "sp", fun);
    emit("ldr x9, [x9]\nblr x9");
    offset("sp", "sp", size);
    if (n->sym) {
        offset("x9", "x29", -n->sym->offset);
        if (!ret->indirect)
            transfer(ret, 0);
        emit("mov x0, x9");
    } else if (floating(n->type))
        fromfp(n->type);
    else
        extend(n->type);
}

static void gen(Node *n) {
    if (!n)
        return;
    int id = ++serial, end = ++serial;
    Node *a = n->a, *b = n->b;
    Type *t = n->type;
    switch (n->kind) {
    case LIT:
        if (t == tfloat) {
            float f = n->real;
            unsigned v;
            memcpy(&v, &f, 4);
            imm(0, v);
        } else if (t == tdouble) {
            unsigned long v;
            memcpy(&v, &n->real, 8);
            imm(0, v);
        } else {
            imm(0, n->val);
            extend(t);
        }
        return;
    case VA_ARG: {
        Arg *arg = classify(t);
        addr(a);
        emit("ldr x1, [x0]");
        offset("x2", "x1", arg->indirect ? 8 : alignup(t->size, 8));
        emit("str x2, [x0]");
        if (arg->indirect)
            emit("ldr x0, [x1]");
        else {
            emit("mov x0, x1");
            load(n);
        }
        return;
    }
    case VA:
        offset("x0", "x29", vaoff);
        return;
    case VAR:
    case DEREF:
    case MEMBER:
        addr(n);
        load(n);
        return;
    case ADDR:
        addr(a);
        return;
    case CAST:
        gen(a);
        convert(a->type, t);
        return;
    case CALL:
        invoke(n);
        return;
    case NEG:
        gen(a);
        if (floating(t))
            emit("eor %s0, %s0, #%s", gp(t), gp(t),
                 t == tfloat ? "0x80000000" : "0x8000000000000000");
        else {
            emit("neg x0, x0");
            extend(t);
        }
        return;
    case INV:
        gen(a);
        emit("mvn x0, x0");
        extend(t);
        return;
    case NOT:
        gen(a);
        test(a->type);
        emit("cset x0, eq");
        return;
    case COND:
        branch(a, id, 0);
        gen(b);
        jump(end);
        mark(id);
        gen(n->c);
        mark(end);
        return;
    case BINARY:
        if (eq(n->op, ",")) {
            gen(a);
            gen(b);
            return;
        }
        if (eq(n->op, "&&") || eq(n->op, "||")) {
            int yes = *n->op == '|';
            branch(a, id, yes);
            gen(b);
            test(b->type);
            emit("cset x0, ne");
            jump(end);
            mark(id);
            imm(0, yes);
            mark(end);
            return;
        }
        gen(a);
        push();
        gen(b);
        pop(1);
        arithmetic(n->op, n->calc);
        return;
    case ASSIGN:
        addr(a);
        push();
        gen(b);
        pop(1);
        store(t, a->field);
        return;
    case UPDATE:
        addr(a);
        push();
        load(a);
        if (n->post)
            push();
        convert(t, n->calc);
        push();
        gen(b);
        pop(1);
        arithmetic(n->op, n->calc);
        convert(n->calc, t);
        if (n->post)
            pop(3);
        pop(1);
        store(t, a->field);
        if (n->post)
            emit("mov x0, x3");
        return;
    case INIT: {
        Sym *s = n->sym;
        if (aggregate(s->type) || s->type->kind == ARRAY) {
            offset("x0", "x29", -s->offset);
            imm(1, s->type->size);
            mark(id);
            emit("strb wzr, [x0], #1\nsubs x1, x1, #1\nb.ne L%d", id);
        }
        for (Init *i = s->init; i; i = i->next) {
            gen(i->expr);
            offset("x1", "x29", i->off - s->offset);
            store(i->type, i->field);
        }
        return;
    }
    case EXPR:
        gen(a);
        return;
    case BLOCK:
        for (Node *p = a; p; p = p->next)
            gen(p);
        return;
    case IF:
        branch(a, id, 0);
        gen(b);
        jump(end);
        mark(id);
        gen(n->c);
        mark(end);
        return;
    case LOOP:
    case DO:
        gen(a);
        mark(id);
        if (n->kind == LOOP && b)
            branch(b, n->id, 0);
        gen(n->d);
        mark(n->val);
        gen(n->c);
        if (n->kind == DO)
            branch(b, id, 1);
        else
            jump(id);
        mark(n->id);
        return;
    case SWITCH:
        gen(a);
        for (Node *p = n->cases; p; p = p->cases) {
            imm(1, p->val);
            emit("cmp x0, x1\nb.eq L%d", p->id);
        }
        jump(n->c ? n->c->id : n->id);
        gen(b);
        mark(n->id);
        return;
    case CASE:
    case LABEL:
        mark(n->id);
        gen(a);
        return;
    case GOTO:
        jump(n->id);
        return;
    case RET:
        gen(a);
        if (a && aggregate(a->type)) {
            Arg *r = classify(a->type);
            if (r->indirect) {
                emit("ldur x1, [x29, #-8]");
                copy(a->type->size);
            } else {
                emit("mov x9, x0");
                transfer(r, 1);
            }
        } else if (a && floating(a->type))
            tofp(a->type, 0);
        jump(retlabel);
        return;
    }
    error(n->tok, "unhandled expression");
}

void emit_function(Node *body) {
    Sym *s = function;
    retlabel = ++serial;
    emit(".text");
    if (!s->internal)
        emit(".globl %s", s->label);
    emit(".p2align 2\n%s:", s->label);
    emit("stp x29, x30, [sp, #-16]!\nmov x29, sp");
    offset("sp", "sp", -alignup(frame, 16));
    emit("stur x8, [x29, #-8]");
    Layout l = {0};
    Arg *args = NULL, **tail = &args;
    Sym *v = s->param;
    for (Field *p = s->type->fields; p; p = p->next) {
        Arg *a = place(&l, p->type, 0);
        *tail = a;
        tail = &a->next;
        if (!a->stack) {
            offset("x9", "x29", -v->offset);
            transfer(a, 0);
        }
        v = v->param;
    }
    vaoff = 16 + alignup(l.stack, 8);
    v = s->param;
    for (Arg *a = args; a; a = a->next) {
        if (!a->stack && !a->indirect && v->type == a->t) {
            v = v->param;
            continue;
        }
        offset("x1", "x29", -v->offset);
        if (a->stack)
            offset("x0", "x29", 16 + a->slot);
        else
            emit("mov x0, x1");
        if (a->indirect) {
            emit("ldr x0, [x0]");
            copy(v->type->size);
        } else if (v->type == tfloat && a->t == tdouble)
            emit("ldr d0, [x0]\nfcvt s0, d0\nstr s0, [x1]");
        else if (a->stack)
            copy(v->type->size);
        v = v->param;
    }
    gen(body);
    emit("mov x0, #0");
    mark(retlabel);
    emit("mov sp, x29\nldp x29, x30, [sp], #16\nret");
}

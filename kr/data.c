#include "cc.h"

static long narrow(long v, Type *t) {
    if (t->size == 1)
        return t->uns ? (unsigned char)v : (signed char)v;
    if (t->size == 2)
        return t->uns ? (unsigned short)v : (short)v;
    if (t->size == 4) {
        if (t->uns)
            return (unsigned int)v;
        return (int)v;
    }
    return v;
}

static long address(Node *n, Sym **base) {
    if (n->kind == MEMBER)
        return address(n->a, base) + n->field->off;
    if (n->kind == DEREF)
        return evaluate(n->a, base);
    if (n->kind != VAR || n->sym->local || !base || *base)
        error(n->tok, "expected static address");
    *base = n->sym;
    return 0;
}

static int truth(Node *n) {
    return floating(n->type) ? evalfp(n) != 0 : evaluate(n, NULL) != 0;
}

double evalfp(Node *n) {
    if (!floating(n->type)) {
        long v = evaluate(n, NULL);
        if (n->type->uns)
            return (unsigned long)v;
        return v;
    }
    if (n->kind == LIT)
        return n->real;
    if (n->kind == CAST)
        return evalfp(n->a);
    if (n->kind == NEG)
        return -evalfp(n->a);
    if (n->kind == COND)
        return evalfp(truth(n->a) ? n->b : n->c);
    if (n->kind == BINARY) {
        double a = evalfp(n->a), b = evalfp(n->b);
        if (eq(n->op, "+"))
            return a + b;
        if (eq(n->op, "-"))
            return a - b;
        if (eq(n->op, "*"))
            return a * b;
        if (eq(n->op, "/"))
            return a / b;
    }
    error(n->tok, "expected floating constant");
    return 0;
}

static long eval(Node *n, Sym **base) {
    if (floating(n->type))
        return (long)evalfp(n);
    switch (n->kind) {
    case LIT:
        return n->val;
    case VAR:
    case MEMBER:
    case DEREF:
        if (n->type->kind == ARRAY || n->type->kind == FUNC)
            return address(n, base);
        break;
    case ADDR:
        return address(n->a, base);
    case CAST:
        return evaluate(n->a, base);
    case NEG:
        return 0UL - evaluate(n->a, NULL);
    case INV:
        return ~evaluate(n->a, NULL);
    case NOT:
        return !truth(n->a);
    case COND:
        return evaluate(truth(n->a) ? n->b : n->c, base);
    case BINARY: {
        char *s = n->op;
        if (eq(s, "&&"))
            return truth(n->a) && truth(n->b);
        if (eq(s, "||"))
            return truth(n->a) || truth(n->b);
        if (floating(n->a->type)) {
            double x = evalfp(n->a), y = evalfp(n->b);
            if (eq(s, "=="))
                return x == y;
            if (eq(s, "!="))
                return x != y;
            if (eq(s, ">"))
                return x > y;
            if (eq(s, "<"))
                return x < y;
            if (eq(s, ">="))
                return x >= y;
            if (eq(s, "<="))
                return x <= y;
            break;
        }
        long a = evaluate(n->a, (*s == '+' || *s == '-') ? base : NULL);
        long b = evaluate(n->b, NULL);
        unsigned long x = a, y = b;
        int u = n->calc && n->calc->uns;
        if (eq(s, "+"))
            return x + y;
        if (eq(s, "-"))
            return x - y;
        if (eq(s, "*"))
            return x * y;
        if ((*s == '/' || *s == '%') && !b)
            error(n->tok, "division by zero");
        if (eq(s, "/"))
            return u ? x / y : a / b;
        if (eq(s, "%"))
            return u ? x % y : a % b;
        if (eq(s, "&"))
            return a & b;
        if (eq(s, "|"))
            return a | b;
        if (eq(s, "^"))
            return a ^ b;
        if (eq(s, "<<"))
            return x << (y & 63);
        if (eq(s, ">>"))
            return u ? x >> (y & 63) : a >> (y & 63);
        if (eq(s, "=="))
            return a == b;
        if (eq(s, "!="))
            return a != b;
        if (eq(s, "<"))
            return u ? x < y : a < b;
        if (eq(s, ">"))
            return u ? x > y : a > b;
        if (eq(s, "<="))
            return u ? x <= y : a <= b;
        if (eq(s, ">="))
            return u ? x >= y : a >= b;
    }
    }
    error(n->tok, "expected constant expression");
    return 0;
}

long evaluate(Node *n, Sym **base) {
    return narrow(eval(n, base), n->type);
}

static void bytes(char *p, int len) {
    for (int i = 0; i < len;) {
        if (!p[i]) {
            int start = i;
            while (i < len && !p[i])
                i++;
            fprintf(out, ".space %d\n", i - start);
        } else {
            fprintf(out, ".byte %d", (unsigned char)p[i++]);
            for (int j = 1; i < len && j < 16; j++)
                fprintf(out, ",%d", (unsigned char)p[i++]);
            fprintf(out, "\n");
        }
    }
}

void emit_data(void) {
    fprintf(out, ".data\n");
    for (Sym *s = globals; s; s = s->next) {
        if (!s->defined || s->type->kind == FUNC)
            continue;
        if (!s->internal)
            fprintf(out, ".globl %s\n", s->label);
        fprintf(out, ".p2align 3\n%s:\n", s->label);
        int size = s->type->size;
        if (!size && s->type->kind == ARRAY)
            size = s->type->base->size;
        if (!size)
            error(NULL, "incomplete definition of %s", s->name);
        if (s->bytes) {
            bytes(s->bytes, size);
            continue;
        }
        if (!s->init) {
            fprintf(out, ".space %d\n", size);
            continue;
        }
        char *data = alloc(size + 8);
        int pos = 0;
        for (Init *i = s->init; i; i = i->next) {
            char *dest = data + i->off;
            Type *t = i->type;
            if (t == tdouble) {
                double d = evalfp(i->expr);
                memcpy(dest, &d, 8);
            } else if (t == tfloat) {
                float f = evalfp(i->expr);
                memcpy(dest, &f, 4);
            } else {
                Sym *ref = NULL;
                long v = evaluate(i->expr, &ref);
                if (ref) {
                    if (t->size != 8)
                        error(i->expr->tok, "relocation needs 8 bytes");
                    bytes(data + pos, i->off - pos);
                    fprintf(out, ".quad %s%+ld\n", ref->label, v);
                    pos = i->off + 8;
                } else if (i->field && i->field->width) {
                    Field *f = i->field;
                    unsigned long unit = 0;
                    memcpy(&unit, dest, t->size);
                    unit |= ((unsigned long)v & (~0UL >> (64 - f->width))) << f->bit;
                    memcpy(dest, &unit, t->size);
                } else
                    memcpy(dest, &v, t->size);
            }
        }
        bytes(data + pos, size - pos);
    }
}

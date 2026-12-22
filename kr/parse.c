#include "cc.h"

Type *tvoid, *tchar, *tuchar, *tshort, *tushort, *tint, *tuint, *tlong, *tulong, *tfloat, *tdouble;
Sym *globals, *function;
int frame, serial;

typedef struct Binding Binding;

struct Binding {
    char *name;
    Sym *sym;
    Type *tag;
    int depth;
    Binding *next;
};

static Binding *scope;
static int depth, brk, cont;
static Node *sw;
static Type *spec(int *storage);
static Type *decl(Type *base, char **name);
static Node *expr(int prec);
static Node *statement(void);
static Node *block(void);
static Node *localdecl(void);

static int constant(void) {
    long v = evaluate(expr(3), NULL);
    if (v > INT_MAX || v < INT_MIN)
        error(tok, "constant out of range");
    return v;
}

static int at(char *s) {
    return eq(tok->s, s);
}

static Token *take(void) {
    Token *t = tok;
    if (t->kind == END)
        error(t, "unexpected end of input");
    tok = t->next;
    return t;
}

static int eat(char *s) {
    if (!at(s))
        return 0;
    take();
    return 1;
}

static void need(char *s) {
    if (!eat(s))
        error(tok, "expected '%s'", s);
}

static char *ident(void) {
    if (tok->kind != ID)
        error(tok, "expected identifier");
    return take()->s;
}

int alignup(int n, int a) {
    return (n + a - 1) / a * a;
}

int aggregate(Type *t) {
    return t->kind == STRUCT || t->kind == UNION;
}

int floating(Type *t) {
    return t->kind == FP;
}

static Type *type(int k, int size, int a, int u) {
    Type *t = alloc(sizeof(Type));
    t->kind = k;
    t->size = size;
    t->align = a;
    t->uns = u;
    return t;
}

void types(void) {
    tvoid = type(VOID, 1, 1, 0);
    tchar = type(INT, 1, 1, 0);
    tuchar = type(INT, 1, 1, 1);
    tshort = type(INT, 2, 2, 0);
    tushort = type(INT, 2, 2, 1);
    tint = type(INT, 4, 4, 0);
    tuint = type(INT, 4, 4, 1);
    tlong = type(INT, 8, 8, 0);
    tulong = type(INT, 8, 8, 1);
    tfloat = type(FP, 4, 4, 0);
    tdouble = type(FP, 8, 8, 0);
}

Type *ptr(Type *b) {
    Type *t = type(PTR, 8, 8, 1);
    t->base = b;
    return t;
}

static Type *array(Type *b, int n) {
    if (n < 0 || (b->size && n > INT_MAX / b->size))
        error(tok, "invalid array size");
    Type *t = type(ARRAY, n * b->size, b->align, 0);
    t->base = b;
    t->n = n;
    return t;
}

static Type *fn(Type *b) {
    Type *t = type(FUNC, 1, 1, 0);
    t->base = b;
    return t;
}

static Type *decay(Type *t) {
    if (t->kind == ARRAY)
        return ptr(t->base);
    if (t->kind == FUNC)
        return ptr(t);
    return t;
}

Type *promote(Type *t) {
    if (t == tfloat)
        return tdouble;
    if (t->kind == INT && t->size < 4)
        return tint;
    return decay(t);
}

static Binding *find(char *s, int tag) {
    for (Binding *b = scope; b; b = b->next)
        if ((b->tag != NULL) == tag && eq(s, b->name))
            return b;
    return NULL;
}

static Sym *lookup(char *s) {
    Binding *b = find(s, 0);
    return b ? b->sym : NULL;
}

static void bind(char *name, Sym *sym, Type *tag) {
    Binding *b = alloc(sizeof(Binding));
    b->name = name;
    b->sym = sym;
    b->tag = tag;
    b->depth = depth;
    b->next = scope;
    scope = b;
}

static void leave(void) {
    while (scope && scope->depth == depth)
        scope = scope->next;
    depth--;
}

static Sym *symbol(char *name, Type *t) {
    Sym *s = alloc(sizeof(Sym));
    s->name = name;
    s->type = t;
    return s;
}

// A declaration such as int printf() carries no fixed-argument count.
// Darwin needs that count even for calls made without a prototype.
static void libc_varargs(char *name, Type *t) {
    if (!name || t->kind != FUNC || t->proto || t->fields)
        return;
    int fixed = 0;
    if (eq(name, "printf") || eq(name, "scanf"))
        fixed = 1;
    if (eq(name, "fprintf") || eq(name, "sprintf") || eq(name, "fscanf") || eq(name, "sscanf") ||
        eq(name, "open") || eq(name, "fcntl"))
        fixed = 2;
    if (eq(name, "snprintf"))
        fixed = 3;
    if (!fixed)
        return;
    t->variadic = 1;
    t->fixed = fixed;
}

static Sym *global(char *name, Type *t) {
    libc_varargs(name, t);
    if (name)
        for (Sym *s = globals; s; s = s->next)
            if (s->name && eq(name, s->name)) {
                if (t->kind != s->type->kind ||
                    (t->kind != FUNC && t->size && s->type->size && t->size != s->type->size))
                    error(tok, "conflicting declaration of %s", name);
                if ((t->kind != FUNC || t->proto || !s->type->proto) && (t->kind != ARRAY || t->n))
                    s->type = t;
                return s;
            }
    Sym *s = symbol(name, t);
    s->label = name ? format("_%s", name) : format("Ldata%d", ++serial);
    s->internal = !name;
    s->next = globals;
    globals = s;
    return s;
}

static Sym *local(char *name, Type *t) {
    if (!t->size || t == tvoid)
        error(tok, "incomplete local type");
    if (t->size > INT_MAX - frame - 32)
        error(tok, "stack frame too large");
    Sym *s = symbol(name, t);
    s->local = 1;
    frame += alignup(t->size, 8);
    s->offset = frame;
    if (name)
        bind(name, s, NULL);
    return s;
}

enum { STATIC = 1, EXTERN, TYPEDEF };

static char *keywords[] = {"void",    "char",     "short",    "int",    "long",   "unsigned",
                           "signed",  "float",    "double",   "struct", "union",  "enum",
                           "const",   "volatile", "register", "auto",   "static", "extern",
                           "typedef", "inline",   "restrict", NULL};

static int typename_at(Token *t) {
    if (t->kind != ID)
        return 0;
    for (int i = 0; keywords[i]; i++)
        if (eq(t->s, keywords[i]))
            return 1;
    Sym *s = lookup(t->s);
    return s && s->alias;
}

static Type *record(int k) {
    char *name = tok->kind == ID ? ident() : NULL;
    Binding *b = name ? find(name, 1) : NULL;
    if (b && (!at("{") || b->depth == depth)) {
        if (b->tag->kind != k)
            error(tok, "wrong tag kind");
        if (!at("{"))
            return b->tag;
        if (b->tag->fields)
            error(tok, "duplicate tag");
    } else
        b = NULL;
    Type *t = b ? b->tag : type(k, 0, 1, 0);
    if (name && !b)
        bind(name, NULL, t);
    if (!eat("{"))
        return t;
    Field **tail = &t->fields;
    int bits = 0;
    while (!eat("}")) {
        Type *base = spec(NULL);
        do {
            char *id = NULL;
            Type *ft = decl(base, &id);
            Field *f = alloc(sizeof(Field));
            f->type = ft;
            f->name = id;
            int pos = k == UNION ? 0 : bits;
            if (eat(":")) {
                int w = constant(), unit = ft->size * 8;
                if (ft->kind != INT || w < 0 || w > unit || (!w && id))
                    error(tok, "invalid bit field");
                if (!w || pos % unit + w > unit)
                    pos = alignup(pos, unit);
                f->off = pos / unit * ft->size;
                f->bit = pos % unit;
                f->width = w;
                pos += w;
            } else {
                if (!id)
                    error(tok, "expected member name");
                if (!ft->size && ft->kind != ARRAY)
                    error(tok, "incomplete member type");
                for (Field *p = t->fields; p; p = p->next)
                    if (eq(id, p->name))
                        error(tok, "duplicate member %s", id);
                f->off = alignup((pos + 7) / 8, ft->align);
                pos = (f->off + ft->size) * 8;
            }
            if (id) {
                *tail = f;
                tail = &f->next;
                if (ft->align > t->align)
                    t->align = ft->align;
            }
            if (pos > bits)
                bits = pos;
        } while (eat(","));
        if (!at("}"))
            need(";");
    }
    t->size = alignup((bits + 7) / 8, t->align);
    return t;
}

static Type *enumeration(void) {
    if (tok->kind == ID)
        take();
    if (eat("{")) {
        long v = 0;
        while (!eat("}")) {
            char *id = ident();
            if (eat("="))
                v = evaluate(expr(3), NULL);
            Sym *s = symbol(id, tint);
            s->constant = 1;
            s->val = v++;
            bind(id, s, NULL);
            if (!eat(",")) {
                need("}");
                break;
            }
        }
    }
    return tint;
}

static int qualifier(void) {
    return eat("const") || eat("volatile") || eat("restrict");
}

static Type *spec(int *storage) {
    int u = 0, l = 0, h = 0, c = 0, seen = 0;
    Type *t = NULL;
    for (;;) {
        if (qualifier() || eat("register") || eat("auto") || eat("inline"))
            continue;
        if (storage && eat("typedef")) {
            *storage = TYPEDEF;
            continue;
        }
        if (storage && eat("static")) {
            *storage = STATIC;
            continue;
        }
        if (storage && eat("extern")) {
            *storage = EXTERN;
            continue;
        }
        if (eat("unsigned"))
            u = 1;
        else if (eat("short"))
            h = 1;
        else if (eat("long"))
            l = 1;
        else if (eat("char"))
            c = 1;
        else if (eat("int") || eat("signed")) {
        } else if (eat("float"))
            t = tfloat;
        else if (eat("double"))
            t = tdouble;
        else if (eat("void"))
            t = tvoid;
        else if (eat("struct"))
            t = record(STRUCT);
        else if (eat("union"))
            t = record(UNION);
        else if (eat("enum"))
            t = enumeration();
        else {
            Sym *s = lookup(tok->s);
            if (!seen && s && s->alias) {
                take();
                t = s->type;
            } else
                break;
        }
        seen = 1;
    }
    if (t)
        return t;
    if (c)
        return u ? tuchar : tchar;
    if (h)
        return u ? tushort : tshort;
    if (l)
        return u ? tulong : tlong;
    return u ? tuint : tint;
}

static Type *suffix(Type *base) {
    if (eat("[")) {
        int n = at("]") ? 0 : constant();
        need("]");
        return array(suffix(base), n);
    }
    if (!eat("("))
        return base;
    Type *t = fn(base);
    if (eat(")"))
        return t;
    t->proto = typename_at(tok);
    if (at("void") && eq(tok->next->s, ")")) {
        take();
        take();
        return t;
    }
    Field **tail = &t->fields;
    do {
        if (eat("...")) {
            t->variadic = 1;
            break;
        }
        t->fixed++;
        Field *p = alloc(sizeof(Field));
        *tail = p;
        tail = &p->next;
        if (t->proto) {
            Type *b = spec(NULL);
            p->type = decay(decl(b, &p->name));
        } else {
            p->name = ident();
            p->type = tint;
        }
    } while (eat(","));
    need(")");
    return t;
}

// Resolve parentheses by inserting the outer suffix at the hole in the inner declarator.
static void refresh_arrays(Type *t, Type *end) {
    if (t == end)
        return;
    refresh_arrays(t->base, end);
    if (t->kind == ARRAY) {
        t->align = t->base->align;
        t->size = t->n * t->base->size;
    }
}

static Type *decl(Type *base, char **name) {
    if (base->kind == ARRAY && !base->n)
        base = array(base->base, 0);
    while (eat("*")) {
        base = ptr(base);
        while (qualifier()) {
        }
    }
    if (at("(") && !eq(tok->next->s, ")") && !typename_at(tok->next)) {
        take();
        Type hole = {0};
        Type *inner = decl(&hole, name);
        need(")");
        Type *outer = suffix(base);
        Type **link = &inner;
        while (*link != &hole)
            link = &(*link)->base;
        *link = outer;
        refresh_arrays(inner, outer);
        return inner;
    }
    if (name && tok->kind == ID)
        *name = ident();
    return suffix(base);
}

static Node *node(int k, Node *a, Node *b) {
    Node *n = alloc(sizeof(Node));
    n->kind = k;
    n->a = a;
    n->b = b;
    n->tok = tok;
    n->type = a ? a->type : tvoid;
    return n;
}

static Node *lit(long v) {
    Node *n = node(LIT, NULL, NULL);
    n->val = v;
    n->type = tint;
    return n;
}

static Node *var(Sym *s) {
    Node *n = node(VAR, NULL, NULL);
    n->sym = s;
    n->type = s->type;
    return n;
}

static Node *cast(Node *a, Type *t) {
    if (t == a->type)
        return a;
    if (a->type == tvoid)
        error(a->tok, "void value used in expression");
    if (aggregate(t) || aggregate(a->type)) {
        if (t != tvoid)
            error(a->tok, "incompatible aggregate");
    }
    Node *n = node(CAST, a, NULL);
    n->type = t;
    return n;
}

static Type *common(Type *a, Type *b) {
    a = decay(a);
    b = decay(b);
    if (a->kind == PTR)
        return a;
    if (b->kind == PTR)
        return b;
    if (a == tdouble || b == tdouble)
        return tdouble;
    if (a == tfloat || b == tfloat)
        return tfloat;
    a = promote(a);
    b = promote(b);
    if (a->size != b->size)
        return a->size > b->size ? a : b;
    return a->uns ? a : b;
}

static Node *binary(char *op, Node *a, Node *b) {
    Node *n = node(BINARY, a, b);
    n->op = op;
    Type *x = decay(a->type), *y = decay(b->type);
    if (eq(op, ",")) {
        n->type = b->type;
        return n;
    }
    if (eq(op, "&&") || eq(op, "||")) {
        n->type = tint;
        return n;
    }
    if (aggregate(x) || aggregate(y) || x == tvoid || y == tvoid)
        error(tok, "invalid operands");
    if ((x->kind == PTR || y->kind == PTR) && strchr("*/%&|^", *op))
        error(tok, "invalid pointer operation");
    if (eq(op, "+") || eq(op, "-")) {
        if (y->kind == PTR && x->kind != PTR && *op == '-')
            error(tok, "subtracting pointer from integer");
        if ((x->kind == PTR && floating(y)) || (y->kind == PTR && floating(x)))
            error(tok, "expected integer offset");
        if (x->kind != PTR && y->kind == PTR && eq(op, "+"))
            return binary(op, b, a);
        if (x->kind == PTR) {
            if (!x->base->size)
                error(tok, "incomplete pointer target");
            Node *scale = lit(x->base->size);
            if (y->kind == PTR) {
                if (eq(op, "+"))
                    error(tok, "cannot add pointers");
                return binary("/", binary("-", cast(a, tlong), cast(b, tlong)), scale);
            }
            n->b = binary("*", cast(b, tlong), scale);
            n->type = x;
            n->calc = x;
            return n;
        }
    }
    Type *t = common(x, y);
    if (eq(op, "<<") || eq(op, ">>"))
        t = promote(x);
    if ((floating(x) || floating(y)) && (strchr("%&|^", *op) || eq(op, "<<") || eq(op, ">>")))
        error(tok, "expected integers");
    n->a = cast(a, t);
    n->b = cast(b, t);
    n->calc = t;
    n->type = (strchr("=!", *op) || ((*op == '<' || *op == '>') && op[1] != *op)) ? tint : t;
    return n;
}

static void writable(Node *a) {
    if ((a->kind != VAR && a->kind != MEMBER && a->kind != DEREF) || a->type->kind == FUNC ||
        a->type->kind == ARRAY)
        error(a->tok, "expected modifiable lvalue");
}

static Node *update(Node *a, char *op, Node *b, int post) {
    writable(a);
    Node *calc = binary(op, a, b);
    Node *n = node(UPDATE, a, calc->b);
    n->op = op;
    n->calc = calc->calc;
    n->post = post;
    if (!n->calc || (a->type->kind == PTR && decay(b->type)->kind == PTR))
        error(tok, "invalid update");
    return n;
}

static Node *deref(Node *a) {
    Type *t = decay(a->type);
    if (t->kind != PTR)
        error(tok, "expected pointer");
    Node *n = node(DEREF, a, NULL);
    n->type = t->base;
    return n;
}

static Node *stringlit(void) {
    int len = 0;
    for (Token *p = tok; p->kind == STR; p = p->next)
        len += p->len;
    Sym *s = global(NULL, array(tchar, len + 1));
    s->defined = 1;
    s->bytes = alloc(len + 1);
    int i = 0;
    while (tok->kind == STR) {
        Token *t = take();
        memcpy(s->bytes + i, t->bytes, t->len);
        i += t->len;
    }
    return var(s);
}

static Node *call(Node *a) {
    Type *t = decay(a->type);
    if (t->kind != PTR || t->base->kind != FUNC)
        error(tok, "expected function");
    t = t->base;
    Node *n = node(CALL, a, NULL);
    n->type = t->base;
    Node **tail = &n->b;
    Field *p = t->fields;
    if (!eat(")")) {
        do {
            Node *arg = expr(2);
            if (!p && t->proto && !t->variadic)
                error(tok, "too many arguments");
            arg = cast(arg, p ? p->type : promote(arg->type));
            *tail = arg;
            tail = &arg->next;
            if (p)
                p = p->next;
        } while (eat(","));
        need(")");
    }
    if (p)
        error(tok, "too few arguments");
    if (aggregate(n->type))
        n->sym = local(NULL, n->type);
    return n;
}

static Node *primary(void) {
    Node *a;
    if (eat("(")) {
        a = expr(1);
        need(")");
    } else if (tok->kind == NUM) {
        Token *t = take();
        a = lit(t->val);
        a->type = t->type;
        a->real = t->real;
    } else if (tok->kind == STR)
        a = stringlit();
    else if (eat("__kr_va_arg")) {
        need("(");
        Node *ap = expr(2);
        writable(ap);
        need(",");
        Type *t = decl(spec(NULL), NULL);
        need(")");
        a = node(VA_ARG, ap, NULL);
        a->type = t;
    } else if (eat("__kr_va_start")) {
        a = node(VA, NULL, NULL);
        a->type = ptr(tchar);
    } else {
        Token *t = tok;
        char *id = ident();
        Sym *s = lookup(id);
        if (!s && at("(")) {
            s = global(id, fn(tint));
            bind(id, s, NULL);
        }
        if (!s || s->alias)
            error(t, "undeclared identifier");
        a = s->constant ? lit(s->val) : var(s);
    }
    for (;;) {
        if (eat("("))
            a = call(a);
        else if (eat("[")) {
            a = deref(binary("+", a, expr(1)));
            need("]");
        } else if (at(".") || at("->")) {
            if (eat("->"))
                a = deref(a);
            else
                take();
            char *name = ident();
            if (!aggregate(a->type))
                error(tok, "expected struct or union");
            Field *f = a->type->fields;
            while (f && !eq(f->name, name))
                f = f->next;
            if (!f)
                error(tok, "unknown member %s", name);
            a = node(MEMBER, a, NULL);
            a->field = f;
            a->type = f->type;
        } else if (eat("++"))
            a = update(a, "+", lit(1), 1);
        else if (eat("--"))
            a = update(a, "-", lit(1), 1);
        else
            return a;
    }
}

static Type *typename_parse(void) {
    need("(");
    Type *t = decl(spec(NULL), NULL);
    need(")");
    return t;
}

static Node *unary(void) {
    if (eat("sizeof")) {
        Type *t = at("(") && typename_at(tok->next) ? typename_parse() : unary()->type;
        if (!t->size)
            error(tok, "incomplete type");
        Node *n = lit(t->size);
        n->type = tulong;
        return n;
    }
    if (at("(") && typename_at(tok->next)) {
        Type *t = typename_parse();
        return cast(unary(), t);
    }
    if (eat("&")) {
        Node *a = unary();
        if (a->kind != VAR && a->kind != MEMBER && a->kind != DEREF)
            error(tok, "expected addressable expression");
        if (a->kind == MEMBER && a->field->width)
            error(tok, "address of bit field");
        Node *n = node(ADDR, a, NULL);
        n->type = ptr(a->type);
        return n;
    }
    if (eat("*"))
        return deref(unary());
    if (eat("++"))
        return update(unary(), "+", lit(1), 0);
    if (eat("--"))
        return update(unary(), "-", lit(1), 0);
    if (eat("!")) {
        Node *n = node(NOT, unary(), NULL);
        n->type = tint;
        return n;
    }
    if (at("+") || at("-") || at("~")) {
        char *op = take()->s;
        Node *a = unary();
        if (*op == '~' && a->type->kind != INT)
            error(tok, "expected integer");
        if (a->type->kind == INT)
            a = cast(a, promote(a->type));
        if (*op == '+')
            return a;
        return node(*op == '-' ? NEG : INV, a, NULL);
    }
    return primary();
}

static int precedence(char *s) {
    if (eq(s, ","))
        return 1;
    if (eq(s, "?"))
        return 3;
    if (eq(s, "||"))
        return 4;
    if (eq(s, "&&"))
        return 5;
    if (eq(s, "|"))
        return 6;
    if (eq(s, "^"))
        return 7;
    if (eq(s, "&"))
        return 8;
    if (eq(s, "==") || eq(s, "!="))
        return 9;
    if (eq(s, "<") || eq(s, ">") || eq(s, "<=") || eq(s, ">="))
        return 10;
    if (eq(s, "<<") || eq(s, ">>"))
        return 11;
    if (eq(s, "+") || eq(s, "-"))
        return 12;
    if (eq(s, "*") || eq(s, "/") || eq(s, "%"))
        return 13;
    if (s[strlen(s) - 1] == '=')
        return 2;
    return 0;
}

static Node *expr(int prec) {
    Node *a = unary();
    for (;;) {
        int p = precedence(tok->s);
        if (p < prec)
            return a;
        char *op = take()->s;
        if (p == 3) {
            Node *b = expr(1);
            need(":");
            Node *c = expr(3);
            Type *t = common(b->type, c->type);
            a = node(COND, a, cast(b, t));
            a->c = cast(c, t);
            a->type = t;
        } else if (p == 2) {
            writable(a);
            Node *b = expr(2);
            if (eq(op, "="))
                a = node(ASSIGN, a, cast(b, a->type));
            else
                a = update(a, format("%.*s", (int)strlen(op) - 1, op), b, 0);
        } else
            a = binary(op, a, expr(p + 1));
    }
}

static Init *addinit(Init *last, Type *t, int off, Field *f, Node *a) {
    Init *i = alloc(sizeof(Init));
    last->next = i;
    i->type = t;
    i->field = f;
    i->off = off;
    i->expr = cast(a, t);
    return i;
}

static Init *initializer(Init *last, Type *t, int off, Field *field, Node *first) {
    int brace = !first && eat("{");
    // A brace-elided element may be a whole struct expression or the
    // first scalar in the struct. Parse it once and pass it down.
    if (!brace && aggregate(t)) {
        if (!first)
            first = expr(2);
        if (first->type == t)
            return addinit(last, t, off, NULL, first);
    }
    if (t->kind == ARRAY && t->base->size == 1 &&
        (first ? (first->kind == VAR && first->sym->bytes) : tok->kind == STR)) {
        Sym *s = first ? first->sym : stringlit()->sym;
        if (!t->n)
            t->size = t->n = s->type->size;
        if (t->n < s->type->size - 1)
            error(tok, "string too long");
        for (int j = 0; j < t->n && j < s->type->size; j++)
            last = addinit(last, t->base, off + j, NULL, lit(s->bytes[j]));
    } else if (t->kind == ARRAY || aggregate(t)) {
        Field *f = t->fields;
        int j = 0;
        while (first || !at("}")) {
            if (t->kind == ARRAY) {
                if (t->n && j >= t->n)
                    break;
            } else if (!f)
                break;
            if (j) {
                if (!at(",") || eq(tok->next->s, "}"))
                    break;
                take();
            }
            if (t->kind == ARRAY)
                last = initializer(last, t->base, off + j * t->base->size, NULL, first);
            else {
                last = initializer(last, f->type, off + f->off, f, first);
                f = t->kind == UNION ? NULL : f->next;
            }
            first = NULL;
            j++;
        }
        if (t->kind == ARRAY && !t->n) {
            t->n = j;
            t->size = j * t->base->size;
        }
    } else
        last = addinit(last, t, off, field, first ? first : expr(2));
    if (brace) {
        eat(",");
        need("}");
    }
    return last;
}

static void initobj(Sym *s) {
    Init head;
    head.next = NULL;
    initializer(&head, s->type, 0, NULL, NULL);
    s->init = head.next;
}

static void alias(char *name, Type *t) {
    Sym *s = symbol(name, t);
    s->alias = 1;
    bind(name, s, NULL);
}

static Node *localdecl(void) {
    int sc = 0;
    Type *base = spec(&sc);
    Node *blocknode = node(BLOCK, NULL, NULL), **tail = &blocknode->a;
    if (eat(";"))
        return blocknode;
    do {
        char *name = NULL;
        Type *t = decl(base, &name);
        if (!name)
            error(tok, "expected name");
        Binding *prior = find(name, 0);
        if (prior && prior->depth == depth && sc != EXTERN && sc != TYPEDEF && t->kind != FUNC)
            error(tok, "duplicate local %s", name);
        if (sc == TYPEDEF)
            alias(name, t);
        else if (sc == EXTERN || t->kind == FUNC)
            bind(name, global(name, t), NULL);
        else if (sc == STATIC) {
            Sym *s = global(NULL, t);
            s->defined = 1;
            bind(name, s, NULL);
            if (eat("="))
                initobj(s);
        } else {
            Sym *s = symbol(name, t);
            bind(name, s, NULL);
            s->local = 1;
            int init = eat("=");
            if (init)
                initobj(s);
            s->offset = local(NULL, t)->offset;
            if (init) {
                Node *n = node(INIT, NULL, NULL);
                n->sym = s;
                *tail = n;
                tail = &n->next;
            }
        }
    } while (eat(","));
    need(";");
    return blocknode;
}

static Node *block(void) {
    need("{");
    depth++;
    Node *n = node(BLOCK, NULL, NULL), **tail = &n->a;
    while (!eat("}")) {
        *tail = typename_at(tok) ? localdecl() : statement();
        tail = &(*tail)->next;
    }
    leave();
    return n;
}

static Node *paren(void) {
    need("(");
    Node *a = expr(1);
    need(")");
    return a;
}

static Node *simple(void) {
    Node *a = at(";") ? NULL : expr(1);
    need(";");
    return node(EXPR, a, NULL);
}
typedef struct Label Label;

struct Label {
    char *name;
    int id, defined;
    Label *next;
};

static Label *labels;

static int label(char *name, int def) {
    Label *p = labels;
    while (p && !eq(name, p->name))
        p = p->next;
    if (!p) {
        p = alloc(sizeof(Label));
        p->next = labels;
        labels = p;
        p->name = name;
        p->id = ++serial;
    }
    if (def && p->defined++)
        error(tok, "duplicate label %s", name);
    return p->id;
}

static Node *statement(void) {
    if (at("{"))
        return block();
    Node *n = node(EXPR, NULL, NULL);
    if (eat("return")) {
        n->kind = RET;
        if (!eat(";")) {
            n->a = cast(expr(1), function->type->base);
            need(";");
        }
    } else if (eat("if")) {
        n->kind = IF;
        n->a = paren();
        n->b = statement();
        if (eat("else"))
            n->c = statement();
    } else if (at("while") || at("for") || at("do")) {
        int oldb = brk, oldc = cont;
        n->kind = LOOP;
        n->id = brk = ++serial;
        n->val = cont = ++serial;
        depth++;
        if (eat("do")) {
            n->kind = DO;
            n->d = statement();
            need("while");
            n->b = paren();
            need(";");
        } else {
            if (eat("for")) {
                need("(");
                n->a = typename_at(tok) ? localdecl() : simple();
                if (!eat(";")) {
                    n->b = expr(1);
                    need(";");
                }
                if (!eat(")")) {
                    n->c = expr(1);
                    need(")");
                }
            } else {
                need("while");
                n->b = paren();
            }
            n->d = statement();
        }
        leave();
        brk = oldb;
        cont = oldc;
    } else if (eat("switch")) {
        int prev = brk;
        Node *old = sw;
        sw = n;
        n->kind = SWITCH;
        n->id = brk = ++serial;
        n->a = paren();
        if (n->a->type->kind != INT)
            error(tok, "expected integer switch expression");
        n->b = statement();
        sw = old;
        brk = prev;
    } else if (at("case") || at("default")) {
        if (!sw)
            error(tok, "case outside switch");
        n->kind = CASE;
        n->id = ++serial;
        if (eat("case")) {
            n->val = evaluate(cast(expr(3), promote(sw->a->type)), NULL);
            for (Node *p = sw->cases; p; p = p->cases)
                if (n->val == p->val)
                    error(tok, "duplicate case");
            n->cases = sw->cases;
            sw->cases = n;
        } else {
            take();
            if (sw->c)
                error(tok, "duplicate default");
            sw->c = n;
        }
        need(":");
        n->a = statement();
    } else if (at("break") || at("continue") || at("goto")) {
        n->kind = GOTO;
        if (eat("goto"))
            n->id = label(ident(), 0);
        else
            n->id = eq(take()->s, "break") ? brk : cont;
        if (!n->id)
            error(tok, "invalid jump");
        need(";");
    } else if (tok->kind == ID && eq(tok->next->s, ":")) {
        n->kind = LABEL;
        n->id = label(ident(), 1);
        need(":");
        n->a = statement();
    } else
        return simple();
    return n;
}

static void definition(Sym *s, Type *t) {
    if (s->defined)
        error(tok, "duplicate definition of %s", s->name);
    s->defined = 1;
    function = s;
    frame = 8;
    labels = NULL;
    depth++;
    if (!t->proto) {
        while (!at("{")) {
            int sc = 0;
            Type *base = spec(&sc);
            do {
                char *id = NULL;
                Type *pt = decl(base, &id);
                Field *p = t->fields;
                while (p && id && !eq(id, p->name))
                    p = p->next;
                if (!p || !id)
                    error(tok, "unknown parameter");
                p->type = decay(pt);
            } while (eat(","));
            need(";");
        }
    }
    Sym **tail = &s->param;
    for (Field *p = t->fields; p; p = p->next) {
        if (!p->name)
            error(tok, "missing parameter name");
        Binding *prev = find(p->name, 0);
        if (prev && prev->depth == depth)
            error(tok, "duplicate parameter %s", p->name);
        Sym *v = local(p->name, p->type);
        *tail = v;
        tail = &v->param;
        if (!t->proto)
            p->type = promote(p->type);
    }
    s->type = t;
    Node *body = block();
    for (Label *p = labels; p; p = p->next)
        if (!p->defined)
            error(tok, "undefined label %s", p->name);
    emit_function(body);
    leave();
    function = NULL;
}

void parse(void) {
    globals = NULL;
    scope = NULL;
    serial = 0;
    while (tok->kind != END) {
        int sc = 0;
        Type *base = spec(&sc);
        if (eat(";"))
            continue;
        do {
            char *name = NULL;
            Type *t = decl(base, &name);
            if (!name)
                error(tok, "missing declarator");
            if (sc == TYPEDEF) {
                alias(name, t);
                continue;
            }
            Sym *s = global(name, t);
            bind(name, s, NULL);
            if (sc == STATIC)
                s->internal = 1;
            if (t->kind == FUNC) {
                if (!at(";") && !at(",")) {
                    definition(s, t);
                    goto done;
                }
            } else if (eat("=")) {
                if (s->init)
                    error(tok, "duplicate initializer");
                s->defined = 1;
                initobj(s);
            } else if (sc != EXTERN)
                s->defined = 1;
        } while (eat(","));
        need(";");
    done:;
    }
    emit_data();
}

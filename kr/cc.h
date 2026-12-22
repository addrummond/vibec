#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>
#include <limits.h>

typedef struct Token Token;
typedef struct Type Type;
typedef struct Field Field;
typedef struct Sym Sym;
typedef struct Node Node;
typedef struct Init Init;

enum { ID = 256, NUM, STR, END };

struct Token {
    int kind, line, len;
    char *s, *file, *bytes;
    unsigned long val;
    double real;
    Type *type;
    Token *next;
};

enum { VOID, INT, FP, PTR, ARRAY, FUNC, STRUCT, UNION };

struct Type {
    int kind, size, align, uns, n, proto, variadic, fixed;
    Type *base;
    Field *fields;
};

struct Field {
    char *name;
    Type *type;
    int off, bit, width;
    Field *next;
};

struct Sym {
    char *name, *label, *bytes;
    Type *type;
    int local, offset, internal, defined, alias, constant;
    long val;
    Init *init;
    Sym *next, *param;
};

// A flattened initializer writes typed values at byte offsets.
// Holes in the object are zero-filled by both backends.
struct Init {
    int off;
    Type *type;
    Field *field;
    Node *expr;
    Init *next;
};

enum {
    LIT,
    VAR,
    CAST,
    ADDR,
    DEREF,
    MEMBER,
    CALL,
    ASSIGN,
    UPDATE,
    BINARY,
    COND,
    NEG,
    NOT,
    INV,
    BLOCK,
    IF,
    LOOP,
    DO,
    SWITCH,
    CASE,
    GOTO,
    LABEL,
    RET,
    EXPR,
    INIT,
    VA,
    VA_ARG
};

// a,b are operands for expressions. Loops use a,b,c,d for the
// initializer, condition, increment and body. next links siblings.
// Switch dispatch uses a separate chain so cases can be nested in blocks.
struct Node {
    int kind, id, post;
    char *op;
    Type *type, *calc;
    Node *a, *b, *c, *d, *next, *cases;
    Sym *sym;
    Field *field;
    long val;
    double real;
    Token *tok;
};

extern Type *tvoid, *tchar, *tuchar, *tshort, *tushort, *tint, *tuint, *tlong, *tulong, *tfloat,
    *tdouble;
extern Token *tok;
extern Sym *globals, *function;
extern int frame, serial;
extern FILE *out;
void *alloc(size_t n);
void begin_unit(void);
void end_unit(void);
char *format(char *fmt, ...);
void error(Token *t, char *fmt, ...);
void lex(FILE *in);
int eq(char *a, char *b);
int alignup(int n, int a);
int aggregate(Type *t);
int floating(Type *t);
Type *promote(Type *t);
Type *ptr(Type *t);
void parse(void);
long evaluate(Node *n, Sym **base);
double evalfp(Node *n);
void emit_function(Node *body);
void emit_data(void);
void types(void);

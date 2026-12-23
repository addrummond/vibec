#include "macho.h"
#include <unistd.h>
#include <sys/wait.h>

#ifndef KR_INCLUDE
#define KR_INCLUDE "include"
#endif
static char *tmp;
static char **files;
static int count;

static void cleanup(void) {
    for (int i = 0; i < count; i++)
        unlink(files[i]);
    if (tmp)
        rmdir(tmp);
}

static char *temporary(char *ext) {
    char *s = format("%s/%d.%s", tmp, count, ext);
    files[count++] = s;
    return s;
}

static void preprocess(char **args) {
    int pid = fork();
    if (pid < 0)
        error(NULL, "cannot fork");
    if (!pid) {
        execv("/usr/bin/cc", args);
        perror("/usr/bin/cc");
        _exit(1);
    }
    int status;
    if (waitpid(pid, &status, 0) < 0 || status)
        exit(1);
}

static int ends(char *s, char *suffix) {
    int n = strlen(s) - strlen(suffix);
    return n >= 0 && eq(s + n, suffix);
}

static char *output(char *s, char *ext) {
    if (eq(s, "-"))
        return format("stdin.%s", ext);
    char *p = strrchr(s, '/');
    p = p ? p + 1 : s;
    return format("%.*s.%s", (int)strlen(p) - 2, p, ext);
}

static void compile(char *input, char *as) {
    FILE *in = fopen(input, "r");
    if (!in)
        error(NULL, "cannot open %s", input);

    out = eq(as, "-") ? stdout : fopen(as, "w");
    if (!out)
        error(NULL, "cannot write %s", as);
    begin_unit();
    types();
    lex(in);
    fclose(in);
    parse();
    end_unit();
    if (out != stdout && fclose(out))
        error(NULL, "write failed");
}

int main(int argc, char **argv) {
    char **cpp = alloc((argc * 2 + 20) * sizeof(char *));
    char **link = alloc((argc + 10) * sizeof(char *));
    char **src = alloc((argc + 1) * sizeof(char *));
    int nc = 0, nl = 0, ns = 0, asm_only = 0, obj = 0, pre = 0;
    char *dest = NULL;
    cpp[nc++] = "cc";
    cpp[nc++] = "-E";
    cpp[nc++] = "-x";
    cpp[nc++] = "c";
    cpp[nc++] = "-std=gnu89";
    cpp[nc++] = "-nostdinc";
    cpp[nc++] = "-isystem";
    cpp[nc++] = KR_INCLUDE;
    cpp[nc++] = "-D__KRC__=1";

    for (int i = 1; i < argc; i++) {
        char *s = argv[i];
        if (eq(s, "-S"))
            asm_only = 1;
        else if (eq(s, "-c"))
            obj = 1;
        else if (eq(s, "-E"))
            pre = 1;
        else if (eq(s, "-o")) {
            if (++i == argc)
                error(NULL, "missing output file");
            dest = argv[i];
        } else if (s[0] == '-' && s[1] && strchr("DIU", s[1])) {
            cpp[nc++] = s;
            if (!s[2]) {
                if (++i == argc)
                    error(NULL, "missing option argument");
                cpp[nc++] = argv[i];
            }
        } else if (ends(s, ".c") || ends(s, ".i") || ends(s, ".s") || eq(s, "-")) {
            src[ns++] = s;
            link[nl++] = NULL;
        } else if (ends(s, ".o") || ends(s, ".a") || !strncmp(s, "-l", 2) || !strncmp(s, "-L", 2))
            link[nl++] = s;
        else
            error(NULL, "unknown option or input %s", s);
    }
    if (dest && !eq(dest, "-")) {
        for (int i = 0; i < nl; i++)
            if (link[i] && eq(dest, link[i]))
                error(NULL, "input and output are the same file");
        for (int i = 0; i < ns; i++)
            if (eq(dest, src[i]))
                error(NULL, "input and output are the same file");
    }
    if (!nl)
        error(NULL, "usage: krc [-E|-S|-c] [-I dir] [-D name] [-o file] source.c ...");
    if (dest && ns > 1 && (asm_only || obj || pre))
        error(NULL, "multiple inputs with one output");
    files = alloc((ns * 4 + 1) * sizeof(char *));
    static char path[] = "/tmp/krc.XXXXXX";
    tmp = mkdtemp(path);
    if (!tmp)
        error(NULL, "cannot create temporary directory");
    atexit(cleanup);
    int index = 0;
    for (int i = 0; i < ns; i++) {
        char *s = src[i], *input = s;
        char *as = s;
        if (ends(s, ".s")) {
            if (pre || asm_only)
                continue;
        } else {
            if (pre || !ends(s, ".i")) {
                input = pre ? (dest ? dest : "-") : temporary("i");
                cpp[nc] = s;
                cpp[nc + 1] = "-o";
                cpp[nc + 2] = input;
                preprocess(cpp);
                if (pre)
                    continue;
            }
            as = asm_only ? (dest ? dest : output(s, "s")) : temporary("s");
            compile(input, as);
        }
        if (asm_only)
            continue;
        char *o = obj ? (dest ? dest : output(s, "o")) : temporary("o");
        assemble(as, o);
        while (link[index])
            index++;
        link[index++] = o;
    }
    if (!asm_only && !obj && !pre)
        link_objects(link, nl, dest ? dest : "a.out");
    return 0;
}

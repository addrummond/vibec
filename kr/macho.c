#include "macho.h"
#include <unistd.h>

int mkstemp(char *);
int fchmod(int, unsigned short);
unsigned short umask(unsigned short);

int append(Buffer *b, void *src, int size) {
    int pos = b->n;
    if (size < 0 || size > (1 << 29) - pos)
        error(NULL, "Mach-O image too large");
    if (!size)
        return pos;
    b->n += size;
    if (b->n > b->cap) {
        b->cap = b->n * 2 + 64;
        b->p = realloc(b->p, b->cap);
        if (!b->p)
            error(NULL, "out of memory");
    }
    if (src)
        memcpy(b->p + pos, src, size);
    else
        memset(b->p + pos, 0, size);
    return pos;
}

void pad(Buffer *b, int alignment) {
    append(b, NULL, alignup(b->n, alignment) - b->n);
}

// Replace the inode so macOS never reuses cached signature pages on rebuild.
void save(Buffer *b, char *path, int executable) {
    char *tmp = format("%s.XXXXXX", path);
    int fd = mkstemp(tmp);
    if (fd < 0)
        error(NULL, "cannot create %s", path);
    unsigned short mask = umask(0777);
    umask(mask);
    FILE *f = fdopen(fd, "wb");
    if (!f || fwrite(b->p, 1, b->n, f) != (size_t)b->n ||
        fchmod(fd, (executable ? 0777 : 0666) & ~mask) || fclose(f) || rename(tmp, path)) {
        unlink(tmp);
        error(NULL, "cannot write %s", path);
    }
}

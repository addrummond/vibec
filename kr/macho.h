#pragma once
#include "cc.h"

// Darwin arm64 files use the host's little-endian LP64 layout.
typedef unsigned U32;
typedef unsigned long U64;
typedef unsigned char Byte;

typedef struct {
    U32 magic, cpu, subtype, kind, count, bytes, flags, reserved;
} Header;

typedef struct {
    U32 cmd, size;
    char name[16];
    U64 addr, vmsize, offset, bytes;
    U32 maxprot, prot, count, flags;
} Segment;

typedef struct {
    char name[16], segment[16];
    U64 addr, size;
    U32 offset, align, reloc, count, flags, reserved[3];
} Section;

typedef struct {
    U32 cmd, size, symbols, count, strings, bytes;
} Symtab;

typedef struct {
    U32 name;
    Byte type, section;
    unsigned short desc;
    U64 value;
} Nlist;

typedef struct {
    U32 offset, info;
} Reloc;

enum { POINTER64, DIFFERENCE, BRANCH26, PAGE21, PAGEOFF12, GOTPAGE, GOTOFF, ADDEND = 10 };

enum { SEGMENT64 = 25, SYMTAB = 2, DYSYMTAB = 11, BUILD_VERSION = 50 };

#define MAGIC64 0xfeedfacfU
#define ARM64_CPU 0x100000c
#define INSTRUCTIONS 0x80000400U

typedef struct {
    Byte *p;
    int n, cap;
} Buffer;

int append(Buffer *b, void *src, int size);
void pad(Buffer *b, int alignment);
void save(Buffer *b, char *path, int executable);
void assemble(char *path, char *dest);
void link_objects(char **paths, int count, char *dest);

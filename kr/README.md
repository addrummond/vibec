# krc

krc is a self-hosting K&R C compiler written in C11 for Apple Silicon Macs.
It includes an ARM64 assembler and a Mach-O linker. The only external
tool krc invokes is `/usr/bin/cc -E` for preprocessing C. Starting from
preprocessed `.i` files, krc builds an executable without running any
other program. The initial `make` uses the host C compiler.

## Quick start

From the repository root, enter the subproject and build the compiler.
Run all subsequent commands from inside `kr/`.

```sh
cd kr
make
make demo
./kr-trace 120
```

The [ray tracer](demo/trace.c) uses old-style definitions, floating-point
arithmetic, recursive reflections and structures passed and returned by value.
Its optional argument sets the width in columns (16–512, default 96).

## Compile a program

```sh
./krc demo/trace.c -o kr-trace
./kr-trace 80
./krc -S demo/trace.c -o trace.s
./krc -c trace.s -o trace.o
./krc trace.o -o kr-trace
./krc -c tests/functions.c -o functions.o
./krc functions.o tests/caller.c -o a.out
./a.out
./krc -E demo/trace.c -o trace.i
./krc trace.i -o kr-trace
```

The default executable is `a.out`. Use `-` as the input to read C from
standard input. The driver accepts `-D`, `-U`, `-I`, `-lfoo` and `-Lpath`.
The build records the absolute path to [include](include), so run `make clean`
followed by `make` if you move the checkout. The clean target removes
`krc`, `krc2`, `krc3` and `kr-trace`. Other outputs are yours to remove.

## Dialect and target

The dialect follows the second edition of K&R with support for first-edition
function syntax, implicit int and implicit function declarations. It accepts
prototypes, mixed declarations and statements, declarations in for loops
and line comments. Assignment operators use the modern spelling, so
`x=-1` assigns negative one. Identifiers use their full spelling.

The data model is Darwin LP64. Plain char is signed, short is 16 bits,
int and float are 32 bits, and long, pointers and double are 64 bits.
Long double uses the same representation as double. Arguments to functions
without prototypes use default promotions. A visible old-style definition
also supplies its promoted parameter types. Declare variadic functions
with prototypes to select Darwin's stack calling convention. The compiler
recognizes common unprototyped libc calls including printf and scanf.

The bundled headers provide declarations for the C89 library and selected
Unix interfaces. They target the installed macOS runtime. Arbitrary Apple
SDK headers, compiler-specific attributes, wide literals, variable-length
arrays and designated initializers are outside the dialect. Qualifiers are
accepted without full constraint checking. The compiler diagnoses many
errors but does not enforce every C constraint or check every incompatible
redeclaration. Use it with trusted source code.

## Assembly and linking

The assembler accepts the instructions, operand forms and directives
that krc emits with `-S`. Its `-c` output is a standard relocatable arm64
Mach-O object usable with Apple's linker.

The linker builds position-independent executables for macOS. It handles
krc objects, compatible arm64 Clang objects, and static archives of those
objects. With `-Ldir -lfoo` it looks for `libfoo.dylib` and `libfoo.a` in
each supplied directory, then checks system libraries. Local dylibs need
an arm64 symbol table and an install name that dyld can resolve. Universal
binaries, arbitrary assembler syntax, debug and unwind information, and
the full set of Apple linker options and relocations are outside its scope.

Executables use macOS dyld and libSystem at runtime. The linker writes
the ad hoc code signature itself using libSystem's SHA-256 routine.

## Implementation

* [main.c](main.c) drives preprocessing, compilation, assembly and linking.
  Preprocessing runs in GNU89 mode.
* [lex.c](lex.c) reads line markers, tokens and literals. An arena holds
  each translation unit's symbols, tokens, types and trees.
* [parse.c](parse.c) implements declarations, scopes, type conversions,
  recursive descent statements, precedence climbing expressions and
  aggregate initialization.
* [data.c](data.c) evaluates constants and emits initialized data,
  including symbolic addresses and byte offsets.
* [arm.c](arm.c) walks the typed syntax tree and emits AArch64 assembly
  for Mach-O. It classifies arguments and results for Darwin, including
  homogeneous floating-point aggregates and indirect structure returns.
  Generated code prioritizes straightforward evaluation over optimization.
* [asm.c](asm.c) encodes instructions and data, resolves local branches
  and emits symbols and relocations for the linker.
* [link.c](link.c) lays out segments, resolves symbols, applies relocations,
  and emits dyld binding and rebasing instructions and the code signature.
* [macho.h](macho.h) and [macho.c](macho.c) provide file structures and
  output routines shared by the assembler and linker.

## Verification

`make test` runs the language and library tests, checks invalid inputs,
cross-links callers and callees compiled by krc and Apple Clang in both
directions, and compares the ray tracer output against Clang with
floating-point contraction disabled. It also tests assembly and linking
with the developer tools disabled, archive extraction, dynamic libraries,
signature verification and error diagnostics. The test harness uses
Apple tools as references.

`make bootstrap` builds krc2 with krc, then krc3 with krc2. It compares
the executables byte for byte, checks the assembly generated by krc and
krc3 for every compiler source file, and runs the tests with krc3.

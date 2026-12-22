# vibec

A small C compiler targeting Apple Silicon macOS. It needs Python 3.9+ and Apple's command line tools. There are no Python packages to install.

## Try it

```sh
./vibec examples/mandelbrot.c -o mandelbrot
file mandelbrot
./mandelbrot

./vibec examples/primes.c -o primes
./primes 100

./vibec examples/fib.c -S -o fib.s
./vibec examples/fib.c -c -o fib.o
cc fib.o -o fib
./fib
```

The default output is `a.out`. Use `-S` for assembly or `-c` for a Mach-O object. Each invocation takes one source file.

## How it works

The executable Python script contains the entire compiler. A lexer splits the source into tokens. A recursive descent parser tracks scoped declarations and builds typed expression trees using operator precedence. It emits ARM64 assembly as it parses statements, filling in the stack frame size after parsing each function.

Expressions return their value in x0. Temporary spills keep the stack aligned to 16 bytes. Fixed arguments travel in x0 through x7. Additional variadic arguments use Apple's stack convention. The driver hands only generated assembly to the system `cc` driver for assembly and linking against libSystem. Python is unnecessary to run the compiled program.

## Language subset

- Signed char, int and long, void, pointers, fixed one-dimensional arrays, strings, local variables and globals
- Functions, prototypes, recursion, up to eight fixed parameters, calls to variadic functions
- Arithmetic, comparisons, short-circuit logic, bitwise operations, assignments, increments, indexing, casts, sizeof and the conditional operator
- Blocks, if/else, for, while, do/while, break, continue and return

There is no preprocessor. The lexer accepts include lines for stdio.h, stdlib.h and string.h. Built-in declarations cover printf, puts, putchar, getchar, strlen, atoi, malloc, free and exit. Declare other functions before calling them.

Unsupported features include unsigned arithmetic, floating point, structs, typedefs, function pointers, switch, aggregate initializers and variadic function definitions. Global initializers are limited to decimal integers. Type checking is partial, const is ignored, and integer conversions and literal escapes cover common cases only. Unsupported inputs can compile with incorrect results. Use small, trusted programs.

## Tests

Run `python3 tests/run.py`. The suite compares stdout, stderr and exit status with Apple Clang, exercises 200 generated expressions, links objects from both compilers in both directions, and checks assembly output and invalid inputs.

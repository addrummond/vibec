"""Compare generated programs and mixed-object calls with Apple Clang."""
from pathlib import Path
from random import Random
from subprocess import run
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
vibec = root / "vibec"


def build(*args):
    run(args, check=True, cwd=root)


def execute(path, *args):
    p = run([path, *args], capture_output=True, timeout=5)
    if p.returncode < 0:
        raise RuntimeError(f"{path} died with signal {-p.returncode}")
    return p.returncode, p.stdout, p.stderr


with TemporaryDirectory() as tmp:
    d = Path(tmp)
    ref, exe = d / "ref", d / "test"
    for source, cases in [
        ("examples/fib.c", [()]),
        ("examples/mandelbrot.c", [()]),
        ("examples/primes.c", [(), ("2",), ("10000",), ("1",)]),
        ("tests/features.c", [()]),
    ]:
        build("cc", source, "-o", ref)
        build(vibec, source, "-o", exe)
        for args in cases:
            expected, got = execute(ref, *args), execute(exe, *args)
            if expected != got:
                raise AssertionError((source, args, expected, got))
            print("PASS", source, *args)

    rng = Random(42)
    lines = ['#include <stdio.h>', 'int main(void) {']
    for _ in range(200):
        a, b, c = (rng.randint(-100, 100) for _ in range(3))
        op = rng.choice(["+", "-", "*", "&", "|", "^", "<", ">", "==", "!="])
        div = rng.choice(["/", "%"])
        divisor = rng.randint(1, 17)
        lines.append(f'printf("%d\\n", (({a}) {op} ({b})) * ({c}) {div} {divisor});')
    source = d / "arithmetic.c"
    source.write_text("\n".join(lines + ["return 0;", "}"]))
    build("cc", source, "-o", ref)
    build(vibec, source, "-o", exe)
    if execute(ref) != execute(exe):
        raise AssertionError("arithmetic")
    print("PASS 200 arithmetic expressions")

    build("cc", "tests/abi.c", "tests/caller.c", "-o", ref)
    for first, second in [("abi", "caller"), ("caller", "abi")]:
        build(vibec, "-c", f"tests/{first}.c", "-o", d / "test.o")
        build("cc", d / "test.o", f"tests/{second}.c", "-o", exe)
        if execute(ref) != execute(exe):
            raise AssertionError(first)
        print("PASS mixed objects, vibec compiled", first)

    build(vibec, "-S", "examples/fib.c", "-o", d / "fib.s")
    build("cc", d / "fib.s", "-o", exe)
    if not execute(exe)[1].endswith(b"144\n"):
        raise AssertionError("assembly")
    print("PASS assembly")

    for bad in ["return missing;", "break;", "int x = ;", "1 = 2;", "return puts();"]:
        src = d / "bad.c"
        src.write_text("int main(void) { " + bad + " }")
        status, _, err = execute(vibec, src, "-o", exe)
        if status != 1 or b"bad.c:1:" not in err or b"Traceback" in err:
            raise AssertionError((bad, err))
    print("PASS diagnostics")

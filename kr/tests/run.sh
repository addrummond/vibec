#!/bin/sh
set -eu
compiler=$1
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
tests=tests
"$compiler" "$tests/core.c" -o "$dir/core"
"$dir/core"
"$compiler" "$tests/functions.c" "$tests/caller.c" -o "$dir/both"
"$dir/both"
for unit in functions caller; do
    cc -c "$tests/$unit.c" -o "$dir/apple-$unit.o"
    "$compiler" -c "$tests/$unit.c" -o "$dir/kr-$unit.o"
done
cc "$dir/apple-caller.o" "$dir/kr-functions.o" -o "$dir/from-apple"
"$dir/from-apple"
cc "$dir/kr-caller.o" "$dir/apple-functions.o" -o "$dir/to-apple"
"$dir/to-apple"
cat > "$dir/implicit.c" <<'SRC'
main() { printf("%d %.2f %s\n", ANSWER, 1.25, "ok"); }
SRC
"$compiler" -DANSWER=42 "$dir/implicit.c" -o "$dir/implicit"
test "$("$dir/implicit")" = '42 1.25 ok'
"$compiler" -E "$tests/core.c" -o "$dir/core.i"
"$compiler" -S "$dir/core.i" -o "$dir/core.s"
cc "$dir/core.s" -o "$dir/asm"
"$dir/asm"
# Disable the developer toolchain for every stage after preprocessing.
(
    export DEVELOPER_DIR="$dir/no-tools" PATH="$dir/no-tools"
    "$compiler" "$dir/core.i" -o "$dir/native"
    "$compiler" -c "$dir/core.s" -o "$dir/core.o"
    "$compiler" "$dir/core.o" -o "$dir/roundtrip"
    "$compiler" "$dir/apple-caller.o" "$dir/kr-functions.o" -o "$dir/mixed"
    "$compiler" "$dir/kr-caller.o" "$dir/apple-functions.o" -o "$dir/mixed2"
)
"$dir/native"
"$dir/roundtrip"
"$dir/mixed"
"$dir/mixed2"
codesign --verify "$dir/native"
cmp "$dir/native" "$dir/roundtrip"

# Pull in only referenced archive members. core.o also defines _main.
ar rcs "$dir/libabi.a" "$dir/kr-functions.o" "$dir/core.o"
"$compiler" "$dir/kr-caller.o" -L"$dir" -labi -lm -o "$dir/archive"
"$dir/archive"
cc -dynamiclib "$dir/apple-functions.o" -o "$dir/libshared.dylib"
"$compiler" "$dir/kr-caller.o" -L"$dir" -lshared -o "$dir/shared"
"$dir/shared"

reject() {
    diagnostic=$1
    shift
    if "$compiler" "$@" -o "$dir/invalid" 2>"$dir/error"; then
        echo "accepted invalid input $*" >&2
        exit 1
    fi
    grep -q "$diagnostic" "$dir/error"
}
echo 'b missing' > "$dir/bad.s"
reject 'invalid branch target' "$dir/bad.s"
echo 'bogus x0' > "$dir/bad.s"
reject 'unsupported assembly' "$dir/bad.s"
reject 'duplicate symbol' "$dir/core.o" "$dir/core.o"
reject 'undefined symbol' "$dir/kr-caller.o"
reject 'missing main' "$dir/kr-functions.o"
echo 'invalid' > "$dir/bad.o"
reject 'truncated Mach-O' "$dir/bad.o"

for bad in 'break;' 'return missing;' 'int a[-1];' 'goto unknown;' 'return 1 + ;'; do
    echo "main() { $bad }" > "$dir/bad.c"
    if "$compiler" -S "$dir/bad.c" -o "$dir/bad.s" 2>"$dir/error"; then
        echo "accepted invalid input $bad" >&2
        exit 1
    fi
    grep -q 'bad.c:1: error' "$dir/error"
done
"$compiler" "$tests/library.c" -o "$dir/library"
"$dir/library"
"$compiler" demo/trace.c -o "$dir/trace"
cc -std=gnu89 -w -ffp-contract=off demo/trace.c -o "$dir/reference"
"$dir/trace" 72 > "$dir/render"
"$dir/reference" 72 > "$dir/expected"
cmp "$dir/render" "$dir/expected"
echo "ray tracer matches Apple Clang"
echo "all checks passed"

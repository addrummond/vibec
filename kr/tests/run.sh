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

#!/usr/bin/env bash
# Rebuild the copied Functions sources and run the supplied example when LLVM 18 is available.
set -euo pipefail

qc_source_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$qc_source_dir"

for qc_file in ast.c ast_dot.c semantic.c semantic_dot.c codegen.c main.c \
               ast.h ast_dot.h semantic.h codegen.h parse_context.h \
               parser.y scanner.l examples/functions/sum_squares.qc; do
    if [[ ! -f "$qc_file" ]]; then
        printf 'Missing source: %s\nMerge this package into the existing ExtOpt source folder first.\n' "$qc_file" >&2
        exit 2
    fi
done

qc_missing=()
for qc_tool in bison flex gcc; do
    command -v "$qc_tool" >/dev/null 2>&1 || qc_missing+=("$qc_tool")
done
if (( ${#qc_missing[@]} )); then
    printf 'Missing build tools: %s\nUse the configured Linux/Codespaces/WSL2 course environment.\n' "${qc_missing[*]}" >&2
    exit 2
fi

qc_build="$qc_source_dir/build/functions"
mkdir -p "$qc_build"

# Always regenerate both generated sources from the copied grammar and scanner.
bison -Wall -Werror -d -o "$qc_build/parser.tab.c" parser.y
flex -o "$qc_build/lex.yy.c" scanner.l
gcc -std=c11 -Wall -Wextra -Werror -pedantic -g \
    -D_POSIX_C_SOURCE=200809L -I. -I"$qc_build" \
    ast.c ast_dot.c semantic.c semantic_dot.c codegen.c main.c \
    "$qc_build/parser.tab.c" "$qc_build/lex.yy.c" \
    -o "$qc_build/quectoc.new"
mv -- "$qc_build/quectoc.new" "$qc_build/quectoc"
printf 'PASS: Functions compiler rebuilt.\n'

"$qc_build/quectoc" --emit-llvm examples/functions/sum_squares.qc \
    > "$qc_build/sum_squares.ll"
test -s "$qc_build/sum_squares.ll"
printf 'PASS: sum_squares.qc compiled to LLVM IR.\n'

qc_missing_llvm=()
for qc_tool in llvm-as-18 opt-18 lli-18; do
    command -v "$qc_tool" >/dev/null 2>&1 || qc_missing_llvm+=("$qc_tool")
done
if (( ${#qc_missing_llvm[@]} == 0 )); then
    llvm-as-18 "$qc_build/sum_squares.ll" -o "$qc_build/sum_squares.bc"
    opt-18 -passes=verify -disable-output "$qc_build/sum_squares.bc"
    lli-18 "$qc_build/sum_squares.bc" > "$qc_build/sum_squares.actual.txt"
    printf '25\n' > "$qc_build/sum_squares.expected.txt"
    diff -u "$qc_build/sum_squares.expected.txt" "$qc_build/sum_squares.actual.txt"
    printf 'Program output:\n'
    cat "$qc_build/sum_squares.actual.txt"
    printf 'PASS: verified LLVM program prints exactly 25.\n'
else
    printf 'LLVM execution check not run; missing: %s\n' "${qc_missing_llvm[*]}"
    printf 'The compiler and LLVM IR are ready. Expected example output: 25.\n'
fi

printf '\nCompiler: %s\nLLVM IR: %s\n' \
    "$qc_build/quectoc" "$qc_build/sum_squares.ll"

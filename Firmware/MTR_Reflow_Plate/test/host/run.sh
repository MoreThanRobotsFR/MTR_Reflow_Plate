#!/bin/sh
# Tests sur ordinateur, sans carte ni PlatformIO : sh test/host/run.sh
set -eu
cd "$(dirname "$0")"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
for t in test_*.c; do
  ${CC:-cc} -std=c99 -Wall -Wextra -Werror -I../../lib/ReflowSafety/src \
    "$t" ../../lib/ReflowSafety/src/*.c -lm -o "$out/t"
  "$out/t"
done

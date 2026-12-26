#!/bin/sh
set -eu
cd "$(dirname "$0")"
out=$(mktemp -d ./khoa.XXXXXXXX)
trap 'rm -f "$out/khoa"; rmdir "$out"' EXIT
"${CC:-cc}" -std=gnu11 -O2 -Wall -Wextra -march=armv8-a -pthread khoa.c -o "$out/khoa"
"$out/khoa"

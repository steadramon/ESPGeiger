#!/bin/sh
# host test, then ASan/UBSan
cd "$(dirname "$0")" || exit 1
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
INC="-I. -I.. -I../../src"
SRC="ab_test.c ../ab.c ../../src/ab_cfg.c"
cc -std=gnu17 -O1 -Wall -Wextra -Wno-unused-parameter $INC $SRC -o "$OUT/ab_test" && "$OUT/ab_test" || exit 1
cc -std=gnu17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall $INC $SRC -o "$OUT/ab_test_asan" && "$OUT/ab_test_asan"

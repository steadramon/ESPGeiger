#!/bin/sh
# host test, then ASan/UBSan, on NOR flash and on a PUYA chip
cd "$(dirname "$0")" || exit 1
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
INC="-I. -I.. -I../../src"
SRC="ab_test.c ../ab.c ../../src/ab_cfg.c"
for P in 0 1; do
  echo "FAKE_PUYA=$P"
  cc -std=gnu17 -O1 -Wall -Wextra -Wno-unused-parameter -DFAKE_PUYA=$P $INC $SRC -o "$OUT/ab_test" && "$OUT/ab_test" || exit 1
  cc -std=gnu17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -DFAKE_PUYA=$P $INC $SRC -o "$OUT/ab_test_asan" && "$OUT/ab_test_asan" || exit 1
done

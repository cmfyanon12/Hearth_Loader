#!/bin/sh
# Builds and runs the hook manager tests (tests/hooks_test.c) outside the game.
#   ./run_hook_tests.sh          the tests, then a 15 s stress test
#   ./run_hook_tests.sh quick    a 3 s stress test
# Also builds a copy without the thread pausing (HOOKS_NO_FREEZE) and runs its stress test, for comparison.
# Needs MinGW-w64 (x86_64-w64-mingw32-gcc).
set -e
cd "$(dirname "$0")"
CC="${CC:-x86_64-w64-mingw32-gcc}"
mkdir -p out
$CC -O2 -Wall -Wextra -I../sdk -o out/hooks_test.exe hooks_test.c
$CC -O2 -Wall -Wextra -I../sdk -DHOOKS_NO_FREEZE -o out/hooks_test_nofreeze.exe hooks_test.c
./out/hooks_test.exe "$1"
echo
echo "--- for comparison, without pausing threads (failures here are the risk the pausing removes):"
./out/hooks_test_nofreeze.exe quick || true

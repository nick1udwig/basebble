#!/usr/bin/env bash
set -euo pipefail

cc -std=c99 -Wall -Wextra -Werror -Isrc/c tests/game_logic_test.c src/c/game_logic.c -o /tmp/basebble-game-logic-test
/tmp/basebble-game-logic-test

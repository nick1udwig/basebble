#include "../src/c/game_logic.h"

#include <assert.h>
#include <string.h>

static void test_new_game_defaults(void) {
  BasebbleGame game;

  bb_game_init(&game, 42, 1234, BB_SIDE_AWAY, "Friday Night");

  assert(game.id == 42);
  assert(game.created_at == 1234);
  assert(strcmp(game.name, "Friday Night") == 0);
  assert(game.status == BB_GAME_ACTIVE);
  assert(game.side == BB_SIDE_AWAY);
  assert(game.inning == 1);
  assert(game.half == BB_HALF_TOP);
  assert(bb_game_total(game.away) == 0);
  assert(bb_game_total(game.home) == 0);
}

static void test_score_current_half_and_totals(void) {
  BasebbleGame game;

  bb_game_init(&game, 1, 1, BB_SIDE_HOME, "");
  assert(bb_game_increment_score(&game, 1));
  assert(game.away[0] == 1);
  assert(bb_game_total(game.away) == 1);

  assert(bb_game_next_half(&game));
  assert(game.half == BB_HALF_BOTTOM);
  assert(bb_game_increment_score(&game, 1));
  assert(game.home[0] == 1);
  assert(bb_game_increment_score(&game, -1));
  assert(game.home[0] == 0);
}

static void test_score_boundaries(void) {
  BasebbleGame game;
  int index;

  bb_game_init(&game, 1, 1, BB_SIDE_HOME, "");
  assert(!bb_game_increment_score(&game, -1));

  for (index = 0; index < BB_SCORE_CAP; index += 1) {
    assert(bb_game_increment_score(&game, 1));
  }
  assert(game.away[0] == BB_SCORE_CAP);
  assert(!bb_game_increment_score(&game, 1));
  assert(game.away[0] == BB_SCORE_CAP);
}

static void test_half_inning_progression(void) {
  BasebbleGame game;

  bb_game_init(&game, 1, 1, BB_SIDE_HOME, "");
  assert(bb_game_next_half(&game));
  assert(game.inning == 1);
  assert(game.half == BB_HALF_BOTTOM);

  assert(bb_game_next_half(&game));
  assert(game.inning == 2);
  assert(game.half == BB_HALF_TOP);

  game.inning = BB_MAX_INNINGS;
  game.half = BB_HALF_BOTTOM;
  assert(!bb_game_next_half(&game));
  assert(game.inning == BB_MAX_INNINGS);
  assert(game.half == BB_HALF_BOTTOM);
}

static void test_last_inning_for_finished_game(void) {
  BasebbleGame game;

  bb_game_init(&game, 1, 1, BB_SIDE_HOME, "");
  game.status = BB_GAME_FINISHED;
  assert(bb_game_last_inning(&game) == 9);

  game.away[10] = 2;
  assert(bb_game_last_inning(&game) == 11);
}

static void test_loaded_game_repair(void) {
  BasebbleGame game;

  bb_game_init(&game, 1, 1, BB_SIDE_HOME, "");
  game.inning = 255;
  game.half = 12;
  game.side = 99;
  game.status = 99;

  bb_game_repair_loaded(&game);
  assert(game.inning == 1);
  assert(game.half == BB_HALF_TOP);
  assert(game.side == BB_SIDE_HOME);
  assert(game.status == BB_GAME_ACTIVE);
}

int main(void) {
  test_new_game_defaults();
  test_score_current_half_and_totals();
  test_score_boundaries();
  test_half_inning_progression();
  test_last_inning_for_finished_game();
  test_loaded_game_repair();
  return 0;
}

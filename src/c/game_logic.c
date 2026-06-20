#include "game_logic.h"

#include <stdio.h>
#include <string.h>

void bb_game_init(BasebbleGame *game, uint32_t id, uint32_t created_at, BasebbleSide side, const char *name) {
  if (!game) {
    return;
  }

  memset(game, 0, sizeof(*game));
  game->id = id;
  game->created_at = created_at;
  snprintf(game->name, sizeof(game->name), "%s", name ? name : "");
  game->status = BB_GAME_ACTIVE;
  game->archived = 0;
  game->side = (uint8_t)side;
  game->inning = 1;
  game->half = BB_HALF_TOP;
}

void bb_game_repair_loaded(BasebbleGame *game) {
  if (!game) {
    return;
  }
  if (game->inning == 0 || game->inning > BB_MAX_INNINGS) {
    game->inning = 1;
  }
  if (game->half > BB_HALF_BOTTOM) {
    game->half = BB_HALF_TOP;
  }
  if (game->side > BB_SIDE_AWAY) {
    game->side = BB_SIDE_HOME;
  }
  if (game->status > BB_GAME_FINISHED) {
    game->status = BB_GAME_ACTIVE;
  }
}

int bb_game_total(const uint8_t scores[BB_MAX_INNINGS]) {
  int total = 0;
  int index;

  if (!scores) {
    return 0;
  }

  for (index = 0; index < BB_MAX_INNINGS; index += 1) {
    total += scores[index];
  }
  return total;
}

int bb_game_last_inning(const BasebbleGame *game) {
  int last = 1;
  int index;

  if (!game) {
    return 1;
  }

  last = game->inning > 0 ? game->inning : 1;
  for (index = 0; index < BB_MAX_INNINGS; index += 1) {
    if (game->home[index] || game->away[index]) {
      last = index + 1;
    }
  }
  if (game->status == BB_GAME_FINISHED && last < 9) {
    last = 9;
  }
  if (last > BB_MAX_INNINGS) {
    last = BB_MAX_INNINGS;
  }
  return last;
}

uint8_t *bb_game_current_half_score(BasebbleGame *game) {
  int inning_index;

  if (!game) {
    return NULL;
  }

  bb_game_repair_loaded(game);
  inning_index = game->inning - 1;
  return game->half == BB_HALF_TOP ? &game->away[inning_index] : &game->home[inning_index];
}

bool bb_game_increment_score(BasebbleGame *game, int delta) {
  uint8_t *score;

  if (!game || game->status != BB_GAME_ACTIVE || delta == 0) {
    return false;
  }

  score = bb_game_current_half_score(game);
  if (!score) {
    return false;
  }

  if (delta > 0) {
    if (*score >= BB_SCORE_CAP) {
      return false;
    }
    *score += 1;
    return true;
  }

  if (*score == 0) {
    return false;
  }
  *score -= 1;
  return true;
}

bool bb_game_next_half(BasebbleGame *game) {
  if (!game || game->status != BB_GAME_ACTIVE) {
    return false;
  }

  bb_game_repair_loaded(game);
  if (game->half == BB_HALF_BOTTOM && game->inning >= BB_MAX_INNINGS) {
    return false;
  }

  if (game->half == BB_HALF_TOP) {
    game->half = BB_HALF_BOTTOM;
  } else {
    game->half = BB_HALF_TOP;
    game->inning += 1;
  }
  return true;
}

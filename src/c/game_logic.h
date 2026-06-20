#ifndef BASEBBLE_GAME_LOGIC_H
#define BASEBBLE_GAME_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#define BB_MAX_INNINGS 18
#define BB_NAME_LENGTH 40
#define BB_SCORE_CAP 99

typedef enum {
  BB_SIDE_HOME = 0,
  BB_SIDE_AWAY = 1,
} BasebbleSide;

typedef enum {
  BB_HALF_TOP = 0,
  BB_HALF_BOTTOM = 1,
} BasebbleHalf;

typedef enum {
  BB_GAME_ACTIVE = 0,
  BB_GAME_FINISHED = 1,
} BasebbleGameStatus;

typedef struct {
  uint32_t id;
  uint32_t created_at;
  char name[BB_NAME_LENGTH];
  uint8_t status;
  uint8_t archived;
  uint8_t side;
  uint8_t inning;
  uint8_t half;
  uint8_t home[BB_MAX_INNINGS];
  uint8_t away[BB_MAX_INNINGS];
} BasebbleGame;

void bb_game_init(BasebbleGame *game, uint32_t id, uint32_t created_at, BasebbleSide side, const char *name);
void bb_game_repair_loaded(BasebbleGame *game);
int bb_game_total(const uint8_t scores[BB_MAX_INNINGS]);
int bb_game_last_inning(const BasebbleGame *game);
uint8_t *bb_game_current_half_score(BasebbleGame *game);
bool bb_game_increment_score(BasebbleGame *game, int delta);
bool bb_game_next_half(BasebbleGame *game);

#endif

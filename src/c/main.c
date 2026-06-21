#include <pebble.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "game_logic.h"
#include "message_keys.auto.h"

#define BB_MAX_GAMES 24
#define BB_STATUS_LENGTH 48
#define BB_UNDO_LIMIT 20
#define BB_MENU_ROW_HEIGHT 44
#define BB_ACTION_ROW_HEIGHT 36
#define BB_TOUCH_TAP_MAX_PX 15
#define BB_TOUCH_SWIPE_MIN_PX 40
#define BB_ACTION_ROW_INDENT 24
#define BB_REVEAL_ANIMATION_INTERVAL_MS 32
#define BB_REVEAL_SHOW_FRAME_COUNT 8
#define BB_REVEAL_DISMISS_FRAME_COUNT 6

#define BB_PERSIST_VERSION 1
#define BB_KEY_VERSION 1
#define BB_KEY_COUNT 2
#define BB_KEY_NEXT_ID 3
#define BB_KEY_GAME_BASE 100

#define BB_MSG_WATCH_READY "watch_ready"

typedef enum {
  BB_ROW_NEW_GAME = 0,
  BB_ROW_EMPTY,
  BB_ROW_GAME,
  BB_ROW_ACTION_NAME,
  BB_ROW_ACTION_ARCHIVE,
  BB_ROW_ACTION_DELETE,
  BB_ROW_ARCHIVE_HEADER,
} BasebbleMainRowType;

typedef enum {
  BB_DICTATION_NONE = 0,
  BB_DICTATION_SETUP_NAME,
  BB_DICTATION_GAME_NAME,
} BasebbleDictationTarget;

typedef enum {
  BB_CONFIRM_NONE = 0,
  BB_CONFIRM_END_GAME,
  BB_CONFIRM_DELETE_GAME,
} BasebbleConfirmAction;

typedef enum {
  BB_GAME_BUTTON_MINUS = 0,
  BB_GAME_BUTTON_NEXT,
  BB_GAME_BUTTON_PLUS,
  BB_GAME_BUTTON_UNDO,
  BB_GAME_BUTTON_END,
} BasebbleGameButton;

typedef struct {
  BasebbleMainRowType type;
  int game_index;
} BasebbleMainRow;

static Window *s_main_window;
static Window *s_setup_window;
static Window *s_game_window;
static Window *s_finished_window;
static Window *s_confirm_window;
static AppTimer *s_reveal_animation_timer;

static MenuLayer *s_main_menu_layer;
static TextLayer *s_main_status_layer;
static MenuLayer *s_setup_menu_layer;
static MenuLayer *s_confirm_menu_layer;
static Layer *s_game_layer;
static ScrollLayer *s_finished_scroll_layer;
static Layer *s_finished_table_layer;

#if defined(PBL_MICROPHONE)
static DictationSession *s_dictation_session;
#endif

static BasebbleGame s_games[BB_MAX_GAMES];
static BasebbleGame s_undo_stack[BB_UNDO_LIMIT];
static char s_setup_name[BB_NAME_LENGTH];
static char s_status[BB_STATUS_LENGTH] = "Ready";
static uint32_t s_next_game_id = 1;
static uint32_t s_selected_game_id;
static uint32_t s_revealed_game_id;
static uint32_t s_reveal_animation_game_id;
static uint32_t s_dictation_game_id;
static uint32_t s_undo_game_id;
static size_t s_game_count;
static int s_undo_count;
static BasebbleDictationTarget s_dictation_target = BB_DICTATION_NONE;
static BasebbleConfirmAction s_confirm_action = BB_CONFIRM_NONE;
static BasebbleSide s_setup_side = BB_SIDE_HOME;
static bool s_touch_subscribed;
static bool s_touch_down;
static bool s_touch_dragged;
static bool s_reveal_animation_dismissing;
static int s_reveal_animation_step;
static int s_touch_down_x;
static int s_touch_down_y;
static int s_touch_last_y;

static void prv_reload_main_menu(void);
static void prv_reload_setup_menu(void);
static void prv_reload_game_layer(void);
static void prv_open_setup(void);
static void prv_open_game(uint32_t game_id);
static void prv_open_finished_game(uint32_t game_id);
static void prv_open_confirm(BasebbleConfirmAction action, uint32_t game_id);
static void prv_start_dictation(BasebbleDictationTarget target, uint32_t game_id);
static void prv_touch_handler(const TouchEvent *event, void *context);
static uint16_t prv_main_num_rows(MenuLayer *menu_layer, uint16_t section_index, void *context);
static void prv_stop_reveal_animation(void);
static void prv_reveal_game_actions(uint32_t game_id);
static void prv_dismiss_game_actions(void);

static void prv_copy_string(char *dest, size_t dest_size, const char *src) {
  if (!dest || dest_size == 0) {
    return;
  }
  snprintf(dest, dest_size, "%s", src ? src : "");
}

static void prv_set_status(const char *status) {
  prv_copy_string(s_status, sizeof(s_status), status ? status : "Ready");
  if (s_main_status_layer) {
    text_layer_set_text(s_main_status_layer, s_status);
  }
}

static void prv_clean_name(char *dest, size_t dest_size, const char *src) {
  size_t write_index = 0;
  size_t read_index;
  bool previous_space = false;

  if (!dest || dest_size == 0) {
    return;
  }
  dest[0] = '\0';
  if (!src) {
    return;
  }

  while (*src == ' ') {
    src += 1;
  }

  for (read_index = 0; src[read_index] && write_index + 1 < dest_size; read_index += 1) {
    char c = src[read_index];
    bool is_space = c == ' ' || c == '\n' || c == '\r' || c == '\t';
    if (c == '|') {
      c = '/';
    }
    if (is_space) {
      if (previous_space || write_index == 0) {
        continue;
      }
      c = ' ';
      previous_space = true;
    } else {
      previous_space = false;
    }
    dest[write_index++] = c;
  }

  while (write_index > 0 && dest[write_index - 1] == ' ') {
    write_index -= 1;
  }
  dest[write_index] = '\0';
}

static void prv_send_phone_message(const char *type, const char *payload) {
  DictionaryIterator *iter;
  AppMessageResult result = app_message_outbox_begin(&iter);
  if (result != APP_MSG_OK || !iter) {
    return;
  }
  dict_write_cstring(iter, MESSAGE_KEY_MessageType, type ? type : "");
  dict_write_cstring(iter, MESSAGE_KEY_Payload, payload ? payload : "");
  app_message_outbox_send();
}

static int prv_iabs(int value) {
  return value < 0 ? -value : value;
}

static bool prv_main_row_is_action(BasebbleMainRowType type) {
  return type == BB_ROW_ACTION_NAME || type == BB_ROW_ACTION_ARCHIVE || type == BB_ROW_ACTION_DELETE;
}

static int prv_action_row_position(BasebbleMainRowType type) {
  switch (type) {
    case BB_ROW_ACTION_NAME:
      return 0;
    case BB_ROW_ACTION_ARCHIVE:
      return 1;
    case BB_ROW_ACTION_DELETE:
      return 2;
    default:
      return 0;
  }
}

static int prv_find_game_index(uint32_t game_id) {
  size_t index;
  for (index = 0; index < s_game_count; index += 1) {
    if (s_games[index].id == game_id) {
      return (int)index;
    }
  }
  return -1;
}

static int prv_game_total(const uint8_t scores[BB_MAX_INNINGS]) {
  return bb_game_total(scores);
}

static int prv_last_inning_for_game(const BasebbleGame *game) {
  return bb_game_last_inning(game);
}

static void prv_format_date(uint32_t timestamp, char *dest, size_t dest_size, bool include_year) {
  time_t created = (time_t)timestamp;
  struct tm *tick_time = localtime(&created);
  if (!tick_time) {
    prv_copy_string(dest, dest_size, "Unknown time");
    return;
  }
  strftime(dest, dest_size, include_year ? "%b %d, %Y %I:%M %p" : "%b %d %I:%M %p", tick_time);
}

static void prv_format_game_title(const BasebbleGame *game, char *dest, size_t dest_size) {
  if (!game) {
    prv_copy_string(dest, dest_size, "");
    return;
  }
  if (game->name[0]) {
    prv_copy_string(dest, dest_size, game->name);
  } else {
    prv_format_date(game->created_at, dest, dest_size, false);
  }
}

static void prv_format_game_summary(const BasebbleGame *game, char *dest, size_t dest_size) {
  char date[24];
  const char *state;
  int away_total;
  int home_total;

  if (!game) {
    prv_copy_string(dest, dest_size, "");
    return;
  }

  state = game->status == BB_GAME_FINISHED ? "Final" : (game->half == BB_HALF_TOP ? "Top" : "Bot");
  away_total = prv_game_total(game->away);
  home_total = prv_game_total(game->home);

  if (game->name[0]) {
    prv_format_date(game->created_at, date, sizeof(date), false);
    if (game->status == BB_GAME_FINISHED) {
      snprintf(dest, dest_size, "%s  A%d H%d", date, away_total, home_total);
    } else {
      snprintf(dest, dest_size, "%s  %s %d  A%d H%d", date, state, game->inning, away_total, home_total);
    }
  } else if (game->status == BB_GAME_FINISHED) {
    snprintf(dest, dest_size, "Final  Away %d  Home %d", away_total, home_total);
  } else {
    snprintf(dest, dest_size, "%s %d  Away %d  Home %d", state, game->inning, away_total, home_total);
  }
}

static void prv_save_games(void) {
  size_t index;

  persist_write_int(BB_KEY_VERSION, BB_PERSIST_VERSION);
  persist_write_int(BB_KEY_COUNT, (int32_t)s_game_count);
  persist_write_int(BB_KEY_NEXT_ID, (int32_t)s_next_game_id);

  for (index = 0; index < s_game_count; index += 1) {
    persist_write_data(BB_KEY_GAME_BASE + (int)index, &s_games[index], sizeof(BasebbleGame));
  }
  for (; index < BB_MAX_GAMES; index += 1) {
    if (persist_exists(BB_KEY_GAME_BASE + (int)index)) {
      persist_delete(BB_KEY_GAME_BASE + (int)index);
    }
  }
}

static void prv_load_games(void) {
  int stored_count;
  size_t index;

  if (!persist_exists(BB_KEY_VERSION) || persist_read_int(BB_KEY_VERSION) != BB_PERSIST_VERSION) {
    s_game_count = 0;
    s_next_game_id = 1;
    return;
  }

  stored_count = persist_exists(BB_KEY_COUNT) ? persist_read_int(BB_KEY_COUNT) : 0;
  if (stored_count < 0) {
    stored_count = 0;
  }
  if (stored_count > BB_MAX_GAMES) {
    stored_count = BB_MAX_GAMES;
  }

  s_game_count = 0;
  for (index = 0; index < (size_t)stored_count; index += 1) {
    BasebbleGame game;
    int read = persist_read_data(BB_KEY_GAME_BASE + (int)index, &game, sizeof(BasebbleGame));
    if (read == (int)sizeof(BasebbleGame) && game.id != 0) {
      bb_game_repair_loaded(&game);
      s_games[s_game_count++] = game;
    }
  }

  s_next_game_id = persist_exists(BB_KEY_NEXT_ID) ? (uint32_t)persist_read_int(BB_KEY_NEXT_ID) : 1;
  if (s_next_game_id == 0) {
    s_next_game_id = 1;
  }
}

static int prv_count_games_with_archive_state(bool archived) {
  int count = 0;
  size_t index;
  for (index = 0; index < s_game_count; index += 1) {
    if ((s_games[index].archived != 0) == archived) {
      count += 1;
    }
  }
  return count;
}

static bool prv_main_row_for_index(int row, BasebbleMainRow *out) {
  int current = 0;
  int pass;
  bool has_games = s_game_count > 0;

  if (!out) {
    return false;
  }

  if (row == current) {
    out->type = BB_ROW_NEW_GAME;
    out->game_index = -1;
    return true;
  }
  current += 1;

  if (!has_games) {
    if (row == current) {
      out->type = BB_ROW_EMPTY;
      out->game_index = -1;
      return true;
    }
    return false;
  }

  for (pass = 0; pass < 2; pass += 1) {
    bool archived = pass == 1;
    int index;

    if (archived && prv_count_games_with_archive_state(true) > 0) {
      if (row == current) {
        out->type = BB_ROW_ARCHIVE_HEADER;
        out->game_index = -1;
        return true;
      }
      current += 1;
    }

    for (index = (int)s_game_count - 1; index >= 0; index -= 1) {
      BasebbleGame *game = &s_games[index];
      if ((game->archived != 0) != archived) {
        continue;
      }
      if (row == current) {
        out->type = BB_ROW_GAME;
        out->game_index = index;
        return true;
      }
      current += 1;

      if (s_revealed_game_id == game->id) {
        if (row == current) {
          out->type = BB_ROW_ACTION_NAME;
          out->game_index = index;
          return true;
        }
        current += 1;
        if (row == current) {
          out->type = BB_ROW_ACTION_ARCHIVE;
          out->game_index = index;
          return true;
        }
        current += 1;
        if (row == current) {
          out->type = BB_ROW_ACTION_DELETE;
          out->game_index = index;
          return true;
        }
        current += 1;
      }
    }
  }

  return false;
}

static int prv_main_row_index_for_game(uint32_t game_id) {
  int row;
  int row_count = prv_main_num_rows(s_main_menu_layer, 0, NULL);

  for (row = 0; row < row_count; row += 1) {
    BasebbleMainRow main_row;
    if (prv_main_row_for_index(row, &main_row) && main_row.type == BB_ROW_GAME &&
        main_row.game_index >= 0 && s_games[main_row.game_index].id == game_id) {
      return row;
    }
  }
  return -1;
}

static uint16_t prv_main_num_rows(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  uint16_t rows = 1;
  int pass;

  (void)menu_layer;
  (void)section_index;
  (void)context;

  if (s_game_count == 0) {
    return 2;
  }

  for (pass = 0; pass < 2; pass += 1) {
    bool archived = pass == 1;
    int index;
    if (archived && prv_count_games_with_archive_state(true) > 0) {
      rows += 1;
    }
    for (index = (int)s_game_count - 1; index >= 0; index -= 1) {
      BasebbleGame *game = &s_games[index];
      if ((game->archived != 0) != archived) {
        continue;
      }
      rows += 1;
      if (s_revealed_game_id == game->id) {
        rows += 3;
      }
    }
  }

  return rows;
}

static uint16_t prv_one_section(MenuLayer *menu_layer, void *context) {
  (void)menu_layer;
  (void)context;
  return 1;
}

static int16_t prv_zero_header(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  (void)section_index;
  (void)context;
  return 0;
}

static int16_t prv_menu_cell_height(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)context;

  if (menu_layer == s_main_menu_layer && cell_index) {
    BasebbleMainRow row;
    if (prv_main_row_for_index(cell_index->row, &row) && prv_main_row_is_action(row.type)) {
      return BB_ACTION_ROW_HEIGHT;
    }
  }

  return BB_MENU_ROW_HEIGHT;
}

static void prv_main_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *context) {
  BasebbleMainRow row;
  BasebbleGame *game;
  char title[BB_NAME_LENGTH + 16];
  char subtitle[64];

  (void)context;

  if (!prv_main_row_for_index(cell_index->row, &row)) {
    return;
  }

  if (prv_main_row_is_action(row.type)) {
    GRect bounds = layer_get_bounds(cell_layer);
    MenuIndex selected_index = menu_layer_get_selected_index(s_main_menu_layer);
    bool selected = selected_index.section == cell_index->section && selected_index.row == cell_index->row;
    int action_offset = 0;
    int action_position = prv_action_row_position(row.type);
    int text_x;
    int rail_x;
    const char *action_title = "";
    const char *action_subtitle = "";
    GColor foreground = selected ? GColorWhite : GColorBlack;
    GColor background = selected ? GColorBlack : GColorWhite;

    if (s_reveal_animation_game_id == s_games[row.game_index].id) {
      static const int show_offsets[BB_REVEAL_SHOW_FRAME_COUNT] = {96, 42, 13, -8, 5, -3, 1, 0};
      static const int dismiss_offsets[BB_REVEAL_DISMISS_FRAME_COUNT] = {0, 8, 22, 48, 82, 128};
      if (s_reveal_animation_dismissing) {
        action_offset = dismiss_offsets[s_reveal_animation_step < BB_REVEAL_DISMISS_FRAME_COUNT ?
                                        s_reveal_animation_step : BB_REVEAL_DISMISS_FRAME_COUNT - 1];
      } else {
        int frame = s_reveal_animation_step - action_position;
        if (frame < 0) {
          action_offset = show_offsets[0];
        } else if (frame >= BB_REVEAL_SHOW_FRAME_COUNT) {
          action_offset = 0;
        } else {
          action_offset = show_offsets[frame];
        }
      }
    }

    text_x = BB_ACTION_ROW_INDENT + action_offset;
    rail_x = text_x - 9;

    switch (row.type) {
      case BB_ROW_ACTION_NAME:
        action_title = "Name";
        action_subtitle = "Dictate game name";
        break;
      case BB_ROW_ACTION_ARCHIVE:
        game = &s_games[row.game_index];
        action_title = game->archived ? "Unarchive" : "Archive";
        action_subtitle = game->archived ? "Return to main list" : "Move to bottom";
        break;
      case BB_ROW_ACTION_DELETE:
        action_title = "Delete";
        action_subtitle = "Confirmation required";
        break;
      default:
        break;
    }

    graphics_context_set_fill_color(ctx, background);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    graphics_context_set_stroke_color(ctx, foreground);
    graphics_context_set_text_color(ctx, foreground);

    graphics_draw_line(ctx, GPoint(0, 0), GPoint(bounds.size.w, 0));
    if (rail_x >= 0 && rail_x < bounds.size.w) {
      graphics_draw_line(ctx, GPoint(rail_x, 5), GPoint(rail_x, bounds.size.h - 5));
    }
    graphics_draw_text(ctx, action_title, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                       GRect(text_x, 0, bounds.size.w - text_x - 2, 20),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    graphics_draw_text(ctx, action_subtitle, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(text_x, 19, bounds.size.w - text_x - 2, 16),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    return;
  }

  switch (row.type) {
    case BB_ROW_NEW_GAME:
      menu_cell_basic_draw(ctx, cell_layer, "New game", "Tap or hold select", NULL);
      break;
    case BB_ROW_EMPTY:
      menu_cell_basic_draw(ctx, cell_layer, "No saved games", "Start a new game", NULL);
      break;
    case BB_ROW_ARCHIVE_HEADER:
      menu_cell_basic_draw(ctx, cell_layer, "Archive", "Archived games", NULL);
      break;
    case BB_ROW_GAME:
      game = &s_games[row.game_index];
      prv_format_game_title(game, title, sizeof(title));
      prv_format_game_summary(game, subtitle, sizeof(subtitle));
      menu_cell_basic_draw(ctx, cell_layer, title, subtitle, NULL);
      break;
    case BB_ROW_ACTION_NAME:
    case BB_ROW_ACTION_ARCHIVE:
    case BB_ROW_ACTION_DELETE:
      break;
  }
}

static void prv_reveal_animation_callback(void *context) {
  int frame_count = s_reveal_animation_dismissing ? BB_REVEAL_DISMISS_FRAME_COUNT : BB_REVEAL_SHOW_FRAME_COUNT + 2;

  (void)context;
  s_reveal_animation_timer = NULL;
  s_reveal_animation_step += 1;

  if (s_reveal_animation_step >= frame_count) {
    if (s_reveal_animation_dismissing) {
      s_revealed_game_id = 0;
    }
    s_reveal_animation_game_id = 0;
    s_reveal_animation_dismissing = false;
    s_reveal_animation_step = 0;
    prv_reload_main_menu();
    return;
  }

  prv_reload_main_menu();
  s_reveal_animation_timer = app_timer_register(BB_REVEAL_ANIMATION_INTERVAL_MS, prv_reveal_animation_callback, NULL);
}

static void prv_stop_reveal_animation(void) {
  if (s_reveal_animation_timer) {
    app_timer_cancel(s_reveal_animation_timer);
    s_reveal_animation_timer = NULL;
  }
  s_reveal_animation_game_id = 0;
  s_reveal_animation_dismissing = false;
  s_reveal_animation_step = 0;
}

static void prv_reveal_game_actions(uint32_t game_id) {
  int game_row;

  if (!game_id) {
    return;
  }

  prv_stop_reveal_animation();
  s_revealed_game_id = game_id;
  s_reveal_animation_game_id = game_id;
  s_reveal_animation_dismissing = false;
  s_reveal_animation_step = 0;
  prv_reload_main_menu();
  game_row = prv_main_row_index_for_game(game_id);
  if (s_main_menu_layer && game_row >= 0) {
    menu_layer_set_selected_index(s_main_menu_layer, MenuIndex(0, (uint16_t)(game_row + 1)), MenuRowAlignCenter, true);
  }
  s_reveal_animation_timer = app_timer_register(BB_REVEAL_ANIMATION_INTERVAL_MS, prv_reveal_animation_callback, NULL);
}

static void prv_dismiss_game_actions(void) {
  if (!s_revealed_game_id) {
    return;
  }

  prv_stop_reveal_animation();
  s_reveal_animation_game_id = s_revealed_game_id;
  s_reveal_animation_dismissing = true;
  s_reveal_animation_step = 0;
  prv_reload_main_menu();
  s_reveal_animation_timer = app_timer_register(BB_REVEAL_ANIMATION_INTERVAL_MS, prv_reveal_animation_callback, NULL);
}

static void prv_reset_undo_for_game(uint32_t game_id) {
  if (s_undo_game_id != game_id) {
    s_undo_game_id = game_id;
    s_undo_count = 0;
  }
}

static void prv_push_undo_for_index(int game_index) {
  int index;

  if (game_index < 0 || game_index >= (int)s_game_count) {
    return;
  }

  prv_reset_undo_for_game(s_games[game_index].id);
  if (s_undo_count >= BB_UNDO_LIMIT) {
    for (index = 1; index < BB_UNDO_LIMIT; index += 1) {
      s_undo_stack[index - 1] = s_undo_stack[index];
    }
    s_undo_count = BB_UNDO_LIMIT - 1;
  }
  s_undo_stack[s_undo_count++] = s_games[game_index];
}

static bool prv_undo_selected_game(void) {
  int game_index = prv_find_game_index(s_selected_game_id);

  if (game_index < 0 || s_undo_game_id != s_selected_game_id || s_undo_count <= 0) {
    prv_set_status("Nothing to undo");
    return false;
  }

  s_games[game_index] = s_undo_stack[--s_undo_count];
  prv_save_games();
  prv_set_status("Undone");
  prv_reload_game_layer();
  prv_reload_main_menu();
  return true;
}

static uint8_t *prv_current_half_score(BasebbleGame *game) {
  return bb_game_current_half_score(game);
}

static void prv_increment_current_score(int delta) {
  int game_index = prv_find_game_index(s_selected_game_id);
  BasebbleGame *game;
  uint8_t *score;

  if (game_index < 0) {
    return;
  }
  game = &s_games[game_index];
  if (game->status != BB_GAME_ACTIVE) {
    return;
  }
  score = prv_current_half_score(game);
  if (!score) {
    return;
  }
  if (delta > 0 && *score >= BB_SCORE_CAP) {
    prv_set_status("Score cap reached");
    return;
  }
  if (delta < 0 && *score == 0) {
    prv_set_status("Already zero");
    return;
  }

  prv_push_undo_for_index(game_index);
  bb_game_increment_score(game, delta);
  prv_save_games();
  prv_reload_game_layer();
  prv_reload_main_menu();
}

static void prv_next_half_inning(void) {
  int game_index = prv_find_game_index(s_selected_game_id);
  BasebbleGame *game;

  if (game_index < 0) {
    return;
  }
  game = &s_games[game_index];
  if (game->status != BB_GAME_ACTIVE) {
    return;
  }

  if (game->half == BB_HALF_BOTTOM && game->inning >= BB_MAX_INNINGS) {
    prv_set_status("Max innings");
    return;
  }

  prv_push_undo_for_index(game_index);
  bb_game_next_half(game);
  prv_save_games();
  prv_reload_game_layer();
  prv_reload_main_menu();
}

static void prv_finish_selected_game(void) {
  int game_index = prv_find_game_index(s_selected_game_id);

  if (game_index < 0) {
    return;
  }

  prv_push_undo_for_index(game_index);
  s_games[game_index].status = BB_GAME_FINISHED;
  prv_save_games();
  prv_set_status("Game ended");
  prv_reload_main_menu();
}

static void prv_delete_game(uint32_t game_id) {
  int game_index = prv_find_game_index(game_id);
  size_t index;

  if (game_index < 0) {
    return;
  }

  for (index = (size_t)game_index + 1; index < s_game_count; index += 1) {
    s_games[index - 1] = s_games[index];
  }
  s_game_count -= 1;
  if (s_revealed_game_id == game_id) {
    prv_stop_reveal_animation();
    s_revealed_game_id = 0;
  }
  if (s_selected_game_id == game_id) {
    s_selected_game_id = 0;
  }
  if (s_undo_game_id == game_id) {
    s_undo_game_id = 0;
    s_undo_count = 0;
  }
  prv_save_games();
  prv_set_status("Game deleted");
  prv_reload_main_menu();
}

static void prv_toggle_archive_for_index(int game_index) {
  if (game_index < 0 || game_index >= (int)s_game_count) {
    return;
  }
  s_games[game_index].archived = s_games[game_index].archived ? 0 : 1;
  prv_stop_reveal_animation();
  s_revealed_game_id = 0;
  prv_save_games();
  prv_set_status(s_games[game_index].archived ? "Archived" : "Unarchived");
  prv_reload_main_menu();
}

static void prv_create_game(BasebbleSide side) {
  BasebbleGame game;

  if (s_game_count >= BB_MAX_GAMES) {
    prv_set_status("Storage full");
    return;
  }

  bb_game_init(&game, s_next_game_id++, (uint32_t)time(NULL), side, s_setup_name);
  if (s_next_game_id == 0) {
    s_next_game_id = 1;
  }

  s_games[s_game_count++] = game;
  s_selected_game_id = game.id;
  prv_stop_reveal_animation();
  s_revealed_game_id = 0;
  prv_reset_undo_for_game(game.id);
  prv_save_games();
  prv_set_status("Game started");
  prv_reload_main_menu();

  if (s_setup_window) {
    window_stack_pop(false);
  }
  prv_open_game(game.id);
}

static void prv_main_select_click(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  BasebbleMainRow row;
  BasebbleGame *game;

  (void)menu_layer;
  (void)context;

  if (!prv_main_row_for_index(cell_index->row, &row)) {
    return;
  }

  switch (row.type) {
    case BB_ROW_NEW_GAME:
      prv_open_setup();
      break;
    case BB_ROW_EMPTY:
    case BB_ROW_ARCHIVE_HEADER:
      break;
    case BB_ROW_GAME:
      game = &s_games[row.game_index];
      prv_stop_reveal_animation();
      s_revealed_game_id = 0;
      if (game->status == BB_GAME_FINISHED) {
        prv_open_finished_game(game->id);
      } else {
        prv_open_game(game->id);
      }
      prv_reload_main_menu();
      break;
    case BB_ROW_ACTION_NAME:
      prv_start_dictation(BB_DICTATION_GAME_NAME, s_games[row.game_index].id);
      break;
    case BB_ROW_ACTION_ARCHIVE:
      prv_toggle_archive_for_index(row.game_index);
      break;
    case BB_ROW_ACTION_DELETE:
      prv_open_confirm(BB_CONFIRM_DELETE_GAME, s_games[row.game_index].id);
      break;
  }
}

static void prv_main_select_long_click(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  BasebbleMainRow row;

  (void)menu_layer;
  (void)context;

  if (!prv_main_row_for_index(cell_index->row, &row)) {
    return;
  }

  if (row.type == BB_ROW_NEW_GAME) {
    prv_open_setup();
  } else if (row.type == BB_ROW_GAME) {
    prv_reveal_game_actions(s_games[row.game_index].id);
  }
}

static uint16_t prv_setup_num_rows(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  (void)section_index;
  (void)context;
  return s_setup_name[0] ? 4 : 3;
}

static void prv_setup_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *context) {
  (void)context;

  switch (cell_index->row) {
    case 0:
      menu_cell_basic_draw(ctx, cell_layer, "Start as Home", "Create active game", NULL);
      break;
    case 1:
      menu_cell_basic_draw(ctx, cell_layer, "Start as Away", "Create active game", NULL);
      break;
    case 2:
      menu_cell_basic_draw(ctx, cell_layer, "Name game", s_setup_name[0] ? s_setup_name : "Dictation optional", NULL);
      break;
    case 3:
      menu_cell_basic_draw(ctx, cell_layer, "Clear name", "Leave unnamed", NULL);
      break;
  }
}

static void prv_setup_select_click(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)menu_layer;
  (void)context;

  switch (cell_index->row) {
    case 0:
      s_setup_side = BB_SIDE_HOME;
      prv_create_game(BB_SIDE_HOME);
      break;
    case 1:
      s_setup_side = BB_SIDE_AWAY;
      prv_create_game(BB_SIDE_AWAY);
      break;
    case 2:
      prv_start_dictation(BB_DICTATION_SETUP_NAME, 0);
      break;
    case 3:
      s_setup_name[0] = '\0';
      prv_reload_setup_menu();
      break;
  }
}

static void prv_reload_main_menu(void) {
  if (s_main_status_layer) {
    text_layer_set_text(s_main_status_layer, s_status);
  }
  if (s_main_menu_layer) {
    menu_layer_reload_data(s_main_menu_layer);
  }
}

static void prv_reload_setup_menu(void) {
  if (s_setup_menu_layer) {
    menu_layer_reload_data(s_setup_menu_layer);
  }
}

static void prv_reload_game_layer(void) {
  if (s_game_layer) {
    layer_mark_dirty(s_game_layer);
  }
}

static bool prv_use_round_layout(void) {
#if defined(PBL_ROUND)
  return true;
#else
  return false;
#endif
}

static GRect prv_game_button_rect(BasebbleGameButton button, GRect bounds) {
  if (prv_use_round_layout()) {
    switch (button) {
      case BB_GAME_BUTTON_MINUS:
        return GRect(bounds.size.w - 62, bounds.size.h - 88, 36, 30);
      case BB_GAME_BUTTON_NEXT:
        return GRect(bounds.size.w - 70, (bounds.size.h - 30) / 2, 62, 30);
      case BB_GAME_BUTTON_PLUS:
        return GRect(bounds.size.w - 62, 54, 36, 30);
      case BB_GAME_BUTTON_UNDO:
        return GRect(28, 54, 48, 28);
      case BB_GAME_BUTTON_END:
        return GRect(28, bounds.size.h - 86, 48, 30);
    }
  }

  switch (button) {
    case BB_GAME_BUTTON_MINUS:
      return GRect(bounds.size.w - 40, bounds.size.h - 58, 36, 30);
    case BB_GAME_BUTTON_NEXT:
      return GRect(bounds.size.w - 56, (bounds.size.h - 30) / 2, 52, 30);
    case BB_GAME_BUTTON_PLUS:
      return GRect(bounds.size.w - 40, 26, 36, 30);
    case BB_GAME_BUTTON_UNDO:
      return GRect(4, 8, 50, 28);
    case BB_GAME_BUTTON_END:
      return GRect(4, bounds.size.h - 36, 50, 30);
  }
  return GRectZero;
}

static void prv_draw_button(GContext *ctx, GRect rect, const char *label) {
  GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_rect(ctx, rect);
  rect.origin.y -= 1;
  graphics_draw_text(ctx, label, font, rect, GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}

static void prv_game_layer_update(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  int game_index = prv_find_game_index(s_selected_game_id);
  BasebbleGame *game = game_index >= 0 ? &s_games[game_index] : NULL;
  char title[BB_NAME_LENGTH + 16];
  char line[64];
  char current_team[16];
  int away_total;
  int home_total;
  GFont title_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  GFont score_font = fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD);
  GFont body_font = fonts_get_system_font(FONT_KEY_GOTHIC_18);
  GRect center = prv_use_round_layout() ? GRect(76, 56, bounds.size.w - 152, 116) :
                                          GRect(42, 46, bounds.size.w - 84, 116);

  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorBlack);

  if (!game) {
    graphics_draw_text(ctx, "Game not found", body_font, bounds, GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    return;
  }

  prv_format_game_title(game, title, sizeof(title));
  graphics_draw_text(ctx, title, title_font, GRect(center.origin.x, center.origin.y, center.size.w, 20),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  snprintf(line, sizeof(line), "%s %d", game->half == BB_HALF_TOP ? "Top" : "Bottom", game->inning);
  graphics_draw_text(ctx, line, body_font, GRect(center.origin.x, center.origin.y + 24, center.size.w, 24),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  away_total = prv_game_total(game->away);
  home_total = prv_game_total(game->home);
  snprintf(line, sizeof(line), "A %d   H %d", away_total, home_total);
  graphics_draw_text(ctx, line, score_font, GRect(center.origin.x, center.origin.y + 48, center.size.w, 34),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  prv_copy_string(current_team, sizeof(current_team), game->half == BB_HALF_TOP ? "Away" : "Home");
  snprintf(line, sizeof(line), "Scoring %s", current_team);
  graphics_draw_text(ctx, line, fonts_get_system_font(FONT_KEY_GOTHIC_14), GRect(center.origin.x, center.origin.y + 84, center.size.w, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  snprintf(line, sizeof(line), "You: %s", game->side == BB_SIDE_HOME ? "Home" : "Away");
  graphics_draw_text(ctx, line, fonts_get_system_font(FONT_KEY_GOTHIC_14), GRect(center.origin.x, center.origin.y + 100, center.size.w, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  prv_draw_button(ctx, prv_game_button_rect(BB_GAME_BUTTON_MINUS, bounds), "-");
  prv_draw_button(ctx, prv_game_button_rect(BB_GAME_BUTTON_NEXT, bounds), "Next");
  prv_draw_button(ctx, prv_game_button_rect(BB_GAME_BUTTON_PLUS, bounds), "+");
  prv_draw_button(ctx, prv_game_button_rect(BB_GAME_BUTTON_UNDO, bounds), "Undo");
  prv_draw_button(ctx, prv_game_button_rect(BB_GAME_BUTTON_END, bounds), "End");
}

static void prv_game_up_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  prv_increment_current_score(1);
}

static void prv_game_down_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  prv_increment_current_score(-1);
}

static void prv_game_select_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  prv_next_half_inning();
}

static void prv_game_select_long_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  prv_undo_selected_game();
}

static void prv_game_down_long_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  prv_open_confirm(BB_CONFIRM_END_GAME, s_selected_game_id);
}

static void prv_game_click_config_provider(void *context) {
  (void)context;
  window_single_click_subscribe(BUTTON_ID_UP, prv_game_up_click);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_game_down_click);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_game_select_click);
  window_long_click_subscribe(BUTTON_ID_SELECT, 500, prv_game_select_long_click, NULL);
  window_long_click_subscribe(BUTTON_ID_DOWN, 500, prv_game_down_long_click, NULL);
}

static void prv_game_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  s_game_layer = layer_create(bounds);
  layer_set_update_proc(s_game_layer, prv_game_layer_update);
  layer_add_child(root, s_game_layer);
}

static void prv_game_window_unload(Window *window) {
  (void)window;
  layer_destroy(s_game_layer);
  s_game_layer = NULL;
}

static int prv_finished_content_height(const BasebbleGame *game, int viewport_height) {
  int last_inning = prv_last_inning_for_game(game);
  int table_y = prv_use_round_layout() ? 82 : 66;
  int content_height = table_y + ((last_inning + 1) * 18) + 8;
  return content_height < viewport_height ? viewport_height : content_height;
}

static void prv_draw_table_cell(GContext *ctx, GRect rect, GFont font, const char *text, GTextAlignment alignment) {
  rect.origin.y -= 1;
  graphics_draw_text(ctx, text, font, rect, GTextOverflowModeTrailingEllipsis, alignment, NULL);
}

static void prv_finished_table_update(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  int game_index = prv_find_game_index(s_selected_game_id);
  BasebbleGame *game = game_index >= 0 ? &s_games[game_index] : NULL;
  char title[BB_NAME_LENGTH + 16];
  char created[40];
  char value[16];
  int away_total;
  int home_total;
  int last_inning;
  int title_y = prv_use_round_layout() ? 20 : 2;
  int created_y = title_y + 18;
  int final_y = created_y + 18;
  int table_x = prv_use_round_layout() ? 12 : 4;
  int table_y = prv_use_round_layout() ? 82 : 66;
  int table_w = bounds.size.w - (table_x * 2);
  int row_h = 18;
  int inning_w = 62;
  int score_w = (table_w - inning_w) / 2;
  int home_x = table_x + inning_w + score_w;
  int row;
  GFont title_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  GFont small_font = fonts_get_system_font(FONT_KEY_GOTHIC_14);
  GFont header_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);

  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_context_set_stroke_color(ctx, GColorBlack);

  if (!game) {
    graphics_draw_text(ctx, "Game not found", small_font, bounds, GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    return;
  }

  prv_format_game_title(game, title, sizeof(title));
  prv_format_date(game->created_at, created, sizeof(created), true);
  away_total = prv_game_total(game->away);
  home_total = prv_game_total(game->home);
  last_inning = prv_last_inning_for_game(game);

  graphics_draw_text(ctx, title, title_font, GRect(table_x, title_y, table_w, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, created, small_font, GRect(table_x, created_y, table_w, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  snprintf(value, sizeof(value), "Final A%d H%d", away_total, home_total);
  graphics_draw_text(ctx, value, header_font, GRect(table_x, final_y, table_w, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  graphics_draw_rect(ctx, GRect(table_x, table_y, table_w, (last_inning + 1) * row_h));
  graphics_draw_line(ctx, GPoint(table_x + inning_w, table_y), GPoint(table_x + inning_w, table_y + (last_inning + 1) * row_h));
  graphics_draw_line(ctx, GPoint(home_x, table_y), GPoint(home_x, table_y + (last_inning + 1) * row_h));

  for (row = 1; row <= last_inning + 1; row += 1) {
    int y = table_y + (row * row_h);
    graphics_draw_line(ctx, GPoint(table_x, y), GPoint(table_x + table_w, y));
  }

  prv_draw_table_cell(ctx, GRect(table_x, table_y, inning_w, row_h), header_font, "Inning", GTextAlignmentCenter);
  prv_draw_table_cell(ctx, GRect(table_x + inning_w, table_y, score_w, row_h), header_font, "Away", GTextAlignmentCenter);
  prv_draw_table_cell(ctx, GRect(home_x, table_y, table_w - inning_w - score_w, row_h), header_font, "Home", GTextAlignmentCenter);

  for (row = 0; row < last_inning; row += 1) {
    int y = table_y + ((row + 1) * row_h);
    snprintf(value, sizeof(value), "%d", row + 1);
    prv_draw_table_cell(ctx, GRect(table_x, y, inning_w, row_h), small_font, value, GTextAlignmentCenter);
    snprintf(value, sizeof(value), "%d", game->away[row]);
    prv_draw_table_cell(ctx, GRect(table_x + inning_w, y, score_w, row_h), small_font, value, GTextAlignmentCenter);
    snprintf(value, sizeof(value), "%d", game->home[row]);
    prv_draw_table_cell(ctx, GRect(home_x, y, table_w - inning_w - score_w, row_h), small_font, value, GTextAlignmentCenter);
  }
}

static void prv_scroll_finished_by(int dy) {
  Layer *scroll_layer;
  GRect bounds;
  GSize content_size;
  GPoint offset;
  int min_y;
  int next_y;

  if (!s_finished_scroll_layer) {
    return;
  }

  scroll_layer = scroll_layer_get_layer(s_finished_scroll_layer);
  bounds = layer_get_bounds(scroll_layer);
  content_size = scroll_layer_get_content_size(s_finished_scroll_layer);
  min_y = bounds.size.h - content_size.h;
  if (min_y > 0) {
    min_y = 0;
  }

  offset = scroll_layer_get_content_offset(s_finished_scroll_layer);
  next_y = offset.y + dy;
  if (next_y > 0) {
    next_y = 0;
  }
  if (next_y < min_y) {
    next_y = min_y;
  }
  scroll_layer_set_content_offset(s_finished_scroll_layer, GPoint(0, next_y), false);
}

static void prv_finished_up_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  prv_scroll_finished_by(42);
}

static void prv_finished_down_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  prv_scroll_finished_by(-42);
}

static void prv_finished_select_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  window_stack_pop(true);
}

static void prv_finished_click_config_provider(void *context) {
  (void)context;
  window_single_click_subscribe(BUTTON_ID_UP, prv_finished_up_click);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_finished_down_click);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_finished_select_click);
}

static void prv_finished_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  int game_index = prv_find_game_index(s_selected_game_id);
  BasebbleGame *game = game_index >= 0 ? &s_games[game_index] : NULL;
  int content_height = prv_finished_content_height(game, bounds.size.h);

  s_finished_scroll_layer = scroll_layer_create(bounds);
  scroll_layer_set_shadow_hidden(s_finished_scroll_layer, true);
  scroll_layer_set_callbacks(s_finished_scroll_layer, (ScrollLayerCallbacks) {
    .click_config_provider = prv_finished_click_config_provider,
  });
  scroll_layer_set_click_config_onto_window(s_finished_scroll_layer, window);
  layer_add_child(root, scroll_layer_get_layer(s_finished_scroll_layer));
  scroll_layer_set_content_size(s_finished_scroll_layer, GSize(bounds.size.w, content_height));

  s_finished_table_layer = layer_create(GRect(0, 0, bounds.size.w, content_height));
  layer_set_update_proc(s_finished_table_layer, prv_finished_table_update);
  scroll_layer_add_child(s_finished_scroll_layer, s_finished_table_layer);
}

static void prv_finished_window_unload(Window *window) {
  (void)window;
  layer_destroy(s_finished_table_layer);
  scroll_layer_destroy(s_finished_scroll_layer);
  s_finished_table_layer = NULL;
  s_finished_scroll_layer = NULL;
}

static uint16_t prv_confirm_num_rows(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  (void)section_index;
  (void)context;
  return 2;
}

static void prv_confirm_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *context) {
  (void)context;
  if (cell_index->row == 0) {
    if (s_confirm_action == BB_CONFIRM_END_GAME) {
      menu_cell_basic_draw(ctx, cell_layer, "End game", "Show final summary", NULL);
    } else {
      menu_cell_basic_draw(ctx, cell_layer, "Delete game", "Permanent", NULL);
    }
  } else {
    menu_cell_basic_draw(ctx, cell_layer, "Cancel", "Go back", NULL);
  }
}

static void prv_confirm_select_click(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  uint32_t game_id = s_selected_game_id;

  (void)menu_layer;
  (void)context;

  if (cell_index->row != 0) {
    window_stack_pop(true);
    return;
  }

  if (s_confirm_action == BB_CONFIRM_END_GAME) {
    prv_finish_selected_game();
    game_id = s_selected_game_id;
    window_stack_pop(false);
    if (s_game_window) {
      window_stack_remove(s_game_window, false);
    }
    prv_open_finished_game(game_id);
  } else if (s_confirm_action == BB_CONFIRM_DELETE_GAME) {
    game_id = s_selected_game_id;
    window_stack_pop(false);
    prv_delete_game(game_id);
  }
}

static void prv_confirm_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);

  s_confirm_menu_layer = menu_layer_create(bounds);
  menu_layer_set_callbacks(s_confirm_menu_layer, NULL, (MenuLayerCallbacks) {
    .get_num_sections = prv_one_section,
    .get_num_rows = prv_confirm_num_rows,
    .get_cell_height = prv_menu_cell_height,
    .get_header_height = prv_zero_header,
    .draw_row = prv_confirm_draw_row,
    .select_click = prv_confirm_select_click,
  });
  menu_layer_set_click_config_onto_window(s_confirm_menu_layer, window);
  layer_add_child(root, menu_layer_get_layer(s_confirm_menu_layer));
}

static void prv_confirm_window_unload(Window *window) {
  (void)window;
  menu_layer_destroy(s_confirm_menu_layer);
  s_confirm_menu_layer = NULL;
  s_confirm_action = BB_CONFIRM_NONE;
}

static void prv_main_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  GRect status_frame = GRect(0, bounds.size.h - 20, bounds.size.w, 20);
  GRect menu_frame = GRect(0, 0, bounds.size.w, bounds.size.h - 20);

  s_main_menu_layer = menu_layer_create(menu_frame);
  menu_layer_set_callbacks(s_main_menu_layer, NULL, (MenuLayerCallbacks) {
    .get_num_sections = prv_one_section,
    .get_num_rows = prv_main_num_rows,
    .get_cell_height = prv_menu_cell_height,
    .get_header_height = prv_zero_header,
    .draw_row = prv_main_draw_row,
    .select_click = prv_main_select_click,
    .select_long_click = prv_main_select_long_click,
  });
  menu_layer_set_click_config_onto_window(s_main_menu_layer, window);
  layer_add_child(root, menu_layer_get_layer(s_main_menu_layer));

  s_main_status_layer = text_layer_create(status_frame);
  text_layer_set_font(s_main_status_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14));
  text_layer_set_text_alignment(s_main_status_layer, GTextAlignmentCenter);
  text_layer_set_text(s_main_status_layer, s_status);
  layer_add_child(root, text_layer_get_layer(s_main_status_layer));
}

static void prv_main_window_unload(Window *window) {
  (void)window;
  menu_layer_destroy(s_main_menu_layer);
  text_layer_destroy(s_main_status_layer);
  s_main_menu_layer = NULL;
  s_main_status_layer = NULL;
}

static void prv_setup_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);

  s_setup_menu_layer = menu_layer_create(bounds);
  menu_layer_set_callbacks(s_setup_menu_layer, NULL, (MenuLayerCallbacks) {
    .get_num_sections = prv_one_section,
    .get_num_rows = prv_setup_num_rows,
    .get_cell_height = prv_menu_cell_height,
    .get_header_height = prv_zero_header,
    .draw_row = prv_setup_draw_row,
    .select_click = prv_setup_select_click,
  });
  menu_layer_set_click_config_onto_window(s_setup_menu_layer, window);
  layer_add_child(root, menu_layer_get_layer(s_setup_menu_layer));
}

static void prv_setup_window_unload(Window *window) {
  (void)window;
  menu_layer_destroy(s_setup_menu_layer);
  s_setup_menu_layer = NULL;
}

static void prv_open_setup(void) {
  s_setup_name[0] = '\0';
  s_setup_side = BB_SIDE_HOME;

  if (!s_setup_window) {
    s_setup_window = window_create();
    window_set_window_handlers(s_setup_window, (WindowHandlers) {
      .load = prv_setup_window_load,
      .unload = prv_setup_window_unload,
    });
  }
  window_stack_push(s_setup_window, true);
}

static void prv_open_game(uint32_t game_id) {
  s_selected_game_id = game_id;
  prv_reset_undo_for_game(game_id);

  if (!s_game_window) {
    s_game_window = window_create();
    window_set_click_config_provider(s_game_window, prv_game_click_config_provider);
    window_set_window_handlers(s_game_window, (WindowHandlers) {
      .load = prv_game_window_load,
      .unload = prv_game_window_unload,
    });
  }
  window_stack_push(s_game_window, true);
}

static void prv_open_finished_game(uint32_t game_id) {
  s_selected_game_id = game_id;

  if (!s_finished_window) {
    s_finished_window = window_create();
    window_set_window_handlers(s_finished_window, (WindowHandlers) {
      .load = prv_finished_window_load,
      .unload = prv_finished_window_unload,
    });
  }
  window_stack_push(s_finished_window, true);
}

static void prv_open_confirm(BasebbleConfirmAction action, uint32_t game_id) {
  s_confirm_action = action;
  s_selected_game_id = game_id;

  if (!s_confirm_window) {
    s_confirm_window = window_create();
    window_set_window_handlers(s_confirm_window, (WindowHandlers) {
      .load = prv_confirm_window_load,
      .unload = prv_confirm_window_unload,
    });
  }
  window_stack_push(s_confirm_window, true);
}

#if defined(PBL_MICROPHONE)
static const char *prv_dictation_status_text(DictationSessionStatus status) {
  switch (status) {
    case DictationSessionStatusFailureTranscriptionRejected:
      return "Dictation canceled";
    case DictationSessionStatusFailureNoSpeechDetected:
      return "No speech detected";
    case DictationSessionStatusFailureConnectivityError:
      return "Voice link failed";
    case DictationSessionStatusFailureDisabled:
      return "Voice disabled";
    default:
      return "Voice failed";
  }
}

static void prv_dictation_callback(DictationSession *session, DictationSessionStatus status, char *transcription,
                                   void *context) {
  char clean[BB_NAME_LENGTH];
  int game_index;

  (void)session;
  (void)context;

  if (status != DictationSessionStatusSuccess || !transcription || !transcription[0]) {
    prv_set_status(prv_dictation_status_text(status));
    s_dictation_target = BB_DICTATION_NONE;
    return;
  }

  prv_clean_name(clean, sizeof(clean), transcription);
  if (!clean[0]) {
    prv_set_status("Name unchanged");
    s_dictation_target = BB_DICTATION_NONE;
    return;
  }

  if (s_dictation_target == BB_DICTATION_SETUP_NAME) {
    prv_copy_string(s_setup_name, sizeof(s_setup_name), clean);
    prv_reload_setup_menu();
    prv_set_status("Name set");
  } else if (s_dictation_target == BB_DICTATION_GAME_NAME) {
    game_index = prv_find_game_index(s_dictation_game_id);
    if (game_index >= 0) {
      if (s_games[game_index].status == BB_GAME_ACTIVE) {
        prv_push_undo_for_index(game_index);
      }
      prv_copy_string(s_games[game_index].name, sizeof(s_games[game_index].name), clean);
      prv_save_games();
      prv_reload_main_menu();
      prv_reload_game_layer();
      prv_set_status("Name set");
    }
  }

  s_dictation_target = BB_DICTATION_NONE;
  s_dictation_game_id = 0;
}
#endif

static void prv_start_dictation(BasebbleDictationTarget target, uint32_t game_id) {
#if defined(PBL_MICROPHONE)
  s_dictation_target = target;
  s_dictation_game_id = game_id;
  prv_set_status("Listening...");
  if (!s_dictation_session ||
      dictation_session_start(s_dictation_session) != DictationSessionStatusSuccess) {
    prv_set_status("Voice unavailable");
    s_dictation_target = BB_DICTATION_NONE;
    s_dictation_game_id = 0;
  }
#else
  (void)target;
  (void)game_id;
  prv_set_status("No microphone");
#endif
}

static bool prv_menu_index_from_touch(MenuLayer *menu_layer, int x, int y, MenuIndex *index) {
  Layer *menu_layer_root;
  ScrollLayer *menu_scroll_layer;
  GRect menu_frame;
  GPoint offset;
  int content_y;
  int row;
  uint16_t row_count;

  if (!menu_layer || !index) {
    return false;
  }

  menu_layer_root = menu_layer_get_layer(menu_layer);
  menu_frame = layer_get_frame(menu_layer_root);
  if (!grect_contains_point(&menu_frame, &(GPoint){x, y})) {
    return false;
  }

  menu_scroll_layer = menu_layer_get_scroll_layer(menu_layer);
  offset = scroll_layer_get_content_offset(menu_scroll_layer);
  content_y = y - menu_frame.origin.y - offset.y;
  if (content_y < 0) {
    return false;
  }

  row_count = menu_layer == s_main_menu_layer ? prv_main_num_rows(menu_layer, 0, NULL) :
              menu_layer == s_setup_menu_layer ? prv_setup_num_rows(menu_layer, 0, NULL) :
              prv_confirm_num_rows(menu_layer, 0, NULL);

  if (menu_layer == s_main_menu_layer) {
    int top = 0;
    uint16_t candidate_row;
    for (candidate_row = 0; candidate_row < row_count; candidate_row += 1) {
      MenuIndex candidate = MenuIndex(0, candidate_row);
      int height = prv_menu_cell_height(menu_layer, &candidate, NULL);
      if (content_y < top + height) {
        index->section = 0;
        index->row = candidate_row;
        return true;
      }
      top += height;
    }
    return false;
  }

  row = content_y / BB_MENU_ROW_HEIGHT;
  if (row < 0 || row >= row_count) {
    return false;
  }

  index->section = 0;
  index->row = (uint16_t)row;
  return true;
}

static void prv_handle_menu_tap(MenuLayer *menu_layer, int x, int y) {
  MenuIndex index;

  if (!prv_menu_index_from_touch(menu_layer, x, y, &index)) {
    return;
  }

  menu_layer_set_selected_index(menu_layer, index, MenuRowAlignCenter, false);
  if (menu_layer == s_main_menu_layer) {
    prv_main_select_click(menu_layer, &index, NULL);
  } else if (menu_layer == s_setup_menu_layer) {
    prv_setup_select_click(menu_layer, &index, NULL);
  } else if (menu_layer == s_confirm_menu_layer) {
    prv_confirm_select_click(menu_layer, &index, NULL);
  }
}

static void prv_handle_main_swipe_left(int x, int y) {
  MenuIndex index;
  BasebbleMainRow row;

  if (!prv_menu_index_from_touch(s_main_menu_layer, x, y, &index)) {
    return;
  }
  if (!prv_main_row_for_index(index.row, &row) || row.type != BB_ROW_GAME) {
    return;
  }

  prv_reveal_game_actions(s_games[row.game_index].id);
}

static void prv_handle_game_tap(int x, int y) {
  Layer *root;
  GRect bounds;
  GRect rect;
  GPoint point = GPoint(x, y);

  if (!s_game_layer) {
    return;
  }

  root = s_game_layer;
  bounds = layer_get_bounds(root);
  rect = prv_game_button_rect(BB_GAME_BUTTON_MINUS, bounds);
  if (grect_contains_point(&rect, &point)) {
    prv_increment_current_score(-1);
    return;
  }
  rect = prv_game_button_rect(BB_GAME_BUTTON_NEXT, bounds);
  if (grect_contains_point(&rect, &point)) {
    prv_next_half_inning();
    return;
  }
  rect = prv_game_button_rect(BB_GAME_BUTTON_PLUS, bounds);
  if (grect_contains_point(&rect, &point)) {
    prv_increment_current_score(1);
    return;
  }
  rect = prv_game_button_rect(BB_GAME_BUTTON_UNDO, bounds);
  if (grect_contains_point(&rect, &point)) {
    prv_undo_selected_game();
    return;
  }
  rect = prv_game_button_rect(BB_GAME_BUTTON_END, bounds);
  if (grect_contains_point(&rect, &point)) {
    prv_open_confirm(BB_CONFIRM_END_GAME, s_selected_game_id);
  }
}

static void prv_touch_handler(const TouchEvent *event, void *context) {
  int dx;
  int dy;

  (void)context;

  if (!event) {
    return;
  }

  switch (event->type) {
    case TouchEvent_Touchdown:
      s_touch_down = true;
      s_touch_dragged = false;
      s_touch_down_x = event->x;
      s_touch_down_y = event->y;
      s_touch_last_y = event->y;
      break;

    case TouchEvent_PositionUpdate:
      if (!s_touch_down) {
        break;
      }
      if (prv_iabs(event->x - s_touch_down_x) > BB_TOUCH_TAP_MAX_PX ||
          prv_iabs(event->y - s_touch_down_y) > BB_TOUCH_TAP_MAX_PX) {
        s_touch_dragged = true;
      }
      if (s_finished_scroll_layer) {
        dy = event->y - s_touch_last_y;
        if (dy != 0) {
          prv_scroll_finished_by(dy);
        }
      }
      s_touch_last_y = event->y;
      break;

    case TouchEvent_Liftoff:
      if (!s_touch_down) {
        break;
      }
      s_touch_down = false;
      dx = event->x - s_touch_down_x;
      dy = event->y - s_touch_down_y;

      if (s_confirm_menu_layer) {
        if (prv_iabs(dx) > BB_TOUCH_SWIPE_MIN_PX && prv_iabs(dx) > prv_iabs(dy) && dx > 0) {
          window_stack_pop(true);
        } else if (prv_iabs(dy) > BB_TOUCH_SWIPE_MIN_PX && prv_iabs(dy) > prv_iabs(dx)) {
          menu_layer_set_selected_next(s_confirm_menu_layer, dy > 0, MenuRowAlignCenter, true);
        } else if (!s_touch_dragged) {
          prv_handle_menu_tap(s_confirm_menu_layer, s_touch_down_x, s_touch_down_y);
        }
        break;
      }

      if (s_finished_scroll_layer) {
        if (prv_iabs(dx) > BB_TOUCH_SWIPE_MIN_PX && prv_iabs(dx) > prv_iabs(dy) && dx > 0) {
          window_stack_pop(true);
        } else if (!s_touch_dragged && prv_iabs(dy) > BB_TOUCH_SWIPE_MIN_PX) {
          prv_scroll_finished_by(dy);
        }
        break;
      }

      if (s_game_layer) {
        if (prv_iabs(dx) > BB_TOUCH_SWIPE_MIN_PX && prv_iabs(dx) > prv_iabs(dy) && dx > 0) {
          window_stack_pop(true);
        } else if (!s_touch_dragged) {
          prv_handle_game_tap(s_touch_down_x, s_touch_down_y);
        }
        break;
      }

      if (s_setup_menu_layer) {
        if (prv_iabs(dx) > BB_TOUCH_SWIPE_MIN_PX && prv_iabs(dx) > prv_iabs(dy) && dx > 0) {
          window_stack_pop(true);
        } else if (prv_iabs(dy) > BB_TOUCH_SWIPE_MIN_PX && prv_iabs(dy) > prv_iabs(dx)) {
          menu_layer_set_selected_next(s_setup_menu_layer, dy > 0, MenuRowAlignCenter, true);
        } else if (!s_touch_dragged) {
          prv_handle_menu_tap(s_setup_menu_layer, s_touch_down_x, s_touch_down_y);
        }
        break;
      }

      if (s_main_menu_layer) {
        if (prv_iabs(dx) > BB_TOUCH_SWIPE_MIN_PX && prv_iabs(dx) > prv_iabs(dy) && dx < 0) {
          prv_handle_main_swipe_left(s_touch_down_x, s_touch_down_y);
        } else if (prv_iabs(dx) > BB_TOUCH_SWIPE_MIN_PX && prv_iabs(dx) > prv_iabs(dy) && dx > 0) {
          prv_dismiss_game_actions();
        } else if (prv_iabs(dy) > BB_TOUCH_SWIPE_MIN_PX && prv_iabs(dy) > prv_iabs(dx)) {
          menu_layer_set_selected_next(s_main_menu_layer, dy > 0, MenuRowAlignCenter, true);
        } else if (!s_touch_dragged) {
          prv_handle_menu_tap(s_main_menu_layer, s_touch_down_x, s_touch_down_y);
        }
      }
      break;

    default:
      break;
  }
}

static void prv_subscribe_touch(void) {
  if (s_touch_subscribed) {
    return;
  }
  touch_service_subscribe(prv_touch_handler, NULL);
  s_touch_subscribed = true;
}

static void prv_unsubscribe_touch(void) {
  if (!s_touch_subscribed) {
    return;
  }
  touch_service_unsubscribe();
  s_touch_subscribed = false;
  s_touch_down = false;
  s_touch_dragged = false;
}

static void prv_init(void) {
  prv_load_games();

  app_message_open(256, 256);

#if defined(PBL_MICROPHONE)
  s_dictation_session = dictation_session_create(BB_NAME_LENGTH, prv_dictation_callback, NULL);
  if (s_dictation_session) {
    dictation_session_enable_confirmation(s_dictation_session, false);
  }
#endif

  s_main_window = window_create();
  window_set_window_handlers(s_main_window, (WindowHandlers) {
    .load = prv_main_window_load,
    .unload = prv_main_window_unload,
  });
  window_stack_push(s_main_window, true);

  prv_subscribe_touch();
  prv_send_phone_message(BB_MSG_WATCH_READY, "");
}

static void prv_deinit(void) {
  prv_unsubscribe_touch();
  prv_stop_reveal_animation();

#if defined(PBL_MICROPHONE)
  if (s_dictation_session) {
    dictation_session_destroy(s_dictation_session);
    s_dictation_session = NULL;
  }
#endif

  if (s_confirm_window) {
    window_destroy(s_confirm_window);
    s_confirm_window = NULL;
  }
  if (s_finished_window) {
    window_destroy(s_finished_window);
    s_finished_window = NULL;
  }
  if (s_game_window) {
    window_destroy(s_game_window);
    s_game_window = NULL;
  }
  if (s_setup_window) {
    window_destroy(s_setup_window);
    s_setup_window = NULL;
  }
  if (s_main_window) {
    window_destroy(s_main_window);
    s_main_window = NULL;
  }
}

int main(void) {
  prv_init();
  app_event_loop();
  prv_deinit();
}

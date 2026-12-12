/* ingame_config.c: PC-only. Connects the game's native Option (Menu_UpdateOptions) and Key Config
   (Menu_UpdateButtonConfig) screens in ui/menu_screens.c to port/sdk/controls.c and
   port/overlay/ingame_config_view.cpp. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "core/state.h"
#include "input/pad.h"
#include "item/item.h"
#include "player/player.h"
#include "ui/link.h"
#include "ui/menu.h"
#include "ui/menu_draw.h"
#include "port/automap.h"
#include "port/controls.h"
#include "port/host.h"
#include "port/ingame_config.h"
#include "port/platform.h"
#include "port/settings.h"
#include "port/bestiary.h"
#include "port/equip_ui.h"
#include "port/quick_slots.h"

extern u16 forward_button;
extern u16 back_button;
extern u16 turn_left_button;
extern u16 turn_right_button;
extern u16 step_left_button;
extern u16 step_right_button;
extern u16 attack_button;
extern u16 magic_button;
extern u16 action_button;
extern u16 look_down_button;
extern u16 look_up_button;
extern u16 menu_button;

extern u8 game_options[0x10];
extern u16 menu_buttons;
extern u32 option_part_count, main_part_count, system_part_count;
extern SpritePacket *option_parts, *main_parts, *system_parts;
extern u16 menu_word_glyphs[2580];
extern u16 menu_word_starts[268];

extern s32 menu_run_step;
extern s32 menu_step;
extern s8 menu_mode;
extern s8 menu_input_enabled;
extern void *menu_screen_handler;
extern s8 main_menu_line;
extern s8 main_menu_state;
extern s32 system_menu_line;
extern s8 system_screen_state;
extern s32 quit_choice;
extern MenuScreenState card_screen_state;
extern u8 card_save_mask;
extern void *save_list_opener;
extern s32 save_screen_run_step;
extern int save_screen_step;
extern int (*save_screen_handler)();
extern char D_005CE0E0[];
extern s8 use_item_state;
extern s8 cast_spell_state;
extern s8 key_items_state;
extern s8 visible_item_state;
extern s8 recollection_state;
extern s8 recollection_cursor;
extern MenuItem *item_list_cursor[4];
extern MenuItem *item_list_top[4];
extern MenuItem *item_list_page_mark[4];
extern MenuItem *owned_list_current[];
extern MenuItem *owned_list_top[];
extern MenuItem *owned_list_page_mark[];
extern MenuItem *owned_list_first;
extern MenuItem *owned_list_last_page;
extern s32 owned_list_count;
extern LevelDef item_name_defs[380];
extern LinkNode model_load_shown;
extern LinkNode model_load_up;
extern LinkNode model_load_down;
extern LinkNode model_load_left;
extern LinkNode model_load_right;
extern DetailPanelFlags detail_panel_flags;
extern s32 trade_run_step;
extern s8 trade_screen_state;
extern HandlerContext trade_context;
extern s32 smith_run_step;
extern s8 smith_screen_state;
extern s8 smith_choices_active;
extern HandlerContext smith_context;
extern s8 modal_input_locked;
extern s8 equip_state;
extern u8 recollection_flags[50][8];
extern u8 recollection_pages[50];
extern s32 recollection_page;
extern s8 recollection_top;
extern MenuItem *castable_spell_cursor[];
extern MenuItem *castable_spell_top[];
extern MenuItem *castable_spell_page_mark[];
extern MenuItem *trade_stock_list_top[4];
extern MenuItem *trade_stock_list_page_mark[4];
extern MenuItem *trade_stock_list_cursor[4];
extern u8 trade_panel_shown;
extern MenuItem *smith_collect_list_top[4];
extern MenuItem *smith_collect_list_page_mark[4];
extern MenuItem *smith_collect_list_cursor[];
extern s8 smith_confirm_shown;
extern s8 smith_upgrade_choice;

s32 Sound_PlayMenu(s32);
void Sound_SetBgmVolume(s32);
void Sound_SyncBgmLevel(void);
void SoundDriver_SetStereo(void);
s32 Menu_MoveItemListCursor(HandlerContext *context, s32 locked);
void Menu_ShiftListModelsNext(s32 value);
void Menu_ShiftListModelsPrev(s32 value);
int PortMenu_JumpItemList(int target_row);
int PortMenu_StepSpellList(int steps);
int PortMenu_JumpSpellList(int target_row);
int PortMenu_GetScreenKind(void);
int PortTrade_GetScreenKind(void);
int PortTrade_StepStockList(int steps);
int PortTrade_JumpStockList(int target_row);
int PortSmith_GetScreenKind(void);
int PortSmith_StepCollectList(int steps);
int PortSmith_JumpCollectList(int target_row);

PortKeyConfMenu port_keyconf_menu;
PortOptionMenu port_option_menu;
PortMainStatusUi port_main_status_ui;
PortPauseMenuUi port_pause_menu_ui;

static int pause_menu_requested;
static int pause_menu_active;

static int click_pending;
static int click_row;
static int click_slot;
static int click_clear;

static int opt_click_pending;
static int opt_click_sel;
static int opt_click_delta;

static int keyconf_active_col;
static int keyconf_scroll_offset;
static int keyconf_last_line;
static int scroll_delta_pending;
static int scroll_to_pending;
static int scroll_to_target;

static int opt_scroll_offset;
static int opt_last_selection;
static int opt_scroll_delta_pending;
static int opt_scroll_to_pending;
static int opt_scroll_to_target;

static int active_pc_menus(void) {
    return port_options.input == NULL && port_options.record_input == NULL;
}

int IngameConfig_IsPcMenusActive(void) {
    return active_pc_menus();
}

void port_keyconf_request_click(int row, int slot, int clear_slot) {
    click_row = row;
    click_slot = slot;
    click_clear = clear_slot;
    click_pending = 1;
}

int port_keyconf_take_click(int *row, int *slot, int *clear_slot) {
    if (!click_pending) {
        return 0;
    }
    click_pending = 0;
    *row = click_row;
    *slot = click_slot;
    *clear_slot = click_clear;
    return 1;
}

void port_option_request_click(int selection, int delta) {
    opt_click_sel = selection;
    opt_click_delta = delta;
    opt_click_pending = 1;
}

int port_option_take_click(int *selection, int *delta) {
    if (!opt_click_pending) {
        return 0;
    }
    opt_click_pending = 0;
    *selection = opt_click_sel;
    *delta = opt_click_delta;
    return 1;
}

const char *port_ingame_action_name(unsigned int pad_bit) {
    static const char *const names[PORT_KEYCONF_ROWS] = {
        "Move forward", "Move backward", "Turn left",   "Turn right",
        "Strafe left",  "Strafe right",  "Attack",      "Magic",
        "Action / Run", "Look down",     "Look up",     "Menu",
    };
    const u16 current_bits[PORT_KEYCONF_ROWS] = {
        forward_button,   back_button,       turn_left_button, turn_right_button,
        step_left_button, step_right_button, attack_button,    magic_button,
        action_button,    look_down_button,  look_up_button,   menu_button,
    };
    int i;

    if (active_pc_menus()) {
        if (game_options[0] == 0) {
            game_options[0] = 1;
            SoundDriver_SetStereo();
        }
        game_options[8] = 0;
    }
    if (pad_bit == 0) {
        return NULL;
    }
    for (i = 0; i < PORT_KEYCONF_ROWS; i++) {
        if (current_bits[i] == pad_bit) {
            return names[i];
        }
    }
    return NULL;
}

/* ---- In-game Option menu (Menu_UpdateOptions) ---------------------------------------------------- */
static int option_max_scroll(void) {
    return PORT_OPTION_TOTAL - PORT_OPTION_VISIBLE;
}

static int clamp_option_scroll(int v) {
    int max_s = option_max_scroll();
    if (v < 0) {
        return 0;
    }
    if (v > max_s) {
        return max_s;
    }
    return v;
}

void port_option_request_scroll(int delta) {
    opt_scroll_delta_pending += delta;
    opt_scroll_to_pending = 0;
}

void port_option_request_scroll_to(int offset) {
    opt_scroll_to_pending = 1;
    opt_scroll_to_target = offset;
    opt_scroll_delta_pending = 0;
}

void IngameConfig_ResetOptionScroll(void) {
    opt_scroll_offset = 0;
    opt_last_selection = 0;
    opt_scroll_delta_pending = 0;
    opt_scroll_to_pending = 0;
    opt_scroll_to_target = 0;
    port_option_menu.scroll_offset = 0;
}

static void reset_default_options(void) {
    game_options[0] = 1;
    SoundDriver_SetStereo();
    game_options[1] = 0x40;
    Sound_SetBgmVolume(0x40);
    Sound_SyncBgmLevel();
    game_options[2] = 0x40;
    game_options[5] = 1;
    game_options[6] = 1;
    game_options[8] = 0;
    game_options[9] = 1;
    port_set_run_speed(1.25f);
    port_set_fov(100.0f);
    port_controls_set_mouse_mode(1);
    port_options.mouse_mode = port_settings.mouse_mode = 1;
    port_controls_set_mouse(0.5, 0);
    port_automap.enabled = 0;
    port_automap.minimap = 1;
    port_automap_settings_changed();
    port_set_debug_f8(0);
    port_settings_changed();
}

s32 IngameConfig_WrapOptionSelection(s32 selection, u16 buttons, s32 menu_input_enabled) {
    int clicked_sel, clicked_delta;

    if (!active_pc_menus()) {
        selection += 7;
        selection %= 7;
        return selection;
    }

    selection += PORT_OPTION_TOTAL;
    selection %= PORT_OPTION_TOTAL;
    if (game_options[0] == 0) {
        game_options[0] = 1;
        SoundDriver_SetStereo();
    }
    game_options[8] = 0;

    if (selection != opt_last_selection) {
        if (selection < opt_scroll_offset) {
            opt_scroll_offset = selection;
        } else if (selection >= opt_scroll_offset + PORT_OPTION_VISIBLE) {
            opt_scroll_offset = selection - PORT_OPTION_VISIBLE + 1;
        }
        opt_scroll_offset = clamp_option_scroll(opt_scroll_offset);
        opt_last_selection = selection;
    }

    if (menu_input_enabled) {
        if (opt_scroll_to_pending || opt_scroll_delta_pending != 0) {
            if (opt_scroll_to_pending) {
                opt_scroll_offset = clamp_option_scroll(opt_scroll_to_target);
                opt_scroll_to_pending = 0;
            } else {
                opt_scroll_offset = clamp_option_scroll(opt_scroll_offset + opt_scroll_delta_pending);
                opt_scroll_delta_pending = 0;
            }
            if (selection < opt_scroll_offset) {
                selection = opt_scroll_offset;
            } else if (selection >= opt_scroll_offset + PORT_OPTION_VISIBLE) {
                selection = opt_scroll_offset + PORT_OPTION_VISIBLE - 1;
            }
            opt_last_selection = selection;
        }

        if (port_option_take_click(&clicked_sel, &clicked_delta)) {
            if (clicked_sel >= 0 && clicked_sel < PORT_OPTION_TOTAL) {
                if (clicked_delta == 999) {
                    if (selection != clicked_sel) {
                        Sound_PlayMenu(1);
                    }
                    selection = clicked_sel;
                } else {
                    selection = clicked_sel;
                    if (clicked_delta >= 1000) {
                        int v = clicked_delta - 1000;
                        switch (selection) {
                        case PORT_OPTION_ROW_BGM: {
                            int nv = v < 0 ? 0 : (v > 0x7F ? 0x7F : v);
                            if (game_options[1] != (u8)nv) {
                                game_options[1] = (u8)nv;
                                Sound_SetBgmVolume(game_options[1]);
                                Sound_SyncBgmLevel();
                                Sound_PlayMenu(1);
                            }
                            break;
                        }
                        case PORT_OPTION_ROW_SE: {
                            int nv = v < 0 ? 0 : (v > 0x7F ? 0x7F : v);
                            if (game_options[2] != (u8)nv) {
                                game_options[2] = (u8)nv;
                                Sound_PlayMenu(1);
                            }
                            break;
                        }
                        case PORT_OPTION_ROW_WALK: {
                            u8 nv = v != 0 ? 1 : 0;
                            if (game_options[5] != nv) {
                                game_options[5] = nv;
                                Sound_PlayMenu(1);
                            }
                            break;
                        }
                        case PORT_OPTION_ROW_VIBRATION: {
                            u8 nv = v != 0 ? 1 : 0;
                            if (game_options[6] != nv) {
                                game_options[6] = nv;
                                Sound_PlayMenu(1);
                            }
                            break;
                        }
                        case PORT_OPTION_ROW_GAUGE: {
                            u8 nv = v != 0 ? 1 : 0;
                            if (game_options[9] != nv) {
                                game_options[9] = nv;
                                Sound_PlayMenu(1);
                            }
                            break;
                        }
                        case PORT_OPTION_ROW_MINIMAP: {
                            int nv = v != 0 ? 1 : 0;
                            if ((port_automap.enabled != 0) != nv) {
                                port_automap.enabled = nv;
                                if (nv != 0) {
                                    port_automap.minimap = 1;
                                }
                                port_automap_settings_changed();
                                Sound_PlayMenu(1);
                            }
                            break;
                        }
                        case PORT_OPTION_ROW_MOUSE_MODE: {
                            int nv = v != 0 ? 1 : 0;
                            if (port_controls_mouse_mode() != nv) {
                                port_controls_set_mouse_mode(nv);
                                port_options.mouse_mode = port_settings.mouse_mode = nv;
                                port_settings_changed();
                                Sound_PlayMenu(1);
                            }
                            break;
                        }
                        case PORT_OPTION_ROW_INVERT_Y: {
                            int nv = v != 0 ? 1 : 0;
                            if (port_controls_mouse_invert() != nv) {
                                port_controls_set_mouse(port_controls_mouse_sensitivity(), nv);
                                port_settings_changed();
                                Sound_PlayMenu(1);
                            }
                            break;
                        }
                        case PORT_OPTION_ROW_DEBUG_F8: {
                            int nv = v != 0 ? 1 : 0;
                            if ((port_debug_f8() != 0) != nv) {
                                port_set_debug_f8(nv);
                                Sound_PlayMenu(1);
                            }
                            break;
                        }
                        }
                    } else if (clicked_delta < 0) {
                        buttons |= PAD_LEFT;
                    } else if (clicked_delta > 0) {
                        buttons |= PAD_RIGHT;
                    } else {
                        buttons |= PAD_CROSS;
                    }
                }
                opt_last_selection = selection;
            }
        }

        switch (selection) {
        case PORT_OPTION_ROW_BGM:
            if ((buttons & PAD_RIGHT) && game_options[1] < 0x7F) {
                game_options[1] = (u8)((game_options[1] + 4 > 0x7F) ? 0x7F : game_options[1] + 4);
                Sound_PlayMenu(1);
            } else if ((buttons & PAD_LEFT) && game_options[1] != 0) {
                game_options[1] = (u8)((game_options[1] < 4) ? 0 : game_options[1] - 4);
                Sound_PlayMenu(1);
            }
            Sound_SetBgmVolume(game_options[1]);
            Sound_SyncBgmLevel();
            break;
        case PORT_OPTION_ROW_SE:
            if ((buttons & PAD_RIGHT) && game_options[2] < 0x7F) {
                game_options[2] = (u8)((game_options[2] + 4 > 0x7F) ? 0x7F : game_options[2] + 4);
                Sound_PlayMenu(1);
            } else if ((buttons & PAD_LEFT) && game_options[2] != 0) {
                game_options[2] = (u8)((game_options[2] < 4) ? 0 : game_options[2] - 4);
                Sound_PlayMenu(1);
            }
            break;
        case PORT_OPTION_ROW_WALK:
            if (buttons & (PAD_LEFT | PAD_RIGHT | PAD_CROSS)) {
                game_options[5] = (u8)(((s8)game_options[5] + 1) % 2);
                Sound_PlayMenu(1);
            }
            break;
        case PORT_OPTION_ROW_VIBRATION:
            if (buttons & (PAD_LEFT | PAD_RIGHT | PAD_CROSS)) {
                game_options[6] = (u8)(((s8)game_options[6] + 1) % 2);
                Sound_PlayMenu(1);
            }
            break;
        case PORT_OPTION_ROW_GAUGE:
            if (buttons & (PAD_LEFT | PAD_RIGHT | PAD_CROSS)) {
                game_options[9] = (u8)(((s8)game_options[9] + 1) % 2);
                Sound_PlayMenu(1);
            }
            break;
        case PORT_OPTION_ROW_MINIMAP:
            if (buttons & (PAD_LEFT | PAD_RIGHT | PAD_CROSS)) {
                port_automap.enabled = !port_automap.enabled;
                if (port_automap.enabled) {
                    port_automap.minimap = 1;
                }
                port_automap_settings_changed();
                Sound_PlayMenu(1);
            }
            break;
        case PORT_OPTION_ROW_RUN_SPEED:
            if (buttons & (PAD_LEFT | PAD_RIGHT)) {
                float spd = port_run_speed();
                if (buttons & PAD_RIGHT) {
                    spd = floorf(spd * 4.0f + 0.5f) / 4.0f + 0.25f;
                } else {
                    spd = floorf(spd * 4.0f + 0.5f) / 4.0f - 0.25f;
                }
                if (spd < 0.5f) {
                    spd = 0.5f;
                } else if (spd > 4.0f) {
                    spd = 4.0f;
                }
                Sound_PlayMenu(1);
                port_set_run_speed(spd);
            }
            break;
        case PORT_OPTION_ROW_FOV:
            if (buttons & (PAD_LEFT | PAD_RIGHT)) {
                float fov = port_fov();
                if (buttons & PAD_RIGHT) {
                    fov = floorf(fov / 5.0f + 0.5f) * 5.0f + 5.0f;
                } else {
                    fov = floorf(fov / 5.0f + 0.5f) * 5.0f - 5.0f;
                }
                Sound_PlayMenu(1);
                port_set_fov(fov);
            }
            break;
        case PORT_OPTION_ROW_MOUSE_MODE:
            if (buttons & (PAD_LEFT | PAD_RIGHT | PAD_CROSS)) {
                int next = !port_controls_mouse_mode();
                port_controls_set_mouse_mode(next);
                port_options.mouse_mode = port_settings.mouse_mode = next;
                port_settings_changed();
                Sound_PlayMenu(1);
            }
            break;
        case PORT_OPTION_ROW_MOUSE_SENS:
            if (buttons & (PAD_LEFT | PAD_RIGHT)) {
                port_controls_step_mouse_sensitivity((buttons & PAD_RIGHT) ? 1 : -1);
                Sound_PlayMenu(1);
            }
            break;
        case PORT_OPTION_ROW_INVERT_Y:
            if (buttons & (PAD_LEFT | PAD_RIGHT | PAD_CROSS)) {
                port_controls_set_mouse(port_controls_mouse_sensitivity(), !port_controls_mouse_invert());
                port_settings_changed();
                Sound_PlayMenu(1);
            }
            break;
        case PORT_OPTION_ROW_DEBUG_F8:
            if (buttons & (PAD_LEFT | PAD_RIGHT | PAD_CROSS)) {
                port_set_debug_f8(!port_debug_f8());
                Sound_PlayMenu(1);
            }
            break;
        case PORT_OPTION_ROW_DEFAULTS:
            if (buttons & PAD_CROSS) {
                reset_default_options();
                Sound_PlayMenu(0);
            }
            break;
        }
        menu_buttons &= ~(PAD_LEFT | PAD_RIGHT);
    } else {
        opt_scroll_delta_pending = 0;
        opt_scroll_to_pending = 0;
    }

    return selection;
}

void IngameConfig_TrackOptions(s32 selection, u32 part_count, SpritePacket *parts, f32 alpha255) {
    (void)part_count;
    (void)parts;
    if (!active_pc_menus()) {
        return;
    }
    port_option_menu.vblank = port_vblank_count();
    port_option_menu.selection = selection;
    port_option_menu.scroll_offset = opt_scroll_offset;
    port_option_menu.alpha = alpha255 / 128.0f;
    port_option_menu.bgm_vol = (int)game_options[1];
    port_option_menu.se_vol = (int)game_options[2];
    port_option_menu.walk_effect = game_options[5] != 0;
    port_option_menu.vibration = game_options[6] != 0;
    port_option_menu.gauge = game_options[9] != 0;
}

/* ---- In-game Key Configurator (Menu_UpdateButtonConfig) ------------------------------------------ */
static int keyconf_max_scroll(void) {
    return PORT_KEYCONF_TOTAL - PORT_KEYCONF_VISIBLE;
}

static int clamp_keyconf_scroll(int v) {
    int max_s = keyconf_max_scroll();
    if (v < 0) {
        return 0;
    }
    if (v > max_s) {
        return max_s;
    }
    return v;
}

static int keyconf_row_action(int row, u16 *const *button_settings) {
    static const int ps2_row_map[PORT_KEYCONF_PC_BASE_ROWS] = { 0, 1, 4, 5, 6, 7, 8, 11 };

    if (row >= 0 && row < PORT_KEYCONF_PC_BASE_ROWS) {
        return port_controls_action_for_pad_bit(*button_settings[ps2_row_map[row]]);
    }
    switch (row) {
    case PORT_KEYCONF_ROW_DODGE:
        return ACTION_DODGE;
    case PORT_KEYCONF_ROW_GUARD:
        return ACTION_GUARD;
    case PORT_KEYCONF_ROW_WEAPON_SWAP:
        return ACTION_WEAPON_SWAP;
    case PORT_KEYCONF_ROW_QS_1:
        return ACTION_QUICK_SLOT_1;
    case PORT_KEYCONF_ROW_QS_2:
        return ACTION_QUICK_SLOT_2;
    case PORT_KEYCONF_ROW_QS_3:
        return ACTION_QUICK_SLOT_3;
    case PORT_KEYCONF_ROW_QS_4:
        return ACTION_QUICK_SLOT_4;
    case PORT_KEYCONF_ROW_QUICK_SAVE:
        return ACTION_GAME_SAVE;
    case PORT_KEYCONF_ROW_QUICK_LOAD:
        return ACTION_GAME_LOAD;
    default:
        return -1;
    }
}

void port_keyconf_request_scroll(int delta) {
    scroll_delta_pending += delta;
    scroll_to_pending = 0;
}

void port_keyconf_request_scroll_to(int offset) {
    scroll_to_pending = 1;
    scroll_to_target = offset;
    scroll_delta_pending = 0;
}

int IngameConfig_KeyConfLineCount(void) {
    return active_pc_menus() ? PORT_KEYCONF_TOTAL : (PORT_KEYCONF_ROWS + 1);
}

int IngameConfig_KeyConfDefaultRow(void) {
    return active_pc_menus() ? PORT_KEYCONF_ROW_DEFAULT : PORT_KEYCONF_ROWS;
}

void IngameConfig_ResetKeyConfScroll(void) {
    keyconf_active_col = 0;
    keyconf_scroll_offset = 0;
    keyconf_last_line = 0;
    scroll_delta_pending = 0;
    scroll_to_pending = 0;
    scroll_to_target = 0;
    port_keyconf_menu.scroll_offset = 0;
    port_keyconf_menu.active_col = 0;
}

int IngameConfig_KeyConfSyncScroll(int button_line, int button_prompt) {
    if (!active_pc_menus()) {
        keyconf_scroll_offset = 0;
        return 0;
    }
    if (button_prompt == 0 && button_line != keyconf_last_line) {
        if (button_line < keyconf_scroll_offset) {
            keyconf_scroll_offset = button_line;
        } else if (button_line >= keyconf_scroll_offset + PORT_KEYCONF_VISIBLE) {
            keyconf_scroll_offset = button_line - PORT_KEYCONF_VISIBLE + 1;
        }
        keyconf_scroll_offset = clamp_keyconf_scroll(keyconf_scroll_offset);
        keyconf_last_line = button_line;
    }
    return keyconf_scroll_offset;
}

u16 IngameConfig_PreKeyConf(u16 menu_buttons, s32 menu_input_enabled, s32 *button_line, s8 *button_choices,
                            s8 *button_choices_shown, u16 *const *button_settings, s8 button_prompt) {
    int clicked_row, clicked_slot, clicked_clear;

    (void)button_choices;
    (void)button_choices_shown;
    if (!active_pc_menus()) {
        return menu_buttons;
    }
    /* While waiting for a PC key/mouse press or controller input (or just after one finished), suppress
       menu buttons so the press that binds the slot never moves the menu cursor or closes the screen. */
    if (port_controls_listening(NULL, NULL) || port_controls_recently_listened()) {
        return 0;
    }
    if (!menu_input_enabled || button_prompt != 0) {
        scroll_delta_pending = 0;
        scroll_to_pending = 0;
        return menu_buttons;
    }
    if (scroll_to_pending || scroll_delta_pending != 0) {
        if (scroll_to_pending) {
            keyconf_scroll_offset = clamp_keyconf_scroll(scroll_to_target);
            scroll_to_pending = 0;
        } else {
            keyconf_scroll_offset = clamp_keyconf_scroll(keyconf_scroll_offset + scroll_delta_pending);
            scroll_delta_pending = 0;
        }
        if (*button_line < keyconf_scroll_offset) {
            *button_line = keyconf_scroll_offset;
        } else if (*button_line >= keyconf_scroll_offset + PORT_KEYCONF_VISIBLE) {
            *button_line = keyconf_scroll_offset + PORT_KEYCONF_VISIBLE - 1;
        }
        keyconf_last_line = *button_line;
    }
    if (port_keyconf_take_click(&clicked_row, &clicked_slot, &clicked_clear)) {
        if (clicked_slot < 0) {
            int hover_col = (clicked_slot == -3) ? 1 : (clicked_slot == -2 ? 0 : keyconf_active_col);
            int changed = (clicked_row >= 0 && clicked_row < PORT_KEYCONF_TOTAL &&
                           (*button_line != clicked_row ||
                            (clicked_row != PORT_KEYCONF_ROW_DEFAULT && keyconf_active_col != hover_col)));
            if (clicked_row >= 0 && clicked_row < PORT_KEYCONF_TOTAL) {
                *button_line = clicked_row;
                keyconf_last_line = *button_line;
                if (clicked_row != PORT_KEYCONF_ROW_DEFAULT && (clicked_slot == -2 || clicked_slot == -3)) {
                    keyconf_active_col = hover_col;
                }
                if (changed) {
                    Sound_PlayMenu(1);
                }
            }
        } else if (clicked_row >= 0 && clicked_row < PORT_KEYCONF_TOTAL && clicked_row != PORT_KEYCONF_ROW_DEFAULT) {
            int action = keyconf_row_action(clicked_row, button_settings);
            int col = (clicked_slot == 1) ? 1 : 0;
            int bind_slot = (col == 1) ? BINDING_PAD_SLOT : 0;
            *button_line = clicked_row;
            keyconf_last_line = *button_line;
            keyconf_active_col = col;
            if (action >= 0) {
                if (clicked_clear) {
                    Sound_PlayMenu(2);
                    port_controls_bind(port_controls_layout(), action, bind_slot, BINDING_NONE);
                    port_settings_changed();
                } else {
                    Sound_PlayMenu(0);
                    port_controls_listen(action, bind_slot);
                }
            }
            return 0;
        } else if (clicked_row == PORT_KEYCONF_ROW_DEFAULT) {
            *button_line = PORT_KEYCONF_ROW_DEFAULT;
            keyconf_last_line = *button_line;
            return PAD_CROSS;
        }
    }
    if ((menu_buttons & (PAD_LEFT | PAD_RIGHT)) && *button_line >= 0 && *button_line < PORT_KEYCONF_TOTAL &&
        *button_line != PORT_KEYCONF_ROW_DEFAULT) {
        keyconf_active_col ^= 1;
        Sound_PlayMenu(1);
        return (u16)(menu_buttons & ~(PAD_LEFT | PAD_RIGHT));
    }
    /* Pressing Cross (Enter / F / Pad A) on a row opens binding listener for the active column. */
    if ((menu_buttons & PAD_CROSS) && *button_line >= 0 && *button_line < PORT_KEYCONF_TOTAL &&
        *button_line != PORT_KEYCONF_ROW_DEFAULT) {
        int action = keyconf_row_action(*button_line, button_settings);
        if (action >= 0) {
            int bind_slot = (keyconf_active_col == 1) ? BINDING_PAD_SLOT : 0;
            Sound_PlayMenu(0);
            port_controls_listen(action, bind_slot);
            return (u16)(menu_buttons & ~PAD_CROSS);
        }
    }
    return menu_buttons;
}

void IngameConfig_ResetDefaultKeys(void) {
    double saved_sens;
    int saved_inv;

    if (!active_pc_menus()) {
        return;
    }
    saved_sens = port_controls_mouse_sensitivity();
    saved_inv = port_controls_mouse_invert();
    port_controls_reset(port_controls_layout());
    port_controls_set_mouse(saved_sens, saved_inv);
    port_settings_changed();
}

void IngameConfig_TrackKeyConf(s32 button_line, s8 button_prompt, f32 alpha255, u16 *const *button_settings) {
    int i;

    if (!active_pc_menus()) {
        return;
    }
    port_keyconf_menu.vblank = port_vblank_count();
    port_keyconf_menu.button_line = button_line;
    port_keyconf_menu.button_prompt = button_prompt;
    port_keyconf_menu.alpha = alpha255 / 128.0f;
    port_keyconf_menu.scroll_offset = keyconf_scroll_offset;
    port_keyconf_menu.active_col = keyconf_active_col;
    for (i = 0; i < PORT_KEYCONF_ROWS; i++) {
        port_keyconf_menu.pad_bits[i] = *button_settings[i];
    }
}

void IngameConfig_TrackMainMenu(int page, float alpha) {
    if (!active_pc_menus()) {
        return;
    }
    port_main_status_ui.vblank = port_vblank_count();
    port_main_status_ui.page = page != 0 ? 1 : 0;
    port_main_status_ui.alpha = alpha < 0.0f ? 0.0f : (alpha > 1.0f ? 1.0f : alpha);
}

void IngameConfig_RequestPauseMenu(void) {
    if (active_pc_menus()) {
        pause_menu_requested = 1;
    }
}

int IngameConfig_TakePauseMenuRequest(void) {
    if (active_pc_menus() && pause_menu_requested) {
        pause_menu_requested = 0;
        pause_menu_active = 1;
        return 1;
    }
    pause_menu_active = 0;
    return 0;
}

int IngameConfig_IsPauseMenuActive(void) {
    return active_pc_menus() && pause_menu_active;
}

void IngameConfig_ClearPauseMenu(void) {
    pause_menu_requested = 0;
    pause_menu_active = 0;
    port_pause_menu_ui.alpha = 0.0f;
}

void IngameConfig_TrackPauseMenu(float alpha) {
    if (!active_pc_menus()) {
        return;
    }
    port_pause_menu_ui.vblank = port_vblank_count();
    port_pause_menu_ui.alpha = alpha < 0.0f ? 0.0f : (alpha > 1.0f ? 1.0f : alpha);
}

/* ---- Native Mouse Hover & Click Selection Across Game Menus -------------------------------------- */
static int is_keyconf_open(void) {
    if (port_keyconf_menu.alpha <= 0.0f) {
        return 0;
    }
    if (port_keyconf_menu.vblank == 0 || port_vblank_count() - port_keyconf_menu.vblank > 3 ||
        PortMenu_GetScreenKind() == 4) {
        port_keyconf_menu.alpha = 0.0f;
        return 0;
    }
    return 1;
}

static int is_option_open(void) {
    if (port_option_menu.alpha <= 0.0f) {
        return 0;
    }
    if (port_option_menu.vblank == 0 || port_vblank_count() - port_option_menu.vblank > 3 ||
        PortMenu_GetScreenKind() == 4) {
        port_option_menu.alpha = 0.0f;
        return 0;
    }
    return 1;
}

int IngameConfig_GetFooterLayout(void) {
    if (trade_run_step != 0) {
        int kind = PortTrade_GetScreenKind();
        if ((kind == 1 && trade_stock_list_cursor[0] != NULL && trade_stock_list_cursor[0]->group != 12) ||
            kind == 3) {
            return 2;
        }
        return 1;
    }
    if (smith_run_step != 0) {
        int kind = PortSmith_GetScreenKind();
        if (kind == 1 || (kind == 3 && smith_confirm_shown == 0) || kind == 5) {
            return 2;
        }
        return 1;
    }
    if (menu_run_step != 0) {
        int kind = PortMenu_GetScreenKind();
        if (kind == 3) {
            return 3; /* Brightness: Low + High + Back */
        }
        if (kind == 2) {
            return 2; /* Equip: Back + Description */
        }
        if (kind == 1) {
            return 2; /* Use Item / Key Items: Back + Keys/Items */
        }
    }
    return 1;
}

#if 0
static void update_all_items_model_names(void) {
    MenuItem *ahead = owned_list_top[0];
    MenuItem *behind = ahead;
    s32 i;

    if (owned_list_count >= 8) {
        for (i = 0; i < 7; i++) {
            ahead = ahead->next;
            behind = behind->prev;
            if (ahead == owned_list_first) {
                i++;
                while (i < 7 && behind != owned_list_last_page) {
                    i++;
                    behind = behind->prev;
                }
                break;
            } else if (behind == owned_list_last_page) {
                i++;
                while (i < 7 && ahead != owned_list_first) {
                    i++;
                    ahead = ahead->next;
                }
                break;
            }
        }
    } else {
        ahead = behind = owned_list_first;
    }
    sprintf(model_load_shown.name, "menu/select2/i%04d.mod", item_name_defs[owned_list_current[0]->item_number].file_number);
    sprintf(model_load_down.name, "menu/select2/i%04d.mod", item_name_defs[owned_list_current[0]->prev->item_number].file_number);
    sprintf(model_load_up.name, "menu/select2/i%04d.mod", item_name_defs[owned_list_current[0]->next->item_number].file_number);
    sprintf(model_load_left.name, "menu/select2/i%04d.mod", item_name_defs[ahead->item_number].file_number);
    sprintf(model_load_right.name, "menu/select2/i%04d.mod", item_name_defs[behind->item_number].file_number);
}
#endif

static float s_last_mx = -1.0f;
static float s_last_my = -1.0f;
static int s_title_moved = 0;
static int s_title_clicked = 0;

#if 0
static void step_owned_list(int dir) {
    MenuItem *cursor = owned_list_current[0];

    if (cursor == NULL || model_load_shown.done == 0) {
        return;
    }
    if (dir < 0) {
        MenuItem *next = cursor->next;
        if (next != NULL) {
            if (cursor == owned_list_top[0] && next != owned_list_page_mark[0]->prev) {
                owned_list_top[0] = next;
                owned_list_page_mark[0] = owned_list_page_mark[0]->next;
            }
            Sound_PlayMenu(1);
            owned_list_current[0] = next;
        }
        Menu_ShiftListModelsNext(0);
        update_all_items_model_names();
    } else if (dir > 0) {
        if (cursor->prev != NULL) {
            if (owned_list_page_mark[0]->prev == cursor && owned_list_top[0]->next != cursor) {
                owned_list_page_mark[0] = cursor;
                owned_list_top[0] = owned_list_top[0]->prev;
            }
            Sound_PlayMenu(1);
            owned_list_current[0] = cursor->prev;
        }
        Menu_ShiftListModelsPrev(0);
        update_all_items_model_names();
    }
}

static int step_owned_cb(void *ctx, int dir) {
    (void)ctx;
    step_owned_list(dir);
    return 1;
}
#endif

static int step_context_item_cb(void *ctx, int dir) {
    u16 saved = menu_buttons;

    menu_buttons = (dir < 0) ? PAD_UP : PAD_DOWN;
    Menu_MoveItemListCursor((HandlerContext *)ctx, 0);
    menu_buttons = saved;
    return 1;
}

static int step_spell_cb(void *ctx, int dir) {
    (void)ctx;
    return PortMenu_StepSpellList(dir);
}

static int step_trade_stock_cb(void *ctx, int dir) {
    (void)ctx;
    return PortTrade_StepStockList(dir);
}

static int step_smith_collect_cb(void *ctx, int dir) {
    (void)ctx;
    return PortSmith_StepCollectList(dir);
}

static int jump_context_item_cb(void *ctx, int hit_row) {
    (void)ctx;
    return PortMenu_JumpItemList(hit_row);
}

static int jump_spell_cb(void *ctx, int hit_row) {
    (void)ctx;
    return PortMenu_JumpSpellList(hit_row);
}

static int jump_trade_stock_cb(void *ctx, int hit_row) {
    (void)ctx;
    return PortTrade_JumpStockList(hit_row);
}

static int jump_smith_collect_cb(void *ctx, int hit_row) {
    (void)ctx;
    return PortSmith_JumpCollectList(hit_row);
}

static void find_visible_ring_row(MenuItem *top, MenuItem *cursor, MenuItem *page_mark, int *cur_row_out,
                                  int *max_row_out) {
    MenuItem *node = top;
    int cur_row = -1;
    int max_row = -1;
    int r;

    for (r = 0; r < 7 && node != NULL; r++, node = node->prev) {
        max_row = r;
        if (node == cursor) {
            cur_row = r;
        }
        if (page_mark != NULL && page_mark->prev == node) {
            break;
        }
    }
    *cur_row_out = cur_row;
    *max_row_out = max_row;
}

static void update_ring_list_mouse(MenuItem *top, MenuItem *cursor, MenuItem *page_mark, int ready, int act,
                                   int left_clicked, float mx, float my, unsigned int *menu_buttons_io,
                                   int (*step_fn)(void *, int), int (*jump_fn)(void *, int), void *step_ctx) {
    if (cursor == NULL) {
        return;
    }
    /* Up arrow sprite (10..42, 68..100) and top list header bar */
    if (left_clicked &&
        ((mx >= 2.0f && mx <= 48.0f && my >= 60.0f && my <= 104.0f) ||
         (mx >= 40.0f && mx <= 365.0f && my >= 68.0f && my < 102.0f))) {
        if (ready) {
            step_fn(step_ctx, -1);
        }
        *menu_buttons_io &= ~PAD_CROSS;
        return;
    }
    /* Down arrow sprite (10..42, 258..290) and bottom list header bar */
    if (left_clicked &&
        ((mx >= 2.0f && mx <= 48.0f && my >= 252.0f && my <= 298.0f) ||
         (mx >= 40.0f && mx <= 365.0f && my >= 256.0f && my <= 292.0f))) {
        if (ready) {
            step_fn(step_ctx, 1);
        }
        *menu_buttons_io &= ~PAD_CROSS;
        return;
    }
    if (mx >= 48.0f && mx <= 365.0f && my >= 102.0f && my < 256.0f) {
        int cur_row = -1;
        int max_row = -1;
        int hit_row = (int)((my - 102.0f) / 22.0f);

        find_visible_ring_row(top, cursor, page_mark, &cur_row, &max_row);
        if (hit_row >= 0 && hit_row <= max_row && cur_row >= 0) {
            if (act && hit_row != cur_row) {
                int jumped = jump_fn(step_ctx, hit_row);

                if (left_clicked && !jumped) {
                    *menu_buttons_io &= ~PAD_CROSS;
                }
            }
        } else if (left_clicked) {
            *menu_buttons_io &= ~PAD_CROSS;
        }
    } else if (left_clicked) {
        *menu_buttons_io &= ~PAD_CROSS;
    }
}

static void update_recollection_mouse(int act, int left_clicked, float mx, float my, unsigned int *menu_buttons_io) {
    int row_count = 0;
    int counter = 3;
    int i;
    int hit_up;
    int hit_down;

    for (i = 3; i < 49; i++) {
        if ((recollection_flags[recollection_page][i / 8] >> counter) & 1) {
            row_count++;
        }
        counter = (counter + 1) % 8;
    }

    if (left_clicked && mx >= 35.0f && mx <= 285.0f && my >= 242.0f && my <= 286.0f) {
        s32 prev_page = recollection_page;
        int tries = 0;
        int delta = (mx < 160.0f) ? 49 : 51;

        do {
            recollection_page = (recollection_page + delta) % 50;
            tries++;
            if (recollection_pages[recollection_page] != 0) {
                break;
            }
        } while (tries < 50);
        if (recollection_page != prev_page) {
            Sound_PlayMenu(1);
            recollection_top = 0;
            recollection_cursor = 0;
        }
        *menu_buttons_io &= ~PAD_CROSS;
        return;
    }

    /* Up/Down arrows on right edge (608..640, 86..118 & 228..260) and top/bottom of list */
    hit_up = (mx >= 598.0f && mx <= 640.0f && my >= 78.0f && my <= 126.0f) ||
             (mx >= 290.0f && mx <= 605.0f && my >= 70.0f && my < 102.0f);
    hit_down = (mx >= 598.0f && mx <= 640.0f && my >= 220.0f && my <= 268.0f) ||
               (mx >= 290.0f && mx <= 605.0f && my >= 256.0f && my <= 288.0f);
    if (left_clicked && (hit_up || hit_down)) {
        if (row_count >= 2) {
            int dir = hit_up ? -1 : 1;
            int cursor = recollection_cursor;
            int top = recollection_top;

            Sound_PlayMenu(1);
            if (dir < 0) {
                if (cursor == top && row_count >= 8) {
                    top = (top - 1 + row_count) % row_count;
                }
                cursor = (cursor - 1 + row_count) % row_count;
            } else {
                if (((top < cursor && cursor - top >= 6) || (cursor < top && cursor + row_count - top >= 6)) &&
                    row_count >= 8) {
                    top = (top + 1) % row_count;
                }
                cursor = (cursor + 1) % row_count;
            }
            recollection_top = (s8)top;
            recollection_cursor = (s8)cursor;
        }
        *menu_buttons_io &= ~PAD_CROSS;
        return;
    }

    if (row_count > 0 && mx >= 290.0f && mx <= 605.0f && my >= 102.0f && my < 256.0f) {
        int hit_vis = (int)((my - 102.0f) / 22.0f);

        if (hit_vis >= 0 && hit_vis < 7 && hit_vis < row_count) {
            if (act) {
                int target = (recollection_top + hit_vis) % row_count;

                if (recollection_cursor != target) {
                    if (row_count >= 2) {
                        Sound_PlayMenu(1);
                    }
                    recollection_cursor = (s8)target;
                }
            }
        } else if (left_clicked) {
            *menu_buttons_io &= ~PAD_CROSS;
        }
    } else if (left_clicked) {
        *menu_buttons_io &= ~PAD_CROSS;
    }
}

static int try_footer_back_click(float mx, float my, int left_clicked, int is_brightness,
                                 unsigned int *menu_buttons_io) {
    int layout;
    float x0, x1;

    (void)is_brightness;
    if (!left_clicked || my < 394.0f || my > 434.0f) {
        return 0;
    }
    layout = IngameConfig_GetFooterLayout();
    if (layout == 4) {
        x0 = 95.0f;  x1 = 190.0f; /* x = 140 */
    } else if (layout == 3) {
        x0 = 395.0f; x1 = 490.0f; /* x = 440 */
    } else if (layout == 2) {
        x0 = 190.0f; x1 = 290.0f; /* x = 240 */
    } else {
        x0 = 265.0f; x1 = 375.0f; /* x = 320 */
    }
    if (mx >= x0 && mx <= x1) {
        *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_CIRCLE;
        return 1;
    }
    return 0;
}

void IngameConfig_UpdateTitleMenu(int *choice_io, unsigned int *pressed_io) {
    int moved = s_title_moved;
    int clicked = s_title_clicked;

    (void)pressed_io;
    s_title_moved = 0;
    s_title_clicked = 0;
    if (!active_pc_menus() || choice_io == NULL || (!moved && !clicked)) {
        return;
    }
    if (s_last_mx >= 160.0f && s_last_mx <= 480.0f) {
        int hit = -1;

        if (s_last_my >= 270.0f && s_last_my < 304.0f) {
            hit = 0;
        } else if (s_last_my >= 304.0f && s_last_my < 336.0f) {
            hit = 1;
        } else if (s_last_my >= 336.0f && s_last_my < 368.0f) {
            hit = 2;
        } else if (s_last_my >= 368.0f && s_last_my <= 404.0f) {
            hit = 3;
        }
        if (hit >= 0) {
            *choice_io = hit;
        }
    }
}

void IngameConfig_UpdateGameOverMenu(int *choice_io, unsigned int *pressed_io) {
    int moved = s_title_moved;
    int clicked = s_title_clicked;

    (void)pressed_io;
    s_title_moved = 0;
    s_title_clicked = 0;
    if (!active_pc_menus() || choice_io == NULL || (!moved && !clicked)) {
        return;
    }
    if (s_last_mx >= 180.0f && s_last_mx <= 460.0f) {
        int hit = -1;

        if (s_last_my >= 190.0f && s_last_my < 224.0f) {
            hit = 0;
        } else if (s_last_my >= 224.0f && s_last_my <= 258.0f) {
            hit = 1;
        }
        if (hit >= 0) {
            *choice_io = hit;
        }
    }
}

void IngameConfig_UpdateMenuMouse(float mx, float my, int mouse_moved, int left_clicked, int right_clicked,
                                  int left_held, unsigned int *menu_buttons_io) {
    static const int save_line_slots[3] = {0, 1, 2};
    int act = mouse_moved || left_clicked;
    u32 i;

    (void)right_clicked;
    if (!active_pc_menus() || menu_buttons_io == NULL) {
        return;
    }
    port_main_status_ui.hovered = 0;
    if (PortMenu_GetScreenKind() != 2 || equip_state != 1 || menu_input_enabled == 0) {
        EquipUi_HandleMenuMouse(0.0f, 0.0f, 0, 0, 0, 0, NULL);
    }
    if (menu_mode != 0 || main_menu_state != 0 || main_menu_line != 5 || !Bestiary_IsOpen() ||
        menu_input_enabled == 0) {
        Bestiary_HandleMenuMouse(0, 0, left_held, 0, mx, my, menu_buttons_io);
    }

    s_last_mx = mx;
    s_last_my = my;
    if (mouse_moved) {
        s_title_moved = 1;
    }
    if (left_clicked) {
        s_title_clicked = 1;
    }

    /* 1. In-game Save Crystal screens (SaveScreen_UpdateCardSelect & SaveScreen_UpdateSaveList) */
    if (save_screen_run_step != 0 && save_screen_step == 1 && save_screen_state.check_finished != 0 &&
        save_screen_state.is_leaving == 0) {
        int in_save_list = (save_list_opener != NULL && (void *)save_screen_handler != save_list_opener);

        if (try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
            return;
        }
        if (!in_save_list) {
            if (save_screen_state.input_locked == 0 && save_screen_state.card_op_running == 0 &&
                system_screen_state == 1) {
                if (save_screen_state.dialog_id == -1) {
                    int hit = -1;
                    if (my >= 125.0f && my <= 315.0f) {
                        if (mx >= 115.0f && mx <= 290.0f) {
                            hit = 0;
                        } else if (mx >= 350.0f && mx <= 525.0f) {
                            hit = 1;
                        }
                    }
                    if (act && hit >= 0 && save_screen_state.selected_card != hit) {
                        Sound_PlayMenu(1);
                        save_screen_state.selected_card = (s8)hit;
                    }
                } else if (save_screen_state.dialog_id == 12) {
                    int hit = -1;
                    if (mx >= 135.0f && mx <= 510.0f) {
                        if (my >= 246.0f && my < 274.0f) {
                            hit = 0;
                        } else if (my >= 274.0f && my <= 304.0f) {
                            hit = 1;
                        }
                    }
                    if (act && hit >= 0 && save_screen_state.selected_save != hit) {
                        Sound_PlayMenu(1);
                        save_screen_state.selected_save = (s8)hit;
                    }
                }
            }
        } else if (save_screen_state.input_locked == 0 && save_screen_state.card_op_running == 0) {
            if (save_screen_state.list_step == -1) {
                int hit = -1;
                if (mx >= 20.0f && mx <= 620.0f) {
                    for (i = 0; i < 3; i++) {
                        float y0 = 90.0f + (float)i * 104.0f;
                        if (my >= y0 && my <= y0 + 102.0f) {
                            if (MENU_SCREEN_SAVES(&save_screen_state)->save_state[save_line_slots[i]] != -1) {
                                hit = (int)i;
                            }
                            break;
                        }
                    }
                }
                if (act && hit >= 0 && save_screen_state.selected_save != hit) {
                    Sound_PlayMenu(1);
                    save_screen_state.selected_save = (s8)hit;
                }
            } else if (save_screen_state.list_step == 6 || save_screen_state.list_step == 7) {
                int hit = -1;
                if (mx >= 135.0f && mx <= 510.0f) {
                    if (my >= 240.0f && my < 268.0f) {
                        hit = 0;
                    } else if (my >= 268.0f && my <= 298.0f) {
                        hit = 1;
                    }
                }
                if (act && hit >= 0 && save_screen_state.confirm_choice != hit) {
                    Sound_PlayMenu(1);
                    save_screen_state.confirm_choice = (s8)hit;
                }
            }
        }
        return;
    }

    /* 2. Merchant (Trade_Update*) & Blacksmith (Smith_Update*) */
    if (trade_run_step != 0) {
        if (trade_screen_state == 1 && modal_input_locked == 0) {
            int kind = PortTrade_GetScreenKind();
            if (try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
                return;
            }
            if (kind == 0) {
                int hit = -1;
                if (mx >= 165.0f && mx <= 480.0f) {
                    if (my >= 200.0f && my < 228.0f) {
                        hit = 0;
                    } else if (my >= 228.0f && my <= 256.0f) {
                        hit = 1;
                    }
                }
                if (act && hit >= 0 && trade_context.active_list != hit) {
                    Sound_PlayMenu(1);
                    trade_context.active_list = hit;
                }
            } else if (kind == 1) {
                if (left_clicked && mx >= 350.0f && mx <= 455.0f && my >= 394.0f && my <= 434.0f) {
                    *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_TRIANGLE;
                    return;
                }
                update_ring_list_mouse(trade_stock_list_top[0], trade_stock_list_cursor[0],
                                       trade_stock_list_page_mark[0], model_load_shown.done != 0, act, left_clicked,
                                       mx, my, menu_buttons_io, step_trade_stock_cb, jump_trade_stock_cb, NULL);
            } else if ((kind == 2 || kind == 4) && trade_panel_shown == 0) {
                if (left_clicked && my >= 236.0f && my <= 276.0f) {
                    if (mx >= 180.0f && mx <= 260.0f) {
                        Sound_PlayMenu(1);
                        trade_context.active_list--;
                        *menu_buttons_io &= ~PAD_CROSS;
                    } else if (mx >= 380.0f && mx <= 465.0f) {
                        Sound_PlayMenu(1);
                        trade_context.active_list++;
                        *menu_buttons_io &= ~PAD_CROSS;
                    }
                }
            } else if (kind == 3) {
                if (left_clicked && mx >= 350.0f && mx <= 455.0f && my >= 394.0f && my <= 434.0f) {
                    *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_TRIANGLE;
                    return;
                }
                update_ring_list_mouse(item_list_top[0], item_list_cursor[0], item_list_page_mark[0],
                                       model_load_shown.done != 0, act, left_clicked, mx, my, menu_buttons_io,
                                       step_context_item_cb, jump_context_item_cb, &trade_context);
            }
        }
        return;
    }
    if (smith_run_step != 0) {
        if (smith_screen_state == 1 && modal_input_locked == 0) {
            int kind = PortSmith_GetScreenKind();
            if (try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
                return;
            }
            if (kind == 0 && smith_choices_active != 0) {
                int hit = -1;
                if (mx >= 165.0f && mx <= 480.0f) {
                    for (i = 0; i < 3; i++) {
                        float y0 = 188.0f + (float)i * 26.0f;
                        if (my >= y0 && my < y0 + 26.0f) {
                            hit = (int)i;
                            break;
                        }
                    }
                }
                if (act && hit >= 0 && smith_context.active_list != hit) {
                    Sound_PlayMenu(1);
                    smith_context.active_list = hit;
                }
            } else if (kind == 1 || (kind == 3 && smith_confirm_shown == 0)) {
                if (left_clicked && mx >= 350.0f && mx <= 455.0f && my >= 394.0f && my <= 434.0f) {
                    *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_TRIANGLE;
                    return;
                }
                update_ring_list_mouse(item_list_top[0], item_list_cursor[0], item_list_page_mark[0],
                                       model_load_shown.done != 0, act, left_clicked, mx, my, menu_buttons_io,
                                       step_context_item_cb, jump_context_item_cb, &smith_context);
            } else if (kind == 4) {
                int hit = -1;
                if (mx >= 125.0f && mx <= 290.0f) {
                    if (my >= 154.0f && my < 182.0f) {
                        hit = 0;
                    } else if (my >= 182.0f && my < 210.0f) {
                        hit = 1;
                    } else if (my >= 210.0f && my <= 240.0f) {
                        hit = 2;
                    }
                }
                if (act && hit >= 0 && smith_upgrade_choice != hit) {
                    Sound_PlayMenu(1);
                    smith_upgrade_choice = (s8)hit;
                }
            } else if (kind == 5) {
                if (left_clicked && mx >= 350.0f && mx <= 455.0f && my >= 394.0f && my <= 434.0f) {
                    *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_TRIANGLE;
                    return;
                }
                update_ring_list_mouse(smith_collect_list_top[0], smith_collect_list_cursor[0],
                                       smith_collect_list_page_mark[0], model_load_shown.done != 0, act, left_clicked,
                                       mx, my, menu_buttons_io, step_smith_collect_cb, jump_smith_collect_cb, NULL);
            }
        }
        return;
    }

    /* 3. Menu_Run screens */
    if (menu_run_step == 0 || menu_step != 1) {
        return;
    }

    /* 3a. Startup Memory Card Check (Menu_UpdateCardCheck, menu_mode == 4) */
    if (menu_mode == 4) {
        if (card_screen_state.input_locked == 0 && card_screen_state.dialog_id == 9) {
            int hit = -1;
            if (mx >= 140.0f && mx <= 500.0f) {
                if (my >= 292.0f && my < 324.0f) {
                    hit = 0;
                } else if (my >= 324.0f && my <= 358.0f) {
                    hit = 1;
                }
            }
            if (act && hit >= 0 && card_screen_state.selected_card != hit) {
                Sound_PlayMenu(1);
                card_screen_state.selected_card = (s8)hit;
            }
        }
        return;
    }

    /* Native PC Option & Key Config overlays */
    if (is_keyconf_open() || is_option_open()) {
        if (try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
            return;
        }
        if ((left_clicked || left_held) && (is_option_open() || port_keyconf_menu.button_prompt == 0)) {
            *menu_buttons_io &= ~PAD_CROSS;
        }
        return;
    }

    /* 3c. Main Menu (Menu_UpdateMain) - checked before 3b so stale card state cannot shadow pause menu */
    if (menu_mode == 0 && main_menu_state == 1 && menu_input_enabled != 0) {
        int hit = -1;
        int over_page = (mx >= 412.0f && mx <= 526.0f && my >= 334.0f && my <= 364.0f);
        port_main_status_ui.hovered = over_page ? 1 : 0;
        if (left_clicked && over_page) {
            PortMenu_ToggleMainStatusPage();
            *menu_buttons_io &= ~PAD_CROSS;
            return;
        }
        if (try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
            return;
        }
        for (i = 0; main_parts != NULL && i < main_part_count; i++) {
            if (main_parts[i].handler_index == 1 && main_parts[i].slot >= 0 && main_parts[i].slot < 6 &&
                main_parts[i].slot != 3) {
                float x0 = (float)(main_parts[i].xyz0.X >> 4) - 1728.0f - 24.0f;
                float x1 = (float)(main_parts[i].xyz1.X >> 4) - 1728.0f + 36.0f;
                float y0 = (float)(((main_parts[i].xyz0.Y >> 4) - 1936) * 2) - 10.0f;
                float y1 = (float)(((main_parts[i].xyz1.Y >> 4) - 1936) * 2) + 10.0f;
                if (mx >= x0 && mx <= x1 && my >= y0 && my <= y1) {
                    hit = main_parts[i].slot;
                    break;
                }
            }
        }
        if (act && hit >= 0 && main_menu_line != hit) {
            Sound_PlayMenu(1);
            main_menu_line = (s8)hit;
        }
        if (left_clicked && hit < 0) {
            *menu_buttons_io &= ~PAD_CROSS;
        }
        return;
    }

    /* 3b. Load Game Memory Card Slot & Save Data List (Menu_UpdateCardSlot & Menu_UpdateSaveList) */
    if (card_screen_state.check_finished != 0 && card_screen_state.is_leaving == 0 &&
        (menu_mode == 1 ||
         (menu_mode == 0 && main_menu_line == 6 && system_menu_line == 0 && main_menu_state == 0))) {
        int in_save_list = (save_list_opener != NULL && menu_screen_handler != save_list_opener);

        if (try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
            return;
        }
        if (!in_save_list) {
            if (card_screen_state.input_locked == 0 && card_screen_state.card_op_running == 0 &&
                system_screen_state == 1 && card_screen_state.dialog_id == -1) {
                int hit = -1;
                if (my >= 125.0f && my <= 315.0f) {
                    if (mx >= 115.0f && mx <= 290.0f) {
                        hit = 0;
                    } else if (mx >= 350.0f && mx <= 525.0f) {
                        hit = 1;
                    }
                }
                if (act && hit >= 0 && card_screen_state.selected_card != hit) {
                    Sound_PlayMenu(1);
                    card_screen_state.selected_card = (s8)hit;
                }
            }
        } else if (card_screen_state.input_locked == 0 && card_screen_state.card_op_running == 0) {
            if (card_screen_state.list_step == -1) {
                int hit = -1;
                if (mx >= 20.0f && mx <= 620.0f) {
                    for (i = 0; i < 3; i++) {
                        float y0 = 90.0f + (float)i * 104.0f;
                        if (my >= y0 && my <= y0 + 102.0f) {
                            if (((card_save_mask >> i) & 1) != 0 ||
                                MENU_SCREEN_SAVES(&card_screen_state)->save_state[i] != 0) {
                                hit = (int)i;
                            }
                            break;
                        }
                    }
                }
                if (act && hit >= 0 && card_screen_state.selected_save != hit) {
                    Sound_PlayMenu(1);
                    card_screen_state.selected_save = (s8)hit;
                }
            } else if (card_screen_state.list_step == 8) {
                int hit = -1;
                if (mx >= 135.0f && mx <= 510.0f) {
                    if (my >= 240.0f && my < 268.0f) {
                        hit = 0;
                    } else if (my >= 268.0f && my <= 298.0f) {
                        hit = 1;
                    }
                }
                if (act && hit >= 0 && card_screen_state.confirm_choice != hit) {
                    Sound_PlayMenu(1);
                    card_screen_state.confirm_choice = (s8)hit;
                }
            }
        }
        return;
    }

    /* 3d. System / Pause Menu (Menu_UpdateSystem) */
    if (menu_mode == 0 && (main_menu_line == 6 || IngameConfig_IsPauseMenuActive()) && main_menu_state == 0 &&
        menu_input_enabled != 0 && !is_keyconf_open() && !is_option_open() && PortMenu_GetScreenKind() == 4) {
        if (try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
            return;
        }
        if (system_screen_state == 1) {
            int hit = -1;
            if (IngameConfig_IsPauseMenuActive()) {
                if (mx >= 247.0f && mx <= 393.0f && my >= 144.0f && my < 144.0f + 5.0f * 34.0f) {
                    int s = (int)((my - 144.0f) / 34.0f);
                    float y0 = 144.0f + (float)s * 34.0f;
                    if (s >= 0 && s < 5 && my <= y0 + 32.0f) {
                        hit = s;
                    }
                }
            } else {
                for (i = 0; system_parts != NULL && i < system_part_count; i++) {
                    if (system_parts[i].handler_index == 1 && system_parts[i].slot >= 0 && system_parts[i].slot < 5) {
                        float x0 = (float)(system_parts[i].xyz0.X >> 4) - 1728.0f - 24.0f;
                        float x1 = (float)(system_parts[i].xyz1.X >> 4) - 1728.0f + 36.0f;
                        float y0 = (float)(((system_parts[i].xyz0.Y >> 4) - 1936) * 2) - 8.0f;
                        float y1 = (float)(((system_parts[i].xyz1.Y >> 4) - 1936) * 2) + 8.0f;
                        if (mx >= x0 && mx <= x1 && my >= y0 && my <= y1) {
                            hit = system_parts[i].slot;
                            break;
                        }
                    }
                }
            }
            if (act && hit >= 0 && system_menu_line != hit) {
                Sound_PlayMenu(1);
                system_menu_line = hit;
            }
            if (left_clicked && hit < 0) {
                *menu_buttons_io &= ~PAD_CROSS;
            }
        } else if (system_screen_state == 4) {
            int hit = -1;
            if (mx >= 165.0f && mx <= 480.0f) {
                if (my >= 222.0f && my < 250.0f) {
                    hit = 0;
                } else if (my >= 250.0f && my <= 278.0f) {
                    hit = 1;
                }
            }
            if (act && hit >= 0 && quit_choice != hit) {
                Sound_PlayMenu(1);
                quit_choice = hit;
            }
            if (left_clicked && hit < 0) {
                *menu_buttons_io &= ~PAD_CROSS;
            }
        }
        return;
    }

    /* 3e. Brightness Screen (Menu_UpdateBrightness) */
    if (menu_input_enabled != 0 && system_screen_state == 1 && PortMenu_GetScreenKind() == 3) {
        if (try_footer_back_click(mx, my, left_clicked, 1, menu_buttons_io)) {
            return;
        }
        if (left_clicked && my >= 394.0f && my <= 434.0f) {
            if (mx >= 155.0f && mx <= 245.0f) {
                *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_LEFT;
                return;
            }
            if (mx >= 275.0f && mx <= 365.0f) {
                *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_RIGHT;
                return;
            }
        }
        if ((left_clicked || left_held) && mx >= 105.0f && mx <= 535.0f && my >= 315.0f && my <= 395.0f) {
            int level = (int)floorf((mx - 122.0f) / (512.0f - 122.0f) * 16.0f + 0.5f);
            if (level < 0) {
                level = 0;
            } else if (level > 16) {
                level = 16;
            }
            if (game_options[10] != (u8)level) {
                Sound_PlayMenu(1);
                game_options[10] = (u8)level;
            }
            *menu_buttons_io &= ~PAD_CROSS;
        }
        return;
    }

    /* 3f. Use Item, Key Items, Magic, Equipment, Status, Diary & Arrange submenus */
    if (menu_mode == 0 && main_menu_state == 0) {
        /* Sub-pages like Menu_UpdateRecollectionPage listen to PAD_CIRCLE even with menu_input_enabled == 0 */
        if (main_menu_line == 4 && try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
            return;
        }
        if (PortMenu_GetScreenKind() == 2) {
            int active = (equip_state == 1 && menu_input_enabled != 0);
            EquipUi_HandleMenuMouse(mx, my, active ? mouse_moved : 0, active ? left_clicked : 0,
                                    active ? right_clicked : 0, active ? left_held : 0, menu_buttons_io);
            return;
        }
        if (menu_input_enabled == 0) {
            return;
        }
        if (main_menu_line == 0) {
            if (use_item_state == 1) {
                if (QuickSlots_HandleUseItemMouse(mx, my, left_clicked, right_clicked, menu_buttons_io)) {
                    return;
                }
                if (left_clicked && my >= 394.0f && my <= 434.0f && mx >= 350.0f && mx <= 455.0f) {
                    *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_SQUARE;
                    return;
                }
                if (try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
                    return;
                }
                update_ring_list_mouse(item_list_top[0], item_list_cursor[0], item_list_page_mark[0],
                                       model_load_shown.done != 0, act, left_clicked, mx, my, menu_buttons_io,
                                       step_context_item_cb, jump_context_item_cb, (void *)D_005CE0E0);
            } else if (use_item_state == 0 && key_items_state == 1) {
                if (left_clicked) {
                    if (mx >= 350.0f && mx <= 455.0f && my >= 394.0f && my <= 434.0f) {
                        *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_SQUARE;
                        return;
                    }
                    if (try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
                        return;
                    }
                    if (mx >= 8.0f && mx <= 56.0f && my >= 78.0f && my <= 126.0f) {
                        *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_UP;
                        return;
                    }
                    if (mx >= 8.0f && mx <= 56.0f && my >= 358.0f && my <= 404.0f) {
                        *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_DOWN;
                        return;
                    }
                    *menu_buttons_io &= ~PAD_CROSS;
                }
            }
        } else if (main_menu_line == 1 && cast_spell_state == 1) {
            if (try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
                return;
            }
            update_ring_list_mouse(castable_spell_top[0], castable_spell_cursor[0], castable_spell_page_mark[0],
                                   model_load_shown.done != 0, act, left_clicked, mx, my, menu_buttons_io,
                                   step_spell_cb, jump_spell_cb, NULL);
        } else if (main_menu_line == 3 && key_items_state == 1) {
            if (try_footer_back_click(mx, my, left_clicked, 0, menu_buttons_io)) {
                return;
            }
        } else if (main_menu_line == 4 && recollection_state == 1) {
            update_recollection_mouse(act, left_clicked, mx, my, menu_buttons_io);
        } else if (main_menu_line == 5 && Bestiary_IsOpen()) {
            Bestiary_HandleMenuMouse(1, mouse_moved, left_held, left_clicked, mx, my, menu_buttons_io);
        }
    }
}

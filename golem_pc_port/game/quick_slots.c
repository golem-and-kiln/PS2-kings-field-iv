/* Quick slots game side (port/include/port/quick_slots.h):
   - identifies consumable items (excluding arrows, key items, equipment, weapons, and spells);
   - reconciles depleted items out of fixed quick slots 1..4 and auto-populates pickups into empty slots;
   - polls rebindable quick-slot actions 1..4 during gameplay and triggers Player_UseItem via GameStatus;
   - updates HUD readout (Hud_Draw), Use Item star column, and the centered 4-slot star picker popup. */
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "core/file.h"
#include "core/game.h"
#include "input/pad.h"
#include "item/item.h"
#include "map/map.h"
#include "player/player.h"
#include "ui/menu.h"

#include "port/automap.h"
#include "port/host.h"
#include "port/platform.h"
#include "port/quick_slots.h"
#include "port/quicksave.h"

extern PlayerState player_state;
extern GameStatus game_status;
extern LevelDef item_name_defs[ITEM_COUNT];
extern ItemCommonDef item_common_defs[150];
extern u8 item_counts[ITEM_COUNT];
extern sptr D_00447000[4];
extern int fade_frames_left;
extern int fade_frames;

s32 Sound_PlayMenu(s32 sound_id);
const char *Quick_WhyNotInPlay(void); /* game/quicksave.c */

static u8 prev_counts[ITEM_COUNT];
static int prev_valid;
static int tri_prev;
static unsigned short picker_pad_prev;

int QuickSlots_IsConsumable(int item) {
    if (item <= 0 || item >= ITEM_WEAPON_FIRST) {
        return 0;
    }
    if (item >= ITEM_ARROW && item <= ITEM_WIDDAS_ARROW) {
        return 0;
    }
    if ((item_name_defs[item].state & 1) == 0) {
        return 0;
    }
    if (item_common_defs[item].type != 0) {
        return 0;
    }
    if (item_common_defs[item].use_mode != 0 && item_common_defs[item].use_mode != 2) {
        return 0;
    }
    return 1;
}

int QuickSlots_IsPickerOpen(void) {
    return port_quick_slots_menu.picker_open != 0;
}

static void decode_item_name(int item, char *out, size_t size) {
    const u16 *codes;
    size_t n = 0;
    int i, space = 0;

    if (out == NULL || size == 0) {
        return;
    }
    out[0] = '\0';
    if (item <= 0 || item >= ITEM_COUNT) {
        return;
    }
    codes = (const u16 *)&item_name_defs[item];
    for (i = 0; i < 0x30 / 2 && codes[i] != 0xFFFF && n + 1 < size; i++) {
        u16 c = codes[i];
        if ((c & 0xFF00u) == 0x0800u) {
            char ch = (char)((c & 0xFFu) + 0x20u);
            if (ch == ' ' && (n == 0 || space)) {
                continue;
            }
            out[n++] = ch;
            space = (ch == ' ');
        } else if (c == 0x8000u && n > 0 && !space) {
            out[n++] = ' ';
            space = 1;
        }
    }
    while (n > 0 && out[n - 1] == ' ') {
        n--;
    }
    out[n] = '\0';
    if (out[0] == '\0') {
        snprintf(out, size, "Item %d", item);
    }
}

static void refresh_menu_slots(void) {
    int i, r;
    port_quick_slots_menu.starred_count = port_quick_slots_count(&port_quick_slots);
    for (i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
        int id = port_quick_slots.items[i];
        port_quick_slots_menu.slot_items[i] = id;
        if (id > 0 && id < ITEM_COUNT && item_counts[id] > 0) {
            port_quick_slots_menu.slot_file_numbers[i] = (int)item_name_defs[id].file_number;
            port_quick_slots_menu.slot_counts[i] = item_counts[id];
            decode_item_name(id, port_quick_slots_menu.slot_names[i], PORT_QUICK_SLOTS_NAME);
        } else {
            port_quick_slots_menu.slot_file_numbers[i] = -1;
            port_quick_slots_menu.slot_counts[i] = 0;
            port_quick_slots_menu.slot_names[i][0] = '\0';
        }
    }
    for (r = 0; r < port_quick_slots_menu.row_count && r < PORT_QUICK_SLOTS_MENU_ROWS; r++) {
        int id = port_quick_slots_menu.items[r];
        int cons = port_quick_slots_menu.consumable[r];
        int idx = cons ? port_quick_slots_find(&port_quick_slots, id) : -1;
        port_quick_slots_menu.starred[r] = idx >= 0 ? 1 : 0;
        port_quick_slots_menu.slot_index[r] = idx;
    }
}

static void open_picker_for_item(int item, int default_slot) {
    port_quick_slots_menu.picker_open = 1;
    port_quick_slots_menu.picker_item = item;
    port_quick_slots_menu.picker_file_number =
        (item > 0 && item < ITEM_COUNT) ? (int)item_name_defs[item].file_number : -1;
    decode_item_name(item, port_quick_slots_menu.picker_item_name, PORT_QUICK_SLOTS_NAME);
    port_quick_slots_menu.picker_hover_slot = default_slot;
    port_quick_slots_menu.picker_hover_close = 0;
}

static void close_picker(void) {
    port_quick_slots_menu.picker_open = 0;
    port_quick_slots_menu.picker_item = 0;
    port_quick_slots_menu.picker_file_number = -1;
    port_quick_slots_menu.picker_item_name[0] = '\0';
    port_quick_slots_menu.picker_hover_slot = -1;
    port_quick_slots_menu.picker_hover_close = 0;
}

static void sync_inventory(int allow_pickup) {
    int changed;
    int item;

    if (!prev_valid) {
        memcpy(prev_counts, item_counts, ITEM_COUNT);
        prev_valid = 1;
        if (port_quick_slots_reconcile(&port_quick_slots, item_counts, ITEM_COUNT, QuickSlots_IsConsumable)) {
            port_quick_slots_changed();
        }
        return;
    }
    changed = port_quick_slots_reconcile(&port_quick_slots, item_counts, ITEM_COUNT, QuickSlots_IsConsumable);
    if (allow_pickup) {
        for (item = 1; item < ITEM_WEAPON_FIRST; item++) {
            if (item_counts[item] > prev_counts[item] && QuickSlots_IsConsumable(item)) {
                if (port_quick_slots_on_pickup(&port_quick_slots, item)) {
                    int idx = port_quick_slots_find(&port_quick_slots, item);
                    if (idx >= 0 && idx < PORT_QUICK_SLOTS_COUNT) {
                        port_quick_slots_hud.pickup_flash_vblank[idx] = port_vblank_count();
                    }
                    changed = 1;
                }
            }
        }
    }
    memcpy(prev_counts, item_counts, ITEM_COUNT);
    if (changed) {
        port_quick_slots_changed();
    }
}

void QuickSlots_OnNewGame(void) {
    if (port_quick_slots_new_game()) {
        memset(prev_counts, 0, sizeof(prev_counts));
        prev_valid = 1;
        tri_prev = 0;
        picker_pad_prev = 0;
    }
}

void QuickSlots_OnSaveLoaded(void) {
    port_quick_slots_take_reloaded();
    memcpy(prev_counts, item_counts, ITEM_COUNT);
    prev_valid = 1;
    tri_prev = 0;
    picker_pad_prev = 0;
    close_picker();
    if (port_quick_slots_reconcile(&port_quick_slots, item_counts, ITEM_COUNT, QuickSlots_IsConsumable)) {
        port_quick_slots_changed();
    }
    port_quick_slots_clear_keys();
}

void QuickSlots_Poll(void) {
    int in_play;
    int slot;

    port_quick_slots_load_live();
    if (port_quick_slots_new_game()) {
        memset(prev_counts, 0, sizeof(prev_counts));
        prev_valid = 1;
    }
    if (port_quick_slots_take_reloaded()) {
        memcpy(prev_counts, item_counts, ITEM_COUNT);
        prev_valid = 1;
    }
    in_play = (Quick_WhyNotInPlay() == NULL && !game_status.paused && player_state.hp_now > 0);
    sync_inventory(in_play);
    if (!in_play || port_automap_full_open()) {
        port_quick_slots_clear_keys();
        return;
    }
    for (slot = 0; slot < PORT_QUICK_SLOTS_COUNT; slot++) {
        if (port_quick_slots_take_slot(slot)) {
            if (!game_status.bit6 && game_status.item_use_cooldown <= 0) {
                int item = port_quick_slots.items[slot];
                if (item > 0 && item < ITEM_COUNT && item_counts[item] > 0 && QuickSlots_IsConsumable(item)) {
                    game_status.item_to_use = item;
                    game_status.bit6 = TRUE;
                    port_quick_slots_hud.use_flash_vblank = port_vblank_count();
                    port_quick_slots_hud.use_flash_slot = slot;
                    break;
                }
            }
        }
    }
}

void QuickSlots_TrackHud(void) {
    float alpha = 1.0f;
    int i;

    if (D_00447000[3] == 1 && fade_frames > 0) {
        int fade = (fade_frames_left << 7) / fade_frames;
        alpha = 1.0f - (float)fade / 128.0f;
    } else if (D_00447000[3] == -1 && fade_frames > 0) {
        int fade = 0x80 - (fade_frames_left << 7) / fade_frames;
        alpha = 1.0f - (float)fade / 128.0f;
    }
    if (alpha < 0.0f) {
        alpha = 0.0f;
    } else if (alpha > 1.0f) {
        alpha = 1.0f;
    }
    if (game_status.paused || player_state.hp_now <= 0) {
        alpha = 0.0f;
    }

    port_quick_slots_hud.vblank = port_vblank_count();
    port_quick_slots_hud.alpha = alpha;
    port_quick_slots_hud.active = port_quick_slots.active;
    for (i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
        int id = port_quick_slots.items[i];
        port_quick_slots_hud.items[i] = id;
        if (id > 0 && id < ITEM_COUNT && item_counts[id] > 0) {
            port_quick_slots_hud.file_numbers[i] = (int)item_name_defs[id].file_number;
            port_quick_slots_hud.counts[i] = item_counts[id];
            decode_item_name(id, port_quick_slots_hud.names[i], PORT_QUICK_SLOTS_NAME);
        } else {
            port_quick_slots_hud.file_numbers[i] = -1;
            port_quick_slots_hud.counts[i] = 0;
            port_quick_slots_hud.names[i][0] = '\0';
        }
    }
}

unsigned short QuickSlots_TrackUseItem(struct MenuItem *top, struct MenuItem *cursor, struct MenuItem *page_mark,
                                        signed char state, signed char input_enabled, unsigned short menu_buttons,
                                        float alpha255) {
    float alpha;
    struct MenuItem *item;
    int row;

    if (port_quick_slots_reconcile(&port_quick_slots, item_counts, ITEM_COUNT, QuickSlots_IsConsumable)) {
        port_quick_slots_changed();
    }

    alpha = alpha255 / 128.0f;
    if (alpha < 0.0f) {
        alpha = 0.0f;
    } else if (alpha > 1.0f) {
        alpha = 1.0f;
    }

    port_quick_slots_menu.vblank = port_vblank_count();
    port_quick_slots_menu.alpha = alpha;
    port_quick_slots_menu.row_count = 0;

    if (top != NULL && cursor != NULL) {
        item = top;
        for (row = 0; row < PORT_QUICK_SLOTS_MENU_ROWS && item != NULL; row++, item = item->prev) {
            int id = item->item_number;
            int cons = QuickSlots_IsConsumable(id);
            port_quick_slots_menu.items[row] = id;
            port_quick_slots_menu.consumable[row] = cons;
            port_quick_slots_menu.row_count = row + 1;
            if (page_mark != NULL && page_mark->prev == item) {
                break;
            }
        }
    }

    if (state != 1 || input_enabled == 0) {
        tri_prev = 0;
        picker_pad_prev = 0;
        port_quick_slots_menu.hover_row = -1;
        close_picker();
        refresh_menu_slots();
        return menu_buttons;
    }

    if (port_quick_slots_menu.picker_open) {
        int pid = port_quick_slots_menu.picker_item;
        if (pid <= 0 || pid >= ITEM_COUNT || item_counts[pid] == 0 || !QuickSlots_IsConsumable(pid)) {
            close_picker();
            picker_pad_prev = menu_buttons;
            refresh_menu_slots();
            return 0;
        }
        unsigned short edges = (unsigned short)(menu_buttons & ~picker_pad_prev);
        picker_pad_prev = menu_buttons;
        if (edges & PAD_CIRCLE) {
            Sound_PlayMenu(2);
            close_picker();
        } else if (edges & (PAD_LEFT | PAD_RIGHT)) {
            int cur = port_quick_slots_menu.picker_hover_slot;
            if (cur < 0 || cur >= PORT_QUICK_SLOTS_COUNT) {
                cur = 0;
            } else {
                cur = (cur + ((edges & PAD_RIGHT) ? 1 : (PORT_QUICK_SLOTS_COUNT - 1))) % PORT_QUICK_SLOTS_COUNT;
            }
            port_quick_slots_menu.picker_hover_slot = cur;
            Sound_PlayMenu(1);
        } else if (edges & PAD_CROSS) {
            int cur = port_quick_slots_menu.picker_hover_slot;
            if (cur >= 0 && cur < PORT_QUICK_SLOTS_COUNT) {
                port_quick_slots_set(&port_quick_slots, cur, pid);
                Sound_PlayMenu(0);
                port_quick_slots_changed();
                close_picker();
            }
        }
        refresh_menu_slots();
        return 0;
    }

    picker_pad_prev = menu_buttons;
    if (cursor != NULL) {
        int tri_now = (menu_buttons & PAD_TRIANGLE) != 0;
        if (tri_now && !tri_prev && QuickSlots_IsConsumable(cursor->item_number)) {
            int id = cursor->item_number;
            if (port_quick_slots_find(&port_quick_slots, id) >= 0) {
                port_quick_slots_remove(&port_quick_slots, id);
                Sound_PlayMenu(2);
                port_quick_slots_changed();
            } else {
                Sound_PlayMenu(0);
                open_picker_for_item(id, 0);
            }
            menu_buttons = (unsigned short)(menu_buttons & ~PAD_TRIANGLE);
        }
        tri_prev = tri_now;
    } else {
        tri_prev = 0;
    }

    refresh_menu_slots();
    return menu_buttons;
}

int QuickSlots_HandleUseItemMouse(float mx, float my, int left_clicked, int right_clicked,
                                  unsigned int *menu_buttons_io) {
    if (port_quick_slots_menu.picker_open) {
        int hover_slot = -1;
        int s;

        port_quick_slots_menu.hover_row = -1;
        port_quick_slots_menu.picker_hover_close =
            (mx >= PORT_QS_POPUP_CLOSE_X0 && mx <= PORT_QS_POPUP_CLOSE_X1 && my >= PORT_QS_POPUP_CLOSE_Y0 &&
             my <= PORT_QS_POPUP_CLOSE_Y1)
                ? 1
                : 0;

        for (s = 0; s < PORT_QUICK_SLOTS_COUNT; s++) {
            float sx0 = PORT_QS_POPUP_SLOT_X0 + (float)s * (PORT_QS_POPUP_SLOT_W + PORT_QS_POPUP_SLOT_GAP);
            float sx1 = sx0 + PORT_QS_POPUP_SLOT_W;
            if (mx >= sx0 && mx <= sx1 && my >= PORT_QS_POPUP_SLOT_Y0 &&
                my <= PORT_QS_POPUP_SLOT_Y0 + PORT_QS_POPUP_SLOT_H) {
                hover_slot = s;
                break;
            }
        }
        port_quick_slots_menu.picker_hover_slot = hover_slot;

        if (right_clicked) {
            Sound_PlayMenu(2);
            close_picker();
            refresh_menu_slots();
        } else if (left_clicked) {
            if (port_quick_slots_menu.picker_hover_close) {
                Sound_PlayMenu(2);
                close_picker();
                refresh_menu_slots();
            } else if (hover_slot >= 0 && hover_slot < PORT_QUICK_SLOTS_COUNT) {
                port_quick_slots_set(&port_quick_slots, hover_slot, port_quick_slots_menu.picker_item);
                Sound_PlayMenu(0);
                port_quick_slots_changed();
                close_picker();
                refresh_menu_slots();
            }
        }

        if (menu_buttons_io != NULL) {
            *menu_buttons_io &= ~(PAD_CROSS | PAD_CIRCLE | PAD_SQUARE | PAD_TRIANGLE | PAD_UP | PAD_DOWN | PAD_LEFT |
                                  PAD_RIGHT);
        }
        return 1;
    }

    port_quick_slots_menu.hover_row = -1;
    if (mx >= 298.0f && mx <= 340.0f && my >= 102.0f && my < 256.0f) {
        int hit_row = (int)((my - 102.0f) / 22.0f);
        if (hit_row >= 0 && hit_row < port_quick_slots_menu.row_count && port_quick_slots_menu.consumable[hit_row]) {
            port_quick_slots_menu.hover_row = hit_row;
            if (left_clicked) {
                int id = port_quick_slots_menu.items[hit_row];
                if (port_quick_slots_find(&port_quick_slots, id) >= 0) {
                    port_quick_slots_remove(&port_quick_slots, id);
                    Sound_PlayMenu(2);
                    port_quick_slots_changed();
                } else {
                    Sound_PlayMenu(0);
                    open_picker_for_item(id, -1);
                }
                refresh_menu_slots();
                if (menu_buttons_io != NULL) {
                    *menu_buttons_io &= ~PAD_CROSS;
                }
                return 1;
            }
        }
    }
    return 0;
}

/* Dark Souls-style Equipment screen game-side state builder, command processor & controller navigation. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "core/game.h"
#include "effect/effect.h"
#include "input/pad.h"
#include "item/item.h"
#include "player/player.h"
#include "ui/menu.h"
#include "ui/message.h"

#include "port/controls.h"
#include "port/equip_ui.h"
#include "port/host.h"
#include "port/ingame_config.h"
#include "port/platform.h"
#include "port/stats.h"
#include "port/weapon_sets.h"

#define SPELLS_COUNT 91
#define WEAPONS_COUNT 70
#define VISIBLE_CANDIDATE_ROWS 6
#define CMD_QUEUE_CAP 32

#define SPELL_IS_SET(spell) \
    (spell_levels[((spell) - 1) / 15][(((spell) - 1) / 3) % 5] == ((spell) - 1) % 3 + 1)

extern PlayerState player_state;
extern LevelDef item_name_defs[ITEM_COUNT];
extern PlayerItemDef weapon_defs[WEAPONS_COUNT];
extern LevelRecordDef worn_defs[160];
extern LevelRecord weapon_level_records[WEAPONS_COUNT];
extern LevelRecord worn_item_level_records[160];
extern FxTableEntry fx_table[];
extern u8 item_counts[ITEM_COUNT];
extern u8 spell_levels[6][5];
extern u16 menu_buttons;
extern sptr menu_heap;
extern s32 equip_group_shown;
extern f32 equip_weapon_model_angle;

s32 Sound_PlayMenu(s32);
void Player_RecomputeStats(void);
void PortMenu_SyncEquipEntry(int group, int index);
void PortMenu_QueueWornModelReload(int group);
void PortMenu_RequestCloseEquip(void);

typedef struct {
    int group;          /* MenuItem.group: 0 weapon, 1 magic, 2 shield, 3..9 armor/acc */
    int equip_idx;      /* EQUIP_* index for worn gear, -1 otherwise */
    int worn_base;      /* first index in worn_defs/worn_item_level_records */
    int count;          /* number of items in group */
    const char *label;
} SlotDef;

static const SlotDef k_slots[EQUIP_UI_SLOT_COUNT] = {
    {0, -1, 0, 70, "Weapon 1"},
    {0, -1, 0, 70, "Weapon 2"},
    {2, EQUIP_SHIELD, 0, 30, "Shield"},
    {1, -1, 0, SPELLS_COUNT, "Magic"},
    {3, EQUIP_HELM, 30, 25, "Helm"},
    {4, EQUIP_ARMOR, 55, 25, "Armor"},
    {5, EQUIP_GAUNTLET, 80, 25, "Gauntlet"},
    {6, EQUIP_BOOT, 105, 25, "Boots"},
    {7, EQUIP_RING, 130, 10, "Ring"},
    {8, EQUIP_BRACELET, 140, 10, "Bracelet"},
    {9, EQUIP_AMULET, 150, 10, "Amulet"},
};

/* Grid navigation table for controller/keyboard: (row 0..2, col 0..3). */
static const int k_grid_rows[3][4] = {
    {EQUIP_UI_WEAPON1, EQUIP_UI_WEAPON2, EQUIP_UI_SHIELD, EQUIP_UI_MAGIC},
    {EQUIP_UI_HELM, EQUIP_UI_ARMOR, EQUIP_UI_GAUNTLET, EQUIP_UI_BOOT},
    {EQUIP_UI_RING, EQUIP_UI_BRACELET, EQUIP_UI_AMULET, EQUIP_UI_AMULET},
};
static const int k_slot_row[EQUIP_UI_SLOT_COUNT] = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2};
static const int k_slot_col[EQUIP_UI_SLOT_COUNT] = {0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2};

PortEquipUiState port_equip_ui;

typedef struct {
    PortEquipCmdKind kind;
    int arg;
} QueuedCmd;

static QueuedCmd s_cmd_queue[CMD_QUEUE_CAP];
static volatile int s_cmd_head = 0;
static volatile int s_cmd_tail = 0;

static int s_selected_slot = EQUIP_UI_WEAPON1;
static int s_editing_slot = -1;
static int s_editing_cursor = 0;
static int s_editing_scroll = 0;
static int s_show_desc = 0;
static int s_mannequin_dragging = 0;
static float s_drag_last_mx = 0.0f;

static void decode_u16_text(const u16 *codes, int max_units, char *out, size_t size, int allow_newlines) {
    size_t n = 0;
    int i, last_space = 0;

    if (out == NULL || size == 0) {
        return;
    }
    out[0] = '\0';
    if (codes == NULL) {
        return;
    }
    for (i = 0; i < max_units && codes[i] != 0xFFFF && n + 1 < size; i++) {
        u16 c = codes[i];
        if (c & 0x4000u) {
            continue;
        }
        if ((c & 0x8000u) != 0) {
            if (allow_newlines) {
                if (n > 0 && out[n - 1] != '\n') {
                    out[n++] = '\n';
                    last_space = 1;
                }
            } else if (n > 0 && !last_space) {
                out[n++] = ' ';
                last_space = 1;
            }
            continue;
        }
        if ((c & 0xFF00u) == 0x0800u) {
            char ch = (char)((c & 0xFFu) + 0x20u);
            if (ch == ' ' && (n == 0 || last_space)) {
                continue;
            }
            out[n++] = ch;
            last_space = (ch == ' ');
        } else if (c == 0x00FBu) {
            out[n++] = '-';
            last_space = 0;
        }
    }
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\n')) {
        n--;
    }
    out[n] = '\0';
}

static void decode_item_name(int item_id, char *out, size_t size) {
    if (item_id < 0 || item_id >= ITEM_COUNT) {
        if (out && size > 0) {
            out[0] = '\0';
        }
        return;
    }
    decode_u16_text((const u16 *)&item_name_defs[item_id], 0x30 / 2, out, size, 0);
}

static void decode_magic_name(int spell_id, char *out, size_t size) {
    if (spell_id < 0 || spell_id >= SPELLS_COUNT) {
        if (out && size > 0) {
            out[0] = '\0';
        }
        return;
    }
    decode_u16_text((const u16 *)&fx_table[spell_id], 0x34 / 2, out, size, 0);
}

static void decode_font_msg(int msg_id, char *out, size_t size) {
    sptr table;
    s32 entry;

    if (out == NULL || size == 0) {
        return;
    }
    out[0] = '\0';
    if (menu_heap == 0 || msg_id < 0) {
        return;
    }
    table = Message_GetFontText(menu_heap);
    if (table == 0) {
        return;
    }
    entry = ((const s32 *)table)[msg_id + 1];
    if (entry <= 0 || entry >= 0x100000) {
        return;
    }
    decode_u16_text((const u16 *)(table + entry), 256, out, size, 1);
}

static void format_weapon_bonuses(int weapon_idx, char *out, size_t size) {
    char base_bonus[PORT_EQUIP_BONUS];
    char m1[PORT_EQUIP_NAME], m2[PORT_EQUIP_NAME];
    const PlayerItemDef *def;
    size_t at = 0;

    if (out == NULL || size == 0) {
        return;
    }
    out[0] = '\0';
    if (weapon_idx <= 0 || weapon_idx >= WEAPONS_COUNT) {
        return;
    }
    PortStats_FormatItemBonuses(ITEM_WEAPON_FIRST + weapon_idx, base_bonus, sizeof(base_bonus));
    def = &weapon_defs[weapon_idx];
    if (def->action_handler_index != 2) {
        if (def->first_magic_id != 0xFFFF && def->first_magic_id < SPELLS_COUNT) {
            int w;
            decode_magic_name(def->first_magic_id, m1, sizeof(m1));
            w = snprintf(out + at, size - at, "Lv1 Magic: %s", m1);
            if (w > 0) {
                at += ((size_t)w < size - at) ? (size_t)w : (size - at - 1);
            }
        }
        if (def->second_magic_id != 0xFFFF && def->second_magic_id < SPELLS_COUNT && at + 1 < size) {
            int w;
            decode_magic_name(def->second_magic_id, m2, sizeof(m2));
            w = snprintf(out + at, size - at, "%sLv3 Magic: %s", at > 0 ? "; " : "", m2);
            if (w > 0) {
                at += ((size_t)w < size - at) ? (size_t)w : (size - at - 1);
            }
        }
    }
    if (base_bonus[0] != '\0' && at + 1 < size) {
        snprintf(out + at, size - at, "%s%s", at > 0 ? "; " : "", base_bonus);
    }
}

static void format_magic_bonuses(int spell_id, char *out, size_t size) {
    const FxTableEntry *fx;
    size_t at = 0;

    if (out == NULL || size == 0) {
        return;
    }
    out[0] = '\0';
    if (spell_id <= 0 || spell_id >= SPELLS_COUNT) {
        return;
    }
    fx = &fx_table[spell_id];
    if (fx->stats.heal_total > 0) {
        int w = snprintf(out + at, size - at, "Restores HP (%d)", (int)fx->stats.heal_total);
        if (w > 0) {
            at += ((size_t)w < size - at) ? (size_t)w : (size - at - 1);
        }
    }
    if (fx->stats.duration > 0 && at + 1 < size) {
        snprintf(out + at, size - at, "%sDuration %.1fs", at > 0 ? "; " : "",
                 (double)fx->stats.duration / 30.0);
    }
}

static int is_item_none(int slot, int raw_index) {
    if (slot == EQUIP_UI_WEAPON1 || slot == EQUIP_UI_WEAPON2 || slot == EQUIP_UI_MAGIC) {
        return raw_index == 0;
    }
    return raw_index == k_slots[slot].worn_base;
}

static int raw_index_to_item_id(int slot, int raw_index) {
    if (slot == EQUIP_UI_WEAPON1 || slot == EQUIP_UI_WEAPON2) {
        return ITEM_WEAPON_FIRST + raw_index;
    }
    if (slot == EQUIP_UI_MAGIC) {
        return raw_index;
    }
    return ITEM_WORN_FIRST + raw_index;
}

static void fill_candidate(int slot, int raw_index, PortEquipCandidate *c) {
    int item_id = raw_index_to_item_id(slot, raw_index);
    int i;

    memset(c, 0, sizeof(*c));
    c->item_id = item_id;
    c->raw_index = raw_index;
    c->is_magic = (slot == EQUIP_UI_MAGIC) ? 1 : 0;
    c->is_none = is_item_none(slot, raw_index);
    c->hand_kind = -1;
    c->ammo_count = -1;

    if (c->is_none) {
        c->file_number = -1;
        snprintf(c->name, sizeof(c->name), "%s", "None (Unequip)");
    } else if (c->is_magic) {
        const FxTableEntry *fx = &fx_table[raw_index];
        decode_magic_name(raw_index, c->name, sizeof(c->name));
        c->file_number = raw_index;
        c->level = (raw_index - 1) % 3 + 1;
        c->mp_cost = fx->mp_cost;
        for (i = 0; i < 9; i++) {
            c->stats[i] = fx->hit_checks[0].strengths.unk00[i];
        }
        decode_font_msg(MSG_MAGIC_TEXT_FIRST + raw_index, c->description, sizeof(c->description));
        format_magic_bonuses(raw_index, c->bonus_text, sizeof(c->bonus_text));
    } else if (slot == EQUIP_UI_WEAPON1 || slot == EQUIP_UI_WEAPON2) {
        const PlayerItemDef *def = &weapon_defs[raw_index];
        const LevelRecord *rec = &weapon_level_records[raw_index];
        int dur = port_durability_percent(rec->level);

        decode_item_name(item_id, c->name, sizeof(c->name));
        c->file_number = (int)item_name_defs[item_id].file_number;
        c->hand_kind = def->action_handler_index;
        c->level = rec->level_index + 1;
        c->has_durability = (def->action_handler_index < 2) ? 1 : 0;
        c->durability = (int)rec->level;
        c->weight_tenths = (int)item_name_defs[item_id].weight_tenths_of_pound;
        c->reach_tenths_ft = (int)(def->weapon_length_cm * 0.03281f * 10.0f);
        if (def->action_handler_index == 2) {
            c->ammo_count = item_counts[def->ammo_item_index];
        }
        for (i = 0; i < 3; i++) {
            c->stats[i] = (rec->gained_values[i] + def->attack_by_level[rec->level_index].values[i]) * dur / 100;
        }
        for (i = 3; i < 9; i++) {
            c->stats[i] = def->attack_by_level[rec->level_index].values[i] * dur / 100;
        }
        decode_font_msg(MSG_ITEM_TEXT_FIRST + item_id, c->description, sizeof(c->description));
        format_weapon_bonuses(raw_index, c->bonus_text, sizeof(c->bonus_text));
    } else {
        const LevelRecordDef *def = &worn_defs[raw_index];
        const LevelRecord *rec = &worn_item_level_records[raw_index];
        int dur = port_durability_percent(rec->level);

        decode_item_name(item_id, c->name, sizeof(c->name));
        c->file_number = (int)item_name_defs[item_id].file_number;
        c->has_durability = (slot >= EQUIP_UI_SHIELD && slot <= EQUIP_UI_BOOT) ? 1 : 0;
        c->durability = (int)rec->level;
        c->weight_tenths = (int)item_name_defs[item_id].weight_tenths_of_pound;
        for (i = 0; i < 3; i++) {
            c->stats[i] = (rec->gained_values[i] + def->base_values[i]) * dur / 100;
        }
        for (i = 3; i < 9; i++) {
            c->stats[i] = def->base_values[i] * dur / 100;
        }
        for (i = 0; i < 6; i++) {
            c->ailments[i] = def->worn_ailment_defence[i];
        }
        decode_font_msg(MSG_ITEM_TEXT_FIRST + item_id, c->description, sizeof(c->description));
        PortStats_FormatItemBonuses(item_id, c->bonus_text, sizeof(c->bonus_text));
    }

    if (slot == EQUIP_UI_WEAPON1 || slot == EQUIP_UI_WEAPON2) {
        int w1 = WeaponSets_GetSlotWeapon(0);
        int w2 = WeaponSets_GetSlotWeapon(1);
        int my_w = WeaponSets_GetSlotWeapon(slot);
        c->is_equipped_here = (raw_index == my_w) ? 1 : 0;
        if (!c->is_none) {
            if (raw_index == w1 && raw_index == w2) {
                snprintf(c->badge, sizeof(c->badge), "W1/2");
            } else if (raw_index == w1) {
                snprintf(c->badge, sizeof(c->badge), "W1");
            } else if (raw_index == w2) {
                snprintf(c->badge, sizeof(c->badge), "W2");
            }
        }
    } else if (slot == EQUIP_UI_SHIELD) {
        int active_s = player_state.equipment[EQUIP_SHIELD];
        int stowed_s = WeaponSets_GetStowedShield();
        int cur_s = (stowed_s != 0) ? stowed_s : active_s;
        c->is_equipped_here = (raw_index == cur_s) ? 1 : 0;
        if (!c->is_none && raw_index == cur_s) {
            snprintf(c->badge, sizeof(c->badge), "%s", (stowed_s != 0) ? "2H" : "E");
        }
    } else if (slot == EQUIP_UI_MAGIC) {
        c->is_equipped_here = (raw_index == player_state.equipped_magic) ? 1 : 0;
        if (!c->is_none && c->is_equipped_here) {
            snprintf(c->badge, sizeof(c->badge), "E");
        }
    } else {
        int eq_val = player_state.equipment[k_slots[slot].equip_idx];
        c->is_equipped_here = (raw_index == eq_val) ? 1 : 0;
        if (!c->is_none && c->is_equipped_here) {
            snprintf(c->badge, sizeof(c->badge), "E");
        }
    }
}

static void build_candidates(int slot, int reset_cursor) {
    int n = 0;
    int i;
    int equipped_idx = 0;

    if (slot < 0 || slot >= EQUIP_UI_SLOT_COUNT) {
        port_equip_ui.candidate_count = 0;
        return;
    }
    if (slot == EQUIP_UI_WEAPON1 || slot == EQUIP_UI_WEAPON2) {
        fill_candidate(slot, 0, &port_equip_ui.candidates[n++]);
        for (i = 1; i < WEAPONS_COUNT && n < PORT_EQUIP_MAX_CANDIDATES; i++) {
            int item_id = ITEM_WEAPON_FIRST + i;
            if (item_counts[item_id] != 0 && (item_name_defs[item_id].state & 1) &&
                weapon_level_records[i].in_smith_rings == 0) {
                fill_candidate(slot, i, &port_equip_ui.candidates[n++]);
            }
        }
    } else if (slot == EQUIP_UI_MAGIC) {
        fill_candidate(slot, 0, &port_equip_ui.candidates[n++]);
        for (i = 1; i < SPELLS_COUNT && n < PORT_EQUIP_MAX_CANDIDATES; i++) {
            if (SPELL_IS_SET(i) && fx_table[i].item_menu_magic == 0) {
                fill_candidate(slot, i, &port_equip_ui.candidates[n++]);
            }
        }
    } else {
        int base = k_slots[slot].worn_base;
        int count = k_slots[slot].count;
        fill_candidate(slot, base, &port_equip_ui.candidates[n++]);
        for (i = 1; i < count && n < PORT_EQUIP_MAX_CANDIDATES; i++) {
            int raw = base + i;
            int item_id = ITEM_WORN_FIRST + raw;
            if (item_counts[item_id] != 0 && (item_name_defs[item_id].state & 1) &&
                worn_item_level_records[raw].in_smith_rings == 0) {
                fill_candidate(slot, raw, &port_equip_ui.candidates[n++]);
            }
        }
    }

    port_equip_ui.candidate_count = n;
    for (i = 0; i < n; i++) {
        if (port_equip_ui.candidates[i].is_equipped_here) {
            equipped_idx = i;
            break;
        }
    }
    port_equip_ui.current_cmp = port_equip_ui.candidates[equipped_idx];

    if (reset_cursor) {
        s_editing_cursor = equipped_idx;
        s_editing_scroll = 0;
    }
    if (s_editing_cursor < 0) {
        s_editing_cursor = 0;
    } else if (s_editing_cursor >= n) {
        s_editing_cursor = n - 1;
    }
    if (s_editing_cursor < s_editing_scroll) {
        s_editing_scroll = s_editing_cursor;
    } else if (s_editing_cursor >= s_editing_scroll + VISIBLE_CANDIDATE_ROWS) {
        s_editing_scroll = s_editing_cursor - VISIBLE_CANDIDATE_ROWS + 1;
    }
    if (s_editing_scroll > n - VISIBLE_CANDIDATE_ROWS) {
        s_editing_scroll = n - VISIBLE_CANDIDATE_ROWS;
    }
    if (s_editing_scroll < 0) {
        s_editing_scroll = 0;
    }
}

static void populate_slot_snapshot(int s, PortEquipSlotSnapshot *out) {
    int raw = 0;

    memset(out, 0, sizeof(*out));
    out->slot_id = s;
    out->durability = -1;
    out->file_number = -1;

    if (s == EQUIP_UI_WEAPON1 || s == EQUIP_UI_WEAPON2) {
        raw = WeaponSets_GetSlotWeapon(s);
        out->is_active_weapon = (s == WeaponSets_GetActiveSlot()) ? 1 : 0;
        if (raw == 0) {
            out->is_empty = 1;
            out->item_id = ITEM_WEAPON_FIRST;
            snprintf(out->name, sizeof(out->name), "Bare Hand");
            snprintf(out->subtitle, sizeof(out->subtitle), "Empty");
        } else {
            int item_id = ITEM_WEAPON_FIRST + raw;
            const LevelRecord *rec = &weapon_level_records[raw];
            out->item_id = item_id;
            out->file_number = (int)item_name_defs[item_id].file_number;
            out->level = rec->level_index + 1;
            out->durability = (weapon_defs[raw].action_handler_index < 2) ? (int)rec->level : -1;
            out->weight_tenths = (int)item_name_defs[item_id].weight_tenths_of_pound;
            decode_item_name(item_id, out->name, sizeof(out->name));
            snprintf(out->subtitle, sizeof(out->subtitle), "%s  Lv%d",
                     weapon_defs[raw].action_handler_index == 2
                         ? "Bow"
                         : (weapon_defs[raw].action_handler_index == 1 ? "2H" : "1H"),
                     out->level);
            decode_font_msg(MSG_ITEM_TEXT_FIRST + item_id, out->description, sizeof(out->description));
            format_weapon_bonuses(raw, out->bonus_text, sizeof(out->bonus_text));
        }
    } else if (s == EQUIP_UI_MAGIC) {
        raw = player_state.equipped_magic;
        out->is_magic = 1;
        out->item_id = raw;
        if (raw == 0) {
            out->is_empty = 1;
            snprintf(out->name, sizeof(out->name), "None");
            snprintf(out->subtitle, sizeof(out->subtitle), "Empty");
        } else {
            out->file_number = raw;
            out->level = (raw - 1) % 3 + 1;
            decode_magic_name(raw, out->name, sizeof(out->name));
            snprintf(out->subtitle, sizeof(out->subtitle), "MP %d  Lv%d", (int)fx_table[raw].mp_cost, out->level);
            decode_font_msg(MSG_MAGIC_TEXT_FIRST + raw, out->description, sizeof(out->description));
            format_magic_bonuses(raw, out->bonus_text, sizeof(out->bonus_text));
        }
    } else if (s == EQUIP_UI_SHIELD) {
        int active_s = player_state.equipment[EQUIP_SHIELD];
        int stowed_s = WeaponSets_GetStowedShield();
        raw = (stowed_s != 0) ? stowed_s : active_s;
        out->is_stowed = (stowed_s != 0) ? 1 : 0;
        if (raw == 0) {
            out->is_empty = 1;
            out->item_id = ITEM_SHIELD_NONE;
            snprintf(out->name, sizeof(out->name), "None");
            snprintf(out->subtitle, sizeof(out->subtitle), "Empty");
        } else {
            int item_id = ITEM_WORN_FIRST + raw;
            const LevelRecord *rec = &worn_item_level_records[raw];
            out->item_id = item_id;
            out->file_number = (int)item_name_defs[item_id].file_number;
            out->durability = (int)rec->level;
            out->weight_tenths = (int)item_name_defs[item_id].weight_tenths_of_pound;
            decode_item_name(item_id, out->name, sizeof(out->name));
            snprintf(out->subtitle, sizeof(out->subtitle), "%s",
                     out->is_stowed ? "Stowed (2H equipped)" : "Equipped");
            decode_font_msg(MSG_ITEM_TEXT_FIRST + item_id, out->description, sizeof(out->description));
            PortStats_FormatItemBonuses(item_id, out->bonus_text, sizeof(out->bonus_text));
        }
    } else {
        int base = k_slots[s].worn_base;
        raw = player_state.equipment[k_slots[s].equip_idx];
        if (raw == base) {
            out->is_empty = 1;
            out->item_id = ITEM_WORN_FIRST + base;
            snprintf(out->name, sizeof(out->name), "None");
            snprintf(out->subtitle, sizeof(out->subtitle), "Empty");
        } else {
            int item_id = ITEM_WORN_FIRST + raw;
            const LevelRecord *rec = &worn_item_level_records[raw];
            out->item_id = item_id;
            out->file_number = (int)item_name_defs[item_id].file_number;
            out->durability = (s >= EQUIP_UI_SHIELD && s <= EQUIP_UI_BOOT) ? (int)rec->level : -1;
            out->weight_tenths = (int)item_name_defs[item_id].weight_tenths_of_pound;
            decode_item_name(item_id, out->name, sizeof(out->name));
            snprintf(out->subtitle, sizeof(out->subtitle), "Wt %.1f", out->weight_tenths * 0.1);
            decode_font_msg(MSG_ITEM_TEXT_FIRST + item_id, out->description, sizeof(out->description));
            PortStats_FormatItemBonuses(item_id, out->bonus_text, sizeof(out->bonus_text));
        }
    }
}

static void apply_equip_candidate(int slot, int raw_index) {
    int group;

    if (slot < 0 || slot >= EQUIP_UI_SLOT_COUNT) {
        return;
    }
    group = k_slots[slot].group;
    Sound_PlayMenu(0);

    if (slot == EQUIP_UI_WEAPON1 || slot == EQUIP_UI_WEAPON2) {
        WeaponSets_SetSlotWeaponInMenu(slot, raw_index);
    } else if (slot == EQUIP_UI_SHIELD) {
        WeaponSets_SetShieldInMenu(raw_index);
    } else if (slot == EQUIP_UI_MAGIC) {
        if (raw_index >= 0 && raw_index < SPELLS_COUNT) {
            player_state.equipped_magic = (u8)raw_index;
            PortMenu_SyncEquipEntry(1, raw_index);
        }
    } else {
        int equip_idx = k_slots[slot].equip_idx;
        if ((int)player_state.equipment[equip_idx] != raw_index) {
            player_state.equipment[equip_idx] = (u8)raw_index;
            PortMenu_SyncEquipEntry(group, raw_index);
            Player_RecomputeStats();
            if (player_state.hp_max < player_state.hp_now) {
                player_state.hp_now = player_state.hp_max;
            }
            if (player_state.mp_now > player_state.mp_max) {
                player_state.mp_now = player_state.mp_max;
            }
            PortMenu_QueueWornModelReload(group);
        }
    }

    s_editing_slot = -1;
    s_show_desc = 0;
    equip_group_shown = group;
}

static void unequip_slot(int slot) {
    int none_raw = (slot == EQUIP_UI_WEAPON1 || slot == EQUIP_UI_WEAPON2 || slot == EQUIP_UI_MAGIC)
                       ? 0
                       : k_slots[slot].worn_base;
    int group = k_slots[slot].group;

    if (slot == EQUIP_UI_WEAPON1 || slot == EQUIP_UI_WEAPON2) {
        if (WeaponSets_GetSlotWeapon(slot) == 0) {
            return;
        }
        Sound_PlayMenu(0);
        WeaponSets_SetSlotWeaponInMenu(slot, 0);
    } else if (slot == EQUIP_UI_SHIELD) {
        if (player_state.equipment[EQUIP_SHIELD] == 0 && WeaponSets_GetStowedShield() == 0) {
            return;
        }
        Sound_PlayMenu(0);
        WeaponSets_SetShieldInMenu(0);
    } else if (slot == EQUIP_UI_MAGIC) {
        if (player_state.equipped_magic == 0) {
            return;
        }
        Sound_PlayMenu(0);
        player_state.equipped_magic = 0;
        PortMenu_SyncEquipEntry(1, 0);
    } else {
        int equip_idx = k_slots[slot].equip_idx;
        if ((int)player_state.equipment[equip_idx] == none_raw) {
            return;
        }
        Sound_PlayMenu(0);
        player_state.equipment[equip_idx] = (u8)none_raw;
        PortMenu_SyncEquipEntry(group, none_raw);
        Player_RecomputeStats();
        if (player_state.hp_max < player_state.hp_now) {
            player_state.hp_now = player_state.hp_max;
        }
        if (player_state.mp_now > player_state.mp_max) {
            player_state.mp_now = player_state.mp_max;
        }
        PortMenu_QueueWornModelReload(group);
    }
    s_show_desc = 0;
}

static void step_editing_cursor(int delta) {
    int n = port_equip_ui.candidate_count;
    if (n <= 0) {
        return;
    }
    if (n >= 2) {
        Sound_PlayMenu(1);
    }
    s_editing_cursor = (s_editing_cursor + delta + n) % n;
    if (s_editing_cursor < s_editing_scroll) {
        s_editing_scroll = s_editing_cursor;
    } else if (s_editing_cursor >= s_editing_scroll + VISIBLE_CANDIDATE_ROWS) {
        s_editing_scroll = s_editing_cursor - VISIBLE_CANDIDATE_ROWS + 1;
    }
}

static void format_swap_key(char *out, size_t size) {
    int layout = port_controls_layout();
    int s;
    for (s = 0; s < BINDING_SLOTS; s++) {
        int b = port_controls_binding(layout, ACTION_WEAPON_SWAP, s);
        if (b != BINDING_NONE) {
            port_controls_binding_label(b, out, size);
            return;
        }
    }
    snprintf(out, size, "R");
}

static void drain_commands(int input_enabled, int equip_state) {
    while (s_cmd_head != s_cmd_tail) {
        QueuedCmd cmd = s_cmd_queue[s_cmd_head];
        s_cmd_head = (s_cmd_head + 1) % CMD_QUEUE_CAP;
        if (!input_enabled || equip_state != 1) {
            continue;
        }
        switch (cmd.kind) {
        case EQUIP_CMD_SELECT_SLOT:
            if (cmd.arg >= 0 && cmd.arg < EQUIP_UI_SLOT_COUNT && s_selected_slot != cmd.arg) {
                Sound_PlayMenu(1);
                s_selected_slot = cmd.arg;
                equip_group_shown = k_slots[s_selected_slot].group;
            }
            break;
        case EQUIP_CMD_OPEN_SLOT:
            if (cmd.arg >= 0 && cmd.arg < EQUIP_UI_SLOT_COUNT) {
                Sound_PlayMenu(0);
                s_selected_slot = cmd.arg;
                s_editing_slot = cmd.arg;
                equip_group_shown = k_slots[s_editing_slot].group;
                build_candidates(s_editing_slot, 1);
            }
            break;
        case EQUIP_CMD_CLOSE_EDIT:
            if (s_editing_slot >= 0) {
                Sound_PlayMenu(2);
                s_editing_slot = -1;
                s_show_desc = 0;
            }
            break;
        case EQUIP_CMD_SELECT_CANDIDATE:
            if (s_editing_slot >= 0 && cmd.arg >= 0 && cmd.arg < port_equip_ui.candidate_count) {
                if (s_editing_cursor != cmd.arg) {
                    Sound_PlayMenu(1);
                    s_editing_cursor = cmd.arg;
                }
            }
            break;
        case EQUIP_CMD_EQUIP_CANDIDATE:
            if (s_editing_slot >= 0 && cmd.arg >= 0 && cmd.arg < port_equip_ui.candidate_count) {
                apply_equip_candidate(s_editing_slot, port_equip_ui.candidates[cmd.arg].raw_index);
            }
            break;
        case EQUIP_CMD_UNEQUIP_SLOT:
            if (s_editing_slot < 0 && cmd.arg >= 0 && cmd.arg < EQUIP_UI_SLOT_COUNT) {
                s_selected_slot = cmd.arg;
                unequip_slot(cmd.arg);
            }
            break;
        case EQUIP_CMD_SWAP_WEAPONS:
            WeaponSets_SwapInMenu();
            if (s_editing_slot == EQUIP_UI_WEAPON1 || s_editing_slot == EQUIP_UI_WEAPON2 ||
                s_editing_slot == EQUIP_UI_SHIELD) {
                build_candidates(s_editing_slot, 0);
            }
            break;
        case EQUIP_CMD_TOGGLE_DESC:
            if (s_show_desc) {
                Sound_PlayMenu(2);
                s_show_desc = 0;
            } else {
                Sound_PlayMenu(1);
                s_show_desc = 1;
            }
            break;
        case EQUIP_CMD_CLOSE_DESC:
            if (s_show_desc) {
                Sound_PlayMenu(2);
                s_show_desc = 0;
            }
            break;
        case EQUIP_CMD_SCROLL_TO:
            if (s_editing_slot >= 0) {
                int max_s = port_equip_ui.candidate_count - VISIBLE_CANDIDATE_ROWS;
                int target = cmd.arg;
                if (max_s < 0) {
                    max_s = 0;
                }
                if (target < 0) {
                    target = 0;
                } else if (target > max_s) {
                    target = max_s;
                }
                s_editing_scroll = target;
            }
            break;
        case EQUIP_CMD_BACK:
            if (s_show_desc) {
                Sound_PlayMenu(2);
                s_show_desc = 0;
            } else if (s_editing_slot >= 0) {
                Sound_PlayMenu(2);
                s_editing_slot = -1;
            } else {
                Sound_PlayMenu(2);
                PortMenu_RequestCloseEquip();
            }
            break;
        }
    }
}

static void handle_pad_navigation(int input_enabled, int equip_state) {
    if (!input_enabled || equip_state != 1) {
        return;
    }
    if (s_editing_slot >= 0) {
        if (menu_buttons & PAD_UP) {
            step_editing_cursor(-1);
        } else if (menu_buttons & PAD_DOWN) {
            step_editing_cursor(1);
        } else if ((menu_buttons & PAD_CROSS) && s_editing_cursor >= 0 &&
                   s_editing_cursor < port_equip_ui.candidate_count) {
            apply_equip_candidate(s_editing_slot, port_equip_ui.candidates[s_editing_cursor].raw_index);
        } else if (menu_buttons & PAD_TRIANGLE) {
            Sound_PlayMenu(s_show_desc ? 2 : 1);
            s_show_desc = !s_show_desc;
        } else if (menu_buttons & PAD_CIRCLE) {
            Sound_PlayMenu(2);
            if (s_show_desc) {
                s_show_desc = 0;
            } else {
                s_editing_slot = -1;
            }
        }
        return;
    }

    if (menu_buttons & (PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_DOWN)) {
        int r = k_slot_row[s_selected_slot];
        int c = k_slot_col[s_selected_slot];
        int next = s_selected_slot;

        if (menu_buttons & PAD_LEFT) {
            int row_len = (r == 2) ? 3 : 4;
            next = k_grid_rows[r][(c + row_len - 1) % row_len];
        } else if (menu_buttons & PAD_RIGHT) {
            int row_len = (r == 2) ? 3 : 4;
            next = k_grid_rows[r][(c + 1) % row_len];
        } else if (menu_buttons & PAD_UP) {
            r = (r + 2) % 3;
            next = k_grid_rows[r][c];
        } else if (menu_buttons & PAD_DOWN) {
            r = (r + 1) % 3;
            next = k_grid_rows[r][c];
        }
        if (next != s_selected_slot) {
            Sound_PlayMenu(1);
            s_selected_slot = next;
            equip_group_shown = k_slots[s_selected_slot].group;
        }
    } else if (menu_buttons & PAD_CROSS) {
        Sound_PlayMenu(0);
        s_editing_slot = s_selected_slot;
        equip_group_shown = k_slots[s_editing_slot].group;
        build_candidates(s_editing_slot, 1);
    } else if (menu_buttons & PAD_TRIANGLE) {
        Sound_PlayMenu(s_show_desc ? 2 : 1);
        s_show_desc = !s_show_desc;
    } else if (menu_buttons & PAD_CIRCLE) {
        Sound_PlayMenu(2);
        if (s_show_desc) {
            s_show_desc = 0;
        } else {
            PortMenu_RequestCloseEquip();
        }
    }
}

void EquipUi_PushCommand(PortEquipCmdKind cmd, int arg) {
    int next = (s_cmd_tail + 1) % CMD_QUEUE_CAP;

    if (next == s_cmd_head) {
        return;
    }
    s_cmd_queue[s_cmd_tail].kind = cmd;
    s_cmd_queue[s_cmd_tail].arg = arg;
    s_cmd_tail = next;
}

void EquipUi_OnOpen(void) {
    s_cmd_head = 0;
    s_cmd_tail = 0;
    s_selected_slot = WeaponSets_GetActiveSlot() ? EQUIP_UI_WEAPON2 : EQUIP_UI_WEAPON1;
    s_editing_slot = -1;
    s_editing_cursor = 0;
    s_editing_scroll = 0;
    s_show_desc = 0;
    s_mannequin_dragging = 0;
    WeaponSets_Sanitize();
    equip_group_shown = k_slots[s_selected_slot].group;
}

void EquipUi_OnClose(void) {
    s_cmd_head = 0;
    s_cmd_tail = 0;
    s_editing_slot = -1;
    s_show_desc = 0;
    s_mannequin_dragging = 0;
    port_equip_ui.alpha = 0.0f;
}

int EquipUi_IsEditingSlot(void) {
    return (s_editing_slot >= 0) ? 1 : 0;
}

void EquipUi_Update(float alpha255, int input_enabled, int equip_state) {
    int i;

    WeaponSets_Sanitize();
    if (port_weapon_sets_pressed() != 0) {
        port_weapon_sets_take_press();
        if (input_enabled && equip_state == 1) {
            WeaponSets_SwapInMenu();
            if (s_editing_slot == EQUIP_UI_WEAPON1 || s_editing_slot == EQUIP_UI_WEAPON2 ||
                s_editing_slot == EQUIP_UI_SHIELD) {
                build_candidates(s_editing_slot, 0);
            }
        }
    }
    drain_commands(input_enabled, equip_state);
    handle_pad_navigation(input_enabled, equip_state);

    if (s_editing_slot >= 0) {
        build_candidates(s_editing_slot, 0);
    } else {
        s_editing_cursor = 0;
        s_editing_scroll = 0;
        port_equip_ui.candidate_count = 0;
    }

    port_equip_ui.vblank = port_vblank_count();
    port_equip_ui.alpha = alpha255 / 128.0f;
    if (port_equip_ui.alpha < 0.0f) {
        port_equip_ui.alpha = 0.0f;
    } else if (port_equip_ui.alpha > 1.0f) {
        port_equip_ui.alpha = 1.0f;
    }
    port_equip_ui.input_enabled = input_enabled;
    port_equip_ui.active_weapon_slot = WeaponSets_GetActiveSlot();
    port_equip_ui.selected_slot = s_selected_slot;
    port_equip_ui.editing_slot = s_editing_slot;
    port_equip_ui.editing_cursor = s_editing_cursor;
    port_equip_ui.editing_scroll = s_editing_scroll;
    port_equip_ui.show_description = s_show_desc;
    port_equip_ui.total_weight = player_state.weight;
    port_equip_ui.max_weight = player_state.max_weight;
    format_swap_key(port_equip_ui.swap_key, sizeof(port_equip_ui.swap_key));

    for (i = 0; i < EQUIP_UI_SLOT_COUNT; i++) {
        populate_slot_snapshot(i, &port_equip_ui.slots[i]);
    }
}

void EquipUi_HandleMenuMouse(float mx, float my, int mouse_moved, int left_clicked, int right_clicked,
                             int left_held, unsigned int *menu_buttons_io) {
    (void)mouse_moved;
    (void)right_clicked;

    if (menu_buttons_io != NULL) {
        *menu_buttons_io &= ~(PAD_CROSS | PAD_CIRCLE | PAD_TRIANGLE | PAD_SQUARE);
    }
    if (s_editing_slot >= 0 || !left_held) {
        s_mannequin_dragging = 0;
    }
    if (s_mannequin_dragging != 0 && left_held != 0) {
        float dx = mx - s_drag_last_mx;
        s_drag_last_mx = mx;
        equip_weapon_model_angle -= dx * 0.022f;
        while (equip_weapon_model_angle > 3.1415927f) {
            equip_weapon_model_angle -= 6.2831855f;
        }
        while (equip_weapon_model_angle < -3.1415927f) {
            equip_weapon_model_angle += 6.2831855f;
        }
        return;
    }
    if (left_clicked && s_editing_slot < 0 &&
        mx >= PORT_EQUIP_RIGHT_X0 && mx <= PORT_EQUIP_RIGHT_X1 &&
        my >= PORT_EQUIP_RIGHT_Y0 && my <= 338.0f) {
        s_mannequin_dragging = 1;
        s_drag_last_mx = mx;
    }
}

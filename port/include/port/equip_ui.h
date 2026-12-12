/* Dark Souls-style Equipment screen bridge (game/equip_ui.c <-> port/overlay/equip_ui_view.cpp). */
#ifndef PORT_EQUIP_UI_H
#define PORT_EQUIP_UI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EQUIP_UI_WEAPON1   0
#define EQUIP_UI_WEAPON2   1
#define EQUIP_UI_SHIELD    2
#define EQUIP_UI_MAGIC     3
#define EQUIP_UI_HELM      4
#define EQUIP_UI_ARMOR     5
#define EQUIP_UI_GAUNTLET  6
#define EQUIP_UI_BOOT      7
#define EQUIP_UI_RING      8
#define EQUIP_UI_BRACELET  9
#define EQUIP_UI_AMULET    10
#define EQUIP_UI_SLOT_COUNT 11

#define PORT_EQUIP_NAME 48
#define PORT_EQUIP_DESC 256
#define PORT_EQUIP_BONUS 128
#define PORT_EQUIP_MAX_CANDIDATES 96

/* Shared 640x448 virtual menu coordinates for Equipment UI panels */
#define PORT_EQUIP_LEFT_X0 18.0f
#define PORT_EQUIP_LEFT_Y0 64.0f
#define PORT_EQUIP_LEFT_X1 308.0f
#define PORT_EQUIP_LEFT_Y1 386.0f

#define PORT_EQUIP_RIGHT_X0 322.0f
#define PORT_EQUIP_RIGHT_Y0 32.0f
#define PORT_EQUIP_RIGHT_X1 620.0f
#define PORT_EQUIP_RIGHT_Y1 376.0f

typedef enum {
    EQUIP_CMD_SELECT_SLOT = 0,
    EQUIP_CMD_OPEN_SLOT,
    EQUIP_CMD_CLOSE_EDIT,
    EQUIP_CMD_SELECT_CANDIDATE,
    EQUIP_CMD_EQUIP_CANDIDATE,
    EQUIP_CMD_UNEQUIP_SLOT,
    EQUIP_CMD_SWAP_WEAPONS,
    EQUIP_CMD_TOGGLE_DESC,
    EQUIP_CMD_CLOSE_DESC,
    EQUIP_CMD_SCROLL_TO,
    EQUIP_CMD_BACK,
} PortEquipCmdKind;

typedef struct {
    int slot_id;                    /* 0..10 (EQUIP_UI_*) */
    int item_id;                    /* 0..379 (or spell id 0..90 when is_magic != 0) */
    int file_number;                /* -1 when empty or bare hand */
    int is_magic;                   /* 1 for Magic slot */
    int is_empty;                   /* 1 when Nothing / Bare Hand is active (or stowed) */
    int is_active_weapon;           /* 1 on the currently active weapon square */
    int is_stowed;                  /* 1 when Shield is auto-stowed due to 2H/Bow weapon */
    int level;                      /* 1..3 for weapons/magic, else 0 */
    int durability;                 /* percent (e.g. 100), or -1 if item does not wear */
    int weight_tenths;              /* weight in tenths of a pound */
    char name[PORT_EQUIP_NAME];
    char subtitle[PORT_EQUIP_NAME];
    char description[PORT_EQUIP_DESC];
    char bonus_text[PORT_EQUIP_BONUS];
} PortEquipSlotSnapshot;

typedef struct {
    int item_id;                    /* 0..379, or spell id 0..90 for Magic */
    int raw_index;                  /* 0..69 weapon, 0..90 spell, 0..159 worn */
    int file_number;                /* -1 for None/Bare Hand */
    int is_magic;
    int is_none;
    int is_equipped_here;           /* 1 if currently in the slot being edited */
    char badge[8];                  /* "E", "W1", "W2", "2H", or "" */
    int hand_kind;                  /* 0=1H, 1=2H, 2=Bow, -1=N/A */
    int level;                      /* 1..3 for weapons/magic, 0 otherwise */
    int durability;                 /* percent */
    int has_durability;
    int weight_tenths;              /* weight in tenths of a pound */
    int reach_tenths_ft;            /* weapon reach in tenths of a foot */
    int mp_cost;                    /* spell MP cost */
    int ammo_count;                 /* arrow count for bows, else -1 */
    int stats[9];                   /* Slash, Blunt, Stab, Fire, Earth, Wind, Water, Light, Dark */
    int ailments[6];                /* Poison, Paralysis, Darkness, Curse, Slow, Seal (%) */
    char name[PORT_EQUIP_NAME];
    char bonus_text[PORT_EQUIP_BONUS];
    char description[PORT_EQUIP_DESC];
} PortEquipCandidate;

typedef struct {
    uint64_t vblank;
    float alpha;                    /* screen fade alpha [0..1] */
    int input_enabled;
    int active_weapon_slot;         /* 0 = Weapon 1 active, 1 = Weapon 2 active */
    int selected_slot;              /* 0..10 */
    int editing_slot;               /* -1 when showing 3D player mannequin, else 0..10 */
    int editing_cursor;             /* 0..candidate_count - 1 */
    int editing_scroll;             /* top visible candidate index */
    int show_description;           /* 1 when Description overlay is visible over left squares */
    int total_weight;               /* player_state.weight (tenths of a pound) */
    int max_weight;                 /* player_state.max_weight (tenths of a pound) */
    char swap_key[24];
    PortEquipSlotSnapshot slots[EQUIP_UI_SLOT_COUNT];
    int candidate_count;
    PortEquipCandidate candidates[PORT_EQUIP_MAX_CANDIDATES];
    PortEquipCandidate current_cmp; /* currently equipped item in editing_slot (for deltas) */
} PortEquipUiState;

extern PortEquipUiState port_equip_ui;

/* Overlay -> Game command queue */
void EquipUi_PushCommand(PortEquipCmdKind cmd, int arg);

/* Game-side hooks called by ui/menu_screens.c and game/ingame_config.c */
void EquipUi_OnOpen(void);
void EquipUi_OnClose(void);
int EquipUi_IsEditingSlot(void);
void EquipUi_Update(float alpha255, int input_enabled, int equip_state);
void EquipUi_HandleMenuMouse(float mx, float my, int mouse_moved, int left_clicked, int right_clicked,
                             int left_held, unsigned int *menu_buttons_io);

/* Overlay view callbacks (port/overlay/equip_ui_view.cpp) */
int equip_ui_view_visible(void);
void equip_ui_view_prepare_textures(void);
int equip_ui_view_event(const void *sdl_event);
void equip_ui_view_draw(int x, int y, int width, int height);

#ifdef __cplusplus
}
#endif

#endif

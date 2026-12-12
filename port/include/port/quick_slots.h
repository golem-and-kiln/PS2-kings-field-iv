/* Quick slots mod: 4 diegetic bottom-left consumable quick slots (1/2/3/4 direct use; rebindable),
   assigned into exact slots 1..4 via a centered slot-picker popup when starring consumables in Use Item,
   auto-populated into the first empty slot on pickup, and auto-cleared when depleted.

   Three parts:
   - game/quick_slots.c: consumable classification, inventory sync / pickup auto-fill / depletion clear,
     gameplay input handling, Use Item star & centered 4-slot picker click/pad handling, and HUD/menu tracking;
   - port/platform/quick_slots.c: fixed-slot state machine, key press latches, and per-save persistence;
   - port/overlay/quick_slots_view.cpp: Dear ImGui diegetic rendering of the bottom-left 4-square HUD,
     Use Item menu stars, and the centered 4-slot star picker popup. */
#ifndef PORT_QUICK_SLOTS_H
#define PORT_QUICK_SLOTS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_QUICK_SLOTS_COUNT 4
#define PORT_QUICK_SLOTS_NAME 48
#define PORT_QUICK_SLOTS_MENU_ROWS 7

/* Virtual 640x448 menu coordinates for the centered 4-slot star picker popup */
#define PORT_QS_POPUP_X0 148.0f
#define PORT_QS_POPUP_Y0 138.0f
#define PORT_QS_POPUP_X1 492.0f
#define PORT_QS_POPUP_Y1 290.0f
#define PORT_QS_POPUP_CLOSE_X0 464.0f
#define PORT_QS_POPUP_CLOSE_Y0 142.0f
#define PORT_QS_POPUP_CLOSE_X1 486.0f
#define PORT_QS_POPUP_CLOSE_Y1 164.0f
#define PORT_QS_POPUP_SLOT_X0 165.0f
#define PORT_QS_POPUP_SLOT_Y0 176.0f
#define PORT_QS_POPUP_SLOT_W 70.0f
#define PORT_QS_POPUP_SLOT_H 86.0f
#define PORT_QS_POPUP_SLOT_GAP 10.0f

/* Live fixed-slot inventory selection (0 = empty slot; index 0..3 maps to Quick Slot 1..4). */
typedef struct {
    int items[PORT_QUICK_SLOTS_COUNT];
    int active;
} PortQuickSlots;
extern PortQuickSlots port_quick_slots;

/* HUD readout updated once per game frame from Hud_Draw (game/quick_slots.c). */
typedef struct {
    uint64_t vblank;
    float alpha;
    int active;
    int items[PORT_QUICK_SLOTS_COUNT];
    int file_numbers[PORT_QUICK_SLOTS_COUNT];
    int counts[PORT_QUICK_SLOTS_COUNT];
    char names[PORT_QUICK_SLOTS_COUNT][PORT_QUICK_SLOTS_NAME];
    uint64_t use_flash_vblank;
    int use_flash_slot;
    uint64_t rotate_vblank;
    int rotate_dir;
    uint64_t pickup_flash_vblank[PORT_QUICK_SLOTS_COUNT];
} PortQuickSlotsHud;
extern PortQuickSlotsHud port_quick_slots_hud;

/* Use Item screen star & centered slot-picker popup state updated once per frame from Menu_UpdateUseItem. */
typedef struct {
    uint64_t vblank;
    float alpha;
    int row_count;
    int starred_count;
    int hover_row;
    int items[PORT_QUICK_SLOTS_MENU_ROWS];
    int consumable[PORT_QUICK_SLOTS_MENU_ROWS];
    int starred[PORT_QUICK_SLOTS_MENU_ROWS];
    int slot_index[PORT_QUICK_SLOTS_MENU_ROWS];
    int picker_open;
    int picker_item;
    int picker_file_number;
    char picker_item_name[PORT_QUICK_SLOTS_NAME];
    int picker_hover_slot;
    int picker_hover_close;
    int slot_items[PORT_QUICK_SLOTS_COUNT];
    int slot_file_numbers[PORT_QUICK_SLOTS_COUNT];
    int slot_counts[PORT_QUICK_SLOTS_COUNT];
    char slot_names[PORT_QUICK_SLOTS_COUNT][PORT_QUICK_SLOTS_NAME];
} PortQuickSlotsMenu;
extern PortQuickSlotsMenu port_quick_slots_menu;

/* ---- Pure fixed-slot state-machine operations (port/platform/quick_slots.c) -------------------- */
int port_quick_slots_find(const PortQuickSlots *qs, int item);
int port_quick_slots_count(const PortQuickSlots *qs);
int port_quick_slots_set(PortQuickSlots *qs, int slot, int item);
int port_quick_slots_add(PortQuickSlots *qs, int item);
int port_quick_slots_remove(PortQuickSlots *qs, int item);
int port_quick_slots_reconcile(PortQuickSlots *qs, const uint8_t *counts, int max_items, int (*is_consumable)(int));
int port_quick_slots_on_pickup(PortQuickSlots *qs, int item);
int port_quick_slots_serialize(const PortQuickSlots *qs, char *buf, size_t size);
int port_quick_slots_parse(const char *buf, PortQuickSlots *qs);

/* ---- Key latches (port/sdk/controls.c -> game/quick_slots.c) ---------------------------------- */
void port_quick_slots_key_slot(int slot);
int port_quick_slots_take_slot(int slot);
void port_quick_slots_clear_keys(void);

/* ---- Per-save persistence (port/platform/quick_slots.c) ---------------------------------------- */
void port_quick_slots_load_live(void);
void port_quick_slots_changed(void);
void port_quick_slots_card_file(const char *name, int writing);
void port_quick_slots_quick_saved(const char *path);
void port_quick_slots_quick_loading(const char *path);
void port_quick_slots_title(void);
int port_quick_slots_new_game(void);
int port_quick_slots_take_reloaded(void);

/* ---- Game-side hooks (game/quick_slots.c) ------------------------------------------------------ */
struct MenuItem;
int QuickSlots_IsConsumable(int item);
int QuickSlots_IsPickerOpen(void);
void QuickSlots_Poll(void);
void QuickSlots_TrackHud(void);
unsigned short QuickSlots_TrackUseItem(struct MenuItem *top, struct MenuItem *cursor, struct MenuItem *page_mark,
                                        signed char state, signed char input_enabled, unsigned short menu_buttons,
                                        float alpha255);
int QuickSlots_HandleUseItemMouse(float mx, float my, int left_clicked, int right_clicked,
                                  unsigned int *menu_buttons_io);
void QuickSlots_OnNewGame(void);
void QuickSlots_OnSaveLoaded(void);

/* ---- Overlay view (port/overlay/quick_slots_view.cpp) ------------------------------------------ */
int quick_slots_view_visible(void);
void quick_slots_view_prepare_textures(void);
void quick_slots_view_draw(int x, int y, int width, int height);

#ifdef __cplusplus
}
#endif

#endif

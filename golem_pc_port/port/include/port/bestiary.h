#ifndef PORT_BESTIARY_H
#define PORT_BESTIARY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_BESTIARY_MAX_ENTRIES  128
#define PORT_BESTIARY_VISIBLE_ROWS 7

/* Virtual 640x448 PS2 coordinates matching menu/item_para.dat */
#define PORT_BESTIARY_LIST_X0      42.0f
#define PORT_BESTIARY_LIST_Y0      68.0f
#define PORT_BESTIARY_LIST_W       330.0f
#define PORT_BESTIARY_LIST_H       220.0f

#define PORT_BESTIARY_PREVIEW_X0   390.0f
#define PORT_BESTIARY_PREVIEW_Y0   68.0f
#define PORT_BESTIARY_PREVIEW_W    230.0f
#define PORT_BESTIARY_PREVIEW_H    220.0f

#define PORT_BESTIARY_DESC_X0      39.0f
#define PORT_BESTIARY_DESC_Y0      294.0f
#define PORT_BESTIARY_DESC_W       579.0f
#define PORT_BESTIARY_DESC_H       102.0f

typedef enum PortBestiaryModelState {
    PORT_BESTIARY_MODEL_NONE = 0,
    PORT_BESTIARY_MODEL_LOADED = 1,
    PORT_BESTIARY_MODEL_UNAVAILABLE = 2,
} PortBestiaryModelState;

typedef struct PortBestiaryEntryInfo {
    int params_id;
    char name[64];
    int discovered;
    uint32_t kill_count;
    int max_hp;
    int exp_reward;
    int gold_reward;
    int16_t resists[9];
} PortBestiaryEntryInfo;

typedef struct PortBestiaryViewState {
    int open;
    uint64_t vblank;
    float fade_alpha;
    int total_count;
    int discovered_count;
    int selected_index;
    int scroll_top;
    int hover_row;
    int model_state;
    int widescreen;
    float yaw;
    float pitch;
    float zoom;
    int dragging;
    PortBestiaryEntryInfo entries[PORT_BESTIARY_MAX_ENTRIES];
} PortBestiaryViewState;

/* Game-side Bestiary API (implemented in game/bestiary.c) */
void Bestiary_Init(void);
void Bestiary_PatchMenuBannerTexture(void *menu_file);
int Bestiary_ResolveParamsId(const void *params_ptr, int fallback_id);
void Bestiary_RecordKillFromHit(const void *entity_key, int params_id);
void Bestiary_RecordKillFromDeathEvent(const void *entity_key, int params_id);
void Bestiary_ResetCounts(void);
void Bestiary_OnNewGame(void);
void Bestiary_OnSaveLoaded(void);
void Bestiary_Poll(void);
size_t Bestiary_Serialize(uint8_t *buf, size_t cap);
int Bestiary_Deserialize(const uint8_t *buf, size_t size);
void Bestiary_Open(void);
void Bestiary_Close(void);
int Bestiary_IsOpen(void);
void Bestiary_UpdateMenu(void *context);
void Bestiary_HandleMenuMouse(int active, int mouse_moved, int left_held, int left_clicked, float mx, float my, unsigned int *menu_buttons_io);
void Bestiary_RequestSelect(int index);
void Bestiary_RequestClose(void);
void Bestiary_PushWheelDelta(float delta, int over_preview);
const PortBestiaryViewState *Bestiary_GetViewState(void);

/* Per-save Bestiary persistence (implemented in port/platform/bestiary.c) */
int port_bestiary_encode(const int32_t *ids, const uint32_t *counts, size_t n, uint8_t *buf, size_t cap,
                         size_t *out_len);
int port_bestiary_decode(const uint8_t *buf, size_t size, int32_t *ids, uint32_t *counts, size_t cap,
                         size_t *out_count);
void port_bestiary_card_file(const char *name, int writing);
void port_bestiary_quick_saved(const char *path);
void port_bestiary_quick_loading(const char *path);
void port_bestiary_title(void);
int port_bestiary_new_game(void);

/* ImGui overlay hooks (implemented in port/overlay/bestiary_view.cpp) */
int bestiary_view_visible(void);
int bestiary_view_event(const void *sdl_event);
void bestiary_view_draw(int x, int y, int width, int height);

#ifdef __cplusplus
}
#endif

#endif /* PORT_BESTIARY_H */

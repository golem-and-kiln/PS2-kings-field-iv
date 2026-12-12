/* In-game Key Config & Option menu PC extensions (game/ingame_config.c, port/overlay/ingame_config_view.cpp):
   - Lets the player see and bind PC keyboard keys and mouse buttons, toggle Mouse Mode (Camera), and
     adjust Mouse Sensitivity and Invert Y directly inside the game's own Key Configurator
     (System -> Key Config, Menu_UpdateButtonConfig).
   - Replaces Sound (forced Stereo) and Background (forced Game Screen) with native Run Speed and
     Field of View rows directly inside the game's own Option menu (System -> Option, Menu_UpdateOptions),
     rendered with the game's PS2 bitmap font and kept in sync with the F1 Settings overlay and settings.json. */
#ifndef PORT_INGAME_CONFIG_H
#define PORT_INGAME_CONFIG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_KEYCONF_ROWS 12
#define PORT_KEYCONF_PC_BASE_ROWS 8
#define PORT_KEYCONF_ROW_DODGE 8
#define PORT_KEYCONF_ROW_GUARD 9
#define PORT_KEYCONF_ROW_WEAPON_SWAP 10
#define PORT_KEYCONF_ROW_QS_1 11
#define PORT_KEYCONF_ROW_QS_2 12
#define PORT_KEYCONF_ROW_QS_3 13
#define PORT_KEYCONF_ROW_QS_4 14
#define PORT_KEYCONF_ROW_QUICK_SAVE 15
#define PORT_KEYCONF_ROW_QUICK_LOAD 16
#define PORT_KEYCONF_ROW_DEFAULT 17
#define PORT_KEYCONF_TOTAL 18
#define PORT_KEYCONF_VISIBLE 13

#define PORT_OPTION_ROW_BGM 0
#define PORT_OPTION_ROW_SE 1
#define PORT_OPTION_ROW_WALK 2
#define PORT_OPTION_ROW_VIBRATION 3
#define PORT_OPTION_ROW_GAUGE 4
#define PORT_OPTION_ROW_MINIMAP 5
#define PORT_OPTION_ROW_RUN_SPEED 6
#define PORT_OPTION_ROW_FOV 7
#define PORT_OPTION_ROW_MOUSE_MODE 8
#define PORT_OPTION_ROW_MOUSE_SENS 9
#define PORT_OPTION_ROW_INVERT_Y 10
#define PORT_OPTION_ROW_DEBUG_F8 11
#define PORT_OPTION_ROW_DEFAULTS 12
#define PORT_OPTION_TOTAL 13
#define PORT_OPTION_VISIBLE 8

typedef struct {
    uint64_t vblank;                  /* last vblank Menu_UpdateButtonConfig ran (0: never) */
    int button_line;                  /* 0..16: action rows, 17: Back to Defaults */
    int button_prompt;                /* > 0: duplicate-button warning prompt is open */
    float alpha;                      /* fade alpha, 0 to 1 */
    uint16_t pad_bits[PORT_KEYCONF_ROWS]; /* current PS2 pad bit assigned to each of the 12 rows */
    int scroll_offset;                /* top visible logical row (0..PORT_KEYCONF_TOTAL - PORT_KEYCONF_VISIBLE) */
    int active_col;                   /* 0: Keyboard / Mouse, 1: Controller */
} PortKeyConfMenu;
extern PortKeyConfMenu port_keyconf_menu;

typedef struct {
    uint64_t vblank;   /* last vblank Menu_UpdateOptions ran (0: never) */
    int selection;     /* 0..PORT_OPTION_TOTAL - 1 */
    int scroll_offset; /* top visible row (0..PORT_OPTION_TOTAL - PORT_OPTION_VISIBLE) */
    float alpha;       /* fade alpha, 0 to 1 */
    int bgm_vol;       /* game_options[1], 0..127 */
    int se_vol;        /* game_options[2], 0..127 */
    int walk_effect;   /* game_options[5] != 0 */
    int vibration;     /* game_options[6] != 0 */
    int gauge;         /* game_options[9] != 0 */
} PortOptionMenu;
extern PortOptionMenu port_option_menu;

typedef struct {
    uint64_t vblank; /* last vblank Menu_UpdateMain ran (0: never) */
    int page;        /* 0: Page 1 (Exp..Condition), 1: Page 2 (Attack/Def) */
    int hovered;     /* 1 while mouse cursor is over the Page 1/2 button */
    float alpha;     /* right panel fade alpha, 0 to 1 */
} PortMainStatusUi;
extern PortMainStatusUi port_main_status_ui;

typedef struct {
    uint64_t vblank; /* last vblank Pause menu ran (0: never) */
    float alpha;     /* fade alpha, 0 to 1 */
} PortPauseMenuUi;
extern PortPauseMenuUi port_pause_menu_ui;

/* Click requests from the Dear ImGui view into the game's menu thread */
void port_keyconf_request_click(int row, int slot, int clear_slot);
int port_keyconf_take_click(int *row, int *slot, int *clear_slot);
void port_keyconf_request_scroll(int delta);
void port_keyconf_request_scroll_to(int offset);

void port_option_request_click(int selection, int delta);
int port_option_take_click(int *selection, int *delta);
void port_option_request_scroll(int delta);
void port_option_request_scroll_to(int offset);
void IngameConfig_ResetOptionScroll(void);

/* Live in-game action name for a PS2 pad button bit (e.g. "Move forward", "Attack", "Magic"), or NULL */
const char *port_ingame_action_name(unsigned int pad_bit);

/* True when interactive PC mouse menus are active (i.e. not playing/recording an input script). */
int IngameConfig_IsPcMenusActive(void);
int IngameConfig_GetFooterLayout(void);
int IngameConfig_KeyConfLineCount(void);
int IngameConfig_KeyConfDefaultRow(void);
int IngameConfig_KeyConfSyncScroll(int button_line, int button_prompt);
void IngameConfig_ResetKeyConfScroll(void);
void IngameConfig_TrackMainMenu(int page, float alpha);
int PortMenu_GetMainStatusPage(void);
void PortMenu_ToggleMainStatusPage(void);
void IngameConfig_RequestPauseMenu(void);
int IngameConfig_TakePauseMenuRequest(void);
int IngameConfig_IsPauseMenuActive(void);
void IngameConfig_ClearPauseMenu(void);
void IngameConfig_TrackPauseMenu(float alpha);

/* Per-vblank menu mouse hover & click update (game/ingame_config.c) */
void IngameConfig_UpdateMenuMouse(float mx, float my, int mouse_moved, int left_clicked, int right_clicked,
                                  int left_held, unsigned int *menu_buttons_io);
void IngameConfig_UpdateTitleMenu(int *choice_io, unsigned int *pressed_io);
void IngameConfig_UpdateGameOverMenu(int *choice_io, unsigned int *pressed_io);

/* Overlay view callbacks (port/overlay/ingame_config_view.cpp) */
int ingame_config_view_visible(void);
int ingame_config_view_event(const void *sdl_event);
void ingame_config_view_poll_mouse(unsigned int *menu_buttons_io);
void ingame_config_view_draw(int x, int y, int width, int height);

#ifdef __cplusplus
}
#endif

#endif

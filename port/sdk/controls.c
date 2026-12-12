/* PC controls (port/include/port/controls.h): the keyboard, the mouse and a game controller as the pad, all at
   once, through one binding table the settings overlay / in-game Key Config rebinds and settings.json keeps. */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "port/automap.h"
#include "port/controls.h"
#include "port/controller_layouts.h"
#include "port/own_text.h" /* OWN_WORD */
#include "port/debug.h"
#include "port/host.h"
#include "port/menu_pointer.h"
#include "port/mouse_lead.h"
#include "port/cinematic.h"
#include "port/overlay.h"
#include "port/player_ui.h"
#include "port/platform.h"
#include "port/present_vk.h"
#include "port/quick_slots.h"
#include "port/savestate.h"
#include "port/quicksave.h"
#include "port/settings.h"
#include "port/stats.h"
#include "port/hands.h"
#include "port/walk_keys.h"
#include "port/weapon_sets.h"

#ifdef KF4_HAVE_SDL
#include <SDL3/SDL.h>
#endif

#define PI 3.14159265358979323846
#define RADIANS_PER_PIXEL (0.15 * PI / 180.0)
#define MAX_TURN (PI / 2.0)

/* 128-bit action bitmask so up to 128 PortAction values never overflow uint64_t shifts */
typedef struct {
    uint64_t lo;
    uint64_t hi;
} ActionMask;

_Static_assert(ACTION_COUNT <= 128, "ActionMask overflow");

static inline int am_has(ActionMask m, int action) {
    if (action < 0 || action >= ACTION_COUNT) {
        return 0;
    }
    return action < 64 ? ((m.lo >> action) & 1u) != 0 : ((m.hi >> (action - 64)) & 1u) != 0;
}

static inline void am_set(ActionMask *m, int action) {
    if (action < 0 || action >= ACTION_COUNT) {
        return;
    }
    if (action < 64) {
        m->lo |= (uint64_t)1 << action;
    } else {
        m->hi |= (uint64_t)1 << (action - 64);
    }
}

static inline ActionMask am_or(ActionMask a, ActionMask b) {
    return (ActionMask){a.lo | b.lo, a.hi | b.hi};
}

static inline ActionMask am_and(ActionMask a, ActionMask b) {
    return (ActionMask){a.lo & b.lo, a.hi & b.hi};
}

static inline ActionMask am_andnot(ActionMask a, ActionMask b) {
    return (ActionMask){a.lo & ~b.lo, a.hi & ~b.hi};
}

static struct {
    int captured;                /* the mouse is held (SDL's relative mouse mode) */
    int wants_capture;           /* the player has not let it go (ACTION_CAPTURE_MOUSE) */
    uint64_t mouse_activity;     /* SDL_GetTicks at the last mouse input */
    int mouse_turning;           /* the mouse turned the view since a controller was last used (port_mouse_turning) */
    PortDevice device;           /* used last (port_controls_device) */
    int device_used;             /* a key, the mouse or a controller has been used */
    uint64_t motion_after;       /* SDL_GetTicks before which mouse motion is not the player's (SDL's warp) */
    uint32_t gameplay_ms;        /* SDL_GetTicks at the last read in play */
    int focused;
    int blocked;                 /* the overlay is open */
    int unblocked;               /* it has just closed: what is held is ignored until let go */
    double yaw;                  /* mouse movement not yet applied, in radians */
    double pitch;
    uint64_t look_vblank;        /* the vblank of the game's last call, and what it said */
    int look_gameplay;
    int seen_look;
    int previous_gameplay;
    unsigned int previous_buttons;
    unsigned int swallowed;      /* mouse buttons held across a change of mode, ignored until released */
    ActionMask previous_actions;
    ActionMask swallowed_actions;/* actions held when the overlay closed */
    int wheel;                   /* wheel movement since the last read: +1 up, -1 down */
    uint32_t tap_until[16];      /* a short press is held this long, so the game's frame sees it */
    uint32_t wheel_until[2];
    int run;                     /* Run is held, on the keyboard (a controller has no Run) */
    uint32_t dodge_until;        /* Dodge was pressed in play; held until Player_Move takes it */
    int guard_held;              /* Guard / Parry is held in play */
    uint32_t guard_pressed_until;/* Guard / Parry press edge; latched for parry window tracking */
    unsigned int pad_buttons;    /* libpad's buttons held on the controller, at the last read */
    unsigned int action_bit;     /* the game's action button, as its last Player_Update said (cross until then) */
    int listen_action;           /* rebinding: the slot waiting for a press (-1: none) */
    int listen_slot;
    uint32_t listen_until;
    uint32_t listen_done_tick;   /* grace window after a rebind finishes so same press doesn't trigger UI */
} pc;

/* ---- The actions ------------------------------------------------------------------------------ */
static const struct {
    const char *id;
    const char *label;
    unsigned int bit; /* libpad's button (0: a stick or the PC's own) */
} actions[ACTION_COUNT] = {
    [ACTION_UP] = {"up", OWN_WORD("D-pad up"), 0x0010},
    [ACTION_DOWN] = {"down", OWN_WORD("D-pad down"), 0x0040},
    [ACTION_LEFT] = {"left", OWN_WORD("D-pad left"), 0x0080},
    [ACTION_RIGHT] = {"right", OWN_WORD("D-pad right"), 0x0020},
    [ACTION_CROSS] = {"cross", OWN_WORD("Cross"), 0x4000},
    [ACTION_CIRCLE] = {"circle", OWN_WORD("Circle"), 0x2000},
    [ACTION_SQUARE] = {"square", OWN_WORD("Square"), 0x8000},
    [ACTION_TRIANGLE] = {"triangle", OWN_WORD("Triangle"), 0x1000},
    [ACTION_L1] = {"l1", OWN_WORD("L1"), 0x0400},
    [ACTION_R1] = {"r1", OWN_WORD("R1"), 0x0800},
    [ACTION_L2] = {"l2", OWN_WORD("L2"), 0x0100},
    [ACTION_R2] = {"r2", OWN_WORD("R2"), 0x0200},
    [ACTION_L3] = {"l3", OWN_WORD("L3 (left stick press)"), 0x0002},
    [ACTION_R3] = {"r3", OWN_WORD("R3 (right stick press)"), 0x0004},
    [ACTION_START] = {"start", OWN_WORD("Start"), 0x0008},
    [ACTION_SELECT] = {"select", OWN_WORD("Select"), 0x0001},
    [ACTION_LEFT_STICK_UP] = {"left_stick_up", OWN_WORD("Walk forward"), 0},
    [ACTION_LEFT_STICK_DOWN] = {"left_stick_down", OWN_WORD("Walk back"), 0},
    [ACTION_LEFT_STICK_LEFT] = {"left_stick_left", OWN_WORD("Step left"), 0},
    [ACTION_LEFT_STICK_RIGHT] = {"left_stick_right", OWN_WORD("Step right"), 0},
    [ACTION_RIGHT_STICK_UP] = {"right_stick_up", OWN_WORD("Right stick up"), 0},
    [ACTION_RIGHT_STICK_DOWN] = {"right_stick_down", OWN_WORD("Right stick down"), 0},
    [ACTION_RIGHT_STICK_LEFT] = {"right_stick_left", OWN_WORD("Right stick left"), 0},
    [ACTION_RIGHT_STICK_RIGHT] = {"right_stick_right", OWN_WORD("Right stick right"), 0},
    [ACTION_RUN] = {"run", OWN_WORD("Run (hold)"), 0},
    [ACTION_DODGE] = {"dodge", OWN_WORD("Dodge"), 0},
    [ACTION_GUARD] = {"guard", OWN_WORD("Guard / Parry"), 0},
    [ACTION_CAPTURE_MOUSE] = {"capture_mouse", OWN_WORD("Release / take back the mouse"), 0},
    [ACTION_QUICK_SAVE] = {"quick_save", OWN_WORD("Save state (debugging, same build)"), 0},
    [ACTION_QUICK_LOAD] = {"quick_load", OWN_WORD("Load state (debugging, same build)"), 0},
    [ACTION_GAME_SAVE] = {"game_quick_save", OWN_WORD("Quick save"), 0},
    [ACTION_GAME_LOAD] = {"game_quick_load", OWN_WORD("Quick load"), 0},
    [ACTION_GS_CAPTURE] = {"gs_capture", OWN_WORD("GS frame capture (debug)"), 0},
    [ACTION_STATE_DUMP] = {"state_dump", OWN_WORD("Game state dump (debug)"), 0},
    [ACTION_AUDIO_TAIL] = {"audio_tail", OWN_WORD("Last 20 s of sound (debug)"), 0},
    [ACTION_FLASH_RECORD] = {"flash_record", OWN_WORD("Flash recorder: the last pictures (debug)"), 0},
    [ACTION_SHOW_FPS] = {"show_fps", OWN_WORD("Show / hide the frame rate"), 0},
    [ACTION_STATS_PANEL] = {"stats_panel", OWN_WORD("Show / hide the stats panel (mod)"), 0},
    [ACTION_MAP] = {"map", OWN_WORD("Map (the automap mod)"), 0},
    [ACTION_WEAPON_SWAP] = {"weapon_swap", OWN_WORD("Switch weapons"), 0},
    [ACTION_SPELL_SWAP] = {"spell_swap", OWN_WORD("Swap spell (hands mod)"), 0},
    [ACTION_HOTKEY_NEXT] = {"hotkey_next", OWN_WORD("Next hotkey (hands mod)"), 0},
    [ACTION_HOTKEY_PREVIOUS] = {"hotkey_previous", OWN_WORD("Previous hotkey (hands mod)"), 0},
    [ACTION_SENS_DOWN] = {"sens_down", OWN_WORD("Mouse sensitivity -"), 0},
    [ACTION_SENS_UP] = {"sens_up", OWN_WORD("Mouse sensitivity +"), 0},
    [ACTION_QUICK_SLOT_1] = {"quick_slot_1", OWN_WORD("Quick slot 1"), 0},
    [ACTION_QUICK_SLOT_2] = {"quick_slot_2", OWN_WORD("Quick slot 2"), 0},
    [ACTION_QUICK_SLOT_3] = {"quick_slot_3", OWN_WORD("Quick slot 3"), 0},
    [ACTION_QUICK_SLOT_4] = {"quick_slot_4", OWN_WORD("Quick slot 4"), 0},
    [ACTION_CINEMATIC_CAMERA] = {"cinematic_camera", OWN_WORD("Cinematic camera: fly / land (cheat)"), 0},
    [ACTION_FLY_UP] = {"fly_up", OWN_WORD("Cinematic camera: fly up"), 0},
    [ACTION_FLY_DOWN] = {"fly_down", OWN_WORD("Cinematic camera: fly down"), 0},
};

/* The hands mod's key of the action, -1 none */
static int hands_key_of(int action) {
    switch (action) {
    case ACTION_WEAPON_SWAP:
        return HANDS_KEY_WEAPON;
    case ACTION_SPELL_SWAP:
        return HANDS_KEY_SPELL;
    case ACTION_HOTKEY_NEXT:
        return HANDS_KEY_HOTKEY_NEXT;
    case ACTION_HOTKEY_PREVIOUS:
        return HANDS_KEY_HOTKEY_PREVIOUS;
    default:
        return -1;
    }
}

/* The mods' keys (ACTION_MOD_FIRST ...): named at start from the mods' mod.json (port/platform/mods.c) */
static char mod_ids[ACTION_MOD_LAST - ACTION_MOD_FIRST + 1][128];
static char mod_labels[ACTION_MOD_LAST - ACTION_MOD_FIRST + 1][128];
static int mod_used[ACTION_MOD_LAST - ACTION_MOD_FIRST + 1];
static volatile int mod_presses[ACTION_MOD_LAST - ACTION_MOD_FIRST + 1];
static volatile int mod_held[ACTION_MOD_LAST - ACTION_MOD_FIRST + 1];

static int is_mod_action(int action) {
    return action >= ACTION_MOD_FIRST && action <= ACTION_MOD_LAST;
}

const char *port_controls_action_label(int action) {
    if (is_mod_action(action)) {
        return mod_labels[action - ACTION_MOD_FIRST];
    }
    return action >= 0 && action < ACTION_COUNT ? actions[action].label : "?";
}

const char *port_controls_action_id(int action) {
    if (is_mod_action(action)) {
        return mod_ids[action - ACTION_MOD_FIRST][0] ? mod_ids[action - ACTION_MOD_FIRST] : "mod.unused";
    }
    return action >= 0 && action < ACTION_COUNT ? actions[action].id : "?";
}

void port_controls_mod_action_used(int action, int used) {
    if (is_mod_action(action)) {
        mod_used[action - ACTION_MOD_FIRST] = used;
    }
}

int port_controls_mod_presses(int action) {
    int presses;

    if (!is_mod_action(action)) {
        return 0;
    }
    presses = mod_presses[action - ACTION_MOD_FIRST];
    mod_presses[action - ACTION_MOD_FIRST] = 0;
    return presses;
}

int port_controls_mod_held(int action) {
    return is_mod_action(action) && mod_held[action - ACTION_MOD_FIRST];
}

int port_controls_action_used(int action) {
    if (is_mod_action(action)) {
        return mod_used[action - ACTION_MOD_FIRST];
    }
    if (action == ACTION_CAPTURE_MOUSE || action == ACTION_SENS_DOWN || action == ACTION_SENS_UP) {
        return port_controls_mouse_mode();
    }
    if (action == ACTION_RUN || action == ACTION_DODGE || action == ACTION_GUARD ||
        (action >= ACTION_QUICK_SLOT_1 && action <= ACTION_QUICK_SLOT_4)) {
        return 1;
    }
    if (action == ACTION_STATS_PANEL) {
        return port_stats_options.on;
    }
    if (action == ACTION_MAP) {
        return port_automap.enabled;
    }
    if (action == ACTION_WEAPON_SWAP) {
        return port_hands.enabled || port_weapon_sets.enabled;
    }
    if (hands_key_of(action) >= 0) {
        return port_hands.enabled;
    }
    if (action == ACTION_CINEMATIC_CAMERA || action == ACTION_FLY_UP || action == ACTION_FLY_DOWN) {
        return port_cinematic_enabled();
    }
    return action >= 0 && action < ACTION_COUNT;
}

int port_controls_action_for_pad_bit(unsigned int bit) {
    int action;

    for (action = 0; action <= ACTION_SELECT; action++) {
        if (actions[action].bit == bit && bit != 0) {
            return action;
        }
    }
    return -1;
}

unsigned int port_controls_action_pad_bit(int action) {
    return action >= 0 && action < ACTION_COUNT ? actions[action].bit : 0;
}

/* ---- The table ------------------------------------------------------------------------------- */
#ifdef KF4_HAVE_SDL
#define KEY(name) (BINDING_KEY | SDL_SCANCODE_##name)
#define MOUSE(n) (BINDING_MOUSE | (n))
#define PAD(name) (BINDING_PAD | SDL_GAMEPAD_BUTTON_##name)
#define TRIGGER(name) (BINDING_TRIGGER | SDL_GAMEPAD_AXIS_##name##_TRIGGER)
#else
#define KEY(name) 0
#define MOUSE(n) 0
#define PAD(name) 0
#define TRIGGER(name) 0
#endif

static int default_bindings[ACTION_COUNT][BINDING_SLOTS] = {
    [ACTION_UP] = {KEY(UP), 0, PAD(DPAD_UP)},
    [ACTION_DOWN] = {KEY(DOWN), 0, PAD(DPAD_DOWN)},
    [ACTION_LEFT] = {KEY(LEFT), 0, PAD(DPAD_LEFT)},
    [ACTION_RIGHT] = {KEY(RIGHT), 0, PAD(DPAD_RIGHT)},
    [ACTION_CROSS] = {KEY(F), MOUSE(2), PAD(SOUTH)},
    [ACTION_CIRCLE] = {KEY(TAB), 0, PAD(EAST)},
    [ACTION_SQUARE] = {KEY(C), MOUSE(1), PAD(WEST)},
    [ACTION_TRIANGLE] = {KEY(Q), 0, PAD(NORTH)},
    [ACTION_L1] = {KEY(Z), MOUSE(4), PAD(LEFT_SHOULDER)},
    [ACTION_R1] = {KEY(E), MOUSE(5), PAD(RIGHT_SHOULDER)},
    [ACTION_L2] = {KEY(PAGEDOWN), 0, TRIGGER(LEFT)},
    [ACTION_R2] = {KEY(PAGEUP), 0, TRIGGER(RIGHT)},
    [ACTION_L3] = {0, 0, PAD(LEFT_STICK)},
    [ACTION_R3] = {0, 0, PAD(RIGHT_STICK)},
    [ACTION_START] = {KEY(ESCAPE), KEY(RETURN), PAD(START)},
    [ACTION_SELECT] = {KEY(BACKSPACE), 0, PAD(BACK)},
    [ACTION_LEFT_STICK_UP] = {KEY(W)},
    [ACTION_LEFT_STICK_DOWN] = {KEY(S)},
    [ACTION_LEFT_STICK_LEFT] = {KEY(A)},
    [ACTION_LEFT_STICK_RIGHT] = {KEY(D)},
    [ACTION_RIGHT_STICK_UP] = {KEY(I)},
    [ACTION_RIGHT_STICK_DOWN] = {KEY(K)},
    [ACTION_RIGHT_STICK_LEFT] = {KEY(J)},
    [ACTION_RIGHT_STICK_RIGHT] = {KEY(L)},
    [ACTION_RUN] = {KEY(LSHIFT)},
    [ACTION_DODGE] = {KEY(SPACE), 0, PAD(LEFT_STICK)},
    [ACTION_GUARD] = {MOUSE(3), 0, PAD(RIGHT_STICK)},
    [ACTION_CAPTURE_MOUSE] = {KEY(GRAVE)},
    [ACTION_QUICK_SAVE] = {0},
    [ACTION_QUICK_LOAD] = {0},
    [ACTION_GAME_SAVE] = {KEY(F5)},
    [ACTION_GAME_LOAD] = {KEY(F9)},
    [ACTION_GS_CAPTURE] = {0},
    [ACTION_STATE_DUMP] = {0},
    [ACTION_AUDIO_TAIL] = {0},
    [ACTION_FLASH_RECORD] = {KEY(SCROLLLOCK)},
    [ACTION_SHOW_FPS] = {KEY(F3)},
    [ACTION_STATS_PANEL] = {KEY(F6)},
    [ACTION_MAP] = {KEY(M)},
    [ACTION_WEAPON_SWAP] = {KEY(R), 0, PAD(DPAD_RIGHT)},
    [ACTION_SPELL_SWAP] = {KEY(T), 0, PAD(DPAD_LEFT)},
    [ACTION_HOTKEY_NEXT] = {KEY(G), 0, PAD(DPAD_DOWN)},
    [ACTION_HOTKEY_PREVIOUS] = {KEY(Y), 0, PAD(DPAD_UP)},
    [ACTION_SENS_DOWN] = {KEY(LEFTBRACKET), KEY(MINUS)},
    [ACTION_SENS_UP] = {KEY(RIGHTBRACKET), KEY(EQUALS)},
    [ACTION_QUICK_SLOT_1] = {KEY(1)},
    [ACTION_QUICK_SLOT_2] = {KEY(2)},
    [ACTION_QUICK_SLOT_3] = {KEY(3)},
    [ACTION_QUICK_SLOT_4] = {KEY(4)},
    [ACTION_CINEMATIC_CAMERA] = {KEY(V), 0, PAD(MISC1)},
    [ACTION_FLY_UP] = {KEY(X)},
    [ACTION_FLY_DOWN] = {KEY(LCTRL)},
};
/* The mouse outside play: left cross, right circle, middle cross */
static const int default_menu_mouse[3] = {ACTION_CROSS, ACTION_CIRCLE, ACTION_CROSS};

/* The table in use: the defaults until settings.json (port/overlay/settings.c) or the overlay changes it */
static int tables_ready;
static int bindings[ACTION_COUNT][BINDING_SLOTS];
static int menu_mouse[3];
static double sensitivity = 0.5;
static int invert_y;
static int mouse_lead = 1;
static int mouse_mode = 1;
static int detected_pad_style = PORT_PAD_STYLE_XBOX;
static int detected_pad_connected = 0;
static ControllerLayout layout = CONTROLLER_LAYOUT_ORIGINAL;
static int trigger_press_percent = PORT_TRIGGER_PRESS_DEFAULT;
static char controls_msg[128];

static void reset_tables(void) {
    memcpy(bindings, default_bindings, sizeof(bindings));
    memcpy(menu_mouse, default_menu_mouse, sizeof(menu_mouse));
    sensitivity = 0.5;
    invert_y = 0;
}

static void tables_init(void) {
    if (tables_ready) {
        return;
    }
    reset_tables();
    tables_ready = 1;
}

void port_controls_reset(void) {
    tables_init();
    reset_tables();
    port_gs_glyph_keys_changed();
}

int port_controls_binding(int action, int slot) {
    if (action < 0 || action >= ACTION_COUNT || slot < 0 || slot >= BINDING_SLOTS) {
        return BINDING_NONE;
    }
    tables_init();
    return bindings[action][slot];
}

void port_controls_bind(int action, int slot, int binding) {
    if (action < 0 || action >= ACTION_COUNT || slot < 0 || slot >= port_controls_action_slots(action)) {
        return;
    }
    tables_init();
    bindings[action][slot] = binding;
    port_gs_glyph_keys_changed();
}

void port_controls_mod_action(int action, const char *id, const char *label, const char *binding) {
    int code = BINDING_NONE, i = action - ACTION_MOD_FIRST;

    if (!is_mod_action(action)) {
        return;
    }
    snprintf(mod_ids[i], sizeof(mod_ids[i]), "%s", id);
    snprintf(mod_labels[i], sizeof(mod_labels[i]), "%s", label);
    if (binding != NULL && !port_controls_binding_parse(binding, &code)) {
        code = BINDING_NONE;
    }
    default_bindings[action][0] = code;
    default_bindings[action][1] = BINDING_NONE;
    default_bindings[action][2] = BINDING_NONE;
    default_bindings[action][3] = BINDING_NONE;
    if (tables_ready) {
        memcpy(bindings[action], default_bindings[action], sizeof(bindings[action]));
    }
}

int port_controls_is_default(int action) {
    tables_init();
    return memcmp(bindings[action], default_bindings[action], sizeof(bindings[action])) == 0;
}

int port_controls_menu_mouse(int button) {
    tables_init();
    return button >= 0 && button < 3 ? menu_mouse[button] : -1;
}

void port_controls_set_menu_mouse(int button, int action) {
    tables_init();
    if (button >= 0 && button < 3) {
        menu_mouse[button] = action;
    }
}

double port_controls_mouse_sensitivity(void) {
    tables_init();
    return sensitivity;
}

int port_controls_mouse_invert(void) {
    tables_init();
    return invert_y;
}

const char *port_controls_message(void) {
    return controls_msg;
}

void port_controls_set_mouse(double new_sensitivity, int new_invert_y) {
    tables_init();
    sensitivity = new_sensitivity < 0.05 ? 0.05 : new_sensitivity > 10.0 ? 10.0 : new_sensitivity;
    invert_y = new_invert_y != 0;
}

void port_controls_step_mouse_sensitivity(int dir) {
    double s = port_controls_mouse_sensitivity();
    double step;

    if (dir == 0) {
        s = 0.5;
    } else {
        if ((dir > 0 && s < 0.50) || (dir < 0 && s <= 0.50)) {
            step = 0.05;
        } else if ((dir > 0 && s < 2.00) || (dir < 0 && s <= 2.00)) {
            step = 0.10;
        } else {
            step = 0.25;
        }
        s = (int)((s + (dir > 0 ? step : -step)) * 20.0 + 0.5) / 20.0;
    }
    port_controls_set_mouse(s, port_controls_mouse_invert());
    port_settings_changed();
    snprintf(controls_msg, sizeof(controls_msg), "Mouse sensitivity: %.2fx   ([ / ] or - / = to adjust)",
             port_controls_mouse_sensitivity());
    port_overlay_notify_controls();
}

int port_controls_mouse_lead(void) {
    return mouse_lead;
}

void port_controls_set_mouse_lead(int on) {
    mouse_lead = on != 0;
}

int port_controls_mouse_mode(void) {
    tables_init();
    return mouse_mode;
}

static void set_captured(int captured);

void port_controls_set_mouse_mode(int on) {
    tables_init();
    mouse_mode = on != 0;
    if (!mouse_mode) {
        set_captured(0);
    }
}

int port_controls_mouse_active(void) {
    tables_init();
    return mouse_mode && port_options.input == NULL && port_options.record_input == NULL;
}

int port_controls_mouse_captured(void) {
    return pc.captured;
}

int port_controls_layout(void) {
    return (int)layout;
}

void port_controls_set_layout(int new_layout) {
    layout = new_layout >= 0 && new_layout < CONTROLLER_LAYOUT_COUNT ? (ControllerLayout)new_layout
                                                                      : CONTROLLER_LAYOUT_ORIGINAL;
}

int port_controls_trigger_press(void) {
    return trigger_press_percent;
}

void port_controls_set_trigger_press(int percent) {
    trigger_press_percent = percent < PORT_TRIGGER_PRESS_MIN   ? PORT_TRIGGER_PRESS_MIN
                            : percent > PORT_TRIGGER_PRESS_MAX ? PORT_TRIGGER_PRESS_MAX
                                                               : percent;
}

/* How far a trigger is pulled before it is down, in SDL's units (0 at rest, 32767 pulled all the way) */
static int trigger_down(void) {
    return trigger_press_percent * 32767 / 100;
}

static int lead_on(void) {
    return mouse_lead && port_controls_mouse_active() && !port_cinematic_flying();
}

static double held_turn(double turn) {
    return turn < -MAX_TURN ? -MAX_TURN : turn > MAX_TURN ? MAX_TURN : turn;
}

static double reading_time(void) {
    double at = port_video_vblanks_at(port_wall_seconds());

    return at >= 0 ? at : (double)port_vblank_count();
}

static void lead_waiting(void) {
    MouseTurn waiting = {0, 0};

    if (lead_on()) {
        waiting.yaw_rad = held_turn(pc.yaw);
        waiting.pitch_rad = held_turn(pc.pitch);
    }
    port_mouse_lead_waiting(waiting, reading_time());
}

static double diag_spin_rad_s(void) {
    static int read;
    static double rad_s;

    if (!read) {
        const char *e = getenv("KF4_DIAG_SPIN");

        rad_s = e != NULL ? atof(e) : 0.0;
        read = 1;
    }
    return rad_s;
}

static int diag_spin_add(void) {
    static double last_v = -1;
    double rad_s = diag_spin_rad_s(), now_v;

    if (rad_s == 0.0) {
        return 0;
    }
    now_v = reading_time();
    if (last_v >= 0 && now_v > last_v && now_v - last_v < 8) {
        pc.yaw += rad_s * (now_v - last_v) * (1001.0 / 60000.0);
    }
    last_v = now_v;
    return 1;
}

void port_controls_init(void) {
    memset(&pc, 0, sizeof(pc));
    pc.action_bit = 0x4000;
    pc.focused = 1;
    pc.wants_capture = 1;
#ifdef KF4_HAVE_SDL
    pc.mouse_activity = SDL_GetTicks();
#endif
    pc.listen_action = -1;
    tables_init();
}

/* The player was in control at the game's last frame (tolerates brief vblank hitches without releasing mouse) */
static int in_gameplay(void) {
    return pc.seen_look && pc.look_gameplay && port_vblank_count() - pc.look_vblank <= 8;
}

int port_controls_in_gameplay(void) {
    return in_gameplay();
}

void port_controls_keep_gameplay(void) {
    if (pc.seen_look && pc.look_gameplay) {
        pc.look_vblank = port_vblank_count();
    }
}

int port_mouse_look(int gameplay, float *yaw, float *pitch) {
    double y;
    double p;

    *yaw = *pitch = 0.0f;
    if (port_options.input != NULL) {
        int turned = port_pad_replay_look(yaw, pitch);

        if (turned >= 0) {
            MouseTurn none = {0, 0};

            port_mouse_lead_waiting(none, reading_time());
            if (turned) {
                pc.mouse_turning = 1;
            }
            return turned;
        }
    }
    if (port_options.input != NULL && diag_spin_rad_s() == 0.0) {
        MouseTurn none = {0, 0};

        port_mouse_lead_waiting(none, reading_time());
        return 0;
    }
    pc.seen_look = 1;
    pc.look_vblank = port_vblank_count();
    pc.look_gameplay = gameplay;
    if (!gameplay || (!port_controls_mouse_active() && diag_spin_rad_s() == 0.0) ||
        (!pc.captured && diag_spin_rad_s() == 0.0)) {
        pc.yaw = pc.pitch = 0.0;
        lead_waiting();
        return 0;
    }
    diag_spin_add();
    y = held_turn(pc.yaw);
    p = held_turn(pc.pitch);
    pc.yaw = pc.pitch = 0.0;
    if (y == 0.0 && p == 0.0) {
        return 0;
    }
    if (lead_on()) {
        MouseTurn spent = {y, p};

        port_mouse_lead_spent(spent);
    } else {
        lead_waiting();
    }
    *yaw = (float)y;
    *pitch = (float)p;
    port_pad_record_look(*yaw, *pitch);
    pc.mouse_turning = 1;
    return 1;
}

int port_mouse_turning(void) {
    return pc.mouse_turning;
}

int port_controls_run_state(void) {
    if (port_options.input != NULL) {
        return -1;
    }
    return pc.run || (pc.pad_buttons & pc.action_bit) != 0;
}

unsigned int port_controls_run_held(unsigned int held, unsigned int action_bit) {
    int run;

    pc.action_bit = action_bit;
    run = port_options.input != NULL ? port_pad_script_run() : port_controls_run_state();

    if (run < 0) {
        return held;
    }
    return run ? held | action_bit : held & ~action_bit;
}

PortPadButton port_controls_pad_button(int action) {
#ifdef KF4_HAVE_SDL
    static const struct {
        int binding;
        PortPadButton button;
    } shown[] = {
        {PAD(SOUTH), PORT_PAD_SOUTH},
        {PAD(EAST), PORT_PAD_EAST},
        {PAD(WEST), PORT_PAD_WEST},
        {PAD(NORTH), PORT_PAD_NORTH},
        {PAD(LEFT_SHOULDER), PORT_PAD_LEFT_SHOULDER},
        {PAD(RIGHT_SHOULDER), PORT_PAD_RIGHT_SHOULDER},
        {TRIGGER(LEFT), PORT_PAD_LEFT_TRIGGER},
        {TRIGGER(RIGHT), PORT_PAD_RIGHT_TRIGGER},
    };
    int binding = BINDING_NONE;
    int slot;

    for (slot = BINDING_PAD_SLOT; slot < port_controls_action_slots(action); slot++) {
        int at = port_controls_binding(action, slot);

        if (BINDING_KIND(at) == BINDING_PAD || BINDING_KIND(at) == BINDING_TRIGGER) {
            binding = at;
            break;
        }
    }
    for (size_t i = 0; i < sizeof(shown) / sizeof(shown[0]); i++) {
        if (shown[i].binding == binding) {
            return shown[i].button;
        }
    }
#else
    (void)action;
#endif
    return PORT_PAD_OTHER;
}

#ifndef KF4_HAVE_SDL
static void set_captured(int captured) {
    (void)captured;
}

void port_controls_binding_label(int binding, char *out, size_t size) {
    (void)binding;
    snprintf(out, size, "-");
}

void port_controls_binding_text(int binding, char *out, size_t size) {
    (void)binding;
    snprintf(out, size, "none");
}

int port_controls_binding_parse(const char *text, int *binding) {
    (void)text;
    *binding = BINDING_NONE;
    return 0;
}

void port_controls_listen(int action, int slot) {
    (void)action;
    (void)slot;
}

int port_controls_listening(int *action, int *slot) {
    (void)action;
    (void)slot;
    return 0;
}

void port_controls_listen_cancel(void) {
}

int port_controls_recently_listened(void) {
    return 0;
}

void port_controls_consume_wheel(void) {
}

void port_controls_sample_mouse(void) {
}

int port_controls_take_dodge(void) {
    return 0;
}

int port_controls_guard_held(void) {
    return 0;
}

int port_controls_guard_pressed(void) {
    return 0;
}

int port_controls_pad_style(void) {
    return detected_pad_style;
}

int port_controls_pad_connected(void) {
    return detected_pad_connected;
}

PortDevice port_controls_device(void) {
    return PORT_DEVICE_KEYS;
}
#else
#define B_UP 0x0010u
#define B_DOWN 0x0040u
#define B_SELECT 0x0001u
#define B_START 0x0008u
#define B_TRIANGLE 0x1000u
#define B_CIRCLE 0x2000u
#define B_CROSS 0x4000u
#define B_SQUARE 0x8000u
#define TAP_BUTTONS (B_SELECT | B_START | B_TRIANGLE | B_CIRCLE | B_CROSS | B_SQUARE)
#define TAP_MS 100u
#define LISTEN_MS 5000u

/* ---- Names ------------------------------------------------------------------------------------ */
static const char *const mouse_ids[6] = {"", "left", "middle", "right", "x1", "x2"};
static const char *const mouse_labels[6] = {"", OWN_WORD("Mouse left"), OWN_WORD("Mouse middle"), OWN_WORD("Mouse right"),
                                            OWN_WORD("Mouse 4"), OWN_WORD("Mouse 5")};

static const char *pad_label(int button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return "Pad A";
    case SDL_GAMEPAD_BUTTON_EAST: return "Pad B";
    case SDL_GAMEPAD_BUTTON_WEST: return "Pad X";
    case SDL_GAMEPAD_BUTTON_NORTH: return "Pad Y";
    case SDL_GAMEPAD_BUTTON_BACK: return "Pad Back";
    case SDL_GAMEPAD_BUTTON_GUIDE: return "Pad Guide";
    case SDL_GAMEPAD_BUTTON_START: return "Pad Start";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "Pad left stick";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "Pad right stick";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "Pad LB";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "Pad RB";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "Pad up";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "Pad down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "Pad left";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "Pad right";
    case SDL_GAMEPAD_BUTTON_MISC1: return "Pad mute / share";
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: return "Pad touchpad";
    case SDL_GAMEPAD_BUTTON_MISC2: return "Pad extra 2";
    case SDL_GAMEPAD_BUTTON_MISC3: return "Pad extra 3";
    case SDL_GAMEPAD_BUTTON_MISC4: return "Pad extra 4";
    case SDL_GAMEPAD_BUTTON_MISC5: return "Pad extra 5";
    case SDL_GAMEPAD_BUTTON_MISC6: return "Pad extra 6";
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: return "Pad right paddle 1";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: return "Pad left paddle 1";
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: return "Pad right paddle 2";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2: return "Pad left paddle 2";
    default: return NULL;
    }
}

void port_controls_binding_label(int binding, char *out, size_t size) {
    int code = BINDING_CODE(binding);
    const char *name;

    switch (BINDING_KIND(binding)) {
    case BINDING_KEY:
        name = SDL_GetScancodeName((SDL_Scancode)code);
        snprintf(out, size, "%s", name && *name ? name : "?");
        return;
    case BINDING_MOUSE:
        snprintf(out, size, "%s", code >= 1 && code <= 5 ? mouse_labels[code] : "Mouse ?");
        return;
    case BINDING_PAD:
        name = pad_label(code);
        if (name == NULL) {
            name = SDL_GetGamepadStringForButton((SDL_GamepadButton)code);
            snprintf(out, size, "Pad %s", name ? name : "?");
        } else {
            snprintf(out, size, "%s", name);
        }
        return;
    case BINDING_TRIGGER:
        snprintf(out, size, "%s", code == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? "Pad LT" : "Pad RT");
        return;
    case BINDING_JOY:
        snprintf(out, size, "Pad button %d", code);
        return;
    default:
        snprintf(out, size, "-");
        return;
    }
}

void port_controls_binding_text(int binding, char *out, size_t size) {
    int code = BINDING_CODE(binding);
    const char *name = NULL;

    switch (BINDING_KIND(binding)) {
    case BINDING_KEY:
        name = SDL_GetScancodeName((SDL_Scancode)code);
        snprintf(out, size, "key:%s", name ? name : "");
        return;
    case BINDING_MOUSE:
        snprintf(out, size, "mouse:%s", code >= 1 && code <= 5 ? mouse_ids[code] : "");
        return;
    case BINDING_PAD:
        name = SDL_GetGamepadStringForButton((SDL_GamepadButton)code);
        snprintf(out, size, "pad:%s", name ? name : "");
        return;
    case BINDING_TRIGGER:
        name = SDL_GetGamepadStringForAxis((SDL_GamepadAxis)code);
        snprintf(out, size, "trigger:%s", name ? name : "");
        return;
    case BINDING_JOY:
        snprintf(out, size, "joy:%d", code);
        return;
    default:
        snprintf(out, size, "none");
        return;
    }
}

int port_controls_binding_parse(const char *text, int *binding) {
    int i;

    *binding = BINDING_NONE;
    if (strcmp(text, "none") == 0) {
        return 1;
    }
    if (strncmp(text, "key:", 4) == 0) {
        SDL_Scancode key = SDL_GetScancodeFromName(text + 4);

        if (key == SDL_SCANCODE_UNKNOWN) {
            return 0;
        }
        *binding = BINDING_KEY | (int)key;
        return 1;
    }
    if (strncmp(text, "mouse:", 6) == 0) {
        for (i = 1; i <= 5; i++) {
            if (strcmp(text + 6, mouse_ids[i]) == 0) {
                *binding = BINDING_MOUSE | i;
                return 1;
            }
        }
        return 0;
    }
    if (strncmp(text, "pad:", 4) == 0) {
        SDL_GamepadButton button = SDL_GetGamepadButtonFromString(text + 4);

        if (button == SDL_GAMEPAD_BUTTON_INVALID) {
            return 0;
        }
        *binding = BINDING_PAD | (int)button;
        return 1;
    }
    if (strncmp(text, "trigger:", 8) == 0) {
        SDL_GamepadAxis axis = SDL_GetGamepadAxisFromString(text + 8);

        if (axis != SDL_GAMEPAD_AXIS_LEFT_TRIGGER && axis != SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
            return 0;
        }
        *binding = BINDING_TRIGGER | (int)axis;
        return 1;
    }
    if (strncmp(text, "joy:", 4) == 0) {
        int button = atoi(text + 4);

        if (button < 0 || button > 255) {
            return 0;
        }
        *binding = BINDING_JOY | button;
        return 1;
    }
    return 0;
}

/* ---- Rebinding -------------------------------------------------------------------------------- */
void port_controls_listen(int action, int slot) {
    if (action < 0 || action >= ACTION_COUNT || slot < 0 || slot >= port_controls_action_slots(action)) {
        return;
    }
    pc.listen_action = action;
    pc.listen_slot = slot;
    pc.listen_until = (uint32_t)SDL_GetTicks() + LISTEN_MS;
}

int port_controls_listening(int *action, int *slot) {
    if (pc.listen_action >= 0 && (int32_t)(pc.listen_until - (uint32_t)SDL_GetTicks()) <= 0) {
        pc.listen_action = -1;
    }
    if (pc.listen_action < 0) {
        return 0;
    }
    if (action) {
        *action = pc.listen_action;
    }
    if (slot) {
        *slot = pc.listen_slot;
    }
    return 1;
}

void port_controls_listen_cancel(void) {
    pc.listen_action = -1;
}

int port_controls_recently_listened(void) {
    return pc.listen_done_tick != 0 && (int32_t)((uint32_t)SDL_GetTicks() - pc.listen_done_tick) < 180;
}

static void listened(int binding) {
    bindings[pc.listen_action][pc.listen_slot] = binding;
    pc.listen_action = -1;
    pc.listen_done_tick = (uint32_t)SDL_GetTicks() | 1u;
    port_gs_glyph_keys_changed();
    port_settings_changed();
}

static int joystick_button_mapped(SDL_JoystickID id, int button) {
    SDL_Gamepad *pad = SDL_GetGamepadFromID(id);
    char needle[16];
    const char *at;
    char *mapping;
    size_t length;
    int mapped = 0;

    if (pad == NULL) {
        return 0;
    }
    mapping = SDL_GetGamepadMapping(pad);
    if (mapping == NULL) {
        return 0;
    }
    snprintf(needle, sizeof(needle), ":b%d", button);
    length = strlen(needle);
    for (at = strstr(mapping, needle); at != NULL && !mapped; at = strstr(at + 1, needle)) {
        char after = at[length];

        mapped = after == ',' || after == '\0';
    }
    SDL_free(mapping);
    return mapped;
}

static int listen_event(const SDL_Event *event) {
    int pad_slot = pc.listen_slot >= BINDING_PAD_SLOT;

    if (!port_controls_listening(NULL, NULL)) {
        return 0;
    }
    switch (event->type) {
    case SDL_EVENT_KEY_DOWN:
        if (event->key.repeat) {
            return 1;
        }
        if (event->key.scancode == SDL_SCANCODE_F1) {
            pc.listen_action = -1;
            pc.listen_done_tick = (uint32_t)SDL_GetTicks() | 1u;
        } else if (event->key.scancode == SDL_SCANCODE_DELETE) {
            listened(BINDING_NONE);
        } else if (!pad_slot) {
            listened(BINDING_KEY | event->key.scancode);
        }
        return 1;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (!pad_slot && event->button.button >= 1 && event->button.button <= 5) {
            listened(BINDING_MOUSE | event->button.button);
        }
        return 1;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (pad_slot) {
            listened(BINDING_PAD | event->gbutton.button);
        }
        return 1;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (pad_slot && event->gaxis.value > trigger_down() &&
            (event->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ||
             event->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
            listened(BINDING_TRIGGER | event->gaxis.axis);
        }
        return 1;
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
        if (pad_slot && !joystick_button_mapped(event->jbutton.which, event->jbutton.button)) {
            listened(BINDING_JOY | event->jbutton.button);
        }
        return 1;
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_MOUSE_WHEEL:
        return 1;
    default:
        return 0;
    }
}

/* ---- Reading ---------------------------------------------------------------------------------- */
#define MOTION_SETTLE_MS 150u
#define STICK_USED 16384
#define CURSOR_IDLE_MS 2500u

static void update_cursor(void) {
    int show = !pc.captured && (!pc.focused || SDL_GetTicks() - pc.mouse_activity < CURSOR_IDLE_MS);

    if (show != SDL_CursorVisible()) {
        if (show) {
            SDL_ShowCursor();
        } else {
            SDL_HideCursor();
        }
    }
}

static void set_captured(int captured) {
    if (captured == pc.captured) {
        return;
    }
    pc.captured = captured;
    pc.yaw = pc.pitch = 0.0;
    lead_waiting();
    if (port_video_window() != NULL) {
        SDL_SetWindowRelativeMouseMode(port_video_window(), captured != 0);
    }
    SDL_GetRelativeMouseState(NULL, NULL);
    pc.motion_after = SDL_GetTicks() + MOTION_SETTLE_MS;
    update_cursor();
}

static void set_blocked(int blocked) {
    if (blocked && !pc.blocked) {
        set_captured(0);
    }
    if (!blocked && pc.blocked) {
        pc.unblocked = 1;
    }
    pc.blocked = blocked;
    update_cursor();
}

static void controller_used(void) {
    pc.mouse_turning = 0;
}

PortDevice port_controls_device(void) {
    return pc.device;
}

static void device_now(PortDevice device) {
    pc.device_used = 1;
    if (pc.device != device) {
        pc.device = device;
        port_gs_glyph_device_changed();
    }
}

static PortDevice pad_device(SDL_JoystickID id) {
    switch (SDL_GetGamepadTypeForID(id)) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
        return PORT_DEVICE_PLAYSTATION_PAD;
    default:
        return PORT_DEVICE_OTHER_PAD;
    }
}

static int contains_ci(const char *haystack, const char *needle) {
    size_t i, j;

    if (haystack == NULL || needle == NULL || !needle[0]) {
        return 0;
    }
    for (i = 0; haystack[i] != '\0'; i++) {
        for (j = 0; needle[j] != '\0'; j++) {
            if (haystack[i + j] == '\0' ||
                tolower((unsigned char)haystack[i + j]) != tolower((unsigned char)needle[j])) {
                break;
            }
        }
        if (needle[j] == '\0') {
            return 1;
        }
    }
    return 0;
}

static void update_detected_pad(SDL_Gamepad *controller) {
    static SDL_Gamepad *last_ctrl = NULL;
    SDL_GamepadType ctype;
    Uint16 vendor;
    const char *name;

    if (controller == NULL) {
        last_ctrl = NULL;
        detected_pad_connected = 0;
        detected_pad_style = PORT_PAD_STYLE_XBOX;
        return;
    }
    detected_pad_connected = 1;
    if (controller == last_ctrl) {
        return;
    }
    last_ctrl = controller;
    ctype = SDL_GetGamepadType(controller);
    if (ctype == SDL_GAMEPAD_TYPE_PS3 || ctype == SDL_GAMEPAD_TYPE_PS4 || ctype == SDL_GAMEPAD_TYPE_PS5) {
        detected_pad_style = PORT_PAD_STYLE_PLAYSTATION;
        return;
    }
    vendor = SDL_GetGamepadVendor(controller);
    if (vendor == 0x054Cu) {
        detected_pad_style = PORT_PAD_STYLE_PLAYSTATION;
        return;
    }
    name = SDL_GetGamepadName(controller);
    if (contains_ci(name, "playstation") || contains_ci(name, "dualshock") ||
        contains_ci(name, "dualsense") || contains_ci(name, "ps3") ||
        contains_ci(name, "ps4") || contains_ci(name, "ps5") ||
        contains_ci(name, "wireless controller")) {
        detected_pad_style = PORT_PAD_STYLE_PLAYSTATION;
        return;
    }
    detected_pad_style = PORT_PAD_STYLE_XBOX;
}

static void note_device(const SDL_Event *event) {
    switch (event->type) {
    case SDL_EVENT_KEY_DOWN:
        if (!event->key.repeat) {
            device_now(PORT_DEVICE_KEYS);
        }
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
        if (!pc.device_used && pc.device != pad_device(event->gdevice.which)) {
            pc.device = pad_device(event->gdevice.which);
            port_gs_glyph_device_changed();
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        controller_used();
        device_now(pad_device(event->gbutton.which));
        break;
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
        controller_used();
        device_now(pad_device(event->jbutton.which));
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (event->gaxis.value > STICK_USED || event->gaxis.value < -STICK_USED) {
            controller_used();
            device_now(pad_device(event->gaxis.which));
        }
        break;
    case SDL_EVENT_MOUSE_MOTION: {
        uint64_t now = SDL_GetTicks();

        if ((event->motion.xrel != 0.0f || event->motion.yrel != 0.0f) && now >= pc.motion_after) {
            pc.mouse_activity = now;
            device_now(PORT_DEVICE_KEYS);
        }
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL:
        pc.mouse_activity = SDL_GetTicks();
        device_now(PORT_DEVICE_KEYS);
        break;
    default:
        break;
    }
}

void port_controls_consume_wheel(void) {
    pc.wheel = 0;
    pc.wheel_until[0] = 0;
    pc.wheel_until[1] = 0;
}

int port_controls_event(const void *sdl_event) {
    const SDL_Event *event = sdl_event;

    if (listen_event(event)) {
        return 1;
    }
    note_device(event);
    if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        pc.focused = 0;
        set_captured(0);
    } else if (event->type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
        pc.focused = 1;
        pc.unblocked = 1;
    }
    if (event->type >= SDL_EVENT_WINDOW_FIRST && event->type <= SDL_EVENT_WINDOW_LAST) {
        update_cursor();
    }
    if (event->type == SDL_EVENT_MOUSE_WHEEL && port_options.input == NULL && !pc.blocked) {
        pc.wheel += event->wheel.integer_y > 0 ? 1 : event->wheel.integer_y < 0 ? -1 : 0;
    }
    return 0;
}

static int binding_down(int binding, const bool *keys, unsigned int mouse, SDL_Gamepad *controller) {
    int code = BINDING_CODE(binding);

    switch (BINDING_KIND(binding)) {
    case BINDING_KEY:
        return pc.focused && code < SDL_SCANCODE_COUNT && keys[code];
    case BINDING_MOUSE:
        return (mouse >> code & 1u) != 0;
    case BINDING_PAD:
        return controller != NULL && SDL_GetGamepadButton(controller, (SDL_GamepadButton)code);
    case BINDING_TRIGGER:
        return controller != NULL && SDL_GetGamepadAxis(controller, (SDL_GamepadAxis)code) > trigger_down();
    case BINDING_JOY: {
        SDL_Joystick *stick = controller != NULL ? SDL_GetGamepadJoystick(controller) : NULL;

        return stick != NULL && SDL_GetNumJoystickButtons(stick) > code && SDL_GetJoystickButton(stick, code);
    }
    default:
        return 0;
    }
}

static int layout_held(ControllerLayout play_layout, int action, SDL_Gamepad *controller) {
    int given[4];
    int count = controller_layout_play_bindings(play_layout, action, given, 4);
    int i;

    for (i = 0; i < count; i++) {
        if (binding_down(given[i], NULL, 0, controller)) {
            return 1;
        }
    }
    return 0;
}

static int action_axis(ActionMask held, int low, int high) {
    int l = am_has(held, low);
    int h = am_has(held, high);

    return l && !h ? 0x00 : h && !l ? 0xFF : 0x80;
}

#define RELEASE_AFTER_MS 250u
#define SAMPLE_EVERY_S 0.0005

void port_controls_sample_mouse(void) {
    static double next_s;
    double now;
    float dx = 0.0f, dy = 0.0f;

    if (diag_spin_rad_s() != 0.0) {
        if (lead_on() && in_gameplay() && diag_spin_add()) {
            lead_waiting();
        }
        return;
    }
    if (!port_controls_mouse_active() || port_options.headless || !lead_on() ||
        pc.blocked || !pc.captured || !in_gameplay()) {
        return;
    }
    now = port_wall_seconds();
    if (now < next_s) {
        return;
    }
    next_s = now + SAMPLE_EVERY_S;
    SDL_PumpEvents();
    SDL_GetRelativeMouseState(&dx, &dy);
    if (dx == 0.0f && dy == 0.0f) {
        return;
    }
    pc.yaw += dx * RADIANS_PER_PIXEL * sensitivity;
    pc.pitch += (invert_y ? dy : -dy) * RADIANS_PER_PIXEL * sensitivity;
    lead_waiting();
}

static int mouse_over_2d(double *x, double *y) {
    SDL_Window *window = SDL_GetMouseFocus();
    float mouse_x = 0.0f, mouse_y = 0.0f;
    int out_w = 0, out_h = 0, place_x, place_y, place_w, place_h;

    if (window == NULL) {
        return 0;
    }
    SDL_GetMouseState(&mouse_x, &mouse_y);
    SDL_GetWindowSize(window, &out_w, &out_h);
    port_video_fit(out_w, out_h, &place_x, &place_y, &place_w, &place_h);
    if (place_w <= 0 || place_h <= 0) {
        return 0;
    }
    *x = (mouse_x - place_x + 0.5) / place_w;
    *y = (mouse_y - place_y + 0.5) / place_h;
    if (port_widescreen()) {
        PortShape shape = port_picture_shape();
        double squeeze = (double)port_shape_squeeze_num(shape) / (double)port_shape_squeeze_den(shape);

        *x = (*x - (1.0 - squeeze) / 2.0) / squeeze;
    }
    return 1;
}

static void feed_menu_pointer(int pointing, unsigned int mouse) {
    static unsigned int previous_mouse;
    static double previous_x = -1.0, previous_y = -1.0;
    unsigned int left = 1u << SDL_BUTTON_LEFT;
    double x = -1.0, y = -1.0;
    int clicks;

    if (port_options.input != NULL || port_options.record_input != NULL) {
        return;
    }
    if (!pointing || !pc.focused || !mouse_over_2d(&x, &y)) {
        previous_mouse = mouse;
        port_menu_pointer_mouse(-1.0, -1.0, 0, 0);
        return;
    }
    clicks = (mouse & left) && !(previous_mouse & left);
    previous_mouse = mouse;
    port_menu_pointer_mouse(x, y, x != previous_x || y != previous_y, clicks);
    previous_x = x;
    previous_y = y;
}

typedef struct {
    int count;
    int binding[HANDS_KEY_COUNT * (BINDING_SLOTS - BINDING_PAD_SLOT)];
} HandsPadBindings;

static HandsPadBindings hands_pad_bindings(void) {
    HandsPadBindings list = {0, {0}};
    int action;
    int binding;

    for (action = 0; action < ACTION_COUNT; action++) {
        int slot;

        for (slot = BINDING_PAD_SLOT; slot < BINDING_SLOTS; slot++) {
            binding = bindings[action][slot];
            if (hands_key_of(action) >= 0 && BINDING_KIND(binding) >= BINDING_PAD &&
                list.count < (int)(sizeof(list.binding) / sizeof(list.binding[0]))) {
                list.binding[list.count++] = binding;
            }
        }
    }
    return list;
}

static int binding_listed(HandsPadBindings list, int binding) {
    int i;

    for (i = 0; i < list.count; i++) {
        if (list.binding[i] == binding) {
            return 1;
        }
    }
    return 0;
}

void port_controls_read(unsigned int *buttons, int axis[4], void *sdl_controller) {
    SDL_Gamepad *controller = sdl_controller;
    const bool *keys = SDL_GetKeyboardState(NULL);
    uint32_t now = (uint32_t)SDL_GetTicks();
    unsigned int pressed = 0;
    unsigned int pad = 0;
    unsigned int mouse = 0;
    unsigned int menu = 0;
    unsigned int walk = 0;
    ActionMask held_keys = {0, 0};
    ActionMask held_pad = {0, 0};
    ActionMask held;
    ActionMask edges;
    SDL_MouseButtonFlags state;
    float dx = 0.0f;
    float dy = 0.0f;
    int gameplay = in_gameplay();
    int mouse_active = port_controls_mouse_active();
    HandsPadBindings hands_pad;
    ControllerLayout play_layout;
    int action;
    int slot;
    int bit;
    int qs;

    update_detected_pad(controller);
    set_blocked(port_overlay_holds_input());
    state = SDL_GetRelativeMouseState(&dx, &dy);
    if (pc.blocked) {
        pc.wheel = 0;
        pc.previous_buttons = 0;
        pc.run = 0;
        pc.guard_held = 0;
        pc.pad_buttons = 0;
        return;
    }
    if (pc.focused) {
        for (bit = 1; bit <= 5; bit++) {
            if (state & SDL_BUTTON_MASK(bit)) {
                mouse |= 1u << bit;
            }
        }
    }
    if (pc.unblocked) {
        pc.swallowed |= mouse;
    }
    if (gameplay != pc.previous_gameplay) {
        pc.swallowed = mouse;
    }
    pc.swallowed &= mouse;
    mouse &= ~pc.swallowed;
    if (gameplay && mouse_active && !pc.wants_capture && mouse != 0) {
        pc.wants_capture = 1;
        pc.swallowed |= mouse;
        mouse = 0;
    }
    if (gameplay) {
        pc.gameplay_ms = now;
    }
    set_captured(mouse_active && pc.wants_capture && pc.focused &&
                 (gameplay || !port_menu_pointer_active() ||
                  (pc.captured && now - pc.gameplay_ms < RELEASE_AFTER_MS)));
    feed_menu_pointer(!gameplay && !pc.captured, mouse);
    if (!gameplay) {
        static const int menu_buttons[3] = {SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE};

        for (bit = 0; bit < 3; bit++) {
            if (menu_buttons[bit] == SDL_BUTTON_LEFT && port_menu_pointer_active()) {
                continue;
            }
            if ((mouse >> menu_buttons[bit] & 1u) && menu_mouse[bit] >= 0) {
                menu |= actions[menu_mouse[bit]].bit;
            }
        }
        mouse &= 1u << SDL_BUTTON_X1 | 1u << SDL_BUTTON_X2;
    } else if (!pc.captured) {
        mouse = 0;
    }

    hands_pad = hands_pad_bindings();
    play_layout = in_gameplay() ? layout : CONTROLLER_LAYOUT_ORIGINAL;
    for (action = 0; action < ACTION_COUNT; action++) {
        if (layout_held(play_layout, action, controller)) {
            am_set(&held_pad, action);
        }
        for (slot = 0; slot < BINDING_SLOTS; slot++) {
            int binding = bindings[action][slot];

            if ((BINDING_KIND(binding) == BINDING_PAD || BINDING_KIND(binding) == BINDING_TRIGGER) &&
                play_layout != CONTROLLER_LAYOUT_ORIGINAL &&
                (controller_layout_play_bindings(play_layout, action, NULL, 0) >= 0 ||
                 controller_layout_takes(play_layout, binding))) {
                continue;
            }
            if (port_hands.enabled && BINDING_KIND(binding) >= BINDING_PAD && binding_listed(hands_pad, binding) &&
                (hands_key_of(action) >= 0) != (in_gameplay() != 0)) {
                continue;
            }
            if (binding_down(binding, keys, mouse, controller)) {
                if (BINDING_KIND(binding) >= BINDING_PAD) {
                    am_set(&held_pad, action);
                } else {
                    am_set(&held_keys, action);
                }
            }
        }
    }
    held = am_or(held_keys, held_pad);
    if (pc.unblocked) {
        pc.swallowed_actions = held;
        pc.unblocked = 0;
    }
    pc.swallowed_actions = am_and(pc.swallowed_actions, held);
    held_keys = am_andnot(held_keys, pc.swallowed_actions);
    held_pad = am_andnot(held_pad, pc.swallowed_actions);
    held = am_or(held_keys, held_pad);
    for (action = 0; action < ACTION_COUNT; action++) {
        if (am_has(held_keys, action)) {
            pressed |= actions[action].bit;
        }
        if (am_has(held_pad, action)) {
            pad |= actions[action].bit;
        }
    }
    edges = am_andnot(held, pc.previous_actions);
    pc.previous_actions = held;
    for (action = ACTION_MOD_FIRST; action <= ACTION_MOD_LAST; action++) {
        mod_held[action - ACTION_MOD_FIRST] = am_has(held, action);
        if (am_has(edges, action)) {
            mod_presses[action - ACTION_MOD_FIRST]++;
        }
    }
    pc.run = am_has(held_keys, ACTION_RUN);
    pc.pad_buttons = pad;

    if (gameplay && pc.focused && !pc.blocked) {
        for (qs = 0; qs < 4; qs++) {
            if (am_has(edges, ACTION_QUICK_SLOT_1 + qs)) {
                port_quick_slots_key_slot(qs);
            }
        }
    }
    if (am_has(edges, ACTION_SENS_DOWN)) {
        port_controls_step_mouse_sensitivity(-1);
    }
    if (am_has(edges, ACTION_SENS_UP)) {
        port_controls_step_mouse_sensitivity(1);
    }
    if (am_has(edges, ACTION_DODGE)) {
        pc.dodge_until = now + TAP_MS;
    }
    if (am_has(edges, ACTION_GUARD)) {
        pc.guard_pressed_until = now + TAP_MS;
    }
    pc.guard_held = gameplay && pc.focused && !pc.blocked && am_has(held, ACTION_GUARD);

    if (am_has(edges, ACTION_QUICK_SAVE)) {
        port_pad_record_note("save state (a replay does not take it)");
        port_state_request_save(0);
        port_player_ui_notice_follow(port_state_message, 2500);
    }
    if (am_has(edges, ACTION_QUICK_LOAD)) {
        port_pad_record_note("load state: a replay goes wrong from here");
        port_state_request_load(0);
        port_player_ui_notice_follow(port_state_message, 2500);
    }
    if (am_has(edges, ACTION_GAME_SAVE)) {
        port_pad_record_event("game_save", port_quick_slot());
        port_quick_request_save(port_quick_slot());
        port_player_ui_notice_follow(port_quick_message, 3000);
    }
    if (am_has(edges, ACTION_GAME_LOAD)) {
        port_pad_record_event("game_load", port_quick_slot());
        port_quick_request_load(port_quick_slot());
        port_player_ui_notice_follow(port_quick_message, 3000);
    }
    if (am_has(edges, ACTION_GS_CAPTURE)) {
        port_debug_request_gs_capture();
    }
    if (am_has(edges, ACTION_STATE_DUMP)) {
        port_debug_write_state_dump();
    }
    if (am_has(edges, ACTION_AUDIO_TAIL)) {
        port_debug_write_audio_tail();
    }
    if (am_has(edges, ACTION_FLASH_RECORD)) {
        port_pad_record_note("F8 (flash record)");
        port_debug_flash_record();
    }
    if (am_has(edges, ACTION_MAP)) {
        port_automap_set_full_open(!port_automap_full_open());
    }
    if (am_has(edges, ACTION_SHOW_FPS)) {
        port_options.show_fps = !port_options.show_fps;
        port_settings.show_fps = port_options.show_fps;
        port_settings_changed();
    }
    if (am_has(edges, ACTION_STATS_PANEL)) {
        port_stats_toggle_panel();
    }
    if (am_has(edges, ACTION_CINEMATIC_CAMERA)) {
        port_pad_record_event("cinematic_camera", 0);
        port_cinematic_key_toggle();
    }
    port_cinematic_set_held(am_has(held, ACTION_FLY_UP) - am_has(held, ACTION_FLY_DOWN), pc.run);
    if (am_has(edges, ACTION_WEAPON_SWAP)) {
        if (port_hands.enabled) {
            port_pad_record_event(port_hands_event_name(HANDS_KEY_WEAPON), 0);
            port_hands_key(HANDS_KEY_WEAPON);
        } else if (port_weapon_sets.enabled) {
            port_weapon_sets_key();
        }
    }
    for (action = ACTION_SPELL_SWAP; action <= ACTION_HOTKEY_PREVIOUS; action++) {
        int key = hands_key_of(action);

        if (key >= 0 && am_has(edges, action)) {
            port_pad_record_event(port_hands_event_name(key), 0);
            port_hands_key(key);
        }
    }
    if (mouse_active && am_has(edges, ACTION_CAPTURE_MOUSE)) {
        if (gameplay) {
            pc.wants_capture = !pc.captured;
            set_captured(pc.wants_capture && pc.focused);
        }
    }

    axis[0] = action_axis(held, ACTION_RIGHT_STICK_LEFT, ACTION_RIGHT_STICK_RIGHT);
    axis[1] = action_axis(held, ACTION_RIGHT_STICK_UP, ACTION_RIGHT_STICK_DOWN);
    walk = walk_keys_read((am_has(held, ACTION_LEFT_STICK_UP) ? WALK_KEY_FORWARD : 0u) |
                              (am_has(held, ACTION_LEFT_STICK_DOWN) ? WALK_KEY_BACK : 0u) |
                              (am_has(held, ACTION_LEFT_STICK_LEFT) ? WALK_KEY_LEFT : 0u) |
                              (am_has(held, ACTION_LEFT_STICK_RIGHT) ? WALK_KEY_RIGHT : 0u),
                          gameplay, port_walk_keys_buttons(), port_walk_keys_instant(), axis);

    if (gameplay && pc.captured && mouse_active) {
        pc.yaw += dx * RADIANS_PER_PIXEL * sensitivity;
        pc.pitch += (invert_y ? dy : -dy) * RADIANS_PER_PIXEL * sensitivity;
    } else if (!gameplay || diag_spin_rad_s() == 0.0) {
        pc.yaw = pc.pitch = 0.0;
    }
    lead_waiting();
    if (!gameplay) {
        pressed |= menu;
        if (pc.wheel > 0) {
            pc.wheel_until[0] = now + TAP_MS;
        } else if (pc.wheel < 0) {
            pc.wheel_until[1] = now + TAP_MS;
        }
    }
    pc.wheel = 0;
    if ((int32_t)(pc.wheel_until[0] - now) > 0) {
        pressed |= B_UP;
    }
    if ((int32_t)(pc.wheel_until[1] - now) > 0) {
        pressed |= B_DOWN;
    }

    for (bit = 0; bit < 16; bit++) {
        unsigned int mask = 1u << bit;

        if ((TAP_BUTTONS & mask) && (pressed & mask) && !(pc.previous_buttons & mask)) {
            pc.tap_until[bit] = now + TAP_MS;
        }
        if (pc.focused && (int32_t)(pc.tap_until[bit] - now) > 0) {
            *buttons |= mask;
        }
    }
    pc.previous_buttons = pressed;
    pc.previous_gameplay = gameplay;
    update_cursor();
    *buttons |= pressed | pad | walk;
}

int port_controls_take_dodge(void) {
    if (port_options.input != NULL || port_options.record_input != NULL || pc.blocked || !pc.focused) {
        return 0;
    }
    if (pc.dodge_until != 0 && (int32_t)(pc.dodge_until - (uint32_t)SDL_GetTicks()) > 0) {
        pc.dodge_until = 0;
        return 1;
    }
    return 0;
}

int port_controls_guard_held(void) {
    if (port_options.input != NULL || port_options.record_input != NULL || pc.blocked || !pc.focused) {
        return 0;
    }
    return pc.guard_held;
}

int port_controls_guard_pressed(void) {
    if (port_options.input != NULL || port_options.record_input != NULL || pc.blocked || !pc.focused) {
        return 0;
    }
    if (pc.guard_pressed_until != 0 && (int32_t)(pc.guard_pressed_until - (uint32_t)SDL_GetTicks()) > 0) {
        pc.guard_pressed_until = 0;
        return 1;
    }
    return 0;
}

int port_controls_pad_style(void) {
    return detected_pad_style;
}

int port_controls_pad_connected(void) {
    return detected_pad_connected;
}
#endif

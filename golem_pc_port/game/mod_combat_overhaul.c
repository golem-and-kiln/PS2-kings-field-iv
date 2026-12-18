/* mod_combat_overhaul.c: Combat, UI, and AI Overhaul systems (1-6) for King's Field IV PC port. */
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "common.h"
#include "core/game.h"
#include "effect/effect.h"
#include "entity/entity.h"
#include "gfx/gs.h"
#include "gfx/packet.h"
#include "input/pad.h"
#include "item/item.h"
#include "map/map.h"
#include "math/vu0.h"
#include "model/model.h"
#include "player/player.h"
#include "port/controls.h"
#include "port/host.h"
#include "port/mod_combat_overhaul.h"
#include "sound/sound_game.h"

extern PlayerState player_state;
extern GameStatus game_status;
extern f32 world_screen_matrix[16];
extern Entity entity_pool[2][0x80];
extern FxTableEntry fx_table[256];
extern GameDefinition item_name_defs[];
extern ItemCommonDef item_common_defs[150];
extern LevelRecord worn_item_level_records[160];
extern LevelRecordDef worn_defs[160];
extern DefinitionByteSet item_counts;
extern MapDrawState map_draw_state;
extern MapObject map_slot_objects[2][0x200];
extern char *entity_params;
extern u32 frame_counter;
extern s32 menu_run_step;
extern s32 trade_run_step;
extern s32 smith_run_step;
extern s32 save_screen_run_step;
extern const char *Automap_CreatureName(int record);

void Widescreen_Mark(int mode);
void Player_RecomputeStats(void);
void GsDraw_QueueFlatSprite(void *sprite);
void GsDraw_QueueTexturedSprite(void *sprite);
void Packet_BeginGsRegisters(void);
void Packet_AddGsRegister(int reg, s64 value);
void Packet_EndGsRegisters(void);

#define MOD_ENTITY_POOL_COUNT     256
#define MOD_MAP_OBJECT_POOL_COUNT (2 * 0x200)
#define MOD_SIM_FPS               30.0f

ModBalanceConfig g_mod_balance = {
    /* System 1: Enemy Health Bar (30 fps ticks) */
    12,    /* hp_bar_trail_delay_frames (~0.40s) */
    0.75f, /* hp_bar_trail_decay_per_sec */
    8,     /* crit_flash_frames (~0.27s) */

    /* System 2: Guard, Parry, Riposte */
    6,     /* parry_window_frames (0.20s) */
    38,    /* parry_freeze_frames (1.25s) */
    2.00f, /* riposte_damage_mult */
    0.90f, /* block_damage_negation */
    650,   /* block_stamina_cost_base */
    18.0f, /* block_stamina_per_damage */
    0.55f, /* guard_break_bleedthrough */
    45,    /* guard_break_penalty_frames (1.50s) */
    0.50f, /* guard_break_speed_mult */
    0.70f, /* guard_move_speed_mult */
    -0.15f,/* guard_arc_min_dot (~197 deg frontal arc) */

    /* System 3: Sidestep / Backstep Hop */
    5,     /* dodge_duration_frames (~0.16s burst) */
    23,    /* dodge_cooldown_frames (~0.75s cooldown) */
    1050,  /* dodge_stamina_cost (21% of 5000, -30% from 1500) */
    1.575f,/* dodge_speed_mult (half distance) */
    9,     /* dodge_double_tap_window */

    /* Stamina Regen & Attack Stamina Cost */
    18,    /* stamina_regen_delay_frames (0.6s at 30fps) */
    18,    /* stamina_zero_regen_delay_frames (0.6s at 30fps, unified with normal delay) */
    18,    /* stamina_regen_weight_divisor (unified medium regen: rate * 42 / 18) */
    3.5f,  /* light_weapon_swings (2.0 kg) */
    2.5f,  /* heavy_weapon_swings (6.5 kg) */

    /* System 4: Rally & Healing Magic Rebalance */
    90,    /* rally_duration_frames (3.0s) */
    0.35f, /* rally_regain_min */
    0.50f, /* rally_regain_max */
    1.60f, /* heal_spell_mp_mult (+60% MP) */
    405,   /* heal_spell_hot_frames (13.5s) */

    /* System 5: Velocity Momentum & Backstab Crits */
    0.82f, /* momentum_min_speed_ratio */
    0.45f, /* backstab_min_dot */
    1.50f, /* momentum_crit_mult */

    /* System 6: Enemy AI Turn Rate & Projectile Speed */
    1.50f, /* enemy_turn_rate_mult */
    1.65f, /* enemy_windup_turn_rate_mult */
    1.85f, /* enemy_projectile_speed_mult */
    1.15f, /* enemy_action_speed_mult */
    1.35f, /* enemy_death_speed_mult */

    /* Enemy Flinch / Poise Threshold */
    100.0f, /* enemy_poise_base */
    58.0f,  /* light_weapon_poise_damage (1.2 kg) */
    68.0f,  /* club_weapon_poise_damage (2.0 kg Timber Club) */
    90.0f,  /* heavy_weapon_poise_damage (6.5+ kg) */
    150,    /* poise_decay_delay_frames (5.0s at 30fps) */
    12.0f,  /* poise_decay_per_sec */

    /* Weapon Reach & Breakable Hit Feedback */
    1.30f,  /* weapon_reach_mult */
    3,      /* map_obj_flash_frames */
};

/* System 1 state */
static Entity *s_target_enemy = NULL;
static Entity *s_last_projected_enemy = NULL;
static int s_target_pool_idx = -1;
static f32 s_target_max_hp = 1.0f;
static f32 s_target_hp_displayed = 0.0f;
static f32 s_target_trail_hp = 0.0f;
static int s_target_trail_delay = 0;
static int s_target_crit_flash = 0;
static int s_target_visible_frames = 0;
static f32 s_target_last_world_pt[3] = {0.0f, 0.0f, 0.0f};
static int s_target_has_world_pt = 0;
static int s_float_bar_valid = 0;
static u32 s_float_bar_frame = 0;
static f32 s_float_bar_x = 0.0f;
static f32 s_float_bar_y = 0.0f;
static f32 s_float_bar_w = 0.0f;
static f32 s_float_bar_h = 0.0f;
static f32 s_float_bar_hp_frac = 0.0f;
static f32 s_float_bar_trail_frac = 0.0f;
static int s_float_bar_crit_flash = 0;
static int s_float_bar_parried = 0;
static short s_float_bar_resists[9];
static char s_float_bar_name[64];

/* System 2 state */
static int s_guard_held_frames = 0;
static int s_guard_break_frames = 0;
static f32 s_guard_blend = 0.0f;
static u16 s_parry_freeze_frames[MOD_ENTITY_POOL_COUNT];
static u8 s_entity_parried[MOD_ENTITY_POOL_COUNT];

/* System 3 & 5 movement state */
static int s_dodge_cooldown = 0;
static int s_dodge_active = 0;
static int s_recent_dodge_frames = 0;
static f32 s_dodge_dir_fwd = 0.0f;
static f32 s_dodge_dir_lat = 0.0f;
static f32 s_last_top_speed = 1.0f;
static f32 s_last_move_fwd = 0.0f;
static f32 s_last_move_lat = 0.0f;
static f32 s_prev_player_x = 0.0f;
static f32 s_prev_player_z = 0.0f;
static int s_has_prev_pos = 0;

/* System 4 state */
static int s_rally_hp = 0;
static int s_rally_timer = 0;
static int s_hot_remaining = 0;
static int s_hot_frames = 0;
static f32 s_hot_accum = 0.0f;
static int s_last_hit_was_crit = 0;
static int s_last_hit_was_riposte = 0;
static f32 s_entity_poise_accum[MOD_ENTITY_POOL_COUNT];
static u16 s_entity_poise_decay_delay[MOD_ENTITY_POOL_COUNT];
static u16 s_entity_poise_last_hp[MOD_ENTITY_POOL_COUNT];

/* Breakable map object cumulative health pool & hit flash */
static s32 s_map_obj_damage[MOD_MAP_OBJECT_POOL_COUNT];
static u8 s_map_obj_cooldown[MOD_MAP_OBJECT_POOL_COUNT];
static void *s_map_obj_source[MOD_MAP_OBJECT_POOL_COUNT];
static u8 s_map_obj_flash[MOD_MAP_OBJECT_POOL_COUNT];
static u32 s_flash_light_cursor;
static MapLightBlockVectors s_flash_lights[16] __attribute__((aligned(16)));
static MapFogBlockValues s_flash_fogs[4] __attribute__((aligned(16)));

static f32 mod_fabs(f32 x) {
    return x < 0.0f ? -x : x;
}

static f32 mod_clamp(f32 v, f32 lo, f32 hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int mod_entity_pool_index(const void *entity_arg) {
    const Entity *entity = (const Entity *)entity_arg;
    const Entity *base = &entity_pool[0][0];
    const Entity *end = &entity_pool[1][0x7F];

    if (entity == NULL || entity < base || entity > end) {
        return -1;
    }
    return (int)(entity - base);
}

static int mod_player_can_act(void) {
    return game_status.player_control != 0 &&
           !(game_status.update_hold_flags & 1) &&
           player_state.death_timer == 0 &&
           (u16)player_state.timed_flags[1] == 0;
}

static int mod_player_has_shield(void) {
    return player_state.equipment[EQUIP_SHIELD] > ITEM_WORN_INDEX(ITEM_SHIELD_NONE) &&
           player_state.equipment[EQUIP_SHIELD] < ITEM_WORN_INDEX(ITEM_HELM_NONE);
}

static void mod_target_set(Entity *entity, int pre_hp, int post_hp, int is_crit) {
    int idx = mod_entity_pool_index(entity);
    f32 max_hp;

    if (entity == NULL || idx < 0) {
        return;
    }
    max_hp = (entity->params != NULL && entity->params->hit_points > 0)
                 ? (f32)entity->params->hit_points
                 : (f32)(pre_hp > 0 ? pre_hp : 1);
    if ((f32)pre_hp > max_hp) {
        max_hp = (f32)pre_hp;
    }

    if (s_target_enemy != entity || s_target_pool_idx != idx) {
        s_target_enemy = entity;
        s_target_pool_idx = idx;
        s_target_max_hp = max_hp;
        s_target_trail_hp = (f32)pre_hp;
        s_target_trail_delay = g_mod_balance.hp_bar_trail_delay_frames;
    } else {
        if (max_hp > s_target_max_hp) {
            s_target_max_hp = max_hp;
        }
        if ((f32)pre_hp > s_target_trail_hp) {
            s_target_trail_hp = (f32)pre_hp;
        }
        if (post_hp < pre_hp) {
            s_target_trail_delay = g_mod_balance.hp_bar_trail_delay_frames;
        }
    }
    s_target_hp_displayed = (f32)(post_hp > 0 ? post_hp : 0);
    s_target_visible_frames = (post_hp > 0) ? 90 : 45;
    if (is_crit) {
        s_target_crit_flash = g_mod_balance.crit_flash_frames;
    }
}

void ModCombat_Reset(void) {
    s_target_enemy = NULL;
    s_last_projected_enemy = NULL;
    s_target_pool_idx = -1;
    s_target_max_hp = 1.0f;
    s_target_hp_displayed = 0.0f;
    s_target_trail_hp = 0.0f;
    s_target_trail_delay = 0;
    s_target_crit_flash = 0;
    s_target_visible_frames = 0;
    s_target_has_world_pt = 0;
    s_float_bar_valid = 0;
    s_float_bar_frame = 0;
    s_float_bar_name[0] = '\0';

    s_guard_held_frames = 0;
    s_guard_break_frames = 0;
    s_guard_blend = 0.0f;
    memset(s_parry_freeze_frames, 0, sizeof(s_parry_freeze_frames));
    memset(s_entity_parried, 0, sizeof(s_entity_parried));

    s_dodge_cooldown = 0;
    s_dodge_active = 0;
    s_recent_dodge_frames = 0;
    s_dodge_dir_fwd = 0.0f;
    s_dodge_dir_lat = 0.0f;
    s_last_top_speed = 1.0f;
    s_last_move_fwd = 0.0f;
    s_last_move_lat = 0.0f;
    s_prev_player_x = player_state.position.x;
    s_prev_player_z = player_state.position.z;
    s_has_prev_pos = 0;

    s_rally_hp = 0;
    s_rally_timer = 0;
    s_hot_remaining = 0;
    s_hot_frames = 0;
    s_hot_accum = 0.0f;
    s_last_hit_was_crit = 0;
    s_last_hit_was_riposte = 0;
    memset(s_entity_poise_accum, 0, sizeof(s_entity_poise_accum));
    memset(s_entity_poise_decay_delay, 0, sizeof(s_entity_poise_decay_delay));
    memset(s_entity_poise_last_hp, 0, sizeof(s_entity_poise_last_hp));
    memset(s_map_obj_damage, 0, sizeof(s_map_obj_damage));
    memset(s_map_obj_cooldown, 0, sizeof(s_map_obj_cooldown));
    memset(s_map_obj_source, 0, sizeof(s_map_obj_source));
    memset(s_map_obj_flash, 0, sizeof(s_map_obj_flash));
    s_flash_light_cursor = 0;
}

void ModCombat_UpdateFrame(void) {
    int can_act = mod_player_can_act();
    int has_shield = mod_player_has_shield();
    int can_guard = can_act &&
                    has_shield &&
                    player_state.item_action_step == 0 &&
                    s_dodge_active == 0 &&
                    s_guard_break_frames == 0;
    int guard_held = port_controls_guard_held();
    int guard_pressed = port_controls_guard_pressed();

    /* Guard pose & parry window timing */
    if (can_guard && (guard_pressed || (s_guard_held_frames == 0 && guard_held) || (s_guard_held_frames > 0 && guard_held))) {
        if (s_guard_held_frames == 0) {
            s_guard_held_frames = 1;
        } else {
            s_guard_held_frames++;
        }
    } else {
        s_guard_held_frames = 0;
    }

    if (s_guard_held_frames > 0) {
        s_guard_blend += 0.25f;
        if (s_guard_blend > 1.0f) {
            s_guard_blend = 1.0f;
        }
    } else if (!has_shield) {
        s_guard_blend = 0.0f;
    } else {
        s_guard_blend -= 0.20f;
        if (s_guard_blend < 0.0f) {
            s_guard_blend = 0.0f;
        }
    }

    if (s_guard_break_frames > 0) {
        s_guard_break_frames--;
    }
    if (s_dodge_cooldown > 0) {
        s_dodge_cooldown--;
    }
    if (s_dodge_active > 0) {
        s_dodge_active--;
    }
    if (s_recent_dodge_frames > 0) {
        s_recent_dodge_frames--;
    }

    /* Rally pool & decay timer */
    if (player_state.hp_now <= 0 || player_state.death_timer != 0) {
        s_target_enemy = NULL;
        s_last_projected_enemy = NULL;
        s_target_pool_idx = -1;
        s_target_visible_frames = 0;
        s_target_has_world_pt = 0;
        s_float_bar_valid = 0;
        s_float_bar_frame = 0;
        s_float_bar_name[0] = '\0';
        s_rally_hp = 0;
        s_rally_timer = 0;
        s_hot_remaining = 0;
        s_hot_frames = 0;
        s_hot_accum = 0.0f;
    } else {
        int missing = player_state.hp_max - player_state.hp_now;
        if (missing < 0) {
            missing = 0;
        }
        if (s_rally_hp > missing) {
            s_rally_hp = missing;
        }
        if (s_rally_timer > 0) {
            s_rally_timer--;
            if (s_rally_timer == 0) {
                s_rally_hp = 0;
            }
        } else {
            s_rally_hp = 0;
        }

        /* Healing spell gradual regeneration over time */
        if (can_act && s_hot_frames > 0 && s_hot_remaining > 0) {
            f32 per_frame = (f32)s_hot_remaining / (f32)s_hot_frames;
            int heal_tick;

            s_hot_accum += per_frame;
            heal_tick = (int)s_hot_accum;
            if (heal_tick > 0) {
                if (heal_tick > s_hot_remaining) {
                    heal_tick = s_hot_remaining;
                }
                s_hot_accum -= (f32)heal_tick;
                s_hot_remaining -= heal_tick;
                player_state.hp_now += heal_tick;
                if (player_state.hp_now > player_state.hp_max) {
                    player_state.hp_now = player_state.hp_max;
                }
            }
            s_hot_frames--;
            if (s_hot_frames == 0 || s_hot_remaining <= 0) {
                s_hot_frames = 0;
                s_hot_remaining = 0;
                s_hot_accum = 0.0f;
            }
        }
    }

    /* System 1 enemy health bar update & trail decay */
    if (s_target_crit_flash > 0) {
        s_target_crit_flash--;
    }
    if (s_target_enemy != NULL) {
        int alive = ((s_target_enemy->flags & ENTITY_FLAG_LIVE) != 0) && (s_target_enemy->hit_points > 0);
        if (alive) {
            s_target_hp_displayed = (f32)s_target_enemy->hit_points;
            if (s_target_hp_displayed > s_target_max_hp) {
                s_target_max_hp = s_target_hp_displayed;
            }
        } else {
            s_target_hp_displayed = 0.0f;
            if (s_target_visible_frames > 45) {
                s_target_visible_frames = 45;
            }
        }

        if (s_target_trail_hp < s_target_hp_displayed) {
            s_target_trail_hp = s_target_hp_displayed;
        } else if (s_target_trail_hp > s_target_hp_displayed) {
            if (s_target_trail_delay > 0) {
                s_target_trail_delay--;
            } else {
                f32 step = (g_mod_balance.hp_bar_trail_decay_per_sec / MOD_SIM_FPS) * s_target_max_hp;
                if (step < 0.25f) {
                    step = 0.25f;
                }
                s_target_trail_hp -= step;
                if (s_target_trail_hp < s_target_hp_displayed) {
                    s_target_trail_hp = s_target_hp_displayed;
                }
            }
        }

        if (s_target_visible_frames > 0) {
            s_target_visible_frames--;
        }
        if (s_target_visible_frames <= 0 || (alive && s_target_enemy->distance_to_player > 2600.0f)) {
            s_target_enemy = NULL;
            s_last_projected_enemy = NULL;
            s_target_pool_idx = -1;
            s_target_has_world_pt = 0;
            s_float_bar_valid = 0;
            s_float_bar_name[0] = '\0';
        }
    }

    /* Per-entity poise decay after delay */
    {
        int i;
        f32 decay_step = g_mod_balance.poise_decay_per_sec / MOD_SIM_FPS;

        for (i = 0; i < MOD_ENTITY_POOL_COUNT; i++) {
            if (s_entity_poise_accum[i] > 0.0f) {
                if (s_entity_poise_decay_delay[i] > 0) {
                    s_entity_poise_decay_delay[i]--;
                } else {
                    s_entity_poise_accum[i] -= decay_step;
                    if (s_entity_poise_accum[i] < 0.0f) {
                        s_entity_poise_accum[i] = 0.0f;
                    }
                }
            }
        }
    }

    /* Breakable map object hit cooldown & flash tick */
    s_flash_light_cursor = 0;
    {
        int i;

        for (i = 0; i < MOD_MAP_OBJECT_POOL_COUNT; i++) {
            if (s_map_obj_cooldown[i] > 0) {
                s_map_obj_cooldown[i]--;
            }
            if (s_map_obj_flash[i] > 0) {
                s_map_obj_flash[i]--;
            }
        }
    }
}

float ModCombat_GetGuardBlend(void) {
    return s_guard_blend;
}

void ModCombat_ApplyGuardViewmodel(float *rot_x, float *rot_y, float *rot_z, float *pos_x, float *pos_y, float *pos_z) {
    f32 b = s_guard_blend;

    if (b <= 0.001f) {
        *rot_x = 0.0f;
        *rot_y = 0.0f;
        *rot_z = 0.0f;
        *pos_x = 0.0f;
        *pos_y = 0.0f;
        *pos_z = 0.0f;
        return;
    }

    /* Tilted cross-screen defensive guard pose driven purely by code */
    *rot_x = b * -0.22f;
    *rot_y = b * -0.42f;
    *rot_z = b * 0.78f;
    *pos_x = b * -14.0f;
    *pos_y = b * -10.0f;
    *pos_z = b * 10.0f;
}

/* Deduct stamina and set the normal (0.6s) or true-zero penalty (1.0s) regen delay. */
static void mod_consume_stamina(int cost) {
    s32 delay_frames;

    player_state.power_gauge -= cost;
    if (player_state.power_gauge <= 0) {
        player_state.power_gauge = 0;
        delay_frames = ModCombat_GetStaminaZeroRegenDelayFrames();
    } else {
        delay_frames = ModCombat_GetStaminaRegenDelayFrames();
    }
    if (player_state.power_gauge_delay < delay_frames) {
        player_state.power_gauge_delay = delay_frames;
    }
}

int ModCombat_OnPlayerHit(int incoming_damage, void *request_arg, int *out_damage) {
    Unk1B1470Request *request = (Unk1B1470Request *)request_arg;
    Entity *attacker = (request != NULL) ? request->owner : NULL;
    f32 atk_x, atk_z;
    f32 fwd_x, fwd_z;
    f32 len;
    f32 dot;
    int att_idx;

    *out_damage = incoming_damage;
    if (!mod_player_has_shield() || s_guard_held_frames <= 0 || s_guard_break_frames > 0 || incoming_damage <= 0) {
        return 0;
    }

    /* Verify attack originates within frontal guard arc */
    if (attacker != NULL && attacker->model != NULL) {
        atk_x = attacker->model->position[0] - player_state.position.x;
        atk_z = attacker->model->position[2] - player_state.position.z;
    } else if (request != NULL) {
        atk_x = request->position[0] - player_state.position.x;
        atk_z = request->position[2] - player_state.position.z;
    } else {
        atk_x = sinf(player_state.rotation.y);
        atk_z = cosf(player_state.rotation.y);
    }

    len = sqrtf(atk_x * atk_x + atk_z * atk_z);
    if (len > 1.0f) {
        fwd_x = sinf(player_state.rotation.y);
        fwd_z = cosf(player_state.rotation.y);
        dot = (atk_x * fwd_x + atk_z * fwd_z) / len;
        if (dot < g_mod_balance.guard_arc_min_dot) {
            return 0;
        }
    }

    /* Perfect Guard / Parry inside 0.2s window */
    if (s_guard_held_frames <= g_mod_balance.parry_window_frames) {
        Sound_PlayCommon(0x34);
        att_idx = mod_entity_pool_index(attacker);
        if (att_idx >= 0) {
            s_parry_freeze_frames[att_idx] = (u16)g_mod_balance.parry_freeze_frames;
            s_entity_parried[att_idx] = 1;
            attacker->hit_cooldown_frames = 0;
            mod_target_set(attacker, attacker->hit_points, attacker->hit_points, 1);
        }
        *out_damage = 0;
        return 1;
    }

    /* Standard Block vs Guard Break */
    {
        int cost = g_mod_balance.block_stamina_cost_base +
                   (int)((f32)incoming_damage * g_mod_balance.block_stamina_per_damage);
        if (player_state.power_gauge >= cost) {
            int chip;

            mod_consume_stamina(cost);
            Sound_PlayCommon(0x33);
            if (incoming_damage <= 2 || g_mod_balance.block_damage_negation >= 0.999f) {
                chip = 0;
            } else {
                chip = (int)((f32)incoming_damage * (1.0f - g_mod_balance.block_damage_negation) + 0.5f);
            }
            *out_damage = chip;
            return (chip == 0) ? 1 : 0;
        }

        /* Stamina depleted while guarding -> Guard Break */
        player_state.power_gauge = 0;
        player_state.power_gauge_delay = ModCombat_GetStaminaZeroRegenDelayFrames();
        s_guard_break_frames = g_mod_balance.guard_break_penalty_frames;
        s_guard_held_frames = 0;
        Sound_PlayCommon(0x32);
        {
            int bleed = (int)((f32)incoming_damage * g_mod_balance.guard_break_bleedthrough + 0.5f);
            if (bleed < 1) {
                bleed = 1;
            }
            *out_damage = bleed;
        }
        return 0;
    }
}

int ModCombat_IsEntityParried(void *entity_arg) {
    Entity *entity = (Entity *)entity_arg;
    int idx = mod_entity_pool_index(entity);

    if (idx < 0) {
        return 0;
    }
    if (!(entity->flags & ENTITY_FLAG_LIVE) || entity->hit_points == 0) {
        s_parry_freeze_frames[idx] = 0;
        s_entity_parried[idx] = 0;
        return 0;
    }
    return s_entity_parried[idx] != 0;
}

int ModCombat_TickEntityFreeze(void *entity_arg) {
    Entity *entity = (Entity *)entity_arg;
    int idx = mod_entity_pool_index(entity);

    if (idx < 0) {
        return 0;
    }
    if (!(entity->flags & ENTITY_FLAG_LIVE) || entity->hit_points == 0) {
        s_parry_freeze_frames[idx] = 0;
        s_entity_parried[idx] = 0;
        return 0;
    }
    if (s_parry_freeze_frames[idx] > 0) {
        s_parry_freeze_frames[idx]--;
        entity->hit_cooldown_frames = 0;
        entity->knockback_speed = 0.0f;
        if (s_parry_freeze_frames[idx] == 0) {
            s_entity_parried[idx] = 0;
        }
        return 1;
    }
    return 0;
}

void ModCombat_ModifyPlayerMove(float *move_fwd_back, float *move_left_right, float top_speed,
                                int player_can_act, int in_forward, int in_back, int in_left, int in_right,
                                int *out_dodge_active) {
    int space_dodge = port_controls_take_dodge();

    /* Check dodge trigger: requires a held movement direction (stick or digital) + dodge button */
    if (space_dodge &&
        player_can_act &&
        s_dodge_cooldown == 0 &&
        s_guard_break_frames == 0 &&
        player_state.power_gauge >= g_mod_balance.dodge_stamina_cost) {
        f32 df = 0.0f;
        f32 dl = 0.0f;
        f32 stick_fwd = 0.0f;
        f32 stick_lat = 0.0f;
        int has_stick = 0;
        int want = 0;

        if (Pad_GetMode(0, 0) == PAD_MODE_ANALOG) {
            PadReport *rep = Pad_GetReport(0, 0);
            if (rep != NULL) {
                f32 sx = ((f32)rep->left_stick_x - 128.0f) / 127.0f;
                f32 sy = ((f32)rep->left_stick_y - 128.0f) / 127.0f;
                f32 smag = sqrtf(sx * sx + sy * sy);
                if (smag > 0.15f) {
                    stick_fwd = -sy / smag;
                    stick_lat = sx / smag;
                    has_stick = 1;
                }
            }
        }

        if (has_stick) {
            df = stick_fwd;
            dl = stick_lat;
            want = 1;
        } else {
            if (in_forward && !in_back) {
                df = 1.0f;
            } else if (in_back && !in_forward) {
                df = -1.0f;
            }
            if (in_left && !in_right) {
                dl = -1.0f;
            } else if (in_right && !in_left) {
                dl = 1.0f;
            }
            if (df != 0.0f || dl != 0.0f) {
                want = 1;
            }
        }

        if (want) {
            f32 mag = sqrtf(df * df + dl * dl);
            if (mag > 0.0f) {
                df /= mag;
                dl /= mag;
            }
            s_dodge_dir_fwd = df;
            s_dodge_dir_lat = dl;
            s_dodge_active = g_mod_balance.dodge_duration_frames;
            s_dodge_cooldown = g_mod_balance.dodge_cooldown_frames;
            s_recent_dodge_frames = g_mod_balance.dodge_duration_frames + 8;
            mod_consume_stamina(g_mod_balance.dodge_stamina_cost);
            s_guard_held_frames = 0;
            Sound_PlayCommon(0x22);
        }
    }

    if (s_dodge_active > 0) {
        f32 burst = top_speed * g_mod_balance.dodge_speed_mult;
        f32 across = mod_fabs(s_dodge_dir_lat);
        f32 along = mod_fabs(s_dodge_dir_fwd);
        f32 sum = across + along;

        if (sum > 0.0001f) {
            f32 enc_fwd = burst * sqrtf(along * sum);
            f32 enc_lat = burst * sqrtf(across * sum);
            *move_fwd_back = (s_dodge_dir_fwd < 0.0f) ? -enc_fwd : enc_fwd;
            *move_left_right = (s_dodge_dir_lat < 0.0f) ? -enc_lat : enc_lat;
        } else {
            *move_fwd_back = s_dodge_dir_fwd * burst;
            *move_left_right = s_dodge_dir_lat * burst;
        }
        if (out_dodge_active != NULL) {
            *out_dodge_active = 1;
        }
    } else {
        if (out_dodge_active != NULL) {
            *out_dodge_active = 0;
        }
        if (s_guard_break_frames > 0) {
            *move_fwd_back *= g_mod_balance.guard_break_speed_mult;
            *move_left_right *= g_mod_balance.guard_break_speed_mult;
        } else if (s_guard_held_frames > 0) {
            *move_fwd_back *= g_mod_balance.guard_move_speed_mult;
            *move_left_right *= g_mod_balance.guard_move_speed_mult;
        }
    }

    if (top_speed > 0.1f) {
        s_last_top_speed = top_speed;
    }
    s_last_move_fwd = *move_fwd_back;
    s_last_move_lat = *move_left_right;
    if (!s_has_prev_pos) {
        s_prev_player_x = player_state.position.x;
        s_prev_player_z = player_state.position.z;
        s_has_prev_pos = 1;
    } else {
        s_prev_player_x = player_state.position.x;
        s_prev_player_z = player_state.position.z;
    }
}

void ModCombat_OnPlayerLoseHp(int amount) {
    if (amount <= 0 || player_state.hp_now <= 0) {
        if (player_state.hp_now <= 0) {
            s_rally_hp = 0;
            s_rally_timer = 0;
        }
        return;
    }
    {
        int missing = player_state.hp_max - player_state.hp_now;
        int add = amount;
        if (add > missing) {
            add = missing;
        }
        if (add > 0) {
            s_rally_hp = add;
            s_rally_timer = g_mod_balance.rally_duration_frames;
        }
    }
}

void ModCombat_OnLoadMagicTable(void) {
    int i;

    for (i = 0; i < 256; i++) {
        if (fx_table[i].stats.heal_total > 0) {
            u32 scaled = (u32)((f32)fx_table[i].mp_cost * g_mod_balance.heal_spell_mp_mult + 0.5f);
            if (scaled > 65535U) {
                scaled = 65535U;
            }
            fx_table[i].mp_cost = (u16)scaled;
        }
    }
}

int ModCombat_ApplySpellHeal(int heal_total) {
    int pool = (heal_total >= 999) ? player_state.hp_max : heal_total;
    int cap = player_state.hp_max * 2;

    if (pool <= 0) {
        return 1;
    }
    s_hot_remaining += pool;
    if (cap > 0 && s_hot_remaining > cap) {
        s_hot_remaining = cap;
    }
    s_hot_frames = g_mod_balance.heal_spell_hot_frames;
    s_hot_accum = 0.0f;
    return 1;
}

int ModCombat_OnEntityHit(void *entity_arg, int *damage_io, void *request_arg, void *extra_arg, int by_weapon) {
    Entity *entity = (Entity *)entity_arg;
    Unk1B1470Extra *extra = (Unk1B1470Extra *)extra_arg;
    int idx = mod_entity_pool_index(entity);
    int pre_hp = (entity != NULL) ? entity->hit_points : 0;
    int is_crit = 0;
    int is_riposte = 0;

    (void)request_arg;

    if (entity == NULL || damage_io == NULL || *damage_io <= 0) {
        s_last_hit_was_crit = 0;
        s_last_hit_was_riposte = 0;
        return 0;
    }

    if (by_weapon) {
        /* Priority 1: Riposte onto parried frozen enemy (2.0x multiplier) */
        if (idx >= 0 && s_entity_parried[idx] != 0) {
            *damage_io = (int)((f32)(*damage_io) * g_mod_balance.riposte_damage_mult + 0.5f);
            if (*damage_io < 1) {
                *damage_io = 1;
            }
            s_parry_freeze_frames[idx] = 0;
            s_entity_parried[idx] = 0;
            is_crit = 1;
            is_riposte = 1;
        } else {
            /* Priority 2: Velocity Momentum Crit OR Backstab (1.5x multiplier) */
            f32 fwd_component = (s_last_move_fwd > 0.0f) ? s_last_move_fwd : 0.0f;
            f32 agg_speed = sqrtf(fwd_component * fwd_component + s_last_move_lat * s_last_move_lat);
            f32 speed_ratio = (s_last_top_speed > 0.1f) ? (agg_speed / s_last_top_speed) : 0.0f;
            int backstab = 0;

            if (entity->model != NULL) {
                f32 to_x = entity->model->position[0] - player_state.position.x;
                f32 to_z = entity->model->position[2] - player_state.position.z;
                f32 len = sqrtf(to_x * to_x + to_z * to_z);
                if (len > 1.0f) {
                    f32 enf_x = -sinf(entity->model->rotation[1]);
                    f32 enf_z = -cosf(entity->model->rotation[1]);
                    f32 dot = (to_x * enf_x + to_z * enf_z) / len;
                    if (dot >= g_mod_balance.backstab_min_dot) {
                        backstab = 1;
                    }
                }
            }

            if (speed_ratio >= g_mod_balance.momentum_min_speed_ratio || s_recent_dodge_frames > 0 || backstab) {
                *damage_io = (int)((f32)(*damage_io) * g_mod_balance.momentum_crit_mult + 0.5f);
                if (*damage_io < 1) {
                    *damage_io = 1;
                }
                is_crit = 1;
            }
        }

        if (is_crit) {
            Sound_PlayCommon(0x34);
        }

        /* System 4: Bloodborne Rally Regain on melee connect */
        if (s_rally_hp > 0 && s_rally_timer > 0 && player_state.hp_now > 0) {
            f32 gauge_ratio = 1.0f;
            f32 regain_frac;
            int regain;

            if (extra != NULL) {
                gauge_ratio = mod_clamp((f32)extra->strength_gauge / 5000.0f, 0.0f, 1.0f);
            }
            regain_frac = g_mod_balance.rally_regain_min +
                          gauge_ratio * (g_mod_balance.rally_regain_max - g_mod_balance.rally_regain_min);
            regain = (int)((f32)s_rally_hp * regain_frac + 0.5f);
            if (regain < 1) {
                regain = 1;
            }
            if (regain > s_rally_hp) {
                regain = s_rally_hp;
            }
            player_state.hp_now += regain;
            if (player_state.hp_now > player_state.hp_max) {
                player_state.hp_now = player_state.hp_max;
            }
            s_rally_hp -= regain;
            if (s_rally_hp > 0) {
                s_rally_timer = g_mod_balance.rally_duration_frames;
            } else {
                s_rally_timer = 0;
            }
        }
    }

    s_last_hit_was_crit = is_crit;
    s_last_hit_was_riposte = is_riposte;
    mod_target_set(entity, pre_hp, pre_hp - *damage_io, is_crit);
    return is_crit;
}

int ModCombat_WasLastHitCrit(void) {
    return s_last_hit_was_crit;
}

int ModCombat_ResolveEntityFlinch(void *entity_arg, int damage, void *request_arg, void *extra_arg, int by_weapon) {
    Entity *entity = (Entity *)entity_arg;
    Unk1B1470Extra *extra = (Unk1B1470Extra *)extra_arg;
    int idx = mod_entity_pool_index(entity);
    f32 percent;
    int full_reaction;
    f32 threshold;
    f32 poise_dmg;

    (void)request_arg;

    if (entity == NULL) {
        return 0;
    }

    percent = (entity->params != NULL && entity->params->hit_points > 0)
                  ? ((f32)damage * 100.0f / (f32)entity->params->hit_points)
                  : 100.0f;
    full_reaction = (percent < 33.3334f && !ModCombat_WasLastHitCrit()) ? 1 : 2;

    if (idx < 0 || idx >= MOD_ENTITY_POOL_COUNT) {
        return full_reaction;
    }

    /* Killing blows, waking dormant enemies, and parry ripostes always stagger. */
    if (entity->hit_points == 0 || (entity->busy_flags & ENTITY_BUSY_DORMANT) != 0 || s_last_hit_was_riposte) {
        s_entity_poise_accum[idx] = 0.0f;
        s_entity_poise_decay_delay[idx] = 0;
        if (entity->hit_points == 0) {
            s_entity_poise_last_hp[idx] = 0;
        } else {
            s_entity_poise_last_hp[idx] = entity->hit_points;
        }
        return full_reaction;
    }

    threshold = g_mod_balance.enemy_poise_base;
    if (entity->params != NULL && entity->params->hit_points > 1200) {
        threshold += mod_clamp(((f32)entity->params->hit_points - 1200.0f) * 0.015f, 0.0f, 60.0f);
    }

    if (by_weapon) {
        s32 weapon_idx = (s32)player_state.weapon;
        s32 weight_tenths = 20;
        f32 base_poise;
        f32 gauge_mult = 1.0f;

        if (weapon_idx >= 0 && weapon_idx < 70) {
            weight_tenths = (s32)item_name_defs[weapon_idx + ITEM_WEAPON_FIRST].weight_tenths_of_kilogram;
            if (weight_tenths <= 0) {
                weight_tenths = 20;
            }
        }
        if (weight_tenths <= 20) {
            f32 u = mod_clamp(((f32)weight_tenths - 12.0f) / 8.0f, 0.0f, 1.0f);
            base_poise = g_mod_balance.light_weapon_poise_damage +
                         (g_mod_balance.club_weapon_poise_damage - g_mod_balance.light_weapon_poise_damage) * u;
        } else {
            f32 u = mod_clamp(((f32)weight_tenths - 20.0f) / 45.0f, 0.0f, 1.0f);
            base_poise = g_mod_balance.club_weapon_poise_damage +
                         (g_mod_balance.heavy_weapon_poise_damage - g_mod_balance.club_weapon_poise_damage) * u;
        }
        if (extra != NULL) {
            gauge_mult = 0.75f + 0.25f * mod_clamp(((f32)extra->strength_gauge - 2500.0f) / 2500.0f, 0.0f, 1.0f);
        }
        poise_dmg = base_poise * gauge_mult;
    } else {
        poise_dmg = 60.0f + mod_clamp(percent * 0.8f, 0.0f, 50.0f);
    }

    if (entity->hit_points > s_entity_poise_last_hp[idx]) {
        s_entity_poise_accum[idx] = 0.0f;
    }
    s_entity_poise_last_hp[idx] = entity->hit_points;
    s_entity_poise_accum[idx] += poise_dmg;
    s_entity_poise_decay_delay[idx] = (u16)g_mod_balance.poise_decay_delay_frames;

    if (s_entity_poise_accum[idx] >= threshold) {
        s_entity_poise_accum[idx] = 0.0f;
        s_entity_poise_decay_delay[idx] = 0;
        return full_reaction;
    }

    /* Non-flinching hit: still flash red and alert the enemy without interrupting its stance. */
    entity->hit_flash_frames = ModCombat_WasLastHitCrit() ? 6 : 3;
    entity->flags |= ENTITY_FLAG_PLAYER_NOTICED;
    return 0;
}

void ModCombat_DrawRallyOrb(void *hp_orb_sprite_arg) {
    const ScreenSprite *base = (const ScreenSprite *)hp_orb_sprite_arg;
    ScreenSprite rally;
    int bottom_level;
    int top_level;
    int rally_end_hp;
    s32 full_dy;
    s32 full_dt;

    if (base == NULL || s_rally_hp <= 0 || s_rally_timer <= 0 || player_state.hp_max <= 0 || player_state.hp_now <= 0) {
        return;
    }

    bottom_level = player_state.hp_bar_level;
    if (bottom_level < 0) bottom_level = 0;
    if (bottom_level >= 49) {
        return;
    }

    rally_end_hp = player_state.hp_now + s_rally_hp;
    if (rally_end_hp > player_state.hp_max) {
        rally_end_hp = player_state.hp_max;
    }
    top_level = (rally_end_hp * 49 + player_state.hp_max - 1) / player_state.hp_max;
    if (top_level <= bottom_level) {
        top_level = bottom_level + 1;
    }
    if (top_level > 49) {
        top_level = 49;
    }

    rally = *base;
    full_dy = base->vertex[1].y - base->vertex[0].y;
    full_dt = base->vertex[1].tex_t - base->vertex[0].tex_t;
    rally.vertex[0].y = base->vertex[1].y - full_dy * top_level / 49;
    rally.vertex[0].tex_t = base->vertex[1].tex_t - full_dt * top_level / 49;
    rally.vertex[1].y = base->vertex[1].y - full_dy * bottom_level / 49;
    rally.vertex[1].tex_t = base->vertex[1].tex_t - full_dt * bottom_level / 49;
    rally.rgba[0] = 240;
    rally.rgba[1] = 175;
    rally.rgba[2] = 28;
    rally.rgba[3] = (s_rally_timer < 30) ? (u32)(96 * s_rally_timer / 30) : 96;
    if (rally.rgba[3] > 8) {
        GsDraw_QueueTexturedSprite(&rally);
    }
}

int ModCombat_GetStaminaRegenDelayFrames(void) {
    return g_mod_balance.stamina_regen_delay_frames > 0 ? g_mod_balance.stamina_regen_delay_frames : 18;
}

int ModCombat_GetStaminaZeroRegenDelayFrames(void) {
    return ModCombat_GetStaminaRegenDelayFrames();
}

int ModCombat_GetStaminaRegenStep(int power) {
    int rate = power < 20 ? 20 : power;
    int divisor = g_mod_balance.stamina_regen_weight_divisor > 0 ? g_mod_balance.stamina_regen_weight_divisor : 18;
    int step = rate * 42 / divisor;
    return step > 0 ? step : 1;
}

void ModCombat_OnWeaponSwing(void) {
    s32 weapon_idx = (s32)player_state.weapon;
    s32 weight_tenths = 20;
    f32 light_w = 20.0f;
    f32 heavy_w = 65.0f;
    f32 t;
    f32 target_swings;
    s32 swing_cost;
    s32 cur_gauge;

    if (weapon_idx >= 0 && weapon_idx < 70) {
        weight_tenths = (s32)item_name_defs[weapon_idx + ITEM_WEAPON_FIRST].weight_tenths_of_kilogram;
        if (weight_tenths <= 0) {
            weight_tenths = 20;
        }
    }

    t = ((f32)weight_tenths - light_w) / (heavy_w - light_w);
    t = mod_clamp(t, 0.0f, 1.0f);
    target_swings = g_mod_balance.light_weapon_swings +
                    (g_mod_balance.heavy_weapon_swings - g_mod_balance.light_weapon_swings) * t;
    if (target_swings < 1.0f) {
        target_swings = 1.0f;
    }

    swing_cost = (s32)(5000.0f / target_swings + 0.5f);
    if (swing_cost < 1) {
        swing_cost = 1;
    }

    cur_gauge = player_state.power_gauge;
    if (cur_gauge < 500) {
        player_state.swing_shot.strength_gauge = 0;
        mod_consume_stamina(0);
    } else {
        /* Remap 10%..100% stamina (500..5000) linearly to 50%..100% damage scaling (2500..5000). */
        s32 clamped = cur_gauge > 5000 ? 5000 : cur_gauge;
        s32 effective_gauge = 2500 + ((clamped - 500) * 2500 + 2250) / 4500;
        player_state.swing_shot.strength_gauge = (u16)effective_gauge;
        mod_consume_stamina(swing_cost);
    }
}

static void mod_format_enemy_name(Entity *entity, char *out, int cap) {
    const char *raw = NULL;
    const char *paren;
    size_t len;

    if (out == NULL || cap <= 0) {
        return;
    }
    out[0] = '\0';
    if (entity == NULL || entity->spawn_info == NULL) {
        return;
    }
    raw = Automap_CreatureName((int)entity->spawn_info->type_id);
    if (raw == NULL || raw[0] == '\0') {
        return;
    }
    paren = strstr(raw, " (");
    len = (paren != NULL) ? (size_t)(paren - raw) : strlen(raw);
    if (len >= (size_t)cap) {
        len = (size_t)cap - 1;
    }
    memcpy(out, raw, len);
    out[len] = '\0';
}

void ModCombat_DrawEnemyHealthBars(void) {
    f32 hp_frac;
    f32 trail_frac;
    int is_parried;

    s_float_bar_valid = 0;
    s_float_bar_frame = 0;
    s_float_bar_name[0] = '\0';

    if (player_state.hp_now <= 0 || player_state.death_timer != 0 || game_status.bit9 != 0 ||
        s_target_enemy == NULL || s_target_visible_frames <= 0 || s_target_max_hp <= 0.0f) {
        return;
    }

    if (s_target_enemy != s_last_projected_enemy) {
        s_last_projected_enemy = s_target_enemy;
        s_target_has_world_pt = 0;
    }

    if (((s_target_enemy->flags & ENTITY_FLAG_LIVE) && s_target_enemy->hit_points > 0 &&
         s_target_enemy->model != NULL) ||
        (!s_target_has_world_pt && s_target_enemy->model != NULL)) {
        f32 head_h = (s_target_enemy->height > 20.0f) ? s_target_enemy->height : 120.0f;
        s_target_last_world_pt[0] = s_target_enemy->model->position[0];
        s_target_last_world_pt[1] = s_target_enemy->model->position[1] - head_h - 24.0f;
        s_target_last_world_pt[2] = s_target_enemy->model->position[2];
        s_target_has_world_pt = 1;
    }

    if (!s_target_has_world_pt) {
        return;
    }

    /* Projected floating health bar above active/slain enemy when directly in view */
    {
        f32 to_x = s_target_last_world_pt[0] - player_state.position.x;
        f32 to_z = s_target_last_world_pt[2] - player_state.position.z;
        f32 dist_sq = to_x * to_x + to_z * to_z;
        f32 fwd_x = sinf(player_state.rotation.y);
        f32 fwd_z = cosf(player_state.rotation.y);

        if (dist_sq < 1800.0f * 1800.0f && (to_x * fwd_x + to_z * fwd_z) > 40.0f) {
            f32 world_pt[4];
            int screen_pt[4];

            world_pt[0] = s_target_last_world_pt[0];
            world_pt[1] = s_target_last_world_pt[1];
            world_pt[2] = s_target_last_world_pt[2];
            world_pt[3] = 1.0f;

            Vu0_LoadMatrix(world_screen_matrix);
            Vu0_ProjectToScreen(screen_pt, world_pt);

            {
                s32 z = screen_pt[2] >> 4;
                f32 sx = (f32)(screen_pt[0] - 0x6C00) / 16.0f;
                f32 sy = (f32)(screen_pt[1] - 0x7200) / 16.0f;
                if (z > 0 && z < 0xFFFF0 && sx >= -160.0f && sx <= 800.0f && sy >= -220.0f && sy <= 600.0f) {
                    f32 bar_w = 80.0f;
                    f32 bar_h = 6.0f;
                    f32 bar_x;
                    f32 bar_y;
                    f32 border = 1.0f;

                    if (sx < 48.0f) sx = 48.0f;
                    if (sx > 592.0f) sx = 592.0f;
                    if (sy < 32.0f) sy = 32.0f;
                    if (sy > 420.0f) sy = 420.0f;
                    bar_x = sx - bar_w * 0.5f;
                    bar_y = sy - bar_h;

                    hp_frac = mod_clamp(s_target_hp_displayed / s_target_max_hp, 0.0f, 1.0f);
                    trail_frac = mod_clamp(s_target_trail_hp / s_target_max_hp, 0.0f, 1.0f);
                    is_parried = (s_target_pool_idx >= 0 && s_entity_parried[s_target_pool_idx] != 0);

                    /* Capture bar, world anchor, name, and resistances for synchronized overlay rendering. */
                    s_float_bar_valid = 1;
                    s_float_bar_frame = frame_counter;
                    s_float_bar_x = bar_x - border;
                    s_float_bar_y = bar_y - border;
                    s_float_bar_w = bar_w + border * 2.0f;
                    s_float_bar_h = bar_h + border * 2.0f;
                    s_float_bar_hp_frac = hp_frac;
                    s_float_bar_trail_frac = trail_frac;
                    s_float_bar_crit_flash = s_target_crit_flash;
                    s_float_bar_parried = is_parried;
                    mod_format_enemy_name(s_target_enemy, s_float_bar_name, (int)sizeof(s_float_bar_name));
                    if (s_target_enemy->params != NULL) {
                        s_float_bar_resists[0] = s_target_enemy->params->resist_slash;
                        s_float_bar_resists[1] = s_target_enemy->params->resist_hit;
                        s_float_bar_resists[2] = s_target_enemy->params->resist_stab;
                        s_float_bar_resists[3] = s_target_enemy->params->resist_fire;
                        s_float_bar_resists[4] = s_target_enemy->params->resist_earth;
                        s_float_bar_resists[5] = s_target_enemy->params->resist_wind;
                        s_float_bar_resists[6] = s_target_enemy->params->resist_water;
                        s_float_bar_resists[7] = s_target_enemy->params->resist_light;
                        s_float_bar_resists[8] = s_target_enemy->params->resist_dark;
                    } else {
                        memset(s_float_bar_resists, 0, sizeof(s_float_bar_resists));
                    }
                }
            }
        }
    }
}

int ModCombat_GetFloatingEnemyBarInfo(ModFloatingEnemyBarInfo *out_info) {
    if (!s_float_bar_valid || s_target_enemy == NULL || s_target_visible_frames <= 0 ||
        player_state.hp_now <= 0 || player_state.death_timer != 0 || game_status.bit9 != 0 ||
        (u32)(frame_counter - s_float_bar_frame) > 2u ||
        game_status.paused || menu_run_step != 0 || trade_run_step != 0 ||
        smith_run_step != 0 || save_screen_run_step != 0 || map_draw_state.hud_shown == 0) {
        return 0;
    }
    if (out_info != NULL) {
        size_t len = strlen(s_float_bar_name);
        int i;

        if (len >= sizeof(out_info->name)) {
            len = sizeof(out_info->name) - 1;
        }
        out_info->world_pt[0] = s_target_last_world_pt[0];
        out_info->world_pt[1] = s_target_last_world_pt[1];
        out_info->world_pt[2] = s_target_last_world_pt[2];
        out_info->gs_x = s_float_bar_x;
        out_info->gs_y = s_float_bar_y;
        out_info->gs_w = s_float_bar_w;
        out_info->gs_h = s_float_bar_h;
        out_info->hp_frac = s_float_bar_hp_frac;
        out_info->trail_frac = s_float_bar_trail_frac;
        out_info->alpha = mod_clamp((f32)s_target_visible_frames / 20.0f, 0.0f, 1.0f);
        out_info->crit_flash = s_float_bar_crit_flash;
        out_info->is_parried = s_float_bar_parried;
        out_info->show_details = 0;
        memcpy(out_info->name, s_float_bar_name, len);
        out_info->name[len] = '\0';
        for (i = 0; i < 9; i++) {
            out_info->resists[i] = s_float_bar_resists[i];
        }
    }
    return 1;
}

int ModCombat_GetFloatingEnemyBar(float *out_gs_x, float *out_gs_y, float *out_gs_w, float *out_gs_h,
                                char *out_name, int name_cap) {
    ModFloatingEnemyBarInfo info;

    if (!ModCombat_GetFloatingEnemyBarInfo(&info)) {
        return 0;
    }
    if (out_gs_x != NULL) {
        *out_gs_x = info.gs_x;
    }
    if (out_gs_y != NULL) {
        *out_gs_y = info.gs_y;
    }
    if (out_gs_w != NULL) {
        *out_gs_w = info.gs_w;
    }
    if (out_gs_h != NULL) {
        *out_gs_h = info.gs_h;
    }
    if (out_name != NULL && name_cap > 0) {
        size_t len = strlen(info.name);
        if (len >= (size_t)name_cap) {
            len = (size_t)name_cap - 1;
        }
        memcpy(out_name, info.name, len);
        out_name[len] = '\0';
    }
    return 1;
}

int ModCombat_GetFileOverride(const char *path, const void **out_data, int *out_size) {
    (void)path;
    (void)out_data;
    (void)out_size;
    return 0;
}

void ModCombat_InitCustomItems(void) {
    int i;

    /* Tone Green Herb down from vanilla 50 (previously boosted 1.5x to 75) to 35 HP;
       scale all other HP-healing consumables 1.5x (Herbal Juice 180 -> 270, Remedy 5 -> 8,
       Body H2O 500 -> 750, Pure H2O 500 -> 750; full-heal items at 999 stay capped at 999). */
    for (i = 0; i < ITEM_WEAPON_FIRST; i++) {
        ItemCommonDef *def = &item_common_defs[i];
        if (i == ITEM_HERB) {
            def->hp_heal = 35U;
        } else if (def->type == 0 && def->hp_heal > 0 && def->hp_heal < 999U) {
            u32 scaled = ((u32)def->hp_heal * 3U + 1U) / 2U;
            if (scaled > 999U) {
                scaled = 999U;
            }
            def->hp_heal = (u16)scaled;
        }
    }
}

void ModCombat_InitCustomItemMessages(void *font_text_base) {
    (void)font_text_base;
}

void ModCombat_EnsureStartingItems(void) {
    GameDefinitionFlags *flags_tbl = (GameDefinitionFlags *)item_name_defs;
    const int retired_satin_veil = 378;

    item_counts.bytes[retired_satin_veil] = 0;
    flags_tbl[retired_satin_veil].flags &= ~0x000C0000u;
    worn_item_level_records[ITEM_WORN_INDEX(retired_satin_veil)].level = 0;
    if (player_state.equipment[EQUIP_AMULET] == ITEM_WORN_INDEX(retired_satin_veil)) {
        player_state.equipment[EQUIP_AMULET] = ITEM_WORN_INDEX(ITEM_AMULET_NONE);
        Player_RecomputeStats();
    }
}

static int mod_is_enemy_params(const EntityParams *params) {
    u32 etype;

    if (params == NULL || params->model_number == 0xFFFF) {
        return 0;
    }
    etype = params->entity_type;
    return etype < 83U && etype != 15U && etype != 27U && etype != 38U && etype != 72U && etype != 81U;
}

int ModCombat_IsEnemyEntity(const void *entity_arg) {
    const Entity *entity = (const Entity *)entity_arg;

    if (entity == NULL) {
        return 0;
    }
    return mod_is_enemy_params(entity->params);
}

static int mod_earliest_hit_frame(const EntityParamsUnk240 *atk) {
    int earliest = 0;
    int p;

    for (p = 0; p < 3; p++) {
        u16 ff = atk->hit_parts[p].first_frame;
        if (ff != 0 && (earliest == 0 || (int)ff < earliest)) {
            earliest = (int)ff;
        }
    }
    return earliest;
}

static u8 mod_windup_track_frame(int earliest_hit) {
    int track = (earliest_hit * 2) / 3;

    if (track > earliest_hit - 4) {
        track = earliest_hit - 4;
    }
    if (track < 4) {
        track = 4;
    }
    if (track > 255) {
        track = 255;
    }
    return (u8)track;
}

static void mod_scale_motion_slot(EntityParams *params, int slot, f32 mult) {
    u16 base_speed = params->motion_speeds[slot];
    s32 scaled;

    if (base_speed == 0) {
        return;
    }
    scaled = (s32)((f32)base_speed * mult + 0.5f);
    if (scaled < 1) {
        scaled = 1;
    } else if (scaled > 65535) {
        scaled = 65535;
    }
    params->motion_speeds[slot] = (u16)scaled;
}

/* Tighten turn acceleration, windup tracking, and melee aggressiveness for slow weapon enemies. */
static void mod_tune_enemy_melee_aggression(int record_id, EntityParams *params) {
    int m;

    /* Reach full turn speed within ~4 frames instead of 12-50 frames after stopping/reversing. */
    if (params->turn_limit > 0.0f && params->turn_step_per_frame < params->turn_limit * 0.25f) {
        params->turn_step_per_frame = params->turn_limit * 0.25f;
    }

    /* Enable early windup heading tracking on attacks that otherwise lock heading at frame 0. */
    if (params->entity_type != 1 && params->turn_limit > 0.0f) {
        for (m = 0; m < 3; m++) {
            EntityParamsUnk240 *atk = &ENTITY_PARAMS_UNK240_RECORD(params, m);
            int earliest_hit;

            if (atk->attack_weight == 0) {
                continue;
            }
            earliest_hit = mod_earliest_hit_frame(atk);
            if (atk->hit_start_frame == 0 && earliest_hit >= 8) {
                atk->hit_start_frame = mod_windup_track_frame(earliest_hit);
            }
        }
    }

    /* Living Dead (ID 56, Upper & Lower Mines): keep weighty feel while tracking & swinging decisively. */
    if (params->entity_type == 11) {
        EntityParamsUnk240 *atk0 = &ENTITY_PARAMS_UNK240_RECORD(params, 0);
        EntityParamsUnk240 *atk1 = &ENTITY_PARAMS_UNK240_RECORD(params, 1);

        if (params->turn_limit < 0.048f) {
            params->turn_limit = 0.048f;
        }
        if (params->turn_step_per_frame < params->turn_limit * 0.35f) {
            params->turn_step_per_frame = params->turn_limit * 0.35f;
        }
        params->combat_choice_weights[0] = 160;
        params->combat_choice_weights[1] = 65;
        if (params->motion_blend_frames > 10) {
            params->motion_blend_frames = 10;
        }
        if (params->attack_range < 1350) {
            params->attack_range = 1350;
        }
        mod_scale_motion_slot(params, 3, 1.15f);
        mod_scale_motion_slot(params, 4, 1.15f);

        atk0->hit_start_frame = 22;
        atk0->attack_delay = 8;
        if (atk0->reach_angle < 0.8726646f) {
            atk0->reach_angle = 0.8726646f;
        }

        if (atk1->attack_weight < 70) {
            atk1->attack_weight = 70;
        }
        atk1->hit_start_frame = 20;
        atk1->attack_delay = 6;
        if (atk1->reach_max < 150) {
            atk1->reach_max = 150;
        }
        if (atk1->reach_angle < 0.6981317f) {
            atk1->reach_angle = 0.6981317f;
        }
        if (params->motion_speeds[21] > 0 && params->motion_speeds[21] < 410) {
            params->motion_speeds[21] = 410;
        }
        if (params->ranged_attacks[0].record.turn_frames < 15) {
            params->ranged_attacks[0].record.turn_frames = 15;
        }
    }

    /* Skeleton (ID 54, Miner's Cemetery): eliminate passive waiting and narrow reach deadzones. */
    if (record_id == 54) {
        EntityParamsUnk240 *atk0 = &ENTITY_PARAMS_UNK240_RECORD(params, 0);

        params->combat_choice_weights[0] = 150;
        params->combat_choice_weights[1] = 75;
        params->combat_choice_weights[2] = 0;
        for (m = 0; m < 2; m++) {
            EntityParamsUnk240 *atk = &ENTITY_PARAMS_UNK240_RECORD(params, m);
            if (atk->attack_weight > 0 && atk->reach_angle < 0.6981317f) {
                atk->reach_angle = 0.6981317f;
            }
        }
        if (atk0->reach_max < 90) {
            atk0->reach_max = 90;
        }
    }

    /* Skeleton Soldiers (IDs 50, 51, 52, 150, 167, 247). */
    if (params->entity_type == 6) {
        if (params->turn_limit < 0.052f) {
            params->turn_limit = 0.052f;
        }
        if (params->turn_step_per_frame < params->turn_limit * 0.30f) {
            params->turn_step_per_frame = params->turn_limit * 0.30f;
        }
        if (params->combat_choice_weights[0] < 145) {
            params->combat_choice_weights[0] = 145;
        }
        if (params->combat_choice_weights[1] > 70) {
            params->combat_choice_weights[1] = 70;
        }
        for (m = 0; m < 3; m++) {
            EntityParamsUnk240 *atk = &ENTITY_PARAMS_UNK240_RECORD(params, m);
            int earliest_hit;

            if (atk->attack_weight == 0) {
                continue;
            }
            if (atk->attack_delay > 12) {
                atk->attack_delay = 12;
            }
            if (atk->reach_angle < 0.6981317f) {
                atk->reach_angle = 0.6981317f;
            }
            earliest_hit = mod_earliest_hit_frame(atk);
            if (earliest_hit >= 8) {
                u8 track = mod_windup_track_frame(earliest_hit);
                if (atk->hit_start_frame < track) {
                    atk->hit_start_frame = track;
                }
            }
        }
    }

    /* Expedition Soldier (ID 93) & Lee Maynor (ID 97). */
    if (params->entity_type == 7) {
        if (params->turn_limit < 0.048f) {
            params->turn_limit = 0.048f;
        }
        if (params->turn_step_per_frame < params->turn_limit * 0.30f) {
            params->turn_step_per_frame = params->turn_limit * 0.30f;
        }
        if (params->motion_blend_frames > 10) {
            params->motion_blend_frames = 10;
        }
        if (params->combat_choice_weights[0] < 140) {
            params->combat_choice_weights[0] = 140;
        }
        if (params->combat_choice_weights[1] > 70) {
            params->combat_choice_weights[1] = 70;
        }
        for (m = 0; m < 3; m++) {
            EntityParamsUnk240 *atk = &ENTITY_PARAMS_UNK240_RECORD(params, m);
            int earliest_hit;

            if (atk->attack_weight == 0) {
                continue;
            }
            if (atk->reach_angle < 0.7853982f) {
                atk->reach_angle = 0.7853982f;
            }
            earliest_hit = mod_earliest_hit_frame(atk);
            if (earliest_hit >= 8) {
                u8 track = mod_windup_track_frame(earliest_hit);
                if (atk->hit_start_frame < track) {
                    atk->hit_start_frame = track;
                }
            }
        }
    }
}

/* Scale enemy movement, turn, and motion speed fields in loaded chr.prm records. */
void ModCombat_OnLoadEntityParams(void) {
    f32 act_mult = g_mod_balance.enemy_action_speed_mult;
    f32 death_mult = g_mod_balance.enemy_death_speed_mult;
    int i;

    if (entity_params == NULL) {
        return;
    }
    for (i = 0; i < 256; i++) {
        EntityParams *params = (EntityParams *)(entity_params + i * (int)sizeof(EntityParams));
        int k;

        if (!mod_is_enemy_params(params)) {
            continue;
        }
        params->speed_step_per_frame *= act_mult;
        params->max_speed *= act_mult;
        params->turn_step_per_frame *= act_mult;
        params->turn_limit *= act_mult;

        /* Indices 32..33 overlap f32 motion_scale at +0xC0; only scale animation slots 0..31. */
        for (k = 0; k < 0x20; k++) {
            mod_scale_motion_slot(params, k, (k == 0x10) ? death_mult : act_mult);
        }
        if (params->entity_type == 1) {
            EntityParamsUnk240 *atk0 = &ENTITY_PARAMS_UNK240_RECORD(params, 0);
            s32 water_dmg;

            /* Keep a tighter, readable hitbox than vanilla (260 -> 218 reach at 1.0x scale) while
               restoring a generous attack trigger window (reach_max 45 -> 228 trigger vs 183 body)
               and raising direct Water attack strength by +30% (10 -> 13). */
            params->radius = (u16)((f32)params->radius * 0.75f + 0.5f);
            atk0->hit_parts[0].radius_bonus =
                (u16)((f32)atk0->hit_parts[0].radius_bonus * 0.85f + 0.5f);
            if (atk0->reach_max > 45) {
                atk0->reach_max = 45;
            }
            water_dmg = (s32)((f32)atk0->hit_parts[0].unk00.unk00[6] * 1.30f + 0.5f);
            if (water_dmg > 32767) {
                water_dmg = 32767;
            }
            atk0->hit_parts[0].unk00.unk00[6] = (s16)water_dmg;

            if (params->motion_blend_frames > 10) {
                params->motion_blend_frames = 10;
            }
            if (params->attack_range < 700) {
                params->attack_range = 700;
            }
            if (i == 2) {
                /* Green Slime: actually chase the player instead of wandering away 90% of the time. */
                params->pitch_limit_deg = 65;
                params->combat_choice_weights[0] = 150;
                params->combat_choice_weights[1] = 80;
                params->combat_choice_weights[2] = 15;
                params->max_speed *= 1.35f;
                params->speed_step_per_frame *= 1.35f;
            } else if (i == 3) {
                /* Poison Slime: aggressive pursuit & snappier splash cadence. */
                params->pitch_limit_deg = 80;
                params->combat_choice_weights[0] = 190;
                params->combat_choice_weights[1] = 60;
                if (atk0->attack_delay > 12) {
                    atk0->attack_delay = 12;
                }
                params->max_speed *= 1.25f;
                params->speed_step_per_frame *= 1.25f;
            }
        }
        mod_tune_enemy_melee_aggression(i, params);
    }
}

int ModCombat_ScaleEnemyBlendFrames(const void *entity_arg, int animation, int blend_frames) {
    const Entity *entity = (const Entity *)entity_arg;
    f32 mult;
    int scaled;

    if (blend_frames <= 0 || !ModCombat_IsEnemyEntity(entity)) {
        return blend_frames;
    }
    mult = ((entity->busy_flags & ENTITY_BUSY_DEATH) || animation == 0x10)
               ? g_mod_balance.enemy_death_speed_mult
               : g_mod_balance.enemy_action_speed_mult;
    if (mult <= 0.0f) {
        return blend_frames;
    }
    scaled = (int)((f32)blend_frames / mult + 0.5f);
    return scaled < 1 ? 1 : scaled;
}

int ModCombat_ShouldExtraTickEnemyTimer(const void *entity_arg) {
    const Entity *entity = (const Entity *)entity_arg;
    u32 slot;

    if (!ModCombat_IsEnemyEntity(entity)) {
        return 0;
    }
    slot = (frame_counter + (u32)entity->spawn_index) % 20U;
    if (entity->busy_flags & ENTITY_BUSY_DEATH) {
        return ((slot * 7U) % 20U) < 7U;
    }
    return ((slot * 3U) % 20U) < 3U;
}

int ModCombat_ScaleEnemyAttackDelay(const void *entity_arg, int base, int hp_item_bonus) {
    int total;

    if (!ModCombat_IsEnemyEntity(entity_arg)) {
        total = base + hp_item_bonus;
    } else {
        int scaled_bonus = (hp_item_bonus * 3 + 5) / 10;
        total = base + scaled_bonus;
    }
    if (total < 0) {
        return 0;
    }
    if (total > 255) {
        return 255;
    }
    return total;
}

float ModCombat_GetEnemyTurnMult(void *entity_arg) {
    Entity *entity = (Entity *)entity_arg;

    if (entity != NULL && (entity->busy_flags & ENTITY_BUSY_ATTACK)) {
        return g_mod_balance.enemy_windup_turn_rate_mult;
    }
    return g_mod_balance.enemy_turn_rate_mult;
}

float ModCombat_GetEnemyProjectileSpeedMult(void) {
    return g_mod_balance.enemy_projectile_speed_mult * g_mod_balance.enemy_action_speed_mult;
}

static int mod_map_obj_index(const MapObject *object) {
    const MapObject *base = &map_slot_objects[0][0];

    if (object == NULL || object < base || object >= base + MOD_MAP_OBJECT_POOL_COUNT) {
        return -1;
    }
    return (int)(object - base);
}

static int mod_map_obj_is_active(const MapObject *object) {
    if (object == NULL || object->source == NULL) {
        return 0;
    }
    return MAP_OBJECT_BYTES(object)->step != 0 &&
           MAP_OBJECT_BYTES(object)->step != 0xF &&
           (object->state_flags & MAP_OBJECT_IN_USE) != 0;
}

static void mod_map_obj_sync_slot(int idx, const MapObject *object) {
    if (s_map_obj_source[idx] != (void *)object->source || !mod_map_obj_is_active(object)) {
        s_map_obj_source[idx] = (void *)object->source;
        s_map_obj_damage[idx] = 0;
        s_map_obj_cooldown[idx] = 0;
        s_map_obj_flash[idx] = 0;
    }
}

float ModCombat_GetWeaponReachMult(void) {
    if (g_mod_balance.weapon_reach_mult <= 0.1f) {
        return 1.0f;
    }
    return g_mod_balance.weapon_reach_mult;
}

void ModCombat_FlashBreakableMapObject(void *object_arg) {
    MapObject *object = (MapObject *)object_arg;
    int idx = mod_map_obj_index(object);
    int frames;

    if (idx < 0 || object->source == NULL || object->definition == NULL) {
        return;
    }
    if (!mod_map_obj_is_active(object)) {
        return;
    }
    if (object->source->def_index != 0x201 &&
        ((MAP_OBJECT_DEF_WORD(object) & 0x800) == 0 ||
         MAP_OBJECT_DEF_TOUGHNESS(object->definition) >= 9999)) {
        return;
    }
    mod_map_obj_sync_slot(idx, object);
    frames = g_mod_balance.map_obj_flash_frames;
    if (frames <= 0) {
        return;
    }
    if (frames > 255) {
        frames = 255;
    }
    s_map_obj_flash[idx] = (u8)frames;
}

int ModCombat_OnMapObjectHit(void *object_arg, int damage, int toughness, int is_melee_swing) {
    MapObject *object = (MapObject *)object_arg;
    int idx;

    if (toughness <= 0) {
        return 1;
    }
    if (toughness >= 9999) {
        return damage >= toughness ? 1 : 0;
    }
    idx = mod_map_obj_index(object);
    if (idx < 0) {
        return damage >= toughness ? 1 : 0;
    }
    mod_map_obj_sync_slot(idx, object);
    if ((is_melee_swing && player_state.struck_solid_object != 0) || s_map_obj_cooldown[idx] > 0) {
        return 0;
    }
    ModCombat_FlashBreakableMapObject(object);
    s_map_obj_cooldown[idx] = 10;
    if (damage <= 0) {
        return 0;
    }
    s_map_obj_damage[idx] += damage;
    if (s_map_obj_damage[idx] >= toughness) {
        s_map_obj_damage[idx] = 0;
        s_map_obj_cooldown[idx] = 0;
        return 1;
    }
    return 0;
}

void ModCombat_ApplyMapObjectFlash(void *object_arg) {
    static const f32 k_fog_levels[4] = { 255.0f, 135.0f, 100.0f, 85.0f };
    static const f32 k_light_blend[4] = { 0.0f, 0.25f, 0.45f, 0.65f };
    MapObject *object = (MapObject *)object_arg;
    int idx = mod_map_obj_index(object);
    int flash;
    int max_frames;
    int level;
    MapFogBlockValues *fog;

    if (idx < 0 || object->model == NULL) {
        return;
    }
    mod_map_obj_sync_slot(idx, object);
    flash = s_map_obj_flash[idx];
    if (flash <= 0) {
        return;
    }
    max_frames = g_mod_balance.map_obj_flash_frames > 0 ? g_mod_balance.map_obj_flash_frames : 3;
    level = (flash * 3 + max_frames - 1) / max_frames;
    if (level < 1) {
        level = 1;
    } else if (level > 3) {
        level = 3;
    }

    /* Point light_block at a per-frame scratch slot keeping directions verbatim for NativeDraw_Skinned */
    if (object->model->light_block != 0) {
        MapLightBlockVectors *dst_light = &s_flash_lights[s_flash_light_cursor++ & 15];
        const MapLightBlockVectors *src_light = (const MapLightBlockVectors *)(uintptr_t)object->model->light_block;
        f32 t = k_light_blend[level];
        int i;

        *dst_light = *src_light;
        for (i = 0; i < 4; i++) {
            f32 target = (i == 3) ? 0.75f : 0.85f;
            if (dst_light->colors[i].x < target) {
                dst_light->colors[i].x += (target - dst_light->colors[i].x) * t;
            }
            if (dst_light->colors[i].y < target) {
                dst_light->colors[i].y += (target - dst_light->colors[i].y) * t;
            }
            if (dst_light->colors[i].z < target) {
                dst_light->colors[i].z += (target - dst_light->colors[i].z) * t;
            }
        }
        object->model->light_block = (sptr)(uintptr_t)dst_light;
    }

    fog = &s_flash_fogs[level];
    fog->unk00 = 0.0f;
    fog->unk04 = 0.0f;
    fog->unk08 = k_fog_levels[level];
    fog->unk0C = 0.0f;
    fog->unk10 = 0x00DEDADA;
    memset(fog->pad18, 0, sizeof(fog->pad18));
    object->model->fog_block = fog;
}

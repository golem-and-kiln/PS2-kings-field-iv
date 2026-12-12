#ifndef PORT_MOD_COMBAT_OVERHAUL_H
#define PORT_MOD_COMBAT_OVERHAUL_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ModBalanceConfig {
    /* System 1: Enemy Health Bar (30 fps simulation ticks) */
    int hp_bar_trail_delay_frames;     /* ~0.4s -> 12 frames */
    float hp_bar_trail_decay_per_sec;  /* fraction of max HP per second */
    int crit_flash_frames;             /* ~0.27s -> 8 frames */

    /* System 2: Guard, Parry, Riposte */
    int parry_window_frames;           /* 0.2s -> 6 frames */
    int parry_freeze_frames;           /* 1.25s -> 38 frames */
    float riposte_damage_mult;         /* 2.0x */
    float block_damage_negation;       /* 0.90f (90% negated) */
    int block_stamina_cost_base;       /* power_gauge units */
    float block_stamina_per_damage;    /* extra power_gauge per incoming damage point */
    float guard_break_bleedthrough;    /* 0.55f damage on stamina depletion */
    int guard_break_penalty_frames;    /* 1.5s -> 45 frames */
    float guard_break_speed_mult;      /* 0.50f */
    float guard_move_speed_mult;       /* 0.70f while guarding */
    float guard_arc_min_dot;           /* -0.15f (frontal cone dot product threshold) */

    /* System 3: Sidestep / Backstep Hop */
    int dodge_duration_frames;         /* ~0.16s -> 5 frames */
    int dodge_cooldown_frames;         /* 0.75s -> 23 frames */
    int dodge_stamina_cost;            /* 1050 / 5000 (21%, -30% from 1500) */
    float dodge_speed_mult;            /* 1.575f burst speed multiplier over top_speed */
    int dodge_double_tap_window;       /* 9 frames (~0.3s) */

    /* Stamina Regen & Attack Stamina Cost */
    int stamina_regen_delay_frames;    /* 0.6s -> 18 frames pause after any stamina use */
    int stamina_zero_regen_delay_frames; /* 1.0s -> 30 frames pause when stamina hits true zero */
    int stamina_regen_weight_divisor;  /* 18 -> unified medium regen rate (rate * 42 / 18) */
    float light_weapon_swings;         /* 3.5f full swings from 5000 gauge (~2.0 kg) */
    float heavy_weapon_swings;         /* 2.5f full swings from 5000 gauge (~6.5 kg) */

    /* System 4: Rally & Healing Magic Rebalance */
    int rally_duration_frames;         /* 3.0s -> 90 frames */
    float rally_regain_min;            /* 0.35f at empty power_gauge */
    float rally_regain_max;            /* 0.50f at full power_gauge */
    float heal_spell_mp_mult;          /* 1.60f (+60% MP cost) */
    int heal_spell_hot_frames;         /* 13.5s -> 405 frames */

    /* System 5: Velocity Momentum & Backstab Crits */
    float momentum_min_speed_ratio;    /* 0.82f of top_speed */
    float backstab_min_dot;            /* 0.45f aligned with enemy facing */
    float momentum_crit_mult;          /* 1.50f */

    /* System 6: Enemy AI Turn Rate & Projectile Velocity */
    float enemy_turn_rate_mult;        /* 1.50f (+50%) */
    float enemy_windup_turn_rate_mult; /* 1.65f (+65% during ENTITY_BUSY_ATTACK) */
    float enemy_projectile_speed_mult; /* 1.85f (+85%) */
    float enemy_action_speed_mult;     /* 1.15f (+15% faster enemy actions, movement, animations, timers) */
    float enemy_death_speed_mult;      /* 1.35f (+35% faster enemy death animations and death timers) */

    /* Enemy Flinch / Poise Threshold */
    float enemy_poise_base;            /* 100.0f base flinch threshold for early/standard enemies */
    float light_weapon_poise_damage;   /* 58.0f at 1.2 kg full stamina */
    float club_weapon_poise_damage;    /* 68.0f at 2.0 kg (Timber Club: 2 hits to flinch 100 poise) */
    float heavy_weapon_poise_damage;   /* 90.0f at 6.5 kg full stamina */
    int poise_decay_delay_frames;      /* 150 frames (5.0s at 30fps) before poise starts decaying */
    float poise_decay_per_sec;         /* 12.0f poise decay per second after delay */

    /* Weapon Reach & Breakable Hit Feedback */
    float weapon_reach_mult;           /* 1.30f (+30% melee swing & breakable sweep reach) */
    int map_obj_flash_frames;          /* 3 frames (~0.10s at 30fps) whitish-grey hit flash */
} ModBalanceConfig;

extern ModBalanceConfig g_mod_balance;

void ModCombat_Reset(void);
void ModCombat_UpdateFrame(void);

/* System 2: Guard, Parry, Riposte & Arm Viewmodel */
float ModCombat_GetGuardBlend(void);
void ModCombat_ApplyGuardViewmodel(float *rot_x, float *rot_y, float *rot_z, float *pos_x, float *pos_y, float *pos_z);
int ModCombat_OnPlayerHit(int incoming_damage, void *request, int *out_damage);
int ModCombat_IsEntityParried(void *entity);
int ModCombat_TickEntityFreeze(void *entity);

/* System 3: Sidestep / Backstep Hop */
void ModCombat_ModifyPlayerMove(float *move_fwd_back, float *move_left_right, float top_speed,
                                int player_can_act, int in_forward, int in_back, int in_left, int in_right,
                                int *out_dodge_active);

/* System 4: Rally & Healing Rebalance */
void ModCombat_OnPlayerLoseHp(int amount);
void ModCombat_OnLoadMagicTable(void);
int ModCombat_ApplySpellHeal(int heal_total);

/* System 1 & 5: Outgoing Melee / Spell Hits & Crit Detection (returns 1 on Crit / Riposte) */
int ModCombat_OnEntityHit(void *entity, int *damage_io, void *request, void *extra, int by_weapon);
int ModCombat_WasLastHitCrit(void);
int ModCombat_ResolveEntityFlinch(void *entity, int damage, void *request, void *extra, int by_weapon);
/* Breakable map object cumulative health pool (returns 1 when accumulated damage >= toughness) */
int ModCombat_OnMapObjectHit(void *object_arg, int damage, int toughness, int is_melee_swing);
float ModCombat_GetWeaponReachMult(void);
void ModCombat_FlashBreakableMapObject(void *object_arg);
void ModCombat_ApplyMapObjectFlash(void *object_arg);

/* Stamina Regen & Weight-Scaled Swing Stamina Cost */
void ModCombat_OnWeaponSwing(void);
int ModCombat_GetStaminaRegenDelayFrames(void);
int ModCombat_GetStaminaZeroRegenDelayFrames(void);
int ModCombat_GetStaminaRegenStep(int power);

/* System 1 & 4: HUD Rendering */
typedef struct ModFloatingEnemyBarInfo {
    float world_pt[3];
    float gs_x, gs_y, gs_w, gs_h;
    float hp_frac;
    float trail_frac;
    float alpha;
    int crit_flash;
    int is_parried;
    int show_details; /* 1 when Satin Veil is equipped */
    char name[64];
    short resists[9]; /* Slash, Strike, Stab, Fire, Earth, Wind, Water, Light, Dark (<0 weak, >0 resist) */
} ModFloatingEnemyBarInfo;

void ModCombat_DrawRallyOrb(void *hp_orb_sprite);
void ModCombat_DrawEnemyHealthBars(void);
int ModCombat_GetFloatingEnemyBar(float *out_gs_x, float *out_gs_y, float *out_gs_w, float *out_gs_h,
                                char *out_name, int name_cap);
int ModCombat_GetFloatingEnemyBarInfo(ModFloatingEnemyBarInfo *out_info);

/* Custom items & asset overrides */
int ModCombat_GetFileOverride(const char *path, const void **out_data, int *out_size);
void ModCombat_InitCustomItems(void);
void ModCombat_InitCustomItemMessages(void *font_text_base);
void ModCombat_EnsureStartingItems(void);

/* System 6: AI Turn Rate & Projectile Speed */
float ModCombat_GetEnemyTurnMult(void *entity);
float ModCombat_GetEnemyProjectileSpeedMult(void);
int ModCombat_IsEnemyEntity(const void *entity);
void ModCombat_OnLoadEntityParams(void);
int ModCombat_ScaleEnemyBlendFrames(const void *entity, int animation, int blend_frames);
int ModCombat_ShouldExtraTickEnemyTimer(const void *entity);
int ModCombat_ScaleEnemyAttackDelay(const void *entity, int base, int hp_item_bonus);

#ifdef __cplusplus
}
#endif

#endif /* PORT_MOD_COMBAT_OVERHAUL_H */

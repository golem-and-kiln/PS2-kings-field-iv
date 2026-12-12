/* In-game Bestiary: tracks defeated enemies per save (port/platform/bestiary.c),
   drives the Bestiary pause screen input/camera, and renders each creature's live idle 3D animation
   in the right-side showcase window via VU1 program 0x280. */
#include "common.h"
#include "entity/entity.h"
#include "model/model.h"
#include "map/map.h"
#include "gfx/gs.h"
#include "gfx/packet.h"
#include "gfx/texture.h"
#include "input/pad.h"
#include "ui/menu.h"
#include "ui/menu_draw.h"
#include "port/host.h"
#include "port/platform.h"
#include "port/settings.h"
#include "port/bestiary.h"

#include <libgraph.h>
#include <libvu0.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern char *entity_params;
extern u32 frame_counter;
extern u16 menu_buttons;
extern s8 menu_input_enabled;
extern f32 screen_part_alphas[0x100];
extern f32 identity_matrix[16];
extern char chr_directory[];
extern char chr_file_path_format[];
extern u32 main_part_count;
extern u32 item_part_count;
extern SpritePacket *main_parts;
extern SpritePacket *item_parts;
extern ColorBytes menu_draw_color;

const char *Automap_CreatureName(int record);
void PortMenu_ReturnToMain(void);
s32 Sound_PlayMenu(s32);
int Menu_SetBlendMode(u8);
int File_Open(char *, int, int);
int File_Read(int, void *, int);
int File_Close(int);
int File_IsLocked(void);
void Model_SetUpSkinned(ModelInstance *, char **, char **);
MotionData *ModelMotion_LoadFile(MotionFile *, ModelChannel **, ModelInstance *, int);
void ModelMotion_Select(ModelInstance *, int);
s32 Motion_StepModel(ModelInstance *, s32, s32);
void ModelMatrix_BuildPartLocal(ModelInstance *, ModelPart *, ModelPart *);
void Model_MultiplyChildMatrices(ModelPart *);
void Model_DrawSkinned(ModelInstance *);
void TextureTable_QueueEnabled(TextureTableHeader *, s32);
void GsDraw_QueueTexFlush(void);
void GsDraw_QueueVu1Matrix(void *);
void ModelTexture_ResetSlots(void);
void Packet_BeginCustom(void *, int);
void Packet_FlushCustom(void);
void Packet_BeginGsRegisters(void);
void Packet_AddGsRegister(int, s64);
void Packet_EndGsRegisters(void);

#define BESTIARY_COUNT 100
#define BESTIARY_PI 3.1415927f
#define BESTIARY_TWO_PI 6.2831855f
#define BESTIARY_DEFAULT_YAW (BESTIARY_PI - 0.35f)
#define BESTIARY_DEFAULT_PITCH 0.08f
#define BESTIARY_DEFAULT_ZOOM 1.0f

/* All 100 killable creatures ordered roughly by in-game encounter progression (including bosses). */
static const int k_bestiary_ids[BESTIARY_COUNT] = {
    /* Palace of Oath, Village Ruins, East Valley, Miner's Cemetery */
    11, 0, 42, 85, 2, 6, 50, 51, 86, 54,
    /* Upper/Lower Mines, Catacombs (+ Giant Spider), Underground Graveyard, Icon of Healing */
    10, 3, 87, 56, 18, 97, 93, 7, 53, 150, 52,
    /* Ancient City Exterior & Level 3 (Central, North, North Cliffs, East) */
    92, 22, 83, 160, 9, 38, 67, 68, 161,
    /* Holy Forest & King's Throne Upper/Lower (+ Ancient King) */
    12, 91, 21, 164, 57, 154, 168, 31, 58,
    /* Underground Canal, Earth Folks' Village, The Forge (+ Earth King), Lava Cavern, Fire Lord's Domain (+ Fire Lord) */
    43, 39, 49, 19, 16, 80, 34, 14, 81, 74, 15,
    /* Level 3 South & Level 2 (+ Giant Beetle, Dark Sorcerer) */
    152, 69, 167, 66, 36, 24, 20, 37, 82, 78, 44,
    /* Cliff Passage, Ocean Shore/Fortress, Seabed Cave, Queen's Palace (+ Widda Queen), Egg Mines, Snake Dens */
    84, 41, 70, 98, 55, 40, 13, 30, 46, 17, 25, 5, 62, 61, 45, 171, 165,
    /* Level 1, Ruins of Dark Folk, Mansion of Howling Winds (+ Giant Leader), Treasury, Passage of Light */
    47, 27, 151, 33, 76, 73, 29, 8, 32, 35, 64, 75, 23,
    /* Underground Jail (+ Dark Knight), Dark Sanctuary (+ Dark Succubus), Dark Reality (+ The Dark One) */
    59, 72, 71, 155, 157, 156, 158, 159, 99,
};

/* Static EE-addressable buffers (.bss) so DMA/VU1 and EE_WORD() pointers are always valid. */
static unsigned char s_chr_buf[0x140000] __attribute__((aligned(16)));
static unsigned char s_model_mem[0x40000] __attribute__((aligned(16)));
static unsigned char s_pkt_buf[0x20000] __attribute__((aligned(16)));
static ModelInstance s_model __attribute__((aligned(16)));
static MapLightBlockLights s_studio_lights __attribute__((aligned(16)));
static MapFogBlockValues s_no_fog __attribute__((aligned(16)));
static f32 s_proj_matrix[16] __attribute__((aligned(16)));
static f32 s_rot_matrix[16] __attribute__((aligned(16)));

/* Discovery counts and kill-dedup state */
static int s_initialized = 0;
static uint32_t s_kill_counts[BESTIARY_COUNT];
static struct {
    const void *entity;
    int params_id;
    u32 frame;
    int used;
} s_hit_kills[64];
static u32 s_hit_kill_next = 0;

/* Menu UI & viewer state */
static int s_open = 0;
static int s_menu_state = 0; /* 0: fade in, 1: active, 2: fade out */
static s8 s_bar_pulse_falling = 0;
static int s_selected_index = 0;
static int s_scroll_top = 0;
static int s_hover_row = -1;
static int s_loaded_params_id = -1;
static int s_model_state = PORT_BESTIARY_MODEL_NONE;
static int s_tex_dirty = 0;
static s32 s_idle_step = 0x80;
static f32 s_bbox_center[3];
static f32 s_bbox_radius = 48.0f;
static f32 s_yaw = BESTIARY_DEFAULT_YAW;
static f32 s_pitch = BESTIARY_DEFAULT_PITCH;
static f32 s_zoom = BESTIARY_DEFAULT_ZOOM;
static int s_dragging = 0;
static f32 s_drag_last_mx = 0.0f;
static f32 s_drag_last_my = 0.0f;

/* Pending cross-overlay interaction state */
static volatile int s_pending_select = -1;
static volatile int s_pending_close = 0;
static volatile float s_pending_list_wheel = 0.0f;
static volatile float s_pending_zoom_wheel = 0.0f;

static PortBestiaryViewState s_view_state;

static int find_catalog_index(int params_id) {
    int i;

    for (i = 0; i < BESTIARY_COUNT; i++) {
        if (k_bestiary_ids[i] == params_id) {
            return i;
        }
    }
    return -1;
}

static f32 wrap_pi(f32 a) {
    while (a > BESTIARY_PI) {
        a -= BESTIARY_TWO_PI;
    }
    while (a <= -BESTIARY_PI) {
        a += BESTIARY_TWO_PI;
    }
    return a;
}

static void init_studio_rig(void) {
    static const f32 raw_dirs[3][3] = {
        { -0.40f, -0.55f, -0.73f }, /* Key: upper front-left */
        {  0.65f, -0.25f, -0.71f }, /* Fill: cool front-right */
        {  0.00f, -0.45f,  0.89f }, /* Rim: upper back */
    };
    int l;

    memset(&s_studio_lights, 0, sizeof(s_studio_lights));
    for (l = 0; l < 3; l++) {
        f32 x = raw_dirs[l][0];
        f32 y = raw_dirs[l][1];
        f32 z = raw_dirs[l][2];
        f32 len = sqrtf(x * x + y * y + z * z);
        if (len > 0.0001f) {
            x /= len;
            y /= len;
            z /= len;
        }
        s_studio_lights.directions[0][l] = x;
        s_studio_lights.directions[1][l] = y;
        s_studio_lights.directions[2][l] = z;
    }
    s_studio_lights.colors[0].x = 0.95f;
    s_studio_lights.colors[0].y = 0.90f;
    s_studio_lights.colors[0].z = 0.82f;
    s_studio_lights.colors[1].x = 0.42f;
    s_studio_lights.colors[1].y = 0.48f;
    s_studio_lights.colors[1].z = 0.58f;
    s_studio_lights.colors[2].x = 0.35f;
    s_studio_lights.colors[2].y = 0.38f;
    s_studio_lights.colors[2].z = 0.48f;
    s_studio_lights.colors[3].x = 0.34f;
    s_studio_lights.colors[3].y = 0.32f;
    s_studio_lights.colors[3].z = 0.36f;

    memset(&s_no_fog, 0, sizeof(s_no_fog));
    s_no_fog.unk08 = 255.0f;
}

static void ensure_initialized(void) {
    if (s_initialized) {
        return;
    }
    s_initialized = 1;
    init_studio_rig();
}

void Bestiary_ResetCounts(void) {
    memset(s_kill_counts, 0, sizeof(s_kill_counts));
    memset(s_hit_kills, 0, sizeof(s_hit_kills));
    s_hit_kill_next = 0;
    if (!s_open) {
        s_loaded_params_id = -1;
        s_model_state = PORT_BESTIARY_MODEL_NONE;
    }
}

void Bestiary_OnNewGame(void) {
    port_bestiary_new_game();
}

void Bestiary_OnSaveLoaded(void) {
    memset(s_hit_kills, 0, sizeof(s_hit_kills));
    s_hit_kill_next = 0;
    if (!s_open) {
        s_loaded_params_id = -1;
        s_model_state = PORT_BESTIARY_MODEL_NONE;
    }
}

void Bestiary_Poll(void) {
    port_bestiary_new_game();
}

size_t Bestiary_Serialize(uint8_t *buf, size_t cap) {
    int32_t ids[BESTIARY_COUNT];
    size_t out_len = 0;
    int i;

    for (i = 0; i < BESTIARY_COUNT; i++) {
        ids[i] = (int32_t)k_bestiary_ids[i];
    }
    if (!port_bestiary_encode(ids, s_kill_counts, BESTIARY_COUNT, buf, cap, &out_len)) {
        return 0;
    }
    return out_len;
}

int Bestiary_Deserialize(const uint8_t *buf, size_t size) {
    int32_t ids[BESTIARY_COUNT];
    uint32_t counts[BESTIARY_COUNT];
    size_t count = 0;
    size_t i;

    Bestiary_ResetCounts();
    if (buf == NULL || size == 0) {
        return 0;
    }
    if (!port_bestiary_decode(buf, size, ids, counts, BESTIARY_COUNT, &count)) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        int idx = find_catalog_index((int)ids[i]);
        if (idx >= 0 && counts[i] > 0) {
            s_kill_counts[idx] = counts[i];
        }
    }
    return 1;
}

static u32 remap_tbp(u32 tbp) {
    /* Place .chr textures (0x3540..0x38C0) inside menu 3D scratch VRAM (0x1B40..0x1EC0),
       avoiding live backdrop/palette pages at 0x3240..0x3FFF. */
    if (tbp >= 0x3500u && tbp <= 0x3CFFu) {
        return tbp - 0x1A00u;
    }
    return tbp;
}

static u32 remap_cbp(u32 cbp) {
    /* Place .chr CLUTs (0x3CF0..0x3E94) at 0x22F0..0x2494, completely clear of menu/font CLUTs. */
    if (cbp >= 0x3C00u && cbp <= 0x3EFFu) {
        return cbp - 0x1A00u;
    }
    return cbp;
}

static void set_bitbltbuf_dbp(void *bitbltbuf_ptr, u32 dbp) {
    u64 val;

    memcpy(&val, bitbltbuf_ptr, sizeof(val));
    val = (val & ~((u64)0x3FFFull << 32)) | ((u64)(dbp & 0x3FFFull) << 32);
    memcpy(bitbltbuf_ptr, &val, sizeof(val));
}

static u32 get_bitbltbuf_dbp(const void *bitbltbuf_ptr) {
    u64 val;

    memcpy(&val, bitbltbuf_ptr, sizeof(val));
    return (u32)((val >> 32) & 0x3FFFull);
}

static void remap_texture_table_vram(TextureTableHeader *table) {
    TextureTableEntry *entries = (TextureTableEntry *)(table + 1);
    u32 i;

    for (i = 0; i < table->entry_count; i++) {
        char *cursor = (char *)table + entries[i].offset;
        u32 img_dbp = get_bitbltbuf_dbp(cursor + 0x40);
        u64 img_tag;

        set_bitbltbuf_dbp(cursor + 0x40, remap_tbp(img_dbp));
        memcpy(&img_tag, cursor + 0x80, sizeof(img_tag));
        if (((img_tag >> 15) & 1ull) == 0) {
            char *clut_bb = cursor + 0x90 + (int)(img_tag & 0x7FFFull) * 16 + 0x20;
            u32 clut_dbp = get_bitbltbuf_dbp(clut_bb);
            set_bitbltbuf_dbp(clut_bb, remap_cbp(clut_dbp));
        }
    }
}

static void remap_model_part_packets(ModelInstance *model) {
    int p;
    int b;

    for (p = 0; p < model->part_count; p++) {
        ModelPart *part = &model->parts[p];
        char *blk = EE_PTR(char *, part->data_addr);

        for (b = 0; b < (int)part->data_count; b++) {
            u32 qwc = *(u32 *)blk & 0xFFFFu;
            u32 reg1 = *(u32 *)(blk + 0x38);
            u32 reg2 = *(u32 *)(blk + 0x68);

            if (reg1 == 0x06u) {
                u64 tex0;
                u32 tbp;
                u32 cbp;

                memcpy(&tex0, blk + 0x30, sizeof(tex0));
                tbp = (u32)(tex0 & 0x3FFFull);
                cbp = (u32)((tex0 >> 37) & 0x3FFFull);
                if (tbp != 0u) {
                    tex0 = (tex0 & ~0x3FFFull) | (u64)remap_tbp(tbp);
                }
                if (cbp != 0u) {
                    tex0 = (tex0 & ~(0x3FFFull << 37)) | ((u64)remap_cbp(cbp) << 37);
                }
                memcpy(blk + 0x30, &tex0, sizeof(tex0));
            }
            /* Strip second-pass sphere map referencing live map VRAM */
            if (reg2 == 0x07u) {
                memset(blk + 0x50, 0, 0x30);
            }
            blk += (qwc + 1u) * 16u;
        }
    }
}

static void sync_motion_part_hierarchy(ModelInstance *model, int motion_index) {
    ModelChannel *chan = MODEL_CHANNEL(model);
    MotionData *mot_hdr;
    MotionVector *vecs;
    int i;

    if (chan == NULL || motion_index < 0 || motion_index >= 0x20 || chan->tables[motion_index] == NULL) {
        return;
    }
    mot_hdr = (MotionData *)((ModelPartLevels *)chan->tables[motion_index] - 1);
    vecs = EE_PTR(MotionVector *, mot_hdr->vectors);
    model->part_count = mot_hdr->part_count;
    for (i = 0; i < model->part_count; i++) {
        ModelPartLevels *lvl = &chan->tables[motion_index][i];
        ModelPart *part = &model->parts[i];

        part->child = (lvl->child != 0 && lvl->child < model->part_count) ? &model->parts[lvl->child] : NULL;
        part->sibling = (lvl->sibling != 0 && lvl->sibling < model->part_count) ? &model->parts[lvl->sibling] : NULL;
        part->part_flags = lvl->part_flags;
        part->level = 0;
        if (lvl->thresholds != 0 && vecs != NULL) {
            MotionKey *k = EE_PTR(MotionKey *, lvl->thresholds);
            part->position[0] = vecs[k->position].x;
            part->position[1] = vecs[k->position].y;
            part->position[2] = vecs[k->position].z;
            part->position[3] = 1.0f;
            part->rotation_x = vecs[k->rotation].x;
            part->rotation_y = vecs[k->rotation].y;
            part->rotation_z = vecs[k->rotation].z;
            part->rotation_w = 1.0f;
            part->scale[0] = vecs[k->scale].x;
            part->scale[1] = vecs[k->scale].y;
            part->scale[2] = vecs[k->scale].z;
        }
    }
}

static void pose_model_local_hierarchy(ModelInstance *model) {
    ModelPart *root = model->root_part;
    f32 saved_pos[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    f32 saved_rot[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    int i;

    if (root != NULL) {
        memcpy(saved_pos, root->position, sizeof(saved_pos));
        saved_rot[0] = root->rotation_x;
        saved_rot[1] = root->rotation_y;
        saved_rot[2] = root->rotation_z;
        saved_rot[3] = root->rotation_w;
        root->position[0] = 0.0f;
        root->position[1] = 0.0f;
        root->position[2] = 0.0f;
        root->rotation_x = 0.0f;
        root->rotation_y = 0.0f;
        root->rotation_z = 0.0f;
    }
    for (i = 0; i < model->part_count; i++) {
        ModelMatrix_BuildPartLocal(model, &model->parts[i], &model->parts[i]);
    }
    if (root != NULL) {
        memcpy(root->position, saved_pos, sizeof(saved_pos));
        root->rotation_x = saved_rot[0];
        root->rotation_y = saved_rot[1];
        root->rotation_z = saved_rot[2];
        root->rotation_w = saved_rot[3];
    }
    for (i = 0; i < model->part_count; i++) {
        Model_MultiplyChildMatrices(&model->parts[i]);
    }
}

static void compute_posed_bbox(ModelInstance *model) {
    f32 min_v[3] = {  1e30f,  1e30f,  1e30f };
    f32 max_v[3] = { -1e30f, -1e30f, -1e30f };
    int valid_pts = 0;
    int p;
    int b;
    u32 k;

    pose_model_local_hierarchy(model);
    for (p = 0; p < model->part_count; p++) {
        ModelPart *part = &model->parts[p];
        char *blk;
        int parent;

        if (MODEL_PART_FLAG_WORD(part) & MODEL_PART_BIT40) {
            continue;
        }
        if (part->scale[0] == 0.0f && part->scale[1] == 0.0f && part->scale[2] == 0.0f) {
            continue;
        }
        parent = MODEL_PART_PARENT_ANY(part);
        blk = EE_PTR(char *, part->data_addr);
        for (b = 0; b < (int)part->data_count; b++) {
            u32 qwc = *(u32 *)blk & 0xFFFFu;
            u32 unpack = *(u32 *)(blk + 0x8C);
            u32 vcount = *(u32 *)(blk + 0x90) & 0x7FFFu;
            u32 max_bytes = (qwc + 1u) * 16u;

            if (((unpack >> 24) & 0xFFu) == 0x6Cu && 0xB0u + vcount * 0x40u <= max_bytes) {
                for (k = 0; k < vcount; k++) {
                    const char *v = blk + 0xB0u + k * 0x40u;
                    const f32 (*m)[4];
                    u32 use_parent = *(const u32 *)(v + 0x2C) & 0xFFFFu;
                    f32 vx = *(const f32 *)(v + 0x00);
                    f32 vy = *(const f32 *)(v + 0x04);
                    f32 vz = *(const f32 *)(v + 0x08);
                    f32 wx, wy, wz;
                    int axis;

                    if (use_parent != 0 && parent >= 0 && parent < model->part_count) {
                        m = PART_MATRIX(&model->parts[parent]);
                    } else {
                        m = PART_MATRIX(part);
                    }
                    wx = m[0][0] * vx + m[1][0] * vy + m[2][0] * vz + m[3][0];
                    wy = m[0][1] * vx + m[1][1] * vy + m[2][1] * vz + m[3][1];
                    wz = m[0][2] * vx + m[1][2] * vy + m[2][2] * vz + m[3][2];
                    if (!valid_pts) {
                        min_v[0] = max_v[0] = wx;
                        min_v[1] = max_v[1] = wy;
                        min_v[2] = max_v[2] = wz;
                        valid_pts = 1;
                    } else {
                        f32 w[3] = { wx, wy, wz };
                        for (axis = 0; axis < 3; axis++) {
                            if (w[axis] < min_v[axis]) min_v[axis] = w[axis];
                            if (w[axis] > max_v[axis]) max_v[axis] = w[axis];
                        }
                    }
                }
            }
            blk += max_bytes;
        }
    }

    if (valid_pts) {
        f32 dx = 0.5f * (max_v[0] - min_v[0]);
        f32 dy = 0.5f * (max_v[1] - min_v[1]);
        f32 dz = 0.5f * (max_v[2] - min_v[2]);
        f32 r = sqrtf(dx * dx + dy * dy + dz * dz);

        s_bbox_center[0] = 0.5f * (min_v[0] + max_v[0]);
        s_bbox_center[1] = 0.5f * (min_v[1] + max_v[1]);
        s_bbox_center[2] = 0.5f * (min_v[2] + max_v[2]);
        s_bbox_radius = r > 12.0f ? r : 12.0f;
    } else {
        s_bbox_center[0] = 0.0f;
        s_bbox_center[1] = 0.0f;
        s_bbox_center[2] = 0.0f;
        s_bbox_radius = 48.0f;
    }
}

static void load_selected_model(int force_reload) {
    int idx = s_selected_index;
    int pid;
    EntityParams *ep;
    char path[128];
    int fd;
    int bytes_read;
    EntityPoolData *hdr;
    char *model_cur;
    char *mem_cur;
    u32 idle_mot;
    u32 speed;

    if (idx < 0 || idx >= BESTIARY_COUNT) {
        s_loaded_params_id = -1;
        s_model_state = PORT_BESTIARY_MODEL_NONE;
        return;
    }
    pid = k_bestiary_ids[idx];
    if (s_kill_counts[idx] == 0 || entity_params == NULL) {
        s_loaded_params_id = -1;
        s_model_state = PORT_BESTIARY_MODEL_NONE;
        return;
    }
    if (!force_reload && s_loaded_params_id == pid && s_model_state != PORT_BESTIARY_MODEL_NONE) {
        return;
    }

    if (File_IsLocked() != 0) {
        return;
    }
    s_loaded_params_id = pid;
    s_model_state = PORT_BESTIARY_MODEL_UNAVAILABLE;
    ep = (EntityParams *)(entity_params + pid * (int)sizeof(EntityParams));
    if (ep->model_number == 0xFFFFu) {
        return;
    }
    snprintf(path, sizeof(path), chr_file_path_format, chr_directory, (int)ep->model_number);
    fd = File_Open(path, 0, 1);
    if (fd < 0) {
        return;
    }
    bytes_read = File_Read(fd, s_chr_buf, (int)sizeof(s_chr_buf));
    File_Close(fd);
    if (bytes_read < (int)sizeof(EntityPoolData) || bytes_read >= (int)sizeof(s_chr_buf)) {
        return;
    }

    hdr = (EntityPoolData *)s_chr_buf;
    if (hdr->model_offset <= 0 || hdr->model_offset >= bytes_read ||
        hdr->motion_offset <= 0 || hdr->motion_offset >= bytes_read ||
        hdr->texture_data <= 0 || hdr->texture_data >= bytes_read) {
        return;
    }

    memset(&s_model, 0, sizeof(s_model));
    memset(s_model_mem, 0, sizeof(s_model_mem));
    model_cur = (char *)(s_chr_buf + hdr->model_offset);
    mem_cur = (char *)s_model_mem;
    Model_SetUpSkinned(&s_model, &model_cur, &mem_cur);
    if (s_model.part_count == 0) {
        return;
    }

    s_model.scale_x = 1.0f;
    s_model.scale_y = 1.0f;
    s_model.scale_z = 1.0f;
    s_model.scale_w = 1.0f;
    s_model.light_block = (sptr)&s_studio_lights;
    s_model.fog_block = &s_no_fog;
    s_model.hit_count = 0;
    s_model.model_flags &= ~0x400u;
    s_model.texture_data = (sptr)(s_chr_buf + hdr->texture_data);

    ModelMotion_LoadFile((MotionFile *)(s_chr_buf + hdr->motion_offset), (ModelChannel **)&mem_cur, &s_model, 1);
    remap_texture_table_vram((TextureTableHeader *)s_model.texture_data);
    remap_model_part_packets(&s_model);

    idle_mot = ep->motion_ids[0];
    if (s_model.motion_file == NULL || s_model.motion_file->motion_count == 0) {
        return;
    }
    if (idle_mot >= s_model.motion_file->motion_count) {
        idle_mot = 0;
    }
    ModelMotion_Select(&s_model, (int)idle_mot);
    sync_motion_part_hierarchy(&s_model, (int)idle_mot);

    speed = ep->motion_speeds[0] != 0 ? ep->motion_speeds[0] : 0x100u;
    s_idle_step = (s32)((speed + 1u) / 2u); /* menu runs at 60Hz vs 30Hz gameplay */
    if (s_idle_step < 0x20) {
        s_idle_step = 0x20;
    }

    compute_posed_bbox(&s_model);
    s_yaw = BESTIARY_DEFAULT_YAW;
    s_pitch = BESTIARY_DEFAULT_PITCH;
    s_zoom = BESTIARY_DEFAULT_ZOOM;
    s_tex_dirty = 1;
    s_model_state = PORT_BESTIARY_MODEL_LOADED;
}

static void draw_bestiary_model(f32 fade) {
    f32 neg_center[4] __attribute__((aligned(16)));
    f32 rot_neg[4] __attribute__((aligned(16)));
    f32 cam_dist;
    f32 ws_x;
    f32 cx_virt;
    f32 cy_virt;
    f32 cx_gs;
    f32 cy_gs;
    int sx0, sy0, sx1, sy1;
    u64 preview_scissor;

    if (s_model_state != PORT_BESTIARY_MODEL_LOADED || fade <= 0.02f) {
        return;
    }

    {
        ModelChannel *chan = MODEL_CHANNEL(&s_model);
        MotionData *mot = (MotionData *)((ModelPartLevels *)chan->tables[chan->motion_index] - 1);
        if (mot->frame_count > 1) {
            Motion_StepModel(&s_model, s_idle_step, 0);
        }
    }
    pose_model_local_hierarchy(&s_model);

    sceVu0RotMatrixY(s_rot_matrix, identity_matrix, wrap_pi(s_yaw));
    sceVu0RotMatrixX(s_rot_matrix, s_rot_matrix, s_pitch);
    neg_center[0] = -s_bbox_center[0];
    neg_center[1] = -s_bbox_center[1];
    neg_center[2] = -s_bbox_center[2];
    neg_center[3] = 0.0f;
    sceVu0ApplyMatrix(rot_neg, s_rot_matrix, neg_center);
    cam_dist = s_bbox_radius * 5.6f / s_zoom;
    if (cam_dist < 64.0f) {
        cam_dist = 64.0f;
    }

    memcpy(s_model.model_matrix, s_rot_matrix, sizeof(s_rot_matrix));
    ((f32 *)s_model.model_matrix)[12] = rot_neg[0];
    ((f32 *)s_model.model_matrix)[13] = rot_neg[1];
    ((f32 *)s_model.model_matrix)[14] = rot_neg[2] + cam_dist;
    ((f32 *)s_model.model_matrix)[15] = 1.0f;
    s_model.rotation.x = s_pitch;
    s_model.rotation.y = wrap_pi(s_yaw);
    s_model.rotation.z = 0.0f;
    s_model.colour_red = 128.0f * fade;
    s_model.colour_green = 128.0f * fade;
    s_model.colour_blue = 128.0f * fade;
    s_model.alpha = 128.0f;

    ws_x = port_widescreen() ? 0.75f : 1.0f;
    cx_virt = PORT_BESTIARY_PREVIEW_X0 + PORT_BESTIARY_PREVIEW_W * 0.5f;
    cy_virt = PORT_BESTIARY_PREVIEW_Y0 + PORT_BESTIARY_PREVIEW_H * 0.5f;
    cx_gs = 2048.0f + (cx_virt - 320.0f) * ws_x;
    cy_gs = 2048.0f + (cy_virt - 224.0f) * 0.5f;
    sceVu0ViewScreenMatrix(s_proj_matrix, 512.0f, ws_x, 0.5f, cx_gs, cy_gs, 0.0f, 16777215.0f, 1.0f, 65536.0f);

    sx0 = (int)floorf(320.0f + (PORT_BESTIARY_PREVIEW_X0 - 320.0f) * ws_x + 0.5f);
    sx1 = (int)floorf(320.0f + (PORT_BESTIARY_PREVIEW_X0 + PORT_BESTIARY_PREVIEW_W - 320.0f) * ws_x + 0.5f) - 1;
    sy0 = (int)floorf(PORT_BESTIARY_PREVIEW_Y0 * 0.5f + 0.5f);
    sy1 = (int)floorf((PORT_BESTIARY_PREVIEW_Y0 + PORT_BESTIARY_PREVIEW_H) * 0.5f + 0.5f) - 1;
    if (sx0 < 0) sx0 = 0;
    if (sx1 > 639) sx1 = 639;
    if (sy0 < 0) sy0 = 0;
    if (sy1 > 223) sy1 = 223;
    preview_scissor = ((u64)sx0) | ((u64)sx1 << 16) | ((u64)sy0 << 32) | ((u64)sy1 << 48);

    Packet_BeginCustom(s_pkt_buf, (int)sizeof(s_pkt_buf));
    if (s_tex_dirty) {
        TextureTable_QueueEnabled((TextureTableHeader *)s_model.texture_data, 0);
        GsDraw_QueueTexFlush();
        s_tex_dirty = 0;
    }
    GsDraw_QueueVu1Matrix(s_proj_matrix);
    Packet_BeginGsRegisters();
    if (port_widescreen()) {
        Packet_AddGsRegister(PORT_GS_REG_WIDESCREEN, PORT_WIDESCREEN_3D);
    }
    Packet_AddGsRegister(GS_REG_ZBUF_1, 0x8CLL);
    Packet_AddGsRegister(GS_REG_ZBUF_2, 0x8CLL);
    Packet_AddGsRegister(GS_REG_TEST_1, 0x5000DLL);
    Packet_AddGsRegister(GS_REG_TEST_2, 0x5000DLL);
    Packet_AddGsRegister(GS_REG_ALPHA_1, 0x44LL);
    Packet_AddGsRegister(GS_REG_ALPHA_2, 0x09LL);
    Packet_AddGsRegister(GS_REG_SCISSOR_1, (s64)preview_scissor);
    Packet_AddGsRegister(GS_REG_SCISSOR_2, (s64)preview_scissor);
    Packet_EndGsRegisters();

    Model_DrawSkinned(&s_model);

    Packet_BeginGsRegisters();
    Packet_AddGsRegister(GS_REG_SCISSOR_1, 0x00DF0000027F0000LL);
    Packet_AddGsRegister(GS_REG_SCISSOR_2, 0x00DF0000027F0000LL);
    Packet_AddGsRegister(GS_REG_ZBUF_1, 0x8CLL);
    Packet_AddGsRegister(GS_REG_ZBUF_2, 0x8CLL);
    Packet_AddGsRegister(GS_REG_TEST_1, 0x70000LL);
    Packet_AddGsRegister(GS_REG_TEST_2, 0x70000LL);
    Packet_AddGsRegister(GS_REG_ALPHA_1, 0x44LL);
    Packet_AddGsRegister(GS_REG_ALPHA_2, 0x44LL);
    Packet_EndGsRegisters();
    Packet_FlushCustom();
}

static void refresh_view_state(f32 fade) {
    int discovered = 0;
    int i;

    s_view_state.open = s_open;
    s_view_state.vblank = port_vblank_count();
    s_view_state.fade_alpha = fade;
    s_view_state.total_count = BESTIARY_COUNT;
    s_view_state.selected_index = s_selected_index;
    s_view_state.scroll_top = s_scroll_top;
    s_view_state.hover_row = s_hover_row;
    s_view_state.model_state = s_model_state;
    s_view_state.widescreen = port_widescreen();
    s_view_state.yaw = wrap_pi(s_yaw);
    s_view_state.pitch = s_pitch;
    s_view_state.zoom = s_zoom;
    s_view_state.dragging = s_dragging;

    for (i = 0; i < BESTIARY_COUNT; i++) {
        PortBestiaryEntryInfo *dst = &s_view_state.entries[i];
        int pid = k_bestiary_ids[i];
        int disc = s_kill_counts[i] > 0;
        const char *name = Automap_CreatureName(pid);

        dst->params_id = pid;
        dst->discovered = disc;
        dst->kill_count = s_kill_counts[i];
        if (disc) {
            discovered++;
            if (name != NULL && name[0] != '\0') {
                snprintf(dst->name, sizeof(dst->name), "%s", name);
            } else {
                snprintf(dst->name, sizeof(dst->name), "Creature #%d", pid);
            }
            if (entity_params != NULL) {
                const EntityParams *ep = (const EntityParams *)(entity_params + pid * (int)sizeof(EntityParams));
                const s16 *res = &ep->resist_slash;
                int r;
                dst->max_hp = (int)ep->hit_points;
                dst->exp_reward = (int)ep->experience_reward;
                dst->gold_reward = (int)ep->gold;
                for (r = 0; r < 9; r++) {
                    dst->resists[r] = res[r];
                }
            } else {
                dst->max_hp = 0;
                dst->exp_reward = 0;
                dst->gold_reward = 0;
                memset(dst->resists, 0, sizeof(dst->resists));
            }
        } else {
            snprintf(dst->name, sizeof(dst->name), "???");
            dst->max_hp = 0;
            dst->exp_reward = 0;
            dst->gold_reward = 0;
            memset(dst->resists, 0, sizeof(dst->resists));
        }
    }
    s_view_state.discovered_count = discovered;
}

static void clamp_scroll_to_selection(void) {
    int max_top = BESTIARY_COUNT - PORT_BESTIARY_VISIBLE_ROWS;

    if (s_selected_index < s_scroll_top) {
        s_scroll_top = s_selected_index;
    } else if (s_selected_index >= s_scroll_top + PORT_BESTIARY_VISIBLE_ROWS) {
        s_scroll_top = s_selected_index - PORT_BESTIARY_VISIBLE_ROWS + 1;
    }
    if (s_scroll_top < 0) {
        s_scroll_top = 0;
    } else if (s_scroll_top > max_top) {
        s_scroll_top = max_top;
    }
}

typedef struct {
    int x0;
    int x1;
    int base_y;
} BannerLetterRun;

static void unswizzle_clut256(const u8 *raw_clut, u8 out_clut[256][4]) {
    int base;
    int j;

    for (base = 0; base < 256; base += 32) {
        for (j = 0; j < 8; j++) {
            memcpy(out_clut[base + j], raw_clut + (base + j) * 4, 4);
            memcpy(out_clut[base + 8 + j], raw_clut + (base + 16 + j) * 4, 4);
            memcpy(out_clut[base + 16 + j], raw_clut + (base + 8 + j) * 4, 4);
            memcpy(out_clut[base + 24 + j], raw_clut + (base + 24 + j) * 4, 4);
        }
    }
}

static int detect_letter_runs(const u8 *src_rgba, const u8 *bg_rgba, BannerLetterRun *runs, int max_runs) {
    int n = 0;
    int in_run = 0;
    int start_x = 0;
    int cur_base = 0;
    int x;
    int y;

    for (x = 0; x < 256; x++) {
        int max_rg = 0;
        int col_base = -1;

        for (y = 14; y <= 51; y++) {
            int p = (y * 256 + x) * 4;
            int diff = ((int)src_rgba[p + 0] - (int)bg_rgba[p + 0]) + ((int)src_rgba[p + 1] - (int)bg_rgba[p + 1]);
            if (diff > max_rg) {
                max_rg = diff;
            }
            if (diff > 110) {
                col_base = y;
            }
        }
        if (max_rg > 110) {
            if (!in_run) {
                in_run = 1;
                start_x = x;
                cur_base = col_base;
            } else if (col_base > cur_base) {
                cur_base = col_base;
            }
        } else if (in_run) {
            if (n < max_runs) {
                runs[n].x0 = start_x;
                runs[n].x1 = x - 1;
                runs[n].base_y = cur_base;
                n++;
            }
            in_run = 0;
        }
    }
    if (in_run && n < max_runs) {
        runs[n].x0 = start_x;
        runs[n].x1 = 255;
        runs[n].base_y = cur_base;
        n++;
    }
    return n;
}

static int clamp_int(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void Bestiary_PatchMenuBannerTexture(void *menu_file) {
    static const u32 k_pool_tbps[8] = {
        8832u, 9792u, 9856u, 9920u, 10048u, 11072u, 11136u, 10240u,
    };
    TextureTableHeader *table = (TextureTableHeader *)menu_file;
    TextureTableEntry *entries;
    TextureHeader *blocks[40];
    u32 block_tbps[40];
    int block_count = 0;
    TextureHeader *dst = NULL;
    TextureHeader *src_bright = NULL;
    TextureHeader *src_diary = NULL;
    TextureHeader *src_system = NULL;
    TextureHeader *pool[8];
    u8 pool_cluts[8][256][4];
    int pool_count = 0;
    u8 *bg_rgba = NULL;
    u8 *out_rgba = NULL;
    u8 *bright_rgba = NULL;
    u8 *diary_rgba = NULL;
    u8 *system_rgba = NULL;
    u8 tmp_clut[256][4];
    u8 dst_clut[256][4];
    BannerLetterRun bright_runs[16];
    BannerLetterRun sys_runs[16];
    BannerLetterRun diary_runs[16];
    int n_bright, n_sys, n_diary;
    u32 i;
    int k, p;

    if (table == NULL || table->entry_count == 0u || table->entry_count > 128u) {
        return;
    }
    entries = (TextureTableEntry *)(table + 1);
    for (i = 0; i < table->entry_count && block_count < 40; i++) {
        TextureHeader *th = (TextureHeader *)((u8 *)menu_file + entries[i].offset);
        u32 psm = (u32)((th->tex0 >> 20) & 0x3Fu);
        u32 tw = (u32)((th->tex0 >> 26) & 0xFu);
        u32 th_log2 = (u32)((th->tex0 >> 30) & 0xFu);
        u32 tbp = (u32)(th->tex0 & 0x3FFFu);

        if (psm == 0x13u && tw == 8u && th_log2 == 6u && th->image_size == 0x4000) {
            blocks[block_count] = th;
            block_tbps[block_count] = tbp;
            block_count++;
            if (tbp == 9856u) {
                dst = th;
            } else if (tbp == 8768u) {
                src_bright = th;
            } else if (tbp == 9792u) {
                src_diary = th;
            } else if (tbp == 9920u) {
                src_system = th;
            }
        }
    }
    if (dst == NULL || src_bright == NULL || src_diary == NULL || src_system == NULL) {
        return;
    }

    for (k = 0; k < 8; k++) {
        for (p = 0; p < block_count; p++) {
            if (block_tbps[p] == k_pool_tbps[k]) {
                const u8 *raw_clut = (const u8 *)blocks[p] + sizeof(TextureHeader) + blocks[p]->image_size;
                pool[pool_count] = blocks[p];
                unswizzle_clut256(raw_clut, pool_cluts[pool_count]);
                pool_count++;
                break;
            }
        }
    }
    if (pool_count < 4) {
        return;
    }

    bg_rgba = (u8 *)malloc(256u * 64u * 4u);
    out_rgba = (u8 *)malloc(256u * 64u * 4u);
    bright_rgba = (u8 *)malloc(256u * 64u * 4u);
    diary_rgba = (u8 *)malloc(256u * 64u * 4u);
    system_rgba = (u8 *)malloc(256u * 64u * 4u);
    if (bg_rgba == NULL || out_rgba == NULL || bright_rgba == NULL || diary_rgba == NULL || system_rgba == NULL) {
        free(bg_rgba);
        free(out_rgba);
        free(bright_rgba);
        free(diary_rgba);
        free(system_rgba);
        return;
    }

    for (p = 0; p < 256 * 64; p++) {
        u8 samples[8][4];
        int keys[8];
        int a, b;

        for (a = 0; a < pool_count; a++) {
            const u8 *pix = (const u8 *)pool[a] + sizeof(TextureHeader);
            const u8 *c = pool_cluts[a][pix[p]];
            memcpy(samples[a], c, 4);
            keys[a] = (int)c[0] + (int)c[1] + (int)c[2] + 2 * (int)c[3];
        }
        for (a = 1; a < pool_count; a++) {
            u8 sc[4];
            int sk = keys[a];
            memcpy(sc, samples[a], 4);
            b = a - 1;
            while (b >= 0 && keys[b] > sk) {
                keys[b + 1] = keys[b];
                memcpy(samples[b + 1], samples[b], 4);
                b--;
            }
            keys[b + 1] = sk;
            memcpy(samples[b + 1], sc, 4);
        }
        memcpy(&bg_rgba[p * 4], samples[1], 4);
    }

    unswizzle_clut256((const u8 *)src_bright + sizeof(TextureHeader) + src_bright->image_size, tmp_clut);
    for (p = 0; p < 256 * 64; p++) {
        u8 idx = ((const u8 *)src_bright + sizeof(TextureHeader))[p];
        memcpy(&bright_rgba[p * 4], tmp_clut[idx], 4);
    }
    unswizzle_clut256((const u8 *)src_diary + sizeof(TextureHeader) + src_diary->image_size, tmp_clut);
    for (p = 0; p < 256 * 64; p++) {
        u8 idx = ((const u8 *)src_diary + sizeof(TextureHeader))[p];
        memcpy(&diary_rgba[p * 4], tmp_clut[idx], 4);
    }
    unswizzle_clut256((const u8 *)src_system + sizeof(TextureHeader) + src_system->image_size, tmp_clut);
    for (p = 0; p < 256 * 64; p++) {
        u8 idx = ((const u8 *)src_system + sizeof(TextureHeader))[p];
        memcpy(&system_rgba[p * 4], tmp_clut[idx], 4);
    }
    unswizzle_clut256((const u8 *)dst + sizeof(TextureHeader) + dst->image_size, dst_clut);

    n_bright = detect_letter_runs(bright_rgba, bg_rgba, bright_runs, 16);
    n_sys = detect_letter_runs(system_rgba, bg_rgba, sys_runs, 16);
    n_diary = detect_letter_runs(diary_rgba, bg_rgba, diary_runs, 16);
    if (n_bright >= 9 && n_sys >= 6 && n_diary >= 5) {
        struct {
            const u8 *src;
            int x0;
            int x1;
            int dy;
        } strips[5];
        int gap = 2;
        int total_w = 0;
        int cur_x;
        int s;

        strips[0].src = bright_rgba;
        strips[0].x0 = bright_runs[0].x0;
        strips[0].x1 = bright_runs[0].x1;
        strips[0].dy = sys_runs[4].base_y - bright_runs[0].base_y;

        strips[1].src = system_rgba;
        strips[1].x0 = sys_runs[4].x0;
        strips[1].x1 = sys_runs[4].x1;
        strips[1].dy = 0;

        strips[2].src = system_rgba;
        strips[2].x0 = sys_runs[2].x0;
        strips[2].x1 = sys_runs[2].x1;
        strips[2].dy = sys_runs[4].base_y - sys_runs[2].base_y;

        strips[3].src = system_rgba;
        strips[3].x0 = sys_runs[3].x0;
        strips[3].x1 = sys_runs[3].x1;
        strips[3].dy = sys_runs[4].base_y - sys_runs[3].base_y;

        strips[4].src = diary_rgba;
        strips[4].x0 = diary_runs[1].x0;
        strips[4].x1 = diary_runs[4].x1;
        strips[4].dy = sys_runs[4].base_y - diary_runs[2].base_y;

        for (s = 0; s < 5; s++) {
            total_w += (strips[s].x1 - strips[s].x0 + 1);
        }
        total_w += gap * 4;
        cur_x = (256 - total_w) / 2;

        memcpy(out_rgba, bg_rgba, 256u * 64u * 4u);
        for (s = 0; s < 5; s++) {
            int sx;
            int y;

            for (sx = strips[s].x0 - 1; sx <= strips[s].x1 + 1; sx++) {
                int dx = cur_x + (sx - strips[s].x0);
                if (sx < 0 || sx >= 256 || dx < 0 || dx >= 256) {
                    continue;
                }
                for (y = 16; y <= 50; y++) {
                    int dy = y + strips[s].dy;
                    int sp, dp;
                    const u8 *sc, *bs;
                    u8 *bd;
                    int pos_diff, denom, tot_diff;

                    if (dy < 0 || dy >= 64) {
                        continue;
                    }
                    sp = (y * 256 + sx) * 4;
                    dp = (dy * 256 + dx) * 4;
                    sc = &strips[s].src[sp];
                    bs = &bg_rgba[sp];
                    bd = &out_rgba[dp];

                    pos_diff = ((int)sc[0] - (int)bs[0]) + ((int)sc[1] - (int)bs[1]);
                    denom = (255 - (int)bs[0]) + (255 - (int)bs[1]);
                    tot_diff = pos_diff + ((int)sc[2] - (int)bs[2]);

                    if (pos_diff > 18 && denom > 1) {
                        f32 f = (f32)pos_diff / (f32)denom;
                        int c, a_blend;
                        if (f < 0.0f) f = 0.0f;
                        if (f > 1.0f) f = 1.0f;
                        for (c = 0; c < 3; c++) {
                            int v = (int)lrintf((f32)bd[c] + (f32)(255 - (int)bd[c]) * f);
                            bd[c] = (u8)clamp_int(v, 0, 255);
                        }
                        a_blend = (int)lrintf((f32)bd[3] * (1.0f - f) + (f32)sc[3] * f);
                        if (a_blend < (int)bd[3]) {
                            a_blend = (int)bd[3];
                        }
                        bd[3] = (u8)clamp_int(a_blend, 0, 128);
                    } else if (tot_diff < -24) {
                        int c;
                        for (c = 0; c < 3; c++) {
                            bd[c] = (u8)clamp_int((int)bd[c] + ((int)sc[c] - (int)bs[c]), 0, 255);
                        }
                        bd[3] = (u8)clamp_int((int)bd[3] + ((int)sc[3] - (int)bs[3]), 0, 128);
                    }
                }
            }
            cur_x += (strips[s].x1 - strips[s].x0 + 1) + gap;
        }

        {
            u8 *dst_pix = (u8 *)dst + sizeof(TextureHeader);
            for (p = 0; p < 256 * 64; p++) {
                const u8 *px = &out_rgba[p * 4];
                int best_idx = 0;
                int best_err = 0x7FFFFFFF;
                int c;

                for (c = 0; c < 256; c++) {
                    int dr = (int)px[0] - (int)dst_clut[c][0];
                    int dg = (int)px[1] - (int)dst_clut[c][1];
                    int db = (int)px[2] - (int)dst_clut[c][2];
                    int da = (int)px[3] - (int)dst_clut[c][3];
                    int err = dr * dr + dg * dg + db * db + 4 * da * da;
                    if (err < best_err) {
                        best_err = err;
                        best_idx = c;
                        if (err == 0) {
                            break;
                        }
                    }
                }
                dst_pix[p] = (u8)best_idx;
            }
        }
    }

    free(bg_rgba);
    free(out_rgba);
    free(bright_rgba);
    free(diary_rgba);
    free(system_rgba);
}

void Bestiary_Init(void) {
    ensure_initialized();
}

int Bestiary_ResolveParamsId(const void *params_ptr, int fallback_id) {
    if (params_ptr != NULL && entity_params != NULL && (const char *)params_ptr >= entity_params) {
        sptr off = (const char *)params_ptr - entity_params;
        if (off >= 0 && (off % (sptr)sizeof(EntityParams)) == 0) {
            return (int)(off / (sptr)sizeof(EntityParams));
        }
    }
    return fallback_id;
}

void Bestiary_RecordKillFromHit(const void *entity_key, int params_id) {
    int idx;
    u32 slot;
    u32 i;

    ensure_initialized();
    idx = find_catalog_index(params_id);
    if (idx < 0) {
        return;
    }
    s_kill_counts[idx]++;
    if (entity_key != NULL) {
        for (i = 0; i < 64u; i++) {
            if (s_hit_kills[i].used && s_hit_kills[i].entity == entity_key) {
                s_hit_kills[i].params_id = params_id;
                s_hit_kills[i].frame = frame_counter;
                return;
            }
        }
        slot = s_hit_kill_next++ & 63u;
        s_hit_kills[slot].entity = entity_key;
        s_hit_kills[slot].params_id = params_id;
        s_hit_kills[slot].frame = frame_counter;
        s_hit_kills[slot].used = 1;
    }
}

void Bestiary_RecordKillFromDeathEvent(const void *entity_key, int params_id) {
    int idx;
    u32 i;

    ensure_initialized();
    idx = find_catalog_index(params_id);
    if (idx < 0) {
        return;
    }
    if (entity_key != NULL) {
        for (i = 0; i < 64u; i++) {
            if (s_hit_kills[i].used &&
                s_hit_kills[i].entity == entity_key &&
                s_hit_kills[i].params_id == params_id &&
                (u32)(frame_counter - s_hit_kills[i].frame) < 1800u) {
                s_hit_kills[i].used = 0;
                return;
            }
        }
    }
    s_kill_counts[idx]++;
}

static void encode_ascii_halfwidth(const char *str, u16 *out, int cap) {
    int i = 0;

    if (out == NULL || cap <= 0) {
        return;
    }
    if (str != NULL) {
        while (str[i] != '\0' && i + 1 < cap) {
            unsigned char c = (unsigned char)str[i];
            if (c < 0x20u || c > 0x7Eu) {
                c = ' ';
            }
            out[i] = (u16)(0x0800u | (u32)(c - 0x20u));
            i++;
        }
    }
    out[i] = 0xFFFFu;
}

static GsPackedWord make_menu_pen(int x, int y_frame) {
    GsPackedWord w;
    u16 gx = (u16)((1728 + x) << 4);
    u16 gy = (u16)((1936 + (y_frame / 2)) << 4);

    w.raw = 0x000A875000000000ULL | ((u64)gy << 16) | (u64)gx;
    return w;
}

static void draw_menu_ascii(int x, int y_frame, u64 glyph_sz_raw, ColorBytes col, const char *str) {
    u16 text_buf[96];
    GsPackedWord sz;

    if (str == NULL || str[0] == '\0') {
        return;
    }
    sz.raw = glyph_sz_raw;
    MenuText_SetGlyphSize(sz);
    MenuText_SetColor(col);
    MenuText_SetPen(make_menu_pen(x, y_frame));
    encode_ascii_halfwidth(str, text_buf, (int)(sizeof(text_buf) / sizeof(text_buf[0])));
    MenuText_DrawLine(text_buf, 64);
}

static int pack_affinity_lines(char tokens[][20], int count, int max_chars, char lines[3][64]) {
    int line_count = 0;
    int cur_len = 0;
    int i;

    if (count <= 0) {
        snprintf(lines[0], 64, "None");
        return 1;
    }
    lines[0][0] = '\0';
    line_count = 1;
    for (i = 0; i < count; i++) {
        int tlen = (int)strlen(tokens[i]);
        int need = (cur_len > 0 ? 2 : 0) + tlen;

        if (cur_len > 0 && cur_len + need > max_chars && line_count < 3) {
            line_count++;
            cur_len = 0;
            lines[line_count - 1][0] = '\0';
            need = tlen;
        }
        if (cur_len + need < 64) {
            if (cur_len > 0) {
                memcpy(lines[line_count - 1] + cur_len, "  ", 2);
                cur_len += 2;
            }
            memcpy(lines[line_count - 1] + cur_len, tokens[i], (size_t)tlen);
            cur_len += tlen;
            lines[line_count - 1][cur_len] = '\0';
        }
    }
    return line_count;
}

static f32 pulse_bar_alpha(f32 value) {
    f32 step = 16.0f / 60.0f;

    if (s_bar_pulse_falling == 0) {
        value += step;
        if (value > 32.0f) {
            value = 32.0f;
            s_bar_pulse_falling = 1;
        }
    } else {
        value -= step;
        if (value < 16.0f) {
            value = 16.0f;
            s_bar_pulse_falling = 0;
        }
    }
    return value;
}

static void draw_item_part(const SpritePacket *part, int param, f32 fade) {
    int alpha = (int)((f32)part->alpha * fade + 0.5f);
    if (alpha < 0) alpha = 0;
    if (alpha > 128) alpha = 128;
    Menu_SetBlendMode(part->blend_mode);
    MenuSprite_Draw((sptr)part, (int)part->handler_index + 1000, param, alpha);
    Menu_SetBlendMode(0);
}

void Bestiary_Open(void) {
    int i;

    ensure_initialized();
    if (s_selected_index < 0 || s_selected_index >= BESTIARY_COUNT || s_kill_counts[s_selected_index] == 0) {
        for (i = 0; i < BESTIARY_COUNT; i++) {
            if (s_kill_counts[i] > 0) {
                s_selected_index = i;
                break;
            }
        }
    }
    s_open = 1;
    s_menu_state = 0;
    s_bar_pulse_falling = 0;
    s_hover_row = -1;
    s_dragging = 0;
    s_pending_select = -1;
    s_pending_close = 0;
    s_pending_list_wheel = 0.0f;
    s_pending_zoom_wheel = 0.0f;
    s_loaded_params_id = -1;
    s_model_state = PORT_BESTIARY_MODEL_NONE;
    screen_part_alphas[255] = 0.0f;
    screen_part_alphas[253] = 0.0f;
    load_selected_model(1);
    clamp_scroll_to_selection();
    refresh_view_state(0.0f);
}

void Bestiary_Close(void) {
    s_open = 0;
    s_menu_state = 0;
    s_dragging = 0;
    s_hover_row = -1;
    s_loaded_params_id = -1;
    s_model_state = PORT_BESTIARY_MODEL_NONE;
    s_view_state.open = 0;
    ModelTexture_ResetSlots();
}

int Bestiary_IsOpen(void) {
    return s_open != 0 && s_menu_state == 1;
}

void Bestiary_UpdateMenu(void *context) {
    f32 fade;
    int prev_selected;
    int i;
    (void)context;

    ensure_initialized();
    if (!s_open) {
        Bestiary_Open();
    }
    prev_selected = s_selected_index;

    /* Apply wheel requests queued by SDL event handler */
    if (s_pending_zoom_wheel != 0.0f) {
        f32 dz = s_pending_zoom_wheel;
        s_pending_zoom_wheel = 0.0f;
        if (s_menu_state == 1 && menu_input_enabled != 0) {
            s_zoom += dz * 0.10f;
            if (s_zoom < 0.65f) s_zoom = 0.65f;
            if (s_zoom > 1.75f) s_zoom = 1.75f;
        }
    }
    if (s_pending_list_wheel != 0.0f) {
        int step = (s_pending_list_wheel > 0.0f) ? -3 : 3;
        int max_top = BESTIARY_COUNT - PORT_BESTIARY_VISIBLE_ROWS;
        s_pending_list_wheel = 0.0f;
        if (s_menu_state == 1 && menu_input_enabled != 0) {
            s_scroll_top += step;
            if (s_scroll_top < 0) s_scroll_top = 0;
            if (s_scroll_top > max_top) s_scroll_top = max_top;
            if (s_selected_index < s_scroll_top) {
                s_selected_index = s_scroll_top;
                Sound_PlayMenu(1);
            } else if (s_selected_index >= s_scroll_top + PORT_BESTIARY_VISIBLE_ROWS) {
                s_selected_index = s_scroll_top + PORT_BESTIARY_VISIBLE_ROWS - 1;
                Sound_PlayMenu(1);
            }
        }
    }

    if (s_pending_select >= 0) {
        int req = s_pending_select;
        s_pending_select = -1;
        if (s_menu_state == 1 && menu_input_enabled != 0 && req < BESTIARY_COUNT && req != s_selected_index) {
            s_selected_index = req;
            Sound_PlayMenu(1);
            clamp_scroll_to_selection();
        }
    }
    if (s_pending_close != 0) {
        s_pending_close = 0;
        if (s_menu_state == 1 && menu_input_enabled != 0) {
            s_menu_state = 2;
            menu_input_enabled = 0;
            Sound_PlayMenu(2);
        }
    }

    if (s_menu_state == 1 && menu_input_enabled != 0) {
        PadReport *rep = Pad_GetReport(0, 0);
        u16 held = (rep != NULL) ? rep->held : menu_buttons;

        if (menu_buttons & PAD_UP) {
            s_selected_index = (s_selected_index + BESTIARY_COUNT - 1) % BESTIARY_COUNT;
            Sound_PlayMenu(1);
            clamp_scroll_to_selection();
        } else if (menu_buttons & PAD_DOWN) {
            s_selected_index = (s_selected_index + 1) % BESTIARY_COUNT;
            Sound_PlayMenu(1);
            clamp_scroll_to_selection();
        } else if (menu_buttons & PAD_L2) {
            s_selected_index -= PORT_BESTIARY_VISIBLE_ROWS;
            if (s_selected_index < 0) s_selected_index = 0;
            Sound_PlayMenu(1);
            clamp_scroll_to_selection();
        } else if (menu_buttons & PAD_R2) {
            s_selected_index += PORT_BESTIARY_VISIBLE_ROWS;
            if (s_selected_index >= BESTIARY_COUNT) s_selected_index = BESTIARY_COUNT - 1;
            Sound_PlayMenu(1);
            clamp_scroll_to_selection();
        } else if (menu_buttons & PAD_CIRCLE) {
            s_menu_state = 2;
            menu_input_enabled = 0;
            Sound_PlayMenu(2);
        } else if (menu_buttons & (PAD_SQUARE | PAD_TRIANGLE)) {
            s_yaw = BESTIARY_DEFAULT_YAW;
            s_pitch = BESTIARY_DEFAULT_PITCH;
            s_zoom = BESTIARY_DEFAULT_ZOOM;
        }

        if (held & (PAD_LEFT | PAD_L1)) {
            s_yaw = wrap_pi(s_yaw - 0.045f);
        }
        if (held & (PAD_RIGHT | PAD_R1)) {
            s_yaw = wrap_pi(s_yaw + 0.045f);
        }
        if (rep != NULL && rep->status == 0 && (rep->right_stick_x != 0 || rep->right_stick_y != 0)) {
            int dx = (int)rep->right_stick_x - 0x80;
            int dy = (int)rep->right_stick_y - 0x80;
            if (dx < -16 || dx > 16) {
                s_yaw = wrap_pi(s_yaw + (f32)dx / 127.0f * 0.055f);
            }
            if (dy < -16 || dy > 16) {
                s_pitch += (f32)dy / 127.0f * 0.040f;
            }
        }
        if (s_pitch < -1.05f) s_pitch = -1.05f;
        if (s_pitch >  1.05f) s_pitch =  1.05f;
    }

    if (s_selected_index != prev_selected || s_loaded_params_id != k_bestiary_ids[s_selected_index]) {
        load_selected_model(0);
    }

    if (s_menu_state == 0) {
        screen_part_alphas[255] += 12.8f;
        if (screen_part_alphas[255] > 128.0f) {
            screen_part_alphas[255] = 128.0f;
        }
        screen_part_alphas[253] += 1.6f;
        if (screen_part_alphas[253] > 16.0f) {
            screen_part_alphas[253] = 16.0f;
        }
        if (screen_part_alphas[255] >= 128.0f) {
            s_menu_state = 1;
            menu_input_enabled = 1;
        }
    } else if (s_menu_state == 1) {
        screen_part_alphas[253] = pulse_bar_alpha(screen_part_alphas[253]);
    } else if (s_menu_state == 2) {
        screen_part_alphas[255] -= 12.8f;
        if (screen_part_alphas[255] < 0.0f) {
            screen_part_alphas[255] = 0.0f;
        }
        screen_part_alphas[253] -= 1.6f;
        if (screen_part_alphas[253] < 0.0f) {
            screen_part_alphas[253] = 0.0f;
        }
        if (screen_part_alphas[255] <= 0.0f) {
            Bestiary_Close();
            PortMenu_ReturnToMain();
            return;
        }
    }

    fade = screen_part_alphas[255] / 128.0f;
    if (fade < 0.0f) fade = 0.0f;
    if (fade > 1.0f) fade = 1.0f;
    menu_draw_color.red = 0x80;
    menu_draw_color.green = 0x80;
    menu_draw_color.blue = 0x80;
    menu_draw_color.alpha = (u8)screen_part_alphas[255];

    if (item_parts != NULL && item_part_count >= 24u) {
        SpritePacket right_box = item_parts[1];
        SpritePacket title_banner = item_parts[15];
        u32 p;

        right_box.xyz1.Y = item_parts[2].xyz1.Y;
        if (main_parts != NULL) {
            for (p = 0; p < main_part_count; p++) {
                if (main_parts[p].handler_index == 1 && main_parts[p].slot == 5) {
                    ((TexturedRectDef *)&title_banner)->tex0 = ((const TexturedRectDef *)&main_parts[p])->tex0;
                    break;
                }
            }
        }

        draw_item_part(&item_parts[0], 0, fade);
        draw_item_part(&right_box, 0, fade);
        draw_item_part(&item_parts[2], 0, fade);
        draw_item_part(&item_parts[11], 0, fade);
        draw_item_part(&item_parts[13], 0, fade);
        draw_item_part(&item_parts[14], 0, fade);
        draw_item_part(&title_banner, 0, fade);
        for (i = 16; i <= 23; i++) {
            draw_item_part(&item_parts[i], 0, fade);
        }
    }

    {
        int vis_row = s_selected_index - s_scroll_top;
        if (vis_row >= 0 && vis_row < PORT_BESTIARY_VISIBLE_ROWS) {
            GsPackedWord corner;
            MenuCursorBar bar;

            memset(&bar, 0, sizeof(bar));
            corner.raw = 0x0A0F42407C306FE0ULL;
            bar.first.f.lo16 = corner.f.lo16;
            bar.first.f.mid16 = (u16)(corner.f.mid16 + vis_row * 0xB0);
            bar.first.f.mid24 = corner.f.mid24;
            bar.red = 0xFF;
            bar.green = 0xFF;
            bar.blue = 0x78;
            bar.second.f.lo16 = (u16)(bar.first.f.lo16 + 0x1240);
            bar.second.f.mid16 = (u16)(bar.first.f.mid16 + 0xB0);
            bar.second.f.mid24 = bar.first.f.mid24;
            bar.alpha = (s32)screen_part_alphas[253];
            MenuDraw_Bar(&bar);
        }
    }

    {
        GsPackedWord word;
        GsPackedWord num_word;
        GsPackedWord glyph_sz;
        ColorBytes col_num;
        u16 text_buf[96];

        word.raw = 0x0A0AAE607C3072C0ULL;     /* x = 108 */
        num_word.raw = 0x0A0AAE607C307050ULL; /* x = 69  */
        col_num = menu_draw_color;
        col_num.red = 0x62;
        col_num.green = 0x64;
        col_num.blue = 0x6A;
        for (i = 0; i < PORT_BESTIARY_VISIBLE_ROWS; i++) {
            int idx = s_scroll_top + i;
            char num_buf[8];
            char name_fallback[64];
            const char *label;
            size_t len;

            if (idx < 0 || idx >= BESTIARY_COUNT) {
                break;
            }
            snprintf(num_buf, sizeof(num_buf), "%03d.", idx + 1);
            glyph_sz.raw = 0x0000000000B00100ULL;
            MenuText_SetColor(col_num);
            MenuText_SetGlyphSize(glyph_sz);
            MenuText_SetPen(num_word);
            encode_ascii_halfwidth(num_buf, text_buf, (int)(sizeof(text_buf) / sizeof(text_buf[0])));
            MenuText_DrawLine(text_buf, 8);

            if (s_kill_counts[idx] > 0) {
                label = Automap_CreatureName(k_bestiary_ids[idx]);
                if (label == NULL || label[0] == '\0') {
                    snprintf(name_fallback, sizeof(name_fallback), "Creature #%d", k_bestiary_ids[idx]);
                    label = name_fallback;
                }
            } else {
                label = "?";
            }
            len = strlen(label);
            if (len > 28u) {
                glyph_sz.raw = 0x0000000000B000F0ULL;
            } else if (len > 24u) {
                glyph_sz.raw = 0x0000000000B00110ULL;
            } else {
                glyph_sz.raw = 0x0000000000B00140ULL;
            }
            MenuText_SetColor(menu_draw_color);
            MenuText_SetGlyphSize(glyph_sz);
            MenuText_SetPen(word);
            encode_ascii_halfwidth(label, text_buf, (int)(sizeof(text_buf) / sizeof(text_buf[0])));
            MenuText_DrawLine(text_buf, 36);
            word.f.mid16 = (u16)(word.f.mid16 + 0xB0);
            word.f.lo16 = 0x72C0;
            num_word.f.mid16 = (u16)(num_word.f.mid16 + 0xB0);
            num_word.f.lo16 = 0x7050;
        }

        if (s_selected_index >= 0 && s_selected_index < BESTIARY_COUNT && s_kill_counts[s_selected_index] == 0) {
            GsPackedWord qword;
            GsPackedWord qsz;
            ColorBytes qcol = menu_draw_color;

            qcol.red = 0x58;
            qcol.green = 0x58;
            qcol.blue = 0x62;
            qword.raw = 0x000A87507DF08B30ULL;
            qsz.raw = 0x0000000000E001C0ULL;
            MenuText_SetColor(qcol);
            MenuText_SetGlyphSize(qsz);
            MenuText_SetPen(qword);
            encode_ascii_halfwidth("?", text_buf, (int)(sizeof(text_buf) / sizeof(text_buf[0])));
            MenuText_DrawLine(text_buf, 4);
        }

        glyph_sz.raw = 0x0000000000B00140ULL;
        MenuText_SetGlyphSize(glyph_sz);
        MenuText_SetColor(menu_draw_color);
        if (s_selected_index >= 0 && s_selected_index < BESTIARY_COUNT && s_kill_counts[s_selected_index] == 0) {
            GsPackedWord desc_word;
            desc_word.raw = 0x000A875083207080ULL;
            MenuText_SetPen(desc_word);
            encode_ascii_halfwidth("Defeat this creature to record it in the Bestiary.", text_buf,
                                   (int)(sizeof(text_buf) / sizeof(text_buf[0])));
            MenuText_DrawLine(text_buf, 60);
        } else if (s_selected_index >= 0 && s_selected_index < BESTIARY_COUNT) {
            static const char *const k_dmg_names[9] = {
                "Slash", "Blunt", "Stab", "Fire", "Earth", "Wind", "Water", "Light", "Dark",
            };
            int pid = k_bestiary_ids[s_selected_index];
            int max_hp = 0;
            int exp_reward = 0;
            int discovered_total = 0;
            s16 resists[9];
            int weak_idx[9];
            int resist_idx[9];
            int w_count = 0;
            int r_count = 0;
            char w_tokens[9][20];
            char r_tokens[9][20];
            char w_lines[3][64];
            char r_lines[3][64];
            int w_line_count;
            int r_line_count;
            int compact = 0;
            char stat_buf[80];
            char found_buf[32];
            ColorBytes col_white = menu_draw_color;
            ColorBytes col_label = menu_draw_color;
            ColorBytes col_none = menu_draw_color;
            ColorBytes col_weak = menu_draw_color;
            ColorBytes col_resist = menu_draw_color;
            int r;
            int j;

            col_label.red = 0x64; col_label.green = 0x66; col_label.blue = 0x6C;
            col_none.red = 0x4E; col_none.green = 0x50; col_none.blue = 0x54;
            col_weak.red = 0x5C; col_weak.green = 0x7A; col_weak.blue = 0x80;
            col_resist.red = 0x80; col_resist.green = 0x5C; col_resist.blue = 0x56;

            memset(resists, 0, sizeof(resists));
            for (r = 0; r < BESTIARY_COUNT; r++) {
                if (s_kill_counts[r] > 0) {
                    discovered_total++;
                }
            }
            if (entity_params != NULL) {
                const EntityParams *ep = (const EntityParams *)(entity_params + pid * (int)sizeof(EntityParams));
                const s16 *res = &ep->resist_slash;
                max_hp = (int)ep->hit_points;
                exp_reward = (int)ep->experience_reward;
                for (r = 0; r < 9; r++) {
                    resists[r] = res[r];
                    if (res[r] < 0) {
                        weak_idx[w_count++] = r;
                    } else if (res[r] > 0) {
                        resist_idx[r_count++] = r;
                    }
                }
            }

            /* Sort weaknesses most-negative first, then canonical index 0..8 */
            for (r = 0; r < w_count; r++) {
                for (j = r + 1; j < w_count; j++) {
                    int ia = weak_idx[r];
                    int ib = weak_idx[j];
                    if (resists[ib] < resists[ia] || (resists[ib] == resists[ia] && ib < ia)) {
                        weak_idx[r] = ib;
                        weak_idx[j] = ia;
                    }
                }
            }
            /* Sort resistances highest first, then canonical index 0..8 */
            for (r = 0; r < r_count; r++) {
                for (j = r + 1; j < r_count; j++) {
                    int ia = resist_idx[r];
                    int ib = resist_idx[j];
                    if (resists[ib] > resists[ia] || (resists[ib] == resists[ia] && ib < ia)) {
                        resist_idx[r] = ib;
                        resist_idx[j] = ia;
                    }
                }
            }

            for (r = 0; r < w_count; r++) {
                int idx = weak_idx[r];
                snprintf(w_tokens[r], sizeof(w_tokens[r]), "%s +%d%%", k_dmg_names[idx], -resists[idx]);
            }
            for (r = 0; r < r_count; r++) {
                int idx = resist_idx[r];
                if (resists[idx] >= 100) {
                    snprintf(r_tokens[r], sizeof(r_tokens[r]), "%s Immune", k_dmg_names[idx]);
                } else {
                    snprintf(r_tokens[r], sizeof(r_tokens[r]), "%s -%d%%", k_dmg_names[idx], resists[idx]);
                }
            }

            w_line_count = pack_affinity_lines(w_tokens, w_count, 50, w_lines);
            r_line_count = pack_affinity_lines(r_tokens, r_count, 50, r_lines);
            if (1 + w_line_count + r_line_count > 3) {
                compact = 1;
                w_line_count = pack_affinity_lines(w_tokens, w_count, 54, w_lines);
                r_line_count = pack_affinity_lines(r_tokens, r_count, 54, r_lines);
            }

            snprintf(stat_buf, sizeof(stat_buf), "HP %d   Exp %d   Slain %u", max_hp, exp_reward,
                     s_kill_counts[s_selected_index]);
            snprintf(found_buf, sizeof(found_buf), "Found %d / %d", discovered_total, BESTIARY_COUNT);

            if (!compact) {
                int fx = 582 - (int)((f32)strlen(found_buf) * 9.5f + 0.5f);

                draw_menu_ascii(72, 314, 0x0000000000A00130ULL, col_white, stat_buf);
                draw_menu_ascii(fx, 314, 0x0000000000A00130ULL, col_label, found_buf);
                draw_menu_ascii(72, 340, 0x0000000000900110ULL, col_label, "Weak");
                draw_menu_ascii(148, 340, 0x0000000000900110ULL, w_count > 0 ? col_weak : col_none, w_lines[0]);
                draw_menu_ascii(72, 362, 0x0000000000900110ULL, col_label, "Resist");
                draw_menu_ascii(148, 362, 0x0000000000900110ULL, r_count > 0 ? col_resist : col_none, r_lines[0]);
            } else {
                int fx = 582 - (int)((f32)strlen(found_buf) * 8.5f + 0.5f);
                int row_y = 330;

                draw_menu_ascii(72, 312, 0x0000000000800110ULL, col_white, stat_buf);
                draw_menu_ascii(fx, 312, 0x0000000000800110ULL, col_label, found_buf);
                for (j = 0; j < w_line_count && row_y <= 368; j++) {
                    if (j == 0) {
                        draw_menu_ascii(72, row_y, 0x0000000000800100ULL, col_label, "Weak");
                    }
                    draw_menu_ascii(148, row_y, 0x0000000000800100ULL, w_count > 0 ? col_weak : col_none, w_lines[j]);
                    row_y += 18;
                }
                for (j = 0; j < r_line_count && row_y <= 368; j++) {
                    if (j == 0) {
                        draw_menu_ascii(72, row_y, 0x0000000000800100ULL, col_label, "Resist");
                    }
                    draw_menu_ascii(148, row_y, 0x0000000000800100ULL, r_count > 0 ? col_resist : col_none,
                                    r_lines[j]);
                    row_y += 18;
                }
            }
        }

        glyph_sz.raw = 0x0000000000B00140ULL;
        MenuText_SetGlyphSize(glyph_sz);
        MenuText_SetColor(menu_draw_color);
    }

    sceGsSyncPath(0, 0);
    draw_bestiary_model(fade);
    sceGsSyncPath(0, 0);
    refresh_view_state(fade);
}

void Bestiary_HandleMenuMouse(int active, int mouse_moved, int left_held, int left_clicked, float mx, float my, unsigned int *menu_buttons_io) {
    int act = mouse_moved || left_clicked;

    if (!active || !s_open || s_menu_state != 1 || menu_input_enabled == 0) {
        s_dragging = 0;
        s_hover_row = -1;
        return;
    }

    if (s_dragging && left_held) {
        f32 dx = mx - s_drag_last_mx;
        f32 dy = my - s_drag_last_my;

        s_drag_last_mx = mx;
        s_drag_last_my = my;
        s_yaw = wrap_pi(s_yaw - dx * 0.022f);
        s_pitch += dy * 0.016f;
        if (s_pitch < -1.05f) s_pitch = -1.05f;
        if (s_pitch >  1.05f) s_pitch =  1.05f;
        if (menu_buttons_io != NULL) {
            *menu_buttons_io &= ~PAD_CROSS;
        }
        return;
    }
    if (!left_held) {
        s_dragging = 0;
    }

    s_hover_row = -1;
    if (mx >= 48.0f && mx <= 365.0f && my >= 102.0f && my < 256.0f) {
        int r = (int)((my - 102.0f) / 22.0f);
        if (r >= 0 && r < PORT_BESTIARY_VISIBLE_ROWS && s_scroll_top + r < BESTIARY_COUNT) {
            s_hover_row = r;
        }
    }

    /* Footer Back (native centered at x=320) */
    if (left_clicked && mx >= 265.0f && mx <= 375.0f && my >= 394.0f && my <= 434.0f) {
        if (menu_buttons_io != NULL) {
            *menu_buttons_io = (*menu_buttons_io & ~PAD_CROSS) | PAD_CIRCLE;
        }
        return;
    }

    /* Up arrow sprite (10..42, 68..100) and top list border */
    if (left_clicked &&
        ((mx >= 2.0f && mx <= 48.0f && my >= 60.0f && my <= 104.0f) ||
         (mx >= 40.0f && mx <= 365.0f && my >= 68.0f && my < 102.0f))) {
        s_selected_index = (s_selected_index + BESTIARY_COUNT - 1) % BESTIARY_COUNT;
        Sound_PlayMenu(1);
        clamp_scroll_to_selection();
        if (menu_buttons_io != NULL) {
            *menu_buttons_io &= ~PAD_CROSS;
        }
        return;
    }

    /* Down arrow sprite (10..42, 258..290) and bottom list border */
    if (left_clicked &&
        ((mx >= 2.0f && mx <= 48.0f && my >= 252.0f && my <= 298.0f) ||
         (mx >= 40.0f && mx <= 365.0f && my >= 256.0f && my <= 292.0f))) {
        s_selected_index = (s_selected_index + 1) % BESTIARY_COUNT;
        Sound_PlayMenu(1);
        clamp_scroll_to_selection();
        if (menu_buttons_io != NULL) {
            *menu_buttons_io &= ~PAD_CROSS;
        }
        return;
    }

    /* Drag inside right 3D showcase box (390..620, 68..288) */
    if (left_clicked &&
        mx >= PORT_BESTIARY_PREVIEW_X0 && mx <= PORT_BESTIARY_PREVIEW_X0 + PORT_BESTIARY_PREVIEW_W &&
        my >= PORT_BESTIARY_PREVIEW_Y0 && my <= PORT_BESTIARY_PREVIEW_Y0 + PORT_BESTIARY_PREVIEW_H) {
        s_dragging = 1;
        s_drag_last_mx = mx;
        s_drag_last_my = my;
        if (menu_buttons_io != NULL) {
            *menu_buttons_io &= ~PAD_CROSS;
        }
        return;
    }

    /* Hover-on-move or click on visible list rows */
    if (act && s_hover_row >= 0) {
        int target = s_scroll_top + s_hover_row;
        if (target >= 0 && target < BESTIARY_COUNT && target != s_selected_index) {
            s_selected_index = target;
            Sound_PlayMenu(1);
        }
    }

    if (left_clicked && menu_buttons_io != NULL) {
        *menu_buttons_io &= ~PAD_CROSS;
    }
}

void Bestiary_RequestSelect(int index) {
    s_pending_select = index;
}

void Bestiary_RequestClose(void) {
    s_pending_close = 1;
}

void Bestiary_PushWheelDelta(float delta, int over_preview) {
    if (over_preview) {
        s_pending_zoom_wheel += delta;
    } else {
        s_pending_list_wheel += delta;
    }
}

const PortBestiaryViewState *Bestiary_GetViewState(void) {
    ensure_initialized();
    return &s_view_state;
}

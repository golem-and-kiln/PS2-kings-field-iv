/* widescreen.c: PC-only. The game's side of --widescreen (port_widescreen(), port/include/port/host.h).

   The patched game code calls Widescreen_Mark around the 2D it draws through the packet chain (DMA
   channel 1: the HUD, the message box, the pause label), to tell the GS front end
   (port/platform/gs.c) what follows: 2D laid out for 4:3, to squeeze into the 16:9 picture, or the 3D
   world again. The mark is a GS register write of its own, queued in the chain where the call is
   made. With the switch off nothing is queued, and the chain is the PS2's. */
#include <math.h>

#include "common.h"
#include "ui/menu_draw.h"

extern LoadedTexture menu_font_texture;
extern u32 slot_part_count, option_part_count, keyconf_part_count, main_part_count;
extern SpritePacket *slot_parts, *option_parts, *keyconf_parts, *main_parts;

void Packet_BeginGsRegisters(void);
void Packet_AddGsRegister(int reg, s64 value);
void Packet_EndGsRegisters(void);

static void unwrap_sprite_uvs(SpritePacket *parts, u32 count) {
    u32 i;

    if (parts == NULL) {
        return;
    }
    for (i = 0; i < count; i++) {
        f32 *uv0 = (f32 *)&parts[i].unk08;
        f32 *uv1 = &parts[i].second_s;
        int a;

        if (parts[i].kind != 0) {
            continue;
        }
        for (a = 0; a < 2; a++) {
            f32 lo = uv0[a] < uv1[a] ? uv0[a] : uv1[a];
            f32 shift = floorf(lo + 0.05f);
            if (shift != 0.0f) {
                uv0[a] -= shift;
                uv1[a] -= shift;
            }
        }
    }
}

/* what: PORT_WIDESCREEN_. Not to be called between Packet_BeginGsRegisters and Packet_EndGsRegisters. */
void Widescreen_Mark(int what) {
    if (menu_font_texture.trailer != 0 && (menu_font_texture.trailer & 0xFC000ULL) == 0) {
        menu_font_texture.trailer |= (menu_font_texture.tex0 & 0xFC000ULL);
    }
    unwrap_sprite_uvs(slot_parts, slot_part_count);
    unwrap_sprite_uvs(option_parts, option_part_count);
    unwrap_sprite_uvs(keyconf_parts, keyconf_part_count);
    unwrap_sprite_uvs(main_parts, main_part_count);
    if (!port_widescreen()) {
        return;
    }
    Packet_BeginGsRegisters();
    Packet_AddGsRegister(PORT_GS_REG_WIDESCREEN, what);
    Packet_EndGsRegisters();
}

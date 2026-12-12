// Quick slots diegetic overlay view (port/include/port/quick_slots.h):
// - Bottom-left 4 compact relic-metal quick-slot sockets matched aesthetically to the in-game
//   HP/Stamina/Magic gauge (gage.tx2), rendering the game's actual painted item icons from
//   menu/select2/iNNNN.mod, bottom-left keybind plate, and top-right overlapping quantity.
// - Use Item menu ("Main -> Item") etched antique stars on consumable rows and "N/4" marginalia.
// - Centered diegetic 4-slot assignment popup (matching pause-menu filigree) with real item icons.
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "imgui.h"
#include "kf4_diegetic.h"
#include "kf4_item_icons.h"
#include "kf4_menu_art.h"

extern "C" {
#include "port/controls.h"
#include "port/host.h"
#include "port/platform.h"
#include "port/present_vk.h"
#include "port/quick_slots.h"
#include "port/widescreen.h"
}

namespace {

const unsigned long long FRESH_VBLANKS = 4;
const int GAGE_TEX_SIZE = 96;

const ImVec4 col_ivory(0.90f, 0.87f, 0.79f, 1.0f);
const ImVec4 col_gold(0.88f, 0.73f, 0.28f, 1.0f);
const ImVec4 col_gold_bright(0.98f, 0.90f, 0.52f, 1.0f);
const ImVec4 col_muted(0.56f, 0.54f, 0.49f, 1.0f);

uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint64_t read_le64(const uint8_t *p) {
    return (uint64_t)read_le32(p) | ((uint64_t)read_le32(p + 4) << 32);
}

// ---- HP/MP/Stamina bar (gage.tx2)-matched relic-metal HUD socket texture -----------------------
struct GagePixel {
    uint8_t r, g, b, a;
};

ImFontAtlasRectId gage_socket_rect_id = ImFontAtlasRectId_Invalid;
bool gage_socket_attempted = false;

bool decode_gage_frame_256x128(std::vector<GagePixel> &out) {
    std::vector<uint8_t> buf;
    if (!kf4_icons::read_disc_member("gage.tx2", buf) || buf.size() < 0x20)
        return false;

    uint32_t entry_count = read_le32(buf.data() + 4);
    if (entry_count == 0 || entry_count > 64 || (size_t)0x10 + (size_t)entry_count * 0x10u > buf.size())
        return false;

    for (uint32_t i = 0; i < entry_count; i++) {
        uint32_t chunk_off = read_le32(buf.data() + 0x10u + (size_t)i * 0x10u);
        if ((size_t)chunk_off + 0x90u > buf.size())
            continue;

        uint32_t dpsm = 0xFFu, w = 0, h = 0;
        for (int q = 0; q < 7; q++) {
            size_t qoff = (size_t)chunk_off + 0x30u + (size_t)q * 16u;
            if (qoff + 16u > buf.size())
                break;
            uint64_t reg_data = read_le64(buf.data() + qoff);
            uint8_t reg_id = buf[qoff + 8u];
            if (reg_id == 0x50u)
                dpsm = (uint32_t)((reg_data >> 56) & 0x3Fu);
            else if (reg_id == 0x52u) {
                w = (uint32_t)(reg_data & 0xFFFu);
                h = (uint32_t)((reg_data >> 32) & 0xFFFu);
            }
        }
        if (w != 256u || h != 128u || dpsm != 0x13u)
            continue;

        size_t img_off = (size_t)chunk_off + 0x90u;
        size_t clut_hdr_off = img_off + 256u * 128u;
        size_t clut_off = clut_hdr_off + 0x70u;
        if (clut_off + 1024u > buf.size())
            continue;

        GagePixel clut[256];
        for (int c = 0; c < 256; c++) {
            // PS2 CSM1 256-entry CLUT swizzle: within each 32-entry block, entries 8..15 and 16..23 swap.
            int idx = c;
            if ((idx & 0x18) == 0x08 || (idx & 0x18) == 0x10)
                idx ^= 0x18;
            const uint8_t *cp = &buf[clut_off + (size_t)idx * 4u];
            // Hud_Load sets hud_sprites[0] vertex RGBA to 0x5A/0x80 modulation over gage.tx2.
            clut[c].r = (uint8_t)std::min(255, ((int)cp[0] * 0x5A) / 0x80);
            clut[c].g = (uint8_t)std::min(255, ((int)cp[1] * 0x5A) / 0x80);
            clut[c].b = (uint8_t)std::min(255, ((int)cp[2] * 0x5A) / 0x80);
            clut[c].a = (uint8_t)std::min(255, ((int)cp[3] * 255) / 128);
        }

        out.resize(256u * 128u);
        for (size_t p = 0; p < 256u * 128u; p++)
            out[p] = clut[buf[img_off + p]];
        return true;
    }
    return false;
}

GagePixel fallback_gage_sample(int sx, int sy) {
    // Fallback cross-section sampled directly from gage.tx2 (y=20..68 modulated by 0x5A/0x80).
    static const GagePixel row_stops[10] = {
        {7, 7, 7, 255},     {45, 55, 54, 255},  {54, 63, 64, 255},  {61, 71, 71, 255},  {54, 63, 64, 255},
        {37, 46, 46, 255},  {39, 38, 26, 255},  {90, 82, 61, 255},  {79, 77, 57, 255},  {27, 26, 20, 255},
    };
    int grain = (((sx * 37 + sy * 17) & 7) - 3);
    if (sy >= 20 && sy <= 29) {
        GagePixel p = row_stops[sy - 20];
        return {(uint8_t)std::clamp((int)p.r + grain, 0, 255), (uint8_t)std::clamp((int)p.g + grain, 0, 255),
                (uint8_t)std::clamp((int)p.b + grain, 0, 255), 255};
    }
    if (sy >= 59 && sy <= 68) {
        static const GagePixel bot_stops[10] = {
            {43, 41, 31, 255}, {90, 82, 61, 255}, {62, 58, 41, 255}, {30, 26, 24, 255}, {43, 52, 52, 255},
            {58, 71, 73, 255}, {64, 75, 71, 255}, {47, 53, 53, 255}, {42, 47, 47, 255}, {37, 42, 42, 255},
        };
        GagePixel p = bot_stops[sy - 59];
        return {(uint8_t)std::clamp((int)p.r + grain, 0, 255), (uint8_t)std::clamp((int)p.g + grain, 0, 255),
                (uint8_t)std::clamp((int)p.b + grain, 0, 255), 255};
    }
    return {48, 30, 30, 255};
}

GagePixel sample_gage(const std::vector<GagePixel> &gage, bool have_gage, int sx, int sy) {
    if (!have_gage || gage.size() < 256u * 128u)
        return fallback_gage_sample(sx, sy);
    int cx = std::clamp(sx, 0, 255);
    int cy = std::clamp(sy, 0, 127);
    GagePixel p = gage[(size_t)cy * 256u + (size_t)cx];
    if (p.a < 80)
        return fallback_gage_sample(cx, cy);
    return p;
}

uint32_t scale_rgb_packed(int r, int g, int b, float mul, int a8) {
    int rr = std::clamp((int)(r * mul + 0.5f), 0, 255);
    int gg = std::clamp((int)(g * mul + 0.5f), 0, 255);
    int bb = std::clamp((int)(b * mul + 0.5f), 0, 255);
    return IM_COL32(rr, gg, bb, std::clamp(a8, 0, 255));
}

void ensure_gage_frame_texture(ImFontAtlas *atlas) {
    if (atlas == nullptr)
        return;
    ImFontAtlasRect check_r;
    if (gage_socket_rect_id != ImFontAtlasRectId_Invalid && atlas->GetCustomRect(gage_socket_rect_id, &check_r))
        return;
    if (gage_socket_attempted && gage_socket_rect_id == ImFontAtlasRectId_Invalid)
        return;
    gage_socket_attempted = true;

    std::vector<GagePixel> gage;
    bool have_gage = decode_gage_frame_256x128(gage);

    const int S = GAGE_TEX_SIZE;
    const int B = 11; // Mitered steel/brass bezel thickness (~11.5% of socket width)
    std::vector<uint32_t> frame((size_t)S * (size_t)S, IM_COL32(0, 0, 0, 0));

    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            int dt = y;
            int db = (S - 1) - y;
            int dl = x;
            int dr = (S - 1) - x;
            int c_tl = dt + dl;
            int c_tr = dt + dr;
            int c_bl = db + dl;
            int c_br = db + dr;
            int min_corner = std::min(std::min(c_tl, c_tr), std::min(c_bl, c_br));

            // 2px octagonal outer corner chamfer matching forged bar end-caps
            if (min_corner < 2) {
                frame[(size_t)y * (size_t)S + (size_t)x] = IM_COL32(0, 0, 0, 0);
                continue;
            }
            if (min_corner == 2) {
                frame[(size_t)y * (size_t)S + (size_t)x] = IM_COL32(8, 9, 9, 225);
                continue;
            }

            int dmin = std::min(std::min(dt, db), std::min(dl, dr));
            if (dmin < B) {
                // Mitered 4-sided frame sampled from gage.tx2's weathered pewter + tarnished brass bezel
                GagePixel gp;
                if (dt == dmin)
                    gp = sample_gage(gage, have_gage, 112 + x, 20 + (dt * 9) / (B - 1));
                else if (dl == dmin)
                    gp = sample_gage(gage, have_gage, 122 + y, 20 + (dl * 9) / (B - 1));
                else if (db == dmin)
                    gp = sample_gage(gage, have_gage, 112 + x, 68 - (db * 9) / (B - 1));
                else
                    gp = sample_gage(gage, have_gage, 122 + y, 68 - (dr * 9) / (B - 1));

                float mul = (dmin == 0) ? 0.42f : 1.14f;
                // Directional top-left key light / bottom-right forge patina
                if (db == dmin || dr == dmin)
                    mul *= 0.88f;
                // Subtle miter seam along the 45-degree corner joints
                if (std::abs(dt - dl) <= 1 || std::abs(dt - dr) <= 1 || std::abs(db - dl) <= 1 ||
                    std::abs(db - dr) <= 1) {
                    mul *= 0.78f;
                }

                int r = (int)gp.r;
                int g = (int)gp.g;
                int b = (int)gp.b;

                // Forged antique-brass rivets at the 4 corner miters
                const int rcx[4] = {5, S - 6, 5, S - 6};
                const int rcy[4] = {5, 5, S - 6, S - 6};
                for (int k = 0; k < 4; k++) {
                    int dxr = x - rcx[k];
                    int dyr = y - rcy[k];
                    int dist2 = dxr * dxr + dyr * dyr;
                    if (dist2 <= 2) {
                        r = 117;
                        g = 105;
                        b = 78;
                        mul = (dxr + dyr <= 0) ? 1.05f : 0.72f;
                        break;
                    }
                    if (dist2 <= 5) {
                        mul *= 0.56f;
                        break;
                    }
                }

                frame[(size_t)y * (size_t)S + (size_t)x] = scale_rgb_packed(r, g, b, mul, 246);
            } else {
                // Deep recessed oxblood-obsidian well from gage.tx2's internal bar trough
                int in_w = S - 2 * B;
                int sy = 30 + ((y - B) * 11) / in_w;
                int sx = 116 + (x - B);
                GagePixel wp = sample_gage(gage, have_gage, sx, sy);
                float r = (float)wp.r * 0.44f;
                float g = (float)wp.g * 0.44f;
                float b = (float)wp.b * 0.44f;

                int ix = x - B;
                int iy = y - B;
                int rx = (S - 1 - B) - x;
                int by = (S - 1 - B) - y;
                // Recessed inner bevel cast shadow (top/left deep shadow, bottom/right dull bronze bounce)
                int tl_d = std::min(ix, iy);
                int br_d = std::min(rx, by);
                if (tl_d < 4) {
                    float sh = 0.36f + 0.16f * (float)tl_d;
                    r *= sh;
                    g *= sh;
                    b *= sh;
                } else if (br_d == 0) {
                    r += 16.0f;
                    g += 13.0f;
                    b += 9.0f;
                }

                // Subtle top-left curved glass sheen echoing the circular HP/MP crystal orb
                float nx = (float)(ix - in_w / 2) / ((float)in_w * 0.5f);
                float ny = (float)(iy - in_w / 2) / ((float)in_w * 0.5f);
                float diag = nx + ny;
                if (diag < -0.15f && nx < 0.35f && ny < 0.35f) {
                    float sheen = std::fmin(1.0f, (-diag - 0.15f) * 1.15f) * 11.0f;
                    r += sheen * 0.85f;
                    g += sheen * 0.95f;
                    b += sheen;
                }

                int a8 = (tl_d < 2) ? 236 : 226;
                frame[(size_t)y * (size_t)S + (size_t)x] = scale_rgb_packed((int)r, (int)g, (int)b, 1.0f, a8);
            }
        }
    }

    gage_socket_rect_id = kf4_icons::upload_rgba_to_atlas(atlas, GAGE_TEX_SIZE, GAGE_TEX_SIZE, frame.data());
}

// ---- Typography & viewport helpers -------------------------------------------------------------
void draw_text(ImDrawList *dl, float size, ImVec2 at, const ImVec4 &c, float alpha, const char *text) {
    kf4_menu::draw_text(dl, size, at, c, alpha, text);
}

// Crisp quantity number designed to overlap icon artwork cleanly without a modern badge box.
void draw_qty_text(ImDrawList *dl, float size, ImVec2 at, const ImVec4 &c, float alpha, const char *text) {
    kf4_menu::draw_text_outlined(dl, size, at, c, alpha, text);
}

float text_w(float size, const char *text) {
    return kf4_menu::text_w(size, text);
}

void resolve_vp(int x, int y, int width, int height, float *px, float *py, float *pw, float *ph) {
    ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    float fx = scale.x > 0.0f ? scale.x : 1.0f;
    float fy = scale.y > 0.0f ? scale.y : 1.0f;
    *px = (float)x / fx;
    *py = (float)y / fy;
    *pw = (float)width / fx;
    *ph = (float)height / fy;
    if (*pw < 32.0f || *ph < 32.0f) {
        const ImGuiViewport *vp = ImGui::GetMainViewport();
        int fit_x = 0, fit_y = 0, fit_w = (int)vp->Size.x, fit_h = (int)vp->Size.y;
        if (fit_w >= 32 && fit_h >= 32) {
            port_video_fit(fit_w, fit_h, &fit_x, &fit_y, &fit_w, &fit_h);
            *px = (float)fit_x;
            *py = (float)fit_y;
            *pw = (float)fit_w;
            *ph = (float)fit_h;
        } else {
            *px = vp->Pos.x;
            *py = vp->Pos.y;
            *pw = vp->Size.x;
            *ph = vp->Size.y;
        }
    }
}

struct MenuFrame {
    float x0, y0, sx, sy;
    ImVec2 at(float x, float y) const {
        return ImVec2(std::floor(x0 + x * sx + 0.5f), std::floor(y0 + y * sy + 0.5f));
    }
};

MenuFrame menu_frame_of(float px, float py, float pw, float ph) {
    MenuFrame f;
    if (port_widescreen()) {
        f.x0 = px + pw * 0.125f;
        f.sx = pw * 0.75f / 640.0f;
    } else {
        f.x0 = px;
        f.sx = pw / 640.0f;
    }
    f.y0 = py;
    f.sy = ph / 448.0f;
    return f;
}

bool hud_up() {
    const PortQuickSlotsHud &h = port_quick_slots_hud;
    return h.vblank != 0 && port_vblank_count() - h.vblank <= FRESH_VBLANKS && h.alpha > 0.01f;
}

bool menu_up() {
    const PortQuickSlotsMenu &m = port_quick_slots_menu;
    return m.vblank != 0 && port_vblank_count() - m.vblank <= FRESH_VBLANKS && m.alpha > 0.01f;
}

void slot_key_label(int slot, char *out, size_t size) {
    int action = ACTION_QUICK_SLOT_1 + slot;
    for (int s = 0; s < BINDING_SLOTS; s++) {
        int b = port_controls_binding(action, s);
        if (b != BINDING_NONE) {
            port_controls_binding_label(b, out, size);
            return;
        }
    }
    std::snprintf(out, size, "%d", slot + 1);
}

void draw_slot_box_contents(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float s, float alpha, int slot, int item,
                            int file_number, int count, bool highlighted, bool hud_style) {
    float w = p1.x - p0.x;
    bool occupied = (item > 0 && count > 0);

    if (occupied) {
        float inset = std::floor(w * (hud_style ? 0.115f : 0.10f));
        ImVec2 ip0(p0.x + inset, p0.y + inset);
        ImVec2 ip1(p1.x - inset, p1.y - inset);
        kf4_icons::draw_icon(dl, file_number, false, ip0, ip1, alpha, true);
    }

    // Bottom-left quick-slot keybind corner plate
    {
        char key_lbl[32];
        slot_key_label(slot, key_lbl, sizeof(key_lbl));
        float kfs = std::fmax(10.0f, std::fmin(w * 0.31f, hud_style ? 11.5f * s : 13.5f * s));
        float kw = text_w(kfs, key_lbl);
        float tag_h = std::floor(kfs * 1.12f);
        float tag_w = std::floor(std::fmax(tag_h, kw + std::fmax(4.0f, w * 0.11f)));
        float pad_xy = std::floor(w * (hud_style ? 0.085f : 0.06f));
        ImVec2 kp0(std::floor(p0.x + pad_xy), std::floor(p1.y - tag_h - pad_xy));
        ImVec2 kp1(kp0.x + tag_w, kp0.y + tag_h);

        ImVec4 bg_c = hud_style ? ImVec4(0.05f, 0.045f, 0.042f, 0.90f) : ImVec4(0.03f, 0.03f, 0.04f, 0.92f);
        ImVec4 rim_c = hud_style
                           ? (highlighted ? ImVec4(0.86f, 0.76f, 0.42f, 0.95f) : ImVec4(0.42f, 0.37f, 0.26f, 0.85f))
                           : (highlighted ? ImVec4(0.92f, 0.82f, 0.42f, 0.90f) : ImVec4(0.56f, 0.52f, 0.44f, 0.72f));
        ImVec4 txt_c = highlighted
                           ? col_gold_bright
                           : (occupied ? (hud_style ? ImVec4(0.86f, 0.77f, 0.50f, 1.0f) : col_gold) : col_muted);

        dl->AddRectFilled(kp0, kp1, kf4d::col(bg_c, alpha));
        dl->AddRect(kp0, kp1, kf4d::col(rim_c, alpha), 0.0f, 0, 1.0f);
        draw_text(dl, kfs,
                  ImVec2(std::floor((kp0.x + kp1.x - kw) * 0.5f), std::floor(kp0.y + (tag_h - kfs) * 0.45f)), txt_c,
                  alpha, key_lbl);
    }

    // Top-right quantity counter drawn AFTER the icon so it overlaps the icon cleanly
    if (occupied) {
        char cnt_lbl[12];
        std::snprintf(cnt_lbl, sizeof(cnt_lbl), "%d", count);
        float qfs = std::fmax(13.0f, std::floor(w * (hud_style ? 0.45f : 0.42f)));
        float qw = text_w(qfs, cnt_lbl);
        draw_qty_text(dl, qfs, ImVec2(std::floor(p1.x - qw - w * 0.08f), std::floor(p0.y + w * 0.01f)),
                      highlighted ? col_gold_bright : col_ivory, alpha, cnt_lbl);
    }
}

void draw_star_picker_popup(ImDrawList *dl, const MenuFrame &f, const PortQuickSlotsMenu &m, float alpha) {
    // Soft ambient dim over underlying item list
    ImVec2 scr0 = f.at(0.0f, 0.0f);
    ImVec2 scr1 = f.at(640.0f, 448.0f);
    dl->AddRectFilled(scr0, scr1, kf4d::col(ImVec4(0.01f, 0.01f, 0.015f, 0.48f), alpha));

    ImVec2 p0 = f.at(PORT_QS_POPUP_X0, PORT_QS_POPUP_Y0);
    ImVec2 p1 = f.at(PORT_QS_POPUP_X1, PORT_QS_POPUP_Y1);
    kf4_menu::draw_panel(dl, p0, p1, f.sx, f.sy, alpha, 0.94f, true);

    // Header icon + title & top-right unboxed X close button
    float title_x = 166.0f;
    if (m.picker_file_number >= 0 && kf4_icons::has_icon(m.picker_file_number, false)) {
        ImVec2 h0 = f.at(163.0f, PORT_QS_POPUP_Y0 + 7.5f);
        ImVec2 h1 = f.at(182.0f, PORT_QS_POPUP_Y0 + 26.5f);
        kf4_icons::draw_icon(dl, m.picker_file_number, false, h0, h1, alpha, true);
        title_x = 188.0f;
    }

    char title[80];
    std::snprintf(title, sizeof(title), "Assign %s",
                  m.picker_item_name[0] != '\0' ? m.picker_item_name : "Consumable");
    float title_fs = 16.5f * f.sy;
    float max_tw = (PORT_QS_POPUP_CLOSE_X0 - title_x - 6.0f) * f.sx;
    while (title_fs > 11.5f * f.sy && text_w(title_fs, title) > max_tw) {
        title_fs -= 0.5f;
    }
    draw_text(dl, title_fs, f.at(title_x, PORT_QS_POPUP_Y0 + 9.0f), col_ivory, alpha, title);

    ImVec2 div0 = f.at(PORT_QS_POPUP_X0 + 12.0f, 168.0f);
    ImVec2 div1 = f.at(PORT_QS_POPUP_X1 - 12.0f, 168.0f);
    kf4_menu::draw_divider_h(dl, div0.x, div1.x, div0.y, f.sy, alpha);

    ImVec2 c0 = f.at(PORT_QS_POPUP_CLOSE_X0, PORT_QS_POPUP_CLOSE_Y0);
    ImVec2 c1 = f.at(PORT_QS_POPUP_CLOSE_X1, PORT_QS_POPUP_CLOSE_Y1);
    kf4_menu::draw_close_x(dl, c0, c1, f.sy, alpha, m.picker_hover_close != 0);

    // 4 horizontal quick-slot option cards (native pause-menu socket style)
    for (int i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
        float sx0 = PORT_QS_POPUP_SLOT_X0 + (float)i * (PORT_QS_POPUP_SLOT_W + PORT_QS_POPUP_SLOT_GAP);
        float sy0 = PORT_QS_POPUP_SLOT_Y0;
        float sx1 = sx0 + PORT_QS_POPUP_SLOT_W;
        bool hovered = (m.picker_hover_slot == i);
        int cur_item = m.slot_items[i];
        int cur_cnt = m.slot_counts[i];
        bool occupied = (cur_item > 0 && cur_cnt > 0);

        ImVec2 box0 = f.at(sx0 + 6.0f, sy0 + 2.0f);
        ImVec2 box1 = f.at(sx1 - 6.0f, sy0 + 60.0f);
        kf4_menu::draw_slot_socket(dl, box0, box1, f.sx, f.sy, alpha, occupied, hovered, false);
        draw_slot_box_contents(dl, box0, box1, f.sy, alpha, i, cur_item, m.slot_file_numbers[i], cur_cnt, hovered,
                               false);

        const char *lbl = (occupied && m.slot_names[i][0] != '\0') ? m.slot_names[i] : "Empty";
        char trunc_buf[PORT_QUICK_SLOTS_NAME];
        std::snprintf(trunc_buf, sizeof(trunc_buf), "%s", lbl);
        float lfs = 12.5f * f.sy;
        float max_nw = (PORT_QS_POPUP_SLOT_W - 2.0f) * f.sx;
        kf4_menu::truncate_text_to_w(trunc_buf, lfs, max_nw);
        float lw = text_w(lfs, trunc_buf);
        ImVec2 center_lbl = f.at((sx0 + sx1) * 0.5f, sy0 + 64.0f);
        draw_text(dl, lfs, ImVec2(std::floor(center_lbl.x - lw * 0.5f), center_lbl.y),
                  hovered ? col_gold_bright : (occupied ? col_ivory : col_muted), alpha, trunc_buf);
    }
}

void draw_use_item_stars(ImDrawList *dl, float px, float py, float pw, float ph) {
    const PortQuickSlotsMenu &m = port_quick_slots_menu;
    float alpha = std::fmin(1.0f, std::fmax(0.0f, m.alpha));
    if (alpha <= 0.01f)
        return;

    MenuFrame f = menu_frame_of(px, py, pw, ph);

    // Diegetic etched header marginalia ("N/4") with mini talisman star and native divider
    {
        ImVec2 mini_c = f.at(304.0f, 86.0f);
        kf4d::draw_etched_star(dl, mini_c, 4.8f * f.sy, 1.9f * f.sy, true, alpha,
                               m.starred_count >= PORT_QUICK_SLOTS_COUNT, false);
        char count_str[16];
        std::snprintf(count_str, sizeof(count_str), "%d/4", m.starred_count);
        draw_text(dl, 14.5f * f.sy, f.at(315.0f, 78.5f),
                  m.starred_count >= PORT_QUICK_SLOTS_COUNT ? col_gold_bright : col_ivory, alpha, count_str);
        ImVec2 dv0 = f.at(296.0f, 95.0f);
        ImVec2 dv1 = f.at(338.0f, 95.0f);
        kf4_menu::draw_divider_h(dl, dv0.x, dv1.x, dv0.y, f.sy, alpha);
    }

    for (int r = 0; r < m.row_count && r < PORT_QUICK_SLOTS_MENU_ROWS; r++) {
        if (!m.consumable[r])
            continue;
        float row_y = 102.0f + r * 22.0f;
        bool hovered = (!m.picker_open && m.hover_row == r);
        bool starred = (m.starred[r] != 0);
        bool full = (m.starred_count >= PORT_QUICK_SLOTS_COUNT);

        ImVec2 center = f.at(326.0f, row_y + 11.0f);
        float outer_r = (hovered ? 7.2f : 6.2f) * f.sy;
        float inner_r = outer_r * 0.38f;

        kf4d::draw_etched_star(dl, center, outer_r, inner_r, starred, alpha, hovered, !starred && full);
        if (starred && m.slot_index[r] >= 0 && m.slot_index[r] < PORT_QUICK_SLOTS_COUNT) {
            char slot_str[4];
            std::snprintf(slot_str, sizeof(slot_str), "%d", m.slot_index[r] + 1);
            draw_text(dl, 12.5f * f.sy, f.at(307.0f, row_y + 4.5f), ImVec4(0.90f, 0.82f, 0.50f, 1.0f), alpha * 0.92f,
                      slot_str);
        }
    }

    if (m.picker_open) {
        draw_star_picker_popup(dl, f, m, alpha);
    }
}

void draw_hud_gage_socket(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float s, float alpha, bool occupied) {
    // Grounded drop shadow matching the top-left gage.tx2 HUD bar
    dl->AddRectFilled(ImVec2(p0.x + 1.5f * s, p0.y + 1.5f * s), ImVec2(p1.x + 2.0f * s, p1.y + 2.0f * s),
                      kf4d::col(ImVec4(0.0f, 0.0f, 0.0f, 0.58f), alpha), 2.0f * s);

    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    ImFontAtlasRect r;
    if (atlas != nullptr && gage_socket_rect_id != ImFontAtlasRectId_Invalid &&
        atlas->GetCustomRect(gage_socket_rect_id, &r)) {
        float mul = occupied ? 1.0f : 0.78f;
        int c255 = (int)(mul * 255.0f + 0.5f);
        int a255 = std::clamp((int)(alpha * (occupied ? 1.0f : 0.84f) * 255.0f + 0.5f), 0, 255);
        dl->AddImage(atlas->TexRef, p0, p1, r.uv0, r.uv1, IM_COL32(c255, c255, c255, a255));
    } else {
        // Fallback matching gage.tx2 palette if atlas rect wasn't ready
        dl->AddRectFilled(p0, p1, kf4d::col(ImVec4(0.08f, 0.055f, 0.055f, occupied ? 0.90f : 0.75f), alpha));
        dl->AddRect(p0, p1, kf4d::col(ImVec4(0.24f, 0.28f, 0.28f, 0.92f), alpha), 0.0f, 0,
                    std::fmax(1.5f, 2.0f * s));
    }
}

void draw_hud(ImDrawList *dl, float px, float py, float pw, float ph) {
    const PortQuickSlotsHud &h = port_quick_slots_hud;
    float alpha = std::fmin(1.0f, std::fmax(0.0f, h.alpha));
    if (alpha <= 0.01f)
        return;

    float s = ph / 448.0f;
    float hud_frac = port_widescreen() ? (float)port_shape_hud_fraction(port_picture_shape(), port_options.widescreen_hud) : 1.0f;
    float x0 = px + pw * (1.0f - hud_frac) * 0.5f;
    float base_x = std::floor(x0 + 16.0f * s);
    float bottom_y = std::floor(py + ph - 12.0f * s);

    // Compact ~65% size of previous 46*s squares (~30*s) styled after the top-left HP/MP/Stamina gauge
    float sq_size = std::floor(30.0f * s);
    float gap = std::fmax(3.0f, std::floor(4.5f * s));
    unsigned long long vb = port_vblank_count();

    float cur_x = base_x;
    for (int i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
        bool occupied = (h.items[i] > 0 && h.counts[i] > 0);
        bool use_flashing =
            (h.use_flash_vblank != 0 && h.use_flash_slot == i && vb >= h.use_flash_vblank && vb - h.use_flash_vblank < 18);

        ImVec2 p0(std::floor(cur_x), std::floor(bottom_y - sq_size));
        ImVec2 p1(p0.x + sq_size, bottom_y);

        draw_hud_gage_socket(dl, p0, p1, s, alpha, occupied);
        draw_slot_box_contents(dl, p0, p1, s, alpha, i, h.items[i], h.file_numbers[i], h.counts[i], use_flashing,
                               true);

        if (use_flashing) {
            float t = 1.0f - (float)(vb - h.use_flash_vblank) / 18.0f;
            float inset = std::fmax(1.5f, sq_size * 0.07f);
            dl->AddRectFilled(ImVec2(p0.x + inset, p0.y + inset), ImVec2(p1.x - inset, p1.y - inset),
                              kf4d::col(ImVec4(0.86f, 0.72f, 0.34f, 0.26f * t), alpha));
            dl->AddRect(p0, p1, kf4d::col(ImVec4(0.92f, 0.80f, 0.42f, 0.90f * t), alpha), 0.0f, 0,
                        std::fmax(1.2f, 1.5f * s));
        }
        if (h.pickup_flash_vblank[i] != 0 && vb >= h.pickup_flash_vblank[i] &&
            vb - h.pickup_flash_vblank[i] < 28) {
            float t = 1.0f - (float)(vb - h.pickup_flash_vblank[i]) / 28.0f;
            dl->AddRect(p0, p1, kf4d::col(ImVec4(0.46f, 0.72f, 0.70f, 0.80f * t), alpha), 0.0f, 0,
                        std::fmax(1.2f, 1.5f * s));
        }

        cur_x += sq_size + gap;
    }
}

} // namespace

extern "C" int quick_slots_view_visible(void) {
    return hud_up() || menu_up();
}

extern "C" void quick_slots_view_prepare_textures(void) {
    if (!quick_slots_view_visible())
        return;
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    if (atlas == nullptr)
        return;

    if (menu_up()) {
        const PortQuickSlotsMenu &m = port_quick_slots_menu;
        if (m.picker_open) {
            for (int i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
                if (m.slot_items[i] > 0 && m.slot_counts[i] > 0 && m.slot_file_numbers[i] >= 0)
                    kf4_icons::prepare_icon(m.slot_file_numbers[i], false);
            }
            if (m.picker_file_number >= 0)
                kf4_icons::prepare_icon(m.picker_file_number, false);
        }
    } else if (hud_up()) {
        ensure_gage_frame_texture(atlas);
        const PortQuickSlotsHud &h = port_quick_slots_hud;
        for (int i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
            if (h.items[i] > 0 && h.counts[i] > 0 && h.file_numbers[i] >= 0)
                kf4_icons::prepare_icon(h.file_numbers[i], false);
        }
    }
}

extern "C" void quick_slots_view_draw(int x, int y, int width, int height) {
    if (!quick_slots_view_visible())
        return;

    float px = 0.0f, py = 0.0f, pw = 0.0f, ph = 0.0f;
    resolve_vp(x, y, width, height, &px, &py, &pw, &ph);
    ImDrawList *dl = ImGui::GetBackgroundDrawList();

    if (menu_up()) {
        draw_use_item_stars(dl, px, py, pw, ph);
    } else if (hud_up()) {
        draw_hud(dl, px, py, pw, ph);
    }
}
// Dark Souls-style Equipment screen overlay styled natively with KF4's original menu/font.tmr
// and menu/menu.tmx art:
// - Left panel: equipped-item sockets with painted .mod icons for Weapon 1, Weapon 2 (with
//   clickable Switch Weapons button between them), Shield, Magic, Helm, Armor, Gauntlet, Boots,
//   Ring, Bracelet, Amulet (Shortcut removed).
// - Right panel: live 3D rotatable player mannequin while browsing slots inside the game's
//   native right frame; clicking any slot replaces the mannequin inside that same frame with a
//   scrollable list of owned items and live 9-stat comparison deltas (click: stats, dbl-click: equip).
// - Description overlay: covers left equip squares on demand; closes automatically on equip/hide.
// - Bottom footer: unboxed clickable Back & Description words matching native menu typography.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "imgui.h"
#include "kf4_item_icons.h"
#include "kf4_menu_art.h"

extern "C" {
#include "port/equip_ui.h"
#include "port/host.h"
#include "port/overlay.h"
#include "port/platform.h"
#include "port/present_vk.h"
}

namespace {

const unsigned long long EQUIP_FRESH_VBLANKS = 4;
const int VISIBLE_CANDIDATES = 6;
const uint64_t DBLCLICK_MS = 450;

const ImVec4 col_ivory(0.88f, 0.87f, 0.82f, 1.0f);
const ImVec4 col_label(0.66f, 0.66f, 0.64f, 1.0f);
const ImVec4 col_muted(0.48f, 0.48f, 0.46f, 1.0f);
const ImVec4 col_gold(0.92f, 0.80f, 0.36f, 1.0f);
const ImVec4 col_gold_bright(1.00f, 0.94f, 0.54f, 1.0f);
const ImVec4 col_accent(0.64f, 0.74f, 0.88f, 1.0f);
const ImVec4 col_good(0.54f, 0.86f, 0.54f, 1.0f);
const ImVec4 col_bad(0.92f, 0.46f, 0.42f, 1.0f);
const ImVec4 col_warn(0.92f, 0.74f, 0.38f, 1.0f);

ImU32 col_u32(const ImVec4 &c, float alpha) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

struct RectF {
    float x0, y0, x1, y1;
    bool contains(float x, float y) const { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }
    float cx() const { return (x0 + x1) * 0.5f; }
    float cy() const { return (y0 + y1) * 0.5f; }
    float w() const { return x1 - x0; }
    float h() const { return y1 - y0; }
};

// Virtual 640x448 geometry matching menu/equip_para.dat's right frame (324..617, 36..368)
const RectF k_left_panel_rect = {20.0f, 68.0f, 304.0f, 372.0f};

const RectF k_slot_rects[EQUIP_UI_SLOT_COUNT] = {
    {28.0f, 90.0f, 78.0f, 140.0f},   // 0: Weapon 1 (50x50)
    {116.0f, 90.0f, 166.0f, 140.0f}, // 1: Weapon 2 (50x50)
    {184.0f, 90.0f, 234.0f, 140.0f}, // 2: Shield   (50x50)
    {244.0f, 90.0f, 294.0f, 140.0f}, // 3: Magic    (50x50)
    {32.0f, 162.0f, 88.0f, 218.0f},  // 4: Helm     (56x56)
    {99.0f, 162.0f, 155.0f, 218.0f}, // 5: Armor    (56x56)
    {166.0f, 162.0f, 222.0f, 218.0f},// 6: Gauntlet (56x56)
    {233.0f, 162.0f, 289.0f, 218.0f},// 7: Boots    (56x56)
    {64.0f, 240.0f, 120.0f, 296.0f}, // 8: Ring     (56x56)
    {133.0f, 240.0f, 189.0f, 296.0f},// 9: Bracelet (56x56)
    {202.0f, 240.0f, 258.0f, 296.0f},// 10: Amulet  (56x56)
};

const char *const k_slot_short_labels[EQUIP_UI_SLOT_COUNT] = {
    "WPN 1", "WPN 2", "SHIELD", "MAGIC", "HEAD", "CHEST", "HANDS", "LEGS", "RING", "BRACLT", "AMULET",
};

const char *const k_slot_titles[EQUIP_UI_SLOT_COUNT] = {
    "Weapon 1", "Weapon 2", "Shield", "Magic", "Helm", "Armor", "Gauntlet", "Boots", "Ring", "Bracelet", "Amulet",
};

const RectF k_swap_btn_rect = {82.0f, 98.0f, 112.0f, 132.0f};
const RectF k_back_btn_rect = {192.0f, 396.0f, 280.0f, 428.0f};
const RectF k_desc_btn_rect = {336.0f, 396.0f, 472.0f, 428.0f};

// Description overlay covers the left equip sockets with the same KF4 frame geometry
const RectF k_desc_panel_rect = {20.0f, 68.0f, 304.0f, 372.0f};
const RectF k_desc_close_rect = {280.0f, 76.0f, 296.0f, 92.0f};

// Right editing contents sit directly inside native equip_para[0,1,2,3,21] frame (324..617, 36..368)
const RectF k_edit_panel_rect = {326.0f, 38.0f, 615.0f, 366.0f};
const RectF k_edit_close_rect = {592.0f, 44.0f, 608.0f, 60.0f};
const float k_list_x0 = 334.0f;
const float k_list_x1 = 594.0f;
const float k_list_y0 = 70.0f;
const float k_row_h = 22.0f;
const float k_sb_x0 = 599.0f;
const float k_sb_x1 = 606.0f;
const float k_sb_top = 80.0f;
const float k_sb_bot = 192.0f;

int last_vp_x = 0, last_vp_y = 0, last_vp_w = 0, last_vp_h = 0;
int hover_slot = -1;
bool hover_swap = false;
bool hover_back = false;
bool hover_desc_btn = false;
bool hover_edit_close = false;
bool hover_desc_close = false;
bool hover_sb = false;
int hover_cand_row = -1;
bool sb_dragging = false;
int last_clicked_cand = -1;
uint64_t last_click_ticks = 0;

struct Frame {
    float x0, y0, sx, sy;

    ImVec2 at(float x, float y) const { return ImVec2(std::floor(x0 + x * sx + 0.5f), std::floor(y0 + y * sy + 0.5f)); }
    float from_win_x(float wx) const { return sx > 0.0f ? (wx - x0) / sx : 0.0f; }
    float from_win_y(float wy) const { return sy > 0.0f ? (wy - y0) / sy : 0.0f; }
};

Frame frame_of(int x, int y, int width, int height) {
    ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    float fx = scale.x > 0.0f ? scale.x : 1.0f;
    float fy = scale.y > 0.0f ? scale.y : 1.0f;
    float px = (float)x / fx;
    float py = (float)y / fy;
    float pw = (float)width / fx;
    float ph = (float)height / fy;
    if (pw < 32.0f || ph < 32.0f) {
        const ImGuiViewport *vp = ImGui::GetMainViewport();
        int fit_x = 0, fit_y = 0, fit_w = (int)vp->Size.x, fit_h = (int)vp->Size.y;
        if (fit_w >= 32 && fit_h >= 32) {
            port_video_fit(fit_w, fit_h, &fit_x, &fit_y, &fit_w, &fit_h);
            px = (float)fit_x;
            py = (float)fit_y;
            pw = (float)fit_w;
            ph = (float)fit_h;
        } else {
            px = vp->Pos.x;
            py = vp->Pos.y;
            pw = vp->Size.x;
            ph = vp->Size.y;
        }
    }
    Frame f;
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

Frame mouse_frame() {
    int win_w = 0, win_h = 0;
    if (port_video_window_size(&win_w, &win_h)) {
        int fit_x = 0, fit_y = 0, fit_w = 0, fit_h = 0;
        port_video_fit(win_w, win_h, &fit_x, &fit_y, &fit_w, &fit_h);
        return frame_of(fit_x, fit_y, fit_w, fit_h);
    }
    return frame_of(last_vp_x, last_vp_y, last_vp_w, last_vp_h);
}

bool equip_up() {
    const PortEquipUiState &st = port_equip_ui;
    return st.vblank != 0 && port_vblank_count() - st.vblank <= EQUIP_FRESH_VBLANKS && st.alpha > 0.005f;
}

int scroll_from_track_y(float my, int count) {
    int max_s = std::max(0, count - VISIBLE_CANDIDATES);
    if (max_s <= 0)
        return 0;
    float t = std::clamp((my - k_sb_top) / (k_sb_bot - k_sb_top), 0.0f, 1.0f);
    return std::clamp((int)std::lround(t * (float)max_s), 0, max_s);
}

// Etched stone silhouette glyphs drawn inside empty equipment sockets
void draw_empty_slot_emblem(ImDrawList *dl, int slot, ImVec2 p0, ImVec2 p1, float s, float alpha) {
    ImU32 c = col_u32(ImVec4(0.56f, 0.62f, 0.70f, 0.42f), alpha);
    float cx = (p0.x + p1.x) * 0.5f;
    float cy = (p0.y + p1.y) * 0.5f;
    float r = std::min(p1.x - p0.x, p1.y - p0.y) * 0.28f;
    float th = std::fmax(1.2f, 1.4f * s);

    switch (slot) {
    case EQUIP_UI_WEAPON1:
    case EQUIP_UI_WEAPON2:
        dl->AddLine(ImVec2(cx - r * 0.7f, cy + r * 0.7f), ImVec2(cx + r * 0.85f, cy - r * 0.85f), c, th * 1.3f);
        dl->AddLine(ImVec2(cx - r * 0.75f, cy + r * 0.1f), ImVec2(cx - r * 0.1f, cy + r * 0.75f), c, th * 1.1f);
        break;
    case EQUIP_UI_SHIELD: {
        ImVec2 pts[5] = {
            ImVec2(cx - r * 0.75f, cy - r * 0.85f),
            ImVec2(cx + r * 0.75f, cy - r * 0.85f),
            ImVec2(cx + r * 0.70f, cy + r * 0.15f),
            ImVec2(cx, cy + r * 0.95f),
            ImVec2(cx - r * 0.70f, cy + r * 0.15f),
        };
        dl->AddPolyline(pts, 5, c, ImDrawFlags_Closed, th);
        break;
    }
    case EQUIP_UI_MAGIC:
        dl->AddCircle(ImVec2(cx, cy), r * 0.78f, c, 12, th);
        dl->AddTriangle(ImVec2(cx, cy - r * 0.72f), ImVec2(cx + r * 0.62f, cy + r * 0.42f),
                        ImVec2(cx - r * 0.62f, cy + r * 0.42f), c, th);
        break;
    case EQUIP_UI_HELM:
        dl->AddCircle(ImVec2(cx, cy - r * 0.15f), r * 0.72f, c, 16, th);
        dl->AddLine(ImVec2(cx, cy - r * 0.25f), ImVec2(cx, cy + r * 0.65f), c, th);
        break;
    case EQUIP_UI_ARMOR:
        dl->AddQuad(ImVec2(cx - r * 0.8f, cy - r * 0.75f), ImVec2(cx + r * 0.8f, cy - r * 0.75f),
                    ImVec2(cx + r * 0.6f, cy + r * 0.80f), ImVec2(cx - r * 0.6f, cy + r * 0.80f), c, th);
        break;
    case EQUIP_UI_GAUNTLET:
        dl->AddRect(ImVec2(cx - r * 0.55f, cy - r * 0.70f), ImVec2(cx + r * 0.55f, cy + r * 0.70f), c, 0.0f, 0, th);
        dl->AddLine(ImVec2(cx - r * 0.20f, cy - r * 0.70f), ImVec2(cx - r * 0.20f, cy - r * 0.10f), c, th);
        dl->AddLine(ImVec2(cx + r * 0.20f, cy - r * 0.70f), ImVec2(cx + r * 0.20f, cy - r * 0.10f), c, th);
        break;
    case EQUIP_UI_BOOT:
        dl->AddLine(ImVec2(cx - r * 0.35f, cy - r * 0.8f), ImVec2(cx - r * 0.35f, cy + r * 0.6f), c, th);
        dl->AddLine(ImVec2(cx - r * 0.35f, cy + r * 0.6f), ImVec2(cx + r * 0.75f, cy + r * 0.6f), c, th);
        dl->AddLine(ImVec2(cx + r * 0.25f, cy - r * 0.8f), ImVec2(cx + r * 0.25f, cy + r * 0.25f), c, th);
        dl->AddLine(ImVec2(cx + r * 0.25f, cy + r * 0.25f), ImVec2(cx + r * 0.75f, cy + r * 0.6f), c, th);
        break;
    case EQUIP_UI_RING:
        dl->AddCircle(ImVec2(cx, cy + r * 0.1f), r * 0.68f, c, 18, th * 1.2f);
        dl->AddCircle(ImVec2(cx, cy - r * 0.62f), r * 0.24f, c, 12, th);
        break;
    case EQUIP_UI_BRACELET:
        dl->AddCircle(ImVec2(cx, cy), r * 0.78f, c, 18, th * 1.4f);
        break;
    case EQUIP_UI_AMULET:
        dl->AddTriangle(ImVec2(cx - r * 0.65f, cy - r * 0.75f), ImVec2(cx + r * 0.65f, cy - r * 0.75f),
                        ImVec2(cx, cy + r * 0.2f), c, th);
        dl->AddCircle(ImVec2(cx, cy + r * 0.45f), r * 0.36f, c, 14, th);
        break;
    }
}

void draw_footer_word(ImDrawList *dl, const Frame &f, const RectF &r, const char *label, bool hovered, bool active,
                      float alpha) {
    float fs = 21.0f * f.sy;
    float tw = kf4_menu::text_w(fs, label);
    ImVec2 center = f.at(r.cx(), 402.0f);
    if (hovered || active) {
        float pad = 9.0f * f.sx;
        kf4_menu::draw_cursor_bar(dl, ImVec2(std::floor(center.x - tw * 0.5f - pad), center.y + 1.0f),
                                 ImVec2(std::floor(center.x + tw * 0.5f + pad), std::floor(center.y + fs)),
                                 alpha * 0.68f);
    }
    ImVec4 tc = (hovered || active) ? col_gold_bright : col_ivory;
    kf4_menu::draw_text(dl, fs, ImVec2(std::floor(center.x - tw * 0.5f), center.y), tc, alpha, label);
}

void draw_left_slots_panel(ImDrawList *dl, const Frame &f, const PortEquipUiState &st, float alpha) {
    ImVec2 lp0 = f.at(k_left_panel_rect.x0, k_left_panel_rect.y0);
    ImVec2 lp1 = f.at(k_left_panel_rect.x1, k_left_panel_rect.y1);
    kf4_menu::draw_panel(dl, lp0, lp1, f.sx, f.sy, alpha, 0.90f, false);

    // Row 1 group headers
    float hdr_fs = 13.0f * f.sy;
    kf4_menu::draw_centered_text(dl, hdr_fs, f.at(97.0f, 75.0f).x, f.at(97.0f, 75.0f).y, col_accent, alpha, "WEAPONS");
    kf4_menu::draw_centered_text(dl, hdr_fs, f.at(209.0f, 75.0f).x, f.at(209.0f, 75.0f).y, col_accent, alpha,
                                 "SHIELD");
    kf4_menu::draw_centered_text(dl, hdr_fs, f.at(269.0f, 75.0f).x, f.at(269.0f, 75.0f).y, col_accent, alpha, "MAGIC");

    // Native vertical divider separating Weapons (1+2) from Shield/Magic
    ImVec2 vd0 = f.at(175.0f, 77.0f);
    ImVec2 vd1 = f.at(175.0f, 144.0f);
    kf4_menu::draw_divider_v(dl, vd0.x, vd0.y, vd1.y, f.sx, alpha * 0.85f);

    // Row 2 & Row 3 slot labels
    float lbl_fs = 12.2f * f.sy;
    for (int s = EQUIP_UI_HELM; s < EQUIP_UI_SLOT_COUNT; s++) {
        float ly = (s <= EQUIP_UI_BOOT) ? 147.0f : 225.0f;
        bool active_lbl = (st.editing_slot == s) || (st.editing_slot < 0 && st.selected_slot == s) || (hover_slot == s);
        ImVec2 lp = f.at(k_slot_rects[s].cx(), ly);
        kf4_menu::draw_centered_text(dl, lbl_fs, lp.x, lp.y, active_lbl ? col_gold : col_label, alpha,
                                     k_slot_short_labels[s]);
    }

    // Clickable Switch Weapons button between Weapon 1 and Weapon 2
    {
        ImVec2 sb0 = f.at(k_swap_btn_rect.x0, k_swap_btn_rect.y0);
        ImVec2 sb1 = f.at(k_swap_btn_rect.x1, k_swap_btn_rect.y1);
        kf4_menu::draw_slot_socket(dl, sb0, sb1, f.sx, f.sy, alpha, true, hover_swap, false);

        float cx = (sb0.x + sb1.x) * 0.5f;
        float cy = sb0.y + (sb1.y - sb0.y) * 0.34f;
        float aw = 7.0f * f.sx;
        float ah = 3.2f * f.sy;
        ImU32 ac = col_u32(hover_swap ? col_gold_bright : col_gold, alpha);
        float th = std::fmax(1.2f, 1.4f * f.sy);
        dl->AddLine(ImVec2(cx - aw, cy - ah), ImVec2(cx + aw, cy - ah), ac, th);
        dl->AddTriangleFilled(ImVec2(cx + aw + 2.5f * f.sx, cy - ah),
                              ImVec2(cx + aw - 2.0f * f.sx, cy - ah - 2.8f * f.sy),
                              ImVec2(cx + aw - 2.0f * f.sx, cy - ah + 2.8f * f.sy), ac);
        dl->AddLine(ImVec2(cx + aw, cy + ah), ImVec2(cx - aw, cy + ah), ac, th);
        dl->AddTriangleFilled(ImVec2(cx - aw - 2.5f * f.sx, cy + ah),
                              ImVec2(cx - aw + 2.0f * f.sx, cy + ah - 2.8f * f.sy),
                              ImVec2(cx - aw + 2.0f * f.sx, cy + ah + 2.8f * f.sy), ac);

        float kfs = 11.5f * f.sy;
        char kbuf[28];
        std::snprintf(kbuf, sizeof(kbuf), "%s", st.swap_key[0] ? st.swap_key : "R");
        kf4_menu::truncate_text_to_w(kbuf, kfs, (k_swap_btn_rect.w() - 3.0f) * f.sx);
        ImVec2 kp = f.at(k_swap_btn_rect.cx(), k_swap_btn_rect.y0 + 19.0f);
        kf4_menu::draw_centered_text(dl, kfs, kp.x, kp.y, hover_swap ? col_gold_bright : col_label, alpha, kbuf);
    }

    // All 11 Equipment Squares
    for (int s = 0; s < EQUIP_UI_SLOT_COUNT; s++) {
        const PortEquipSlotSnapshot &slot = st.slots[s];
        const RectF &r = k_slot_rects[s];
        ImVec2 p0 = f.at(r.x0, r.y0);
        ImVec2 p1 = f.at(r.x1, r.y1);
        float w = p1.x - p0.x;

        bool editing_this = (st.editing_slot == s);
        bool focused = editing_this || (!st.show_description && st.editing_slot < 0 && st.selected_slot == s) ||
                       (!st.show_description && hover_slot == s);
        bool occupied = (slot.is_empty == 0);

        kf4_menu::draw_slot_socket(dl, p0, p1, f.sx, f.sy, alpha, occupied, focused, slot.is_active_weapon != 0);

        if (occupied && slot.file_number >= 0) {
            float inset = std::floor(w * 0.10f);
            ImVec2 ip0(p0.x + inset, p0.y + inset);
            ImVec2 ip1(p1.x - inset, p1.y - inset);
            float icon_alpha = slot.is_stowed ? alpha * 0.42f : alpha;
            kf4_icons::draw_icon(dl, slot.file_number, slot.is_magic != 0, ip0, ip1, icon_alpha, true);
        } else {
            draw_empty_slot_emblem(dl, s, p0, p1, f.sy, alpha);
        }

        // Bottom-left crisp "1" / "2" numeral directly in the corner (no modern plate)
        if (s == EQUIP_UI_WEAPON1 || s == EQUIP_UI_WEAPON2) {
            const char *num = (s == EQUIP_UI_WEAPON1) ? "1" : "2";
            float nfs = 13.0f * f.sy;
            kf4_menu::draw_text_outlined(dl, nfs, ImVec2(std::floor(p0.x + 4.0f * f.sx), std::floor(p1.y - nfs - 1.5f * f.sy)),
                                         slot.is_active_weapon ? col_gold_bright : col_label, alpha, num);
        }

        // Tiny top-right "2H" tag if Shield is stowed behind a two-handed weapon/bow
        if (s == EQUIP_UI_SHIELD && slot.is_stowed) {
            float tfs = 11.5f * f.sy;
            float tw = kf4_menu::text_w(tfs, "2H");
            kf4_menu::draw_text_outlined(dl, tfs, ImVec2(p1.x - tw - 4.0f * f.sx, p0.y + 2.5f * f.sy), col_warn, alpha,
                                         "2H");
        }
    }

    // Native horizontal divider & caption strip summarizing focused slot
    ImVec2 hd0 = f.at(28.0f, 304.0f);
    ImVec2 hd1 = f.at(296.0f, 304.0f);
    kf4_menu::draw_divider_h(dl, hd0.x, hd1.x, hd0.y, f.sy, alpha * 0.90f);

    int cap_slot = (st.editing_slot >= 0) ? st.editing_slot : ((hover_slot >= 0) ? hover_slot : st.selected_slot);
    if (cap_slot < 0 || cap_slot >= EQUIP_UI_SLOT_COUNT)
        cap_slot = 0;
    const PortEquipSlotSnapshot &cs = st.slots[cap_slot];

    char slot_hdr[64];
    if ((cap_slot == EQUIP_UI_WEAPON1 || cap_slot == EQUIP_UI_WEAPON2) && cs.is_active_weapon) {
        std::snprintf(slot_hdr, sizeof(slot_hdr), "%s (Active)", k_slot_titles[cap_slot]);
    } else if (cap_slot == EQUIP_UI_SHIELD && cs.is_stowed) {
        std::snprintf(slot_hdr, sizeof(slot_hdr), "%s (Stowed)", k_slot_titles[cap_slot]);
    } else {
        std::snprintf(slot_hdr, sizeof(slot_hdr), "%s", k_slot_titles[cap_slot]);
    }
    kf4_menu::draw_text(dl, 13.5f * f.sy, f.at(30.0f, 309.0f), col_accent, alpha, slot_hdr);

    // Total carry weight on top-right of caption strip
    {
        char wt_buf[36];
        std::snprintf(wt_buf, sizeof(wt_buf), "Wt %.1f/%.1f", st.total_weight * 0.1, st.max_weight * 0.1);
        float wfs = 13.0f * f.sy;
        float ww = kf4_menu::text_w(wfs, wt_buf);
        ImVec2 wp = f.at(294.0f, 309.0f);
        kf4_menu::draw_text(dl, wfs, ImVec2(wp.x - ww, wp.y), st.total_weight > st.max_weight ? col_bad : col_label,
                            alpha, wt_buf);
    }

    char name_buf[PORT_EQUIP_NAME];
    std::snprintf(name_buf, sizeof(name_buf), "%s", cs.name[0] ? cs.name : "Empty");
    float nfs = 18.0f * f.sy;
    float max_nw = 262.0f * f.sx;
    while (nfs > 13.5f * f.sy && kf4_menu::text_w(nfs, name_buf) > max_nw)
        nfs -= 0.5f;
    kf4_menu::draw_text(dl, nfs, f.at(30.0f, 325.0f), cs.is_empty ? col_muted : col_gold_bright, alpha, name_buf);

    char sub_buf[96];
    if (cs.is_empty) {
        std::snprintf(sub_buf, sizeof(sub_buf), "Click slot to equip");
    } else if (cs.durability >= 0) {
        std::snprintf(sub_buf, sizeof(sub_buf), "%s  -  Dur %d%%", cs.subtitle, cs.durability);
    } else {
        std::snprintf(sub_buf, sizeof(sub_buf), "%s", cs.subtitle);
    }
    kf4_menu::draw_text(dl, 13.0f * f.sy, f.at(30.0f, 345.0f), col_ivory, alpha * 0.90f, sub_buf);
}

void draw_description_overlay(ImDrawList *dl, const Frame &f, const PortEquipUiState &st, float alpha) {
    ImVec2 dp0 = f.at(k_desc_panel_rect.x0, k_desc_panel_rect.y0);
    ImVec2 dp1 = f.at(k_desc_panel_rect.x1, k_desc_panel_rect.y1);
    kf4_menu::draw_panel(dl, dp0, dp1, f.sx, f.sy, alpha, 0.96f, true);

    ImVec2 c0 = f.at(k_desc_close_rect.x0, k_desc_close_rect.y0);
    ImVec2 c1 = f.at(k_desc_close_rect.x1, k_desc_close_rect.y1);
    kf4_menu::draw_close_x(dl, c0, c1, f.sy, alpha, hover_desc_close);

    int file_number = -1;
    bool is_magic = false;
    bool is_empty = true;
    const char *title = "None";
    const char *sub = "";
    const char *desc = "";
    const char *bonus = "";

    if (st.editing_slot >= 0 && st.editing_cursor >= 0 && st.editing_cursor < st.candidate_count) {
        const PortEquipCandidate &cand = st.candidates[st.editing_cursor];
        file_number = cand.file_number;
        is_magic = cand.is_magic != 0;
        is_empty = cand.is_none != 0;
        title = cand.name;
        desc = cand.description;
        bonus = cand.bonus_text;
        sub = k_slot_titles[st.editing_slot];
    } else {
        int s = (st.selected_slot >= 0 && st.selected_slot < EQUIP_UI_SLOT_COUNT) ? st.selected_slot : 0;
        const PortEquipSlotSnapshot &slot = st.slots[s];
        file_number = slot.file_number;
        is_magic = slot.is_magic != 0;
        is_empty = slot.is_empty != 0;
        title = slot.name;
        sub = slot.subtitle;
        desc = slot.description;
        bonus = slot.bonus_text;
    }

    float text_x = 32.0f;
    if (!is_empty && file_number >= 0) {
        ImVec2 ip0 = f.at(32.0f, 82.0f);
        ImVec2 ip1 = f.at(78.0f, 128.0f);
        kf4_menu::draw_slot_socket(dl, ip0, ip1, f.sx, f.sy, alpha, true, true, false);
        float ins = 4.5f * f.sy;
        kf4_icons::draw_icon(dl, file_number, is_magic, ImVec2(ip0.x + ins, ip0.y + ins),
                             ImVec2(ip1.x - ins, ip1.y - ins), alpha, true);
        text_x = 86.0f;
    }

    char tbuf[PORT_EQUIP_NAME];
    std::snprintf(tbuf, sizeof(tbuf), "%s", title);
    float tfs = 18.0f * f.sy;
    float max_tw = (k_desc_close_rect.x0 - text_x - 4.0f) * f.sx;
    while (tfs > 13.0f * f.sy && kf4_menu::text_w(tfs, tbuf) > max_tw)
        tfs -= 0.5f;
    kf4_menu::draw_text(dl, tfs, f.at(text_x, 84.0f), col_gold_bright, alpha, tbuf);
    kf4_menu::draw_text(dl, 13.5f * f.sy, f.at(text_x, 106.0f), col_accent, alpha, sub);

    ImVec2 dh0 = f.at(30.0f, 136.0f);
    ImVec2 dh1 = f.at(294.0f, 136.0f);
    kf4_menu::draw_divider_h(dl, dh0.x, dh1.x, dh0.y, f.sy, alpha * 0.90f);

    const char *body =
        (desc[0] != '\0') ? desc : (is_empty ? "No item equipped in this slot." : "No description available.");
    float body_w = (k_desc_panel_rect.x1 - 32.0f - 22.0f) * f.sx;
    kf4_menu::draw_text_wrapped(dl, 15.0f * f.sy, f.at(32.0f, 144.0f), body_w, col_ivory, alpha, body);

    if (bonus[0] != '\0') {
        ImVec2 bh0 = f.at(30.0f, 290.0f);
        ImVec2 bh1 = f.at(294.0f, 290.0f);
        kf4_menu::draw_divider_h(dl, bh0.x, bh1.x, bh0.y, f.sy, alpha * 0.85f);
        kf4_menu::draw_text(dl, 13.0f * f.sy, f.at(32.0f, 296.0f), col_accent, alpha, "Special Properties");
        kf4_menu::draw_text_wrapped(dl, 13.5f * f.sy, f.at(32.0f, 313.0f), body_w, col_good, alpha, bonus);
    }
}

void draw_right_edit_panel(ImDrawList *dl, const Frame &f, const PortEquipUiState &st, float alpha) {
    // Native equip_parts[0,1,2,3,21] already provide the smoked backdrop and scribbled outer borders
    // around (324, 36)->(617, 368). Add only a subtle interior smoke pass so list text stays sharp.
    kf4_menu::draw_smoke_bg(dl, f.at(330.0f, 44.0f), f.at(610.0f, 360.0f), alpha, 0.42f);

    char hdr[64];
    std::snprintf(hdr, sizeof(hdr), "Select %s", k_slot_titles[st.editing_slot]);
    kf4_menu::draw_text(dl, 17.5f * f.sy, f.at(336.0f, 44.0f), col_gold_bright, alpha, hdr);

    const char *hint = "Dbl-Click: Equip";
    float hfs = 12.0f * f.sy;
    float hw = kf4_menu::text_w(hfs, hint);
    kf4_menu::draw_text(dl, hfs, ImVec2(f.at(k_edit_close_rect.x0 - 6.0f, 47.0f).x - hw, f.at(0.0f, 47.0f).y),
                        col_label, alpha, hint);

    ImVec2 c0 = f.at(k_edit_close_rect.x0, k_edit_close_rect.y0);
    ImVec2 c1 = f.at(k_edit_close_rect.x1, k_edit_close_rect.y1);
    kf4_menu::draw_close_x(dl, c0, c1, f.sy, alpha, hover_edit_close);

    kf4_menu::draw_divider_h(dl, f.at(332.0f, 65.0f).x, f.at(608.0f, 65.0f).x, f.at(332.0f, 65.0f).y, f.sy,
                             alpha * 0.90f);

    // Scrollable candidate list
    int count = st.candidate_count;
    int max_scroll = std::max(0, count - VISIBLE_CANDIDATES);
    int scroll = std::clamp(st.editing_scroll, 0, max_scroll);

    for (int vis = 0; vis < VISIBLE_CANDIDATES; vis++) {
        int idx = scroll + vis;
        if (idx >= count)
            break;
        const PortEquipCandidate &cand = st.candidates[idx];
        float ry0 = k_list_y0 + (float)vis * k_row_h;
        float ry1 = ry0 + k_row_h - 1.0f;
        ImVec2 row0 = f.at(k_list_x0, ry0);
        ImVec2 row1 = f.at(k_list_x1, ry1);

        bool selected = (idx == st.editing_cursor);
        bool hovered = (vis == hover_cand_row);
        if (selected) {
            kf4_menu::draw_cursor_bar(dl, row0, row1, alpha);
        } else if (hovered) {
            kf4_menu::draw_cursor_bar(dl, row0, row1, alpha * 0.45f);
        }

        if (!cand.is_none && cand.file_number >= 0) {
            ImVec2 ic0 = f.at(k_list_x0 + 3.0f, ry0 + 2.0f);
            ImVec2 ic1 = f.at(k_list_x0 + 21.0f, ry0 + 20.0f);
            kf4_icons::draw_icon(dl, cand.file_number, cand.is_magic != 0, ic0, ic1, alpha, false);
        } else {
            dl->AddLine(f.at(k_list_x0 + 7.0f, ry0 + 11.0f), f.at(k_list_x0 + 17.0f, ry0 + 11.0f),
                        col_u32(col_muted, alpha), 1.3f);
        }

        float right_margin = k_list_x1 - 4.0f;
        char quick_stat[24];
        if (cand.is_none) {
            quick_stat[0] = '\0';
        } else if (cand.is_magic) {
            std::snprintf(quick_stat, sizeof(quick_stat), "MP %d", cand.mp_cost);
        } else {
            int sum3 = cand.stats[0] + cand.stats[1] + cand.stats[2];
            int best = std::max({cand.stats[0], cand.stats[1], cand.stats[2]});
            if (best == 0) {
                int esum = 0;
                for (int k = 3; k < 9; k++)
                    esum += std::abs(cand.stats[k]);
                if (esum > 0)
                    std::snprintf(quick_stat, sizeof(quick_stat), "%s %d",
                                  (st.editing_slot <= EQUIP_UI_WEAPON2) ? "ELE" : "RES", esum);
                else
                    std::snprintf(quick_stat, sizeof(quick_stat), "%.1f lb", cand.weight_tenths * 0.1);
            } else {
                std::snprintf(quick_stat, sizeof(quick_stat), "%s %d",
                              (st.editing_slot <= EQUIP_UI_WEAPON2) ? "ATK" : "DEF",
                              (st.editing_slot <= EQUIP_UI_WEAPON2) ? best : sum3 / 3);
            }
        }
        float qfs = 13.0f * f.sy;
        float qw = quick_stat[0] ? kf4_menu::text_w(qfs, quick_stat) : 0.0f;
        if (quick_stat[0]) {
            ImVec2 qp = f.at(right_margin, ry0 + 4.5f);
            kf4_menu::draw_text(dl, qfs, ImVec2(qp.x - qw, qp.y), selected ? col_ivory : col_label, alpha, quick_stat);
            right_margin -= (qw / f.sx) + 7.0f;
        }

        if (cand.badge[0] != '\0') {
            char btext[12];
            std::snprintf(btext, sizeof(btext), "[%s]", cand.badge);
            float bfs = 12.5f * f.sy;
            float bw = kf4_menu::text_w(bfs, btext);
            float bx1 = right_margin;
            float bx0 = bx1 - (bw / f.sx);
            kf4_menu::draw_text(dl, bfs, f.at(bx0, ry0 + 4.5f), col_gold_bright, alpha, btext);
            right_margin = bx0 - 5.0f;
        }

        char nbuf[PORT_EQUIP_NAME];
        std::snprintf(nbuf, sizeof(nbuf), "%s", cand.name);
        float cfs = 16.0f * f.sy;
        float max_nw = std::max(40.0f, (right_margin - (k_list_x0 + 25.0f)) * f.sx);
        kf4_menu::truncate_text_to_w(nbuf, cfs, max_nw);
        kf4_menu::draw_text(dl, cfs, f.at(k_list_x0 + 25.0f, ry0 + 3.0f),
                            selected ? col_gold_bright : (cand.is_none ? col_label : col_ivory), alpha, nbuf);
    }

    // Diegetic spectral scrollbar & scroll arrows
    {
        float sb_cx = (k_sb_x0 + k_sb_x1) * 0.5f;
        ImVec2 sb_top_p = f.at(sb_cx, k_sb_top);
        ImVec2 sb_bot_p = f.at(sb_cx, k_sb_bot);
        kf4_menu::draw_scrollbar_v(dl, sb_top_p.x, sb_top_p.y, sb_bot_p.y, f.sx, f.sy, alpha, scroll,
                                   VISIBLE_CANDIDATES, count, hover_sb, sb_dragging);
    }

    // ---- Lower Stats Pane --------------------------------------------------------------------
    kf4_menu::draw_divider_h(dl, f.at(332.0f, 207.0f).x, f.at(608.0f, 207.0f).x, f.at(332.0f, 207.0f).y, f.sy,
                             alpha * 0.90f);

    if (st.editing_cursor < 0 || st.editing_cursor >= count)
        return;
    const PortEquipCandidate &sel = st.candidates[st.editing_cursor];
    const PortEquipCandidate &cur = st.current_cmp;

    char sname[PORT_EQUIP_NAME];
    std::snprintf(sname, sizeof(sname), "%s", sel.name);
    float title_fs = 17.0f * f.sy;
    while (title_fs > 13.0f * f.sy && kf4_menu::text_w(title_fs, sname) > 270.0f * f.sx)
        title_fs -= 0.5f;
    kf4_menu::draw_text(dl, title_fs, f.at(336.0f, 211.0f), sel.is_none ? col_label : col_gold_bright, alpha, sname);

    char meta[96] = "";
    size_t mat = 0;
    if (sel.hand_kind >= 0) {
        const char *hk = sel.hand_kind == 2 ? "Bow" : (sel.hand_kind == 1 ? "Two-Hand" : "One-Hand");
        mat += (size_t)std::snprintf(meta + mat, sizeof(meta) - mat, "%s  -  Lv %d", hk, sel.level);
    } else if (sel.is_magic && !sel.is_none) {
        mat += (size_t)std::snprintf(meta + mat, sizeof(meta) - mat, "Spell Lv %d  -  MP %d", sel.level, sel.mp_cost);
    }
    if (sel.has_durability && mat + 1 < sizeof(meta)) {
        int w = std::snprintf(meta + mat, sizeof(meta) - mat, "%sDur %d%%", mat ? "  -  " : "", sel.durability);
        if (w > 0)
            mat += ((size_t)w < sizeof(meta) - mat) ? (size_t)w : (sizeof(meta) - mat - 1);
    }
    if (!sel.is_magic && !sel.is_none && mat + 1 < sizeof(meta)) {
        int w = std::snprintf(meta + mat, sizeof(meta) - mat, "%sWt %.1f", mat ? "  -  " : "",
                              sel.weight_tenths * 0.1);
        if (w > 0)
            mat += ((size_t)w < sizeof(meta) - mat) ? (size_t)w : (sizeof(meta) - mat - 1);
    }
    if (sel.reach_tenths_ft > 0 && mat + 1 < sizeof(meta)) {
        int w = std::snprintf(meta + mat, sizeof(meta) - mat, "%sLen %.1fft", mat ? "  -  " : "",
                              sel.reach_tenths_ft * 0.1);
        if (w > 0)
            mat += ((size_t)w < sizeof(meta) - mat) ? (size_t)w : (sizeof(meta) - mat - 1);
    }
    if (sel.ammo_count >= 0 && mat + 1 < sizeof(meta)) {
        std::snprintf(meta + mat, sizeof(meta) - mat, "%sArrows %d", mat ? "  -  " : "", sel.ammo_count);
    }
    if (meta[0] != '\0') {
        kf4_menu::draw_text(dl, 12.8f * f.sy, f.at(336.0f, 229.0f), col_accent, alpha, meta);
    } else if (sel.is_none) {
        kf4_menu::draw_text(dl, 12.8f * f.sy, f.at(336.0f, 229.0f), col_label, alpha,
                            "Double-click to remove current equipment");
    }

    // Weight comparison pill on metadata row right
    if (!sel.is_magic && sel.weight_tenths != cur.weight_tenths) {
        int dw = sel.weight_tenths - cur.weight_tenths;
        char wdiff[24];
        std::snprintf(wdiff, sizeof(wdiff), "%+.1f lb", dw * 0.1);
        float wfs = 12.8f * f.sy;
        kf4_menu::draw_text(dl, wfs,
                            ImVec2(f.at(606.0f, 229.0f).x - kf4_menu::text_w(wfs, wdiff), f.at(606.0f, 229.0f).y),
                            dw < 0 ? col_good : col_bad, alpha, wdiff);
    }

    // 9-stat 3x3 grid: Slash, Blunt, Stab / Fire, Earth, Wind / Water, Light, Dark
    static const char *const k_stat_names[9] = {
        "Slash", "Blunt", "Stab", "Fire", "Earth", "Wind", "Water", "Light", "Dark",
    };
    const float col_x[3] = {336.0f, 428.0f, 520.0f};
    const float row_y[3] = {248.0f, 266.0f, 284.0f};
    float sfs = 13.5f * f.sy;
    float dfs = 12.0f * f.sy;

    for (int k = 0; k < 9; k++) {
        int r = k / 3;
        int c = k % 3;
        float x = col_x[c];
        float y = row_y[r];
        int val = sel.stats[k];
        int diff = val - cur.stats[k];

        kf4_menu::draw_text(dl, sfs, f.at(x, y), col_label, alpha, k_stat_names[k]);

        char vstr[16];
        std::snprintf(vstr, sizeof(vstr), "%d", val);
        ImVec4 vc = (val == 0 && diff == 0) ? col_muted : (diff > 0 ? col_good : (diff < 0 ? col_bad : col_ivory));
        kf4_menu::draw_text(dl, sfs, f.at(x + 36.0f, y), vc, alpha, vstr);

        if (diff != 0) {
            char dstr[16];
            std::snprintf(dstr, sizeof(dstr), "(%+d)", diff);
            kf4_menu::draw_text(dl, dfs, f.at(x + 56.0f, y + 1.0f), diff > 0 ? col_good : col_bad, alpha, dstr);
        }
    }

    // Ailments + Bonus/Properties summary below the 9-stat grid
    kf4_menu::draw_divider_h(dl, f.at(332.0f, 304.0f).x, f.at(608.0f, 304.0f).x, f.at(332.0f, 304.0f).y, f.sy,
                             alpha * 0.85f);

    char extra[256] = "";
    size_t eat = 0;
    {
        static const char *const ail_names[6] = {"Poison", "Paralyze", "Dark", "Curse", "Slow", "Seal"};
        for (int a = 0; a < 6; a++) {
            if (sel.ailments[a] > 0 && eat + 1 < sizeof(extra)) {
                int w = std::snprintf(extra + eat, sizeof(extra) - eat, "%s%s +%d%%", eat ? ", " : "Guard: ",
                                      ail_names[a], sel.ailments[a]);
                if (w > 0)
                    eat += ((size_t)w < sizeof(extra) - eat) ? (size_t)w : (sizeof(extra) - eat - 1);
            }
        }
    }
    if (sel.bonus_text[0] != '\0' && eat + 1 < sizeof(extra)) {
        std::snprintf(extra + eat, sizeof(extra) - eat, "%s%s", eat ? "\n" : "", sel.bonus_text);
    }
    if (extra[0] != '\0') {
        kf4_menu::draw_text_wrapped(dl, 12.8f * f.sy, f.at(336.0f, 309.0f), (606.0f - 336.0f) * f.sx, col_good, alpha,
                                    extra);
    } else if (!sel.is_none) {
        kf4_menu::draw_text(dl, 12.8f * f.sy, f.at(336.0f, 311.0f), col_muted, alpha, "No special bonus effects");
    }
}

void update_hover(float mx, float my) {
    const PortEquipUiState &st = port_equip_ui;

    hover_slot = -1;
    hover_swap = false;
    hover_back = k_back_btn_rect.contains(mx, my);
    hover_desc_btn = k_desc_btn_rect.contains(mx, my);
    hover_desc_close = st.show_description != 0 && k_desc_close_rect.contains(mx, my);
    hover_edit_close = st.editing_slot >= 0 && k_edit_close_rect.contains(mx, my);
    hover_sb = (st.editing_slot >= 0 && mx >= k_sb_x0 - 4.0f && mx <= k_sb_x1 + 4.0f && my >= k_sb_top &&
                my <= k_sb_bot);
    hover_cand_row = -1;

    if (st.show_description == 0) {
        if (k_swap_btn_rect.contains(mx, my)) {
            hover_swap = true;
        } else {
            for (int s = 0; s < EQUIP_UI_SLOT_COUNT; s++) {
                if (k_slot_rects[s].contains(mx, my)) {
                    hover_slot = s;
                    break;
                }
            }
        }
    }

    if (st.editing_slot >= 0 && mx >= k_list_x0 && mx <= k_list_x1 && my >= k_list_y0) {
        int vis = (int)((my - k_list_y0) / k_row_h);
        if (vis >= 0 && vis < VISIBLE_CANDIDATES && st.editing_scroll + vis < st.candidate_count) {
            hover_cand_row = vis;
        }
    }
}

} // namespace

extern "C" int equip_ui_view_visible(void) {
    return equip_up() ? 1 : 0;
}

extern "C" void equip_ui_view_prepare_textures(void) {
    if (!equip_up())
        return;
    const PortEquipUiState &st = port_equip_ui;
    for (int s = 0; s < EQUIP_UI_SLOT_COUNT; s++) {
        if (!st.slots[s].is_empty && st.slots[s].file_number >= 0)
            kf4_icons::prepare_icon(st.slots[s].file_number, st.slots[s].is_magic != 0);
    }
    if (st.editing_slot >= 0) {
        for (int i = 0; i < st.candidate_count && i < PORT_EQUIP_MAX_CANDIDATES; i++) {
            if (!st.candidates[i].is_none && st.candidates[i].file_number >= 0)
                kf4_icons::prepare_icon(st.candidates[i].file_number, st.candidates[i].is_magic != 0);
        }
    }
}

extern "C" int equip_ui_view_event(const void *sdl_event) {
    const SDL_Event *event = static_cast<const SDL_Event *>(sdl_event);
    const PortEquipUiState &st = port_equip_ui;

    if (event == nullptr || port_overlay_open() || !equip_up() || st.input_enabled == 0) {
        sb_dragging = false;
        return 0;
    }

    if (event->type == SDL_EVENT_MOUSE_BUTTON_UP && event->button.button == SDL_BUTTON_LEFT) {
        sb_dragging = false;
        return 0;
    }

    if (event->type == SDL_EVENT_MOUSE_MOTION) {
        Frame f = mouse_frame();
        float mx = f.from_win_x((float)event->motion.x);
        float my = f.from_win_y((float)event->motion.y);
        update_hover(mx, my);
        if (sb_dragging) {
            if (st.editing_slot >= 0) {
                EquipUi_PushCommand(EQUIP_CMD_SCROLL_TO, scroll_from_track_y(my, st.candidate_count));
                return 1;
            }
            sb_dragging = false;
        }
        return 0;
    }

    if (event->type == SDL_EVENT_MOUSE_WHEEL && event->wheel.y != 0) {
        float wx = 0.0f, wy = 0.0f;
        SDL_GetMouseState(&wx, &wy);
        Frame f = mouse_frame();
        float mx = f.from_win_x(wx);
        float my = f.from_win_y(wy);
        if (st.editing_slot >= 0 && k_edit_panel_rect.contains(mx, my)) {
            int max_s = std::max(0, st.candidate_count - VISIBLE_CANDIDATES);
            int next_s = std::clamp(st.editing_scroll + (event->wheel.y > 0 ? -1 : 1), 0, max_s);
            EquipUi_PushCommand(EQUIP_CMD_SCROLL_TO, next_s);
        }
        return 1;
    }

    if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        Frame f = mouse_frame();
        float mx = f.from_win_x((float)event->button.x);
        float my = f.from_win_y((float)event->button.y);
        update_hover(mx, my);

        if (event->button.button == SDL_BUTTON_RIGHT) {
            if (st.show_description == 0 && st.editing_slot < 0) {
                for (int s = 0; s < EQUIP_UI_SLOT_COUNT; s++) {
                    if (k_slot_rects[s].contains(mx, my)) {
                        EquipUi_PushCommand(EQUIP_CMD_UNEQUIP_SLOT, s);
                        return 1;
                    }
                }
            }
            EquipUi_PushCommand(EQUIP_CMD_BACK, 0);
            return 1;
        }

        if (event->button.button != SDL_BUTTON_LEFT)
            return 0;

        // Unboxed Footer Words
        if (k_back_btn_rect.contains(mx, my)) {
            EquipUi_PushCommand(EQUIP_CMD_BACK, 0);
            return 1;
        }
        if (k_desc_btn_rect.contains(mx, my)) {
            EquipUi_PushCommand(EQUIP_CMD_TOGGLE_DESC, 0);
            return 1;
        }

        // Description close button
        if (st.show_description != 0 && k_desc_close_rect.contains(mx, my)) {
            EquipUi_PushCommand(EQUIP_CMD_CLOSE_DESC, 0);
            return 1;
        }

        // Left equipment squares & Swap Weapons button
        if (st.show_description == 0) {
            if (k_swap_btn_rect.contains(mx, my)) {
                EquipUi_PushCommand(EQUIP_CMD_SWAP_WEAPONS, 0);
                return 1;
            }
            for (int s = 0; s < EQUIP_UI_SLOT_COUNT; s++) {
                if (k_slot_rects[s].contains(mx, my)) {
                    last_clicked_cand = -1;
                    EquipUi_PushCommand(EQUIP_CMD_OPEN_SLOT, s);
                    return 1;
                }
            }
        }

        // Right editing list + scrollbar/arrows + X close
        if (st.editing_slot >= 0) {
            if (k_edit_close_rect.contains(mx, my)) {
                EquipUi_PushCommand(EQUIP_CMD_CLOSE_EDIT, 0);
                return 1;
            }
            if (mx >= k_sb_x0 - 4.0f && mx <= k_sb_x1 + 4.0f && my >= k_sb_top - 14.0f && my < k_sb_top) {
                EquipUi_PushCommand(EQUIP_CMD_SCROLL_TO, st.editing_scroll - 1);
                return 1;
            }
            if (mx >= k_sb_x0 - 4.0f && mx <= k_sb_x1 + 4.0f && my > k_sb_bot && my <= k_sb_bot + 14.0f) {
                EquipUi_PushCommand(EQUIP_CMD_SCROLL_TO, st.editing_scroll + 1);
                return 1;
            }
            if (mx >= k_sb_x0 - 2.0f && mx <= k_sb_x1 + 2.0f && my >= k_sb_top && my <= k_sb_bot) {
                sb_dragging = true;
                EquipUi_PushCommand(EQUIP_CMD_SCROLL_TO, scroll_from_track_y(my, st.candidate_count));
                return 1;
            }
            if (mx >= k_list_x0 && mx <= k_list_x1 && my >= k_list_y0) {
                int vis = (int)((my - k_list_y0) / k_row_h);
                int idx = st.editing_scroll + vis;
                if (vis >= 0 && vis < VISIBLE_CANDIDATES && idx >= 0 && idx < st.candidate_count) {
                    uint64_t now = SDL_GetTicks();
                    bool is_dbl = (event->button.clicks >= 2) ||
                                  (idx == last_clicked_cand && (now - last_click_ticks) <= DBLCLICK_MS);
                    if (is_dbl) {
                        last_clicked_cand = -1;
                        EquipUi_PushCommand(EQUIP_CMD_EQUIP_CANDIDATE, idx);
                    } else {
                        last_clicked_cand = idx;
                        last_click_ticks = now;
                        EquipUi_PushCommand(EQUIP_CMD_SELECT_CANDIDATE, idx);
                    }
                    return 1;
                }
            }
            return 1;
        }

        // Allow left-mouse drag to spin the 3D mannequin on the right when browsing
        if (mx >= PORT_EQUIP_RIGHT_X0 && mx <= PORT_EQUIP_RIGHT_X1 && my >= PORT_EQUIP_RIGHT_Y0 && my <= 338.0f) {
            return 0;
        }
        return 1;
    }

    return 0;
}

extern "C" void equip_ui_view_draw(int x, int y, int width, int height) {
    last_vp_x = x;
    last_vp_y = y;
    last_vp_w = width;
    last_vp_h = height;

    if (!equip_up())
        return;

    const PortEquipUiState &st = port_equip_ui;
    float alpha = std::clamp(st.alpha, 0.0f, 1.0f);
    if (alpha <= 0.01f)
        return;

    Frame f = frame_of(x, y, width, height);
    ImDrawList *dl = ImGui::GetBackgroundDrawList();

    draw_left_slots_panel(dl, f, st, alpha);

    if (st.editing_slot >= 0)
        draw_right_edit_panel(dl, f, st, alpha);

    if (st.show_description != 0)
        draw_description_overlay(dl, f, st, alpha);

    // Unboxed native footer words (no surrounding box/border)
    draw_footer_word(dl, f, k_back_btn_rect, "Back", hover_back, false, alpha);
    draw_footer_word(dl, f, k_desc_btn_rect, st.show_description ? "Hide Desc" : "Description", hover_desc_btn,
                     st.show_description != 0, alpha);
}

// The in-game Key Config and Option screen PC overlays (port/include/port/ingame_config.h):
// - On System -> Key Config (Menu_UpdateButtonConfig): draws the 2 PC Keyboard/Mouse binding slots
//   beside each of the 12 in-game actions, shows a live "Press key / mouse..." prompt when rebinding,
//   and lets the player click any slot directly with the mouse (left-click to bind, right-click to clear)
//   or press Cross / Enter on the selected row.
// - On System -> Option (Menu_UpdateOptions): draws 3 extra selectable rows below row 6 (Menu Backdrop)
//   for Mouse Mode (ON/OFF), Mouse Sensitivity (0.25x..4.00x), and Run Speed (0.50x..4.00x), operable
//   with Up/Down + Left/Right/Cross or by clicking with the mouse.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "imgui.h"
#include "kf4_menu_art.h"

extern "C" {
#include "port/automap.h"
#include "port/controls.h"
#include "port/host.h"
#include "port/ingame_config.h"
#include "port/present_vk.h"
#include "port/overlay.h"
#include "port/platform.h"
#include "port/present_vk.h"
#include "port/settings.h"
}

namespace {

const ImVec4 colour_text(0.86f, 0.85f, 0.81f, 1.0f);
const ImVec4 colour_label(0.66f, 0.66f, 0.64f, 1.0f);
const ImVec4 colour_selected(1.00f, 0.94f, 0.52f, 1.0f);
const ImVec4 colour_listen(0.95f, 0.80f, 0.34f, 1.0f);
const ImVec4 colour_accent(0.84f, 0.78f, 0.60f, 1.0f);

const unsigned long long MENU_FRESH = 3;

struct Frame {
    float x0, y0, sx, sy;

    ImVec2 at(float x, float y) const {
        return ImVec2(std::floor(x0 + x * sx + 0.5f), std::floor(y0 + y * sy + 0.5f));
    }
    float from_win_x(float wx) const { return sx > 0.0f ? (wx - x0) / sx : 0.0f; }
    float from_win_y(float wy) const { return sy > 0.0f ? (wy - y0) / sy : 0.0f; }
};

int last_vp_x, last_vp_y, last_vp_w, last_vp_h;
int last_wx = -1, last_wy = -1;
bool ev_moved, ev_left_click, ev_right_click;
int dragging_sb = 0; /* 0: none, 1: keyconf, 2: option */
bool keyconf_sb_hover = false;
bool option_sb_hover = false;

Frame frame_of(int x, int y, int width, int height) {
    ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    float fx = scale.x > 0.0f ? scale.x : 1.0f, fy = scale.y > 0.0f ? scale.y : 1.0f;
    float px = (float)x / fx, py = (float)y / fy, pw = (float)width / fx, ph = (float)height / fy;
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
            px = vp->Pos.x, py = vp->Pos.y, pw = vp->Size.x, ph = vp->Size.y;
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

ImU32 col(const ImVec4 &c, float alpha) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

void draw_text(ImDrawList *dl, float size, ImVec2 at, const ImVec4 &c, float alpha, const char *t) {
    kf4_menu::draw_text(dl, size, at, c, alpha, t);
}

float text_w(float size, const char *t) {
    return kf4_menu::text_w(size, t);
}

bool keyconf_up() {
    return port_keyconf_menu.vblank != 0 && port_vblank_count() - port_keyconf_menu.vblank <= MENU_FRESH &&
           port_keyconf_menu.alpha > 0.01f;
}

bool option_up() {
    return port_option_menu.vblank != 0 && port_vblank_count() - port_option_menu.vblank <= MENU_FRESH &&
           port_option_menu.alpha > 0.01f;
}

bool main_status_up() {
    return port_main_status_ui.vblank != 0 && port_vblank_count() - port_main_status_ui.vblank <= MENU_FRESH &&
           port_main_status_ui.alpha > 0.01f;
}

bool pause_banner_up() {
    return port_pause_menu_ui.vblank != 0 && port_vblank_count() - port_pause_menu_ui.vblank <= MENU_FRESH &&
           port_pause_menu_ui.alpha > 0.01f;
}

// ---- Key Configurator overlay (System -> Key Config) ---------------------------------------------
static int scroll_from_track_y(float my) {
    const float track_top = 112.0f;
    const float track_bot = 366.0f;
    const int max_scroll = PORT_KEYCONF_TOTAL - PORT_KEYCONF_VISIBLE;
    float t = (my - track_top) / (track_bot - track_top);
    t = std::fmin(1.0f, std::fmax(0.0f, t));
    int off = (int)std::lround(t * (float)max_scroll);
    if (off < 0)
        return 0;
    if (off > max_scroll)
        return max_scroll;
    return off;
}

static int option_scroll_from_track_y(float my) {
    const float track_top = 112.0f;
    const float track_bot = 320.0f;
    const int max_scroll = PORT_OPTION_TOTAL - PORT_OPTION_VISIBLE;
    float t = (my - track_top) / (track_bot - track_top);
    t = std::fmin(1.0f, std::fmax(0.0f, t));
    return std::clamp((int)std::lround(t * (float)max_scroll), 0, max_scroll);
}

static bool keyconf_row_info(int row, const PortKeyConfMenu &m, int *action_out, const char **label_out) {
    static const int ps2_row_map[PORT_KEYCONF_PC_BASE_ROWS] = { 0, 1, 4, 5, 6, 7, 8, 11 };
    static const char *const row_labels[PORT_KEYCONF_TOTAL] = {
        "Forward",        "Backward",      "Strafe L",       "Strafe R",
        "Attack",         "Magic",         "Action",         "Menu",
        "Dodge",          "Guard / Parry", "Switch Weapons", "Quick Slot 1",
        "Quick Slot 2",   "Quick Slot 3",  "Quick Slot 4",   "Quick Save",
        "Quick Load",     "Back to Defaults",
    };

    if (row < 0 || row >= PORT_KEYCONF_TOTAL)
        return false;
    *label_out = row_labels[row];
    if (row < PORT_KEYCONF_PC_BASE_ROWS) {
        *action_out = port_controls_action_for_pad_bit(m.pad_bits[ps2_row_map[row]]);
        return true;
    }
    switch (row) {
    case PORT_KEYCONF_ROW_DODGE:
        *action_out = ACTION_DODGE;
        return true;
    case PORT_KEYCONF_ROW_GUARD:
        *action_out = ACTION_GUARD;
        return true;
    case PORT_KEYCONF_ROW_WEAPON_SWAP:
        *action_out = ACTION_WEAPON_SWAP;
        return true;
    case PORT_KEYCONF_ROW_QS_1:
        *action_out = ACTION_QUICK_SLOT_1;
        return true;
    case PORT_KEYCONF_ROW_QS_2:
        *action_out = ACTION_QUICK_SLOT_2;
        return true;
    case PORT_KEYCONF_ROW_QS_3:
        *action_out = ACTION_QUICK_SLOT_3;
        return true;
    case PORT_KEYCONF_ROW_QS_4:
        *action_out = ACTION_QUICK_SLOT_4;
        return true;
    case PORT_KEYCONF_ROW_QUICK_SAVE:
        *action_out = ACTION_GAME_SAVE;
        return true;
    case PORT_KEYCONF_ROW_QUICK_LOAD:
        *action_out = ACTION_GAME_LOAD;
        return true;
    default:
        *action_out = -1;
        return true;
    }
}

void draw_keyconf(ImDrawList *dl, const Frame &f) {
    const PortKeyConfMenu &m = port_keyconf_menu;
    float alpha = std::fmin(1.0f, std::fmax(0.0f, m.alpha));
    if (alpha <= 0.01f || m.button_prompt != 0)
        return;

    int listen_action = -1, listen_slot = -1;
    bool is_listening = port_controls_listening(&listen_action, &listen_slot) != 0;
    int max_scroll = PORT_KEYCONF_TOTAL - PORT_KEYCONF_VISIBLE;
    int scroll = m.scroll_offset < 0 ? 0 : (m.scroll_offset > max_scroll ? max_scroll : m.scroll_offset);
    bool ps_style = port_controls_pad_style() == PORT_PAD_STYLE_PLAYSTATION;

    // Left header inside native keyconf_para panel (x = 64..282, y = 78..384)
    float hdr_size = 13.8f * f.sy;
    draw_text(dl, hdr_size, f.at(84.0f, 82.0f), colour_accent, alpha, "Action");
    kf4_menu::draw_divider_h(dl, f.at(66.0f, 97.0f).x, f.at(282.0f, 97.0f).x, f.at(66.0f, 97.0f).y, f.sy, alpha);

    // Diegetic right panel (x = 308..592, y = 74..386)
    kf4_menu::draw_panel(dl, f.at(308.0f, 74.0f), f.at(592.0f, 386.0f), f.sx, f.sy, alpha, 0.88f, false);
    kf4_menu::draw_centered_text(dl, hdr_size, f.at(378.0f, 82.0f).x, f.at(378.0f, 82.0f).y, colour_accent, alpha,
                                 "Keyboard / Mouse");
    kf4_menu::draw_centered_text(dl, hdr_size, f.at(504.0f, 82.0f).x, f.at(504.0f, 82.0f).y, colour_accent, alpha,
                                 "Controller");
    kf4_menu::draw_divider_h(dl, f.at(314.0f, 97.0f).x, f.at(566.0f, 97.0f).x, f.at(314.0f, 97.0f).y, f.sy, alpha);

    float label_font = 16.5f * f.sy;
    float row_font = 15.0f * f.sy;
    for (int vis = 0; vis < PORT_KEYCONF_VISIBLE; vis++) {
        int row = scroll + vis;
        int action = -1;
        const char *label = nullptr;
        if (!keyconf_row_info(row, m, &action, &label))
            continue;

        float y0 = 103.0f + vis * 21.0f;
        float y1 = y0 + 19.0f;
        bool selected = (m.button_line == row);
        bool row_listening = (row != PORT_KEYCONF_ROW_DEFAULT) && is_listening && action >= 0 && listen_action == action;

        if (selected) {
            kf4_menu::draw_cursor_bar(dl, f.at(64.0f, y0), f.at(280.0f, y1), alpha);
        }
        draw_text(dl, label_font, f.at(84.0f, y0 + 1.5f), selected ? colour_selected : colour_text, alpha, label);

        ImVec2 r0 = f.at(314.0f, y0), r1 = f.at(566.0f, y1);
        if (row == PORT_KEYCONF_ROW_DEFAULT) {
            if (selected) {
                kf4_menu::draw_cursor_bar(dl, r0, r1, alpha);
            }
            continue;
        }
        if (row_listening) {
            dl->AddRectFilled(r0, r1, col(ImVec4(0.32f, 0.25f, 0.08f, 0.80f), alpha));
            dl->AddRect(r0, r1, col(colour_listen, alpha), 0.0f, 0, 1.3f);
            const char *msg =
                (listen_slot == BINDING_PAD_SLOT) ? "Press controller button..." : "Press key / mouse...";
            float mfs = row_font * 0.92f;
            while (mfs > 10.5f * f.sy && text_w(mfs, msg) > 240.0f * f.sx)
                mfs -= 0.5f;
            kf4_menu::draw_centered_text(dl, mfs, f.at(440.0f, y0 + 2.0f).x, f.at(440.0f, y0 + 2.0f).y, colour_listen,
                                         alpha, msg);
            continue;
        }
        if (selected) {
            kf4_menu::draw_cursor_bar(dl, r0, r1, alpha);
        }

        // Column 0: Keyboard / Mouse
        {
            char name[64] = "-";
            if (action >= 0) {
                port_controls_binding_label(port_controls_binding(action, 0), name, sizeof(name));
            }
            ImVec2 s0 = f.at(318.0f, y0 + 1.5f), s1 = f.at(438.0f, y1 - 1.5f);
            bool active0 = selected && (m.active_col == 0);
            kf4_menu::draw_slot_socket(dl, s0, s1, f.sx, f.sy, alpha, action >= 0, false, active0);
            float fs = row_font;
            float max_w = (438.0f - 318.0f - 8.0f) * f.sx;
            while (fs > 10.0f * f.sy && text_w(fs, name) > max_w)
                fs -= 0.5f;
            float tx = std::floor((s0.x + s1.x - text_w(fs, name)) * 0.5f);
            float ty = std::floor((s0.y + s1.y - fs) * 0.5f);
            draw_text(dl, fs, ImVec2(tx, ty), active0 ? colour_selected : colour_text, alpha, name);
        }

        // Column 1: Controller glyph (PlayStation or Xbox)
        {
            int pad_b = (action >= 0) ? port_controls_binding(action, BINDING_PAD_SLOT) : BINDING_NONE;
            ImVec2 s0 = f.at(446.0f, y0 + 1.5f), s1 = f.at(562.0f, y1 - 1.5f);
            bool active1 = selected && (m.active_col == 1);
            kf4_menu::draw_slot_socket(dl, s0, s1, f.sx, f.sy, alpha, pad_b != BINDING_NONE, false, active1);
            if (pad_b != BINDING_NONE) {
                ImVec2 gc((s0.x + s1.x) * 0.5f, (s0.y + s1.y) * 0.5f);
                kf4_menu::draw_pad_glyph(dl, gc, 14.5f * f.sy, pad_b, ps_style, alpha, active1);
            } else {
                float ty = std::floor((s0.y + s1.y - row_font) * 0.5f);
                kf4_menu::draw_centered_text(dl, row_font, (s0.x + s1.x) * 0.5f, ty,
                                             active1 ? colour_selected : colour_label, alpha, "-");
            }
        }
    }

    // Diegetic spectral scrollbar & scroll arrows (x = 577, y = 112..366)
    {
        ImVec2 sb_top_p = f.at(577.0f, 112.0f);
        ImVec2 sb_bot_p = f.at(577.0f, 366.0f);
        kf4_menu::draw_scrollbar_v(dl, sb_top_p.x, sb_top_p.y, sb_bot_p.y, f.sx, f.sy, alpha, scroll,
                                   PORT_KEYCONF_VISIBLE, PORT_KEYCONF_TOTAL, keyconf_sb_hover, dragging_sb == 1);
    }
}

// ---- Option screen overlay (System -> Option) ----------------------------------------------------
void draw_option(ImDrawList *dl, const Frame &f) {
    const PortOptionMenu &m = port_option_menu;
    float alpha = std::fmin(1.0f, std::fmax(0.0f, m.alpha));
    if (alpha <= 0.01f)
        return;

    int max_scroll = PORT_OPTION_TOTAL - PORT_OPTION_VISIBLE;
    int scroll = std::clamp(m.scroll_offset, 0, max_scroll);
    float fs = 17.5f * f.sy;

    static const char *const row_labels[PORT_OPTION_TOTAL] = {
        "BGM Volume",        "SE Volume",      "Walk Effect",      "Vibration",       "Gauge",
        "Mini-Map",          "Run Speed",      "Field of View",    "Mouse Mode",      "Mouse Sensitivity",
        "Invert Y",          "Enable Debug F8","Back to Defaults",
    };

    for (int vis = 0; vis < PORT_OPTION_VISIBLE; vis++) {
        int row = scroll + vis;
        if (row < 0 || row >= PORT_OPTION_TOTAL)
            continue;
        float y0 = 100.0f + vis * 29.0f;
        float y1 = y0 + 25.0f;
        bool selected = (m.selection == row);

        if (row == PORT_OPTION_ROW_DEFAULTS) {
            ImVec2 d0 = f.at(96.0f, y0 - 2.0f);
            ImVec2 d1 = f.at(534.0f, y0 - 2.0f);
            kf4_menu::draw_divider_h(dl, d0.x, d1.x, d0.y, f.sy, alpha * 0.72f);
        }

        if (selected) {
            kf4_menu::draw_cursor_bar(dl, f.at(80.0f, y0), f.at(542.0f, y1), alpha);
        }

        draw_text(dl, fs, f.at(108.0f, y0 + 3.0f), selected ? colour_selected : colour_text, alpha, row_labels[row]);

        switch (row) {
        case PORT_OPTION_ROW_BGM:
        case PORT_OPTION_ROW_SE: {
            int val = (row == PORT_OPTION_ROW_BGM) ? m.bgm_vol : m.se_vol;
            float frac = std::clamp((float)val / 127.0f, 0.0f, 1.0f);
            int pct = (int)std::lround(frac * 100.0f);

            ImVec2 gp0 = f.at(360.0f, y0 + 8.0f);
            ImVec2 gp1 = f.at(482.0f, y0 + 17.0f);
            kf4_menu::draw_smoke_bg(dl, gp0, gp1, alpha, 0.85f);
            dl->AddRect(gp0, gp1,
                        col(selected ? ImVec4(0.92f, 0.84f, 0.44f, 0.82f) : ImVec4(0.48f, 0.66f, 0.88f, 0.56f), alpha),
                        0.0f, 0, 1.0f);
            float fill_w = (gp1.x - gp0.x - 2.0f) * frac;
            if (fill_w > 1.0f) {
                ImVec4 bar_c = selected ? ImVec4(0.96f, 0.86f, 0.44f, 0.92f) : ImVec4(0.56f, 0.74f, 0.94f, 0.86f);
                dl->AddRectFilled(ImVec2(gp0.x + 1.0f, gp0.y + 1.0f), ImVec2(gp0.x + 1.0f + fill_w, gp1.y - 1.0f),
                                  col(bar_c, alpha));
            }
            char vbuf[16];
            std::snprintf(vbuf, sizeof(vbuf), "%d%%", pct);
            draw_text(dl, fs * 0.88f, f.at(492.0f, y0 + 3.5f), selected ? colour_selected : colour_label, alpha, vbuf);
            break;
        }
        case PORT_OPTION_ROW_WALK:
        case PORT_OPTION_ROW_VIBRATION:
        case PORT_OPTION_ROW_GAUGE:
        case PORT_OPTION_ROW_MINIMAP:
        case PORT_OPTION_ROW_MOUSE_MODE:
        case PORT_OPTION_ROW_INVERT_Y:
        case PORT_OPTION_ROW_DEBUG_F8: {
            bool is_on = false;
            if (row == PORT_OPTION_ROW_WALK)
                is_on = m.walk_effect != 0;
            else if (row == PORT_OPTION_ROW_VIBRATION)
                is_on = m.vibration != 0;
            else if (row == PORT_OPTION_ROW_GAUGE)
                is_on = m.gauge != 0;
            else if (row == PORT_OPTION_ROW_MINIMAP)
                is_on = port_automap.enabled != 0;
            else if (row == PORT_OPTION_ROW_MOUSE_MODE)
                is_on = port_controls_mouse_mode() != 0;
            else if (row == PORT_OPTION_ROW_INVERT_Y)
                is_on = port_controls_mouse_invert() != 0;
            else
                is_on = port_debug_f8() != 0;

            const ImVec4 col_dim(0.42f, 0.44f, 0.48f, 0.58f);
            ImVec4 col_on = is_on ? (selected ? colour_selected : colour_text) : col_dim;
            ImVec4 col_off = !is_on ? (selected ? colour_selected : colour_text) : col_dim;
            draw_text(dl, fs, f.at(378.0f, y0 + 3.0f), col_on, alpha, "On");
            draw_text(dl, fs, f.at(450.0f, y0 + 3.0f), col_off, alpha, "Off");
            break;
        }
        case PORT_OPTION_ROW_RUN_SPEED:
        case PORT_OPTION_ROW_FOV:
        case PORT_OPTION_ROW_MOUSE_SENS: {
            char vbuf[32];
            if (row == PORT_OPTION_ROW_RUN_SPEED) {
                int pct = (int)std::lround(port_run_speed() * 100.0f);
                if (pct % 10 == 0)
                    std::snprintf(vbuf, sizeof(vbuf), "%d.%dx", pct / 100, (pct / 10) % 10);
                else
                    std::snprintf(vbuf, sizeof(vbuf), "%d.%02dx", pct / 100, pct % 100);
            } else if (row == PORT_OPTION_ROW_FOV) {
                std::snprintf(vbuf, sizeof(vbuf), "%d", (int)std::lround(port_fov()));
            } else {
                std::snprintf(vbuf, sizeof(vbuf), "%.2fx", port_controls_mouse_sensitivity());
            }
            ImVec4 arr_c = selected ? colour_selected : colour_label;
            draw_text(dl, fs, f.at(360.0f, y0 + 3.0f), arr_c, alpha, "<");
            kf4_menu::draw_centered_text(dl, fs, f.at(432.0f, y0 + 3.0f).x, f.at(432.0f, y0 + 3.0f).y,
                                         selected ? colour_selected : colour_text, alpha, vbuf);
            draw_text(dl, fs, f.at(496.0f, y0 + 3.0f), arr_c, alpha, ">");
            break;
        }
        case PORT_OPTION_ROW_DEFAULTS:
            draw_text(dl, fs * 0.92f, f.at(378.0f, y0 + 3.5f), selected ? colour_selected : colour_label, alpha,
                      "Reset Settings");
            break;
        }
    }

    ImVec2 sb_top_p = f.at(555.0f, 112.0f);
    ImVec2 sb_bot_p = f.at(555.0f, 320.0f);
    kf4_menu::draw_scrollbar_v(dl, sb_top_p.x, sb_top_p.y, sb_bot_p.y, f.sx, f.sy, alpha, scroll, PORT_OPTION_VISIBLE,
                               PORT_OPTION_TOTAL, option_sb_hover, dragging_sb == 2);
}

void draw_main_status_page_btn(ImDrawList *dl, const Frame &f) {
    const PortMainStatusUi &st = port_main_status_ui;
    float alpha = std::fmin(1.0f, std::fmax(0.0f, st.alpha));
    if (alpha <= 0.01f)
        return;

    float fs = 18.0f * f.sy;
    const char *p_pre = "Page ";
    const char *p_1 = "1";
    const char *p_sep = " / ";
    const char *p_2 = "2";
    float w_pre = text_w(fs, p_pre);
    float w_1 = text_w(fs, p_1);
    float w_sep = text_w(fs, p_sep);
    float w_2 = text_w(fs, p_2);
    float total_w = w_pre + w_1 + w_sep + w_2;

    ImVec2 center = f.at(469.0f, 340.0f);
    float x = std::floor(center.x - total_w * 0.5f);
    float y = center.y;

    if (st.hovered != 0) {
        float pad = 10.0f * f.sx;
        kf4_menu::draw_cursor_bar(dl, ImVec2(x - pad, y), ImVec2(x + total_w + pad, std::floor(y + fs)),
                                 alpha * 0.52f);
    }

    ImVec4 col_idle = st.hovered != 0 ? colour_text : colour_label;
    draw_text(dl, fs, ImVec2(x, y), colour_label, alpha, p_pre);
    x += w_pre;

    ImVec4 col_1 = (st.page == 0) ? colour_selected : col_idle;
    draw_text(dl, fs, ImVec2(x, y), col_1, alpha, p_1);
    if (st.page == 0) {
        float uy = std::floor(y + fs + 1.0f * f.sy);
        dl->AddRectFilled(ImVec2(x, uy), ImVec2(x + w_1, uy + std::fmax(1.0f, std::floor(1.5f * f.sy))),
                          col(colour_selected, alpha * 0.90f));
    }
    x += w_1;

    draw_text(dl, fs, ImVec2(x, y), colour_label, alpha, p_sep);
    x += w_sep;

    ImVec4 col_2 = (st.page != 0) ? colour_selected : col_idle;
    draw_text(dl, fs, ImVec2(x, y), col_2, alpha, p_2);
    if (st.page != 0) {
        float uy = std::floor(y + fs + 1.0f * f.sy);
        dl->AddRectFilled(ImVec2(x, uy), ImVec2(x + w_2, uy + std::fmax(1.0f, std::floor(1.5f * f.sy))),
                          col(colour_selected, alpha * 0.90f));
    }
}

void draw_pause_banner(ImDrawList *dl, const Frame &f) {
    float alpha = std::fmin(1.0f, std::fmax(0.0f, port_pause_menu_ui.alpha));
    if (alpha <= 0.01f)
        return;
    kf4_menu::draw_pause_banner(dl, f.at(256.0f, 88.0f), f.at(384.0f, 120.0f), alpha);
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

} // namespace

extern "C" int ingame_config_view_visible(void) {
    return keyconf_up() || option_up() || main_status_up() || pause_banner_up();
}

extern "C" int ingame_config_view_event(const void *sdl_event) {
    const SDL_Event *event = static_cast<const SDL_Event *>(sdl_event);
    if (port_overlay_open() || port_controls_listening(nullptr, nullptr)) {
        dragging_sb = 0;
        keyconf_sb_hover = false;
        option_sb_hover = false;
        return 0;
    }

    if (event->type == SDL_EVENT_MOUSE_BUTTON_UP && event->button.button == SDL_BUTTON_LEFT) {
        dragging_sb = 0;
        return 0;
    }

    if (event->type == SDL_EVENT_MOUSE_MOTION) {
        ev_moved = true;
        Frame f = mouse_frame();
        float mx = f.from_win_x((float)event->motion.x);
        float my = f.from_win_y((float)event->motion.y);
        keyconf_sb_hover = (keyconf_up() && port_keyconf_menu.button_prompt == 0 && mx >= 568.0f && mx <= 588.0f &&
                            my >= 112.0f && my <= 366.0f);
        option_sb_hover = (option_up() && mx >= 546.0f && mx <= 566.0f && my >= 112.0f && my <= 320.0f);

        if (dragging_sb == 1) {
            if (keyconf_up() && port_keyconf_menu.button_prompt == 0) {
                port_keyconf_request_scroll_to(scroll_from_track_y(my));
                return 1;
            }
            dragging_sb = 0;
        } else if (dragging_sb == 2) {
            if (option_up()) {
                port_option_request_scroll_to(option_scroll_from_track_y(my));
                return 1;
            }
            dragging_sb = 0;
        }
        if (keyconf_up() && port_keyconf_menu.button_prompt == 0 && mx >= 64.0f && mx <= 566.0f) {
            for (int vis = 0; vis < PORT_KEYCONF_VISIBLE; vis++) {
                float y0 = 103.0f + vis * 21.0f;
                if (my >= y0 && my <= y0 + 19.0f) {
                    int row = port_keyconf_menu.scroll_offset + vis;
                    if (row >= 0 && row < PORT_KEYCONF_TOTAL) {
                        int hover_slot = -1;
                        if (row != PORT_KEYCONF_ROW_DEFAULT) {
                            if (mx >= 316.0f && mx < 442.0f)
                                hover_slot = -2;
                            else if (mx >= 442.0f && mx <= 566.0f)
                                hover_slot = -3;
                        }
                        port_keyconf_request_click(row, hover_slot, 0);
                    }
                    break;
                }
            }
        }
        if (option_up() && mx >= 80.0f && mx <= 542.0f) {
            for (int vis = 0; vis < PORT_OPTION_VISIBLE; vis++) {
                float y0 = 100.0f + vis * 29.0f;
                if (my >= y0 && my <= y0 + 26.0f) {
                    int row = port_option_menu.scroll_offset + vis;
                    if (row >= 0 && row < PORT_OPTION_TOTAL) {
                        port_option_request_click(row, 999);
                    }
                    break;
                }
            }
        }
        return 0;
    }

    if (event->type == SDL_EVENT_MOUSE_WHEEL && (keyconf_up() || option_up()) && event->wheel.y != 0) {
        float wx = 0.0f, wy = 0.0f;
        SDL_GetMouseState(&wx, &wy);
        Frame f = mouse_frame();
        float mx = f.from_win_x(wx);
        float my = f.from_win_y(wy);
        if (keyconf_up() && port_keyconf_menu.button_prompt == 0 && mx >= 60.0f && mx <= 594.0f && my >= 72.0f &&
            my <= 388.0f) {
            port_keyconf_request_scroll(event->wheel.y > 0 ? -1 : 1);
            port_controls_consume_wheel();
            return 1;
        }
        if (option_up() && mx >= 64.0f && mx <= 572.0f && my >= 86.0f && my <= 348.0f) {
            port_option_request_scroll(event->wheel.y > 0 ? -1 : 1);
            port_controls_consume_wheel();
            return 1;
        }
    }

    if (event->type != SDL_EVENT_MOUSE_BUTTON_DOWN)
        return 0;

    if (event->button.button == SDL_BUTTON_LEFT)
        ev_left_click = true;
    else if (event->button.button == SDL_BUTTON_RIGHT)
        ev_right_click = true;

    // Right click in menus is always Circle (Back / Cancel)
    if (event->button.button != SDL_BUTTON_LEFT)
        return 0;

    Frame f = mouse_frame();
    float mx = f.from_win_x((float)event->button.x);
    float my = f.from_win_y((float)event->button.y);

    if (keyconf_up() && port_keyconf_menu.button_prompt == 0) {
        // Scrollbar up/down arrows and track (x = 566..588, y = 112..366)
        if (mx >= 566.0f && mx <= 588.0f && my >= 96.0f && my < 112.0f) {
            port_keyconf_request_scroll(-1);
            return 1;
        }
        if (mx >= 566.0f && mx <= 588.0f && my > 366.0f && my <= 384.0f) {
            port_keyconf_request_scroll(1);
            return 1;
        }
        if (mx >= 568.0f && mx <= 588.0f && my >= 112.0f && my <= 366.0f) {
            dragging_sb = 1;
            port_keyconf_request_scroll_to(scroll_from_track_y(my));
            return 1;
        }
        for (int vis = 0; vis < PORT_KEYCONF_VISIBLE; vis++) {
            float y0 = 103.0f + vis * 21.0f;
            float y1 = y0 + 19.0f;
            if (my >= y0 && my <= y1 && mx >= 64.0f && mx <= 566.0f) {
                int row = port_keyconf_menu.scroll_offset + vis;
                if (row >= 0 && row < PORT_KEYCONF_TOTAL) {
                    int col = (row == PORT_KEYCONF_ROW_DEFAULT) ? 0 : (mx >= 442.0f ? 1 : 0);
                    port_keyconf_request_click(row, col, 0);
                }
                return 1;
            }
        }
    }
    if (option_up()) {
        if (mx >= 544.0f && mx <= 568.0f && my >= 94.0f && my < 112.0f) {
            port_option_request_scroll(-1);
            return 1;
        }
        if (mx >= 544.0f && mx <= 568.0f && my > 320.0f && my <= 338.0f) {
            port_option_request_scroll(1);
            return 1;
        }
        if (mx >= 546.0f && mx <= 566.0f && my >= 112.0f && my <= 320.0f) {
            dragging_sb = 2;
            port_option_request_scroll_to(option_scroll_from_track_y(my));
            return 1;
        }
        if (mx >= 80.0f && mx <= 542.0f) {
            for (int vis = 0; vis < PORT_OPTION_VISIBLE; vis++) {
                float y0 = 100.0f + vis * 29.0f;
                float y1 = y0 + 26.0f;
                if (my >= y0 && my <= y1) {
                    int row = port_option_menu.scroll_offset + vis;
                    if (row < 0 || row >= PORT_OPTION_TOTAL)
                        return 1;
                    int delta = 1;
                    if (row == PORT_OPTION_ROW_BGM || row == PORT_OPTION_ROW_SE) {
                        if (mx >= 356.0f && mx <= 486.0f) {
                            float t = std::clamp((mx - 360.0f) / (482.0f - 360.0f), 0.0f, 1.0f);
                            int nv = (t >= 0.98f) ? 0x7F : ((int)std::lround(t * 31.0f) * 4);
                            delta = 1000 + nv;
                        } else if (mx >= 336.0f && mx < 356.0f) {
                            delta = -1;
                        } else if (mx > 486.0f) {
                            delta = 1;
                        } else {
                            delta = 999;
                        }
                    } else if (row == PORT_OPTION_ROW_WALK || row == PORT_OPTION_ROW_VIBRATION ||
                               row == PORT_OPTION_ROW_GAUGE || row == PORT_OPTION_ROW_MINIMAP ||
                               row == PORT_OPTION_ROW_MOUSE_MODE || row == PORT_OPTION_ROW_INVERT_Y ||
                               row == PORT_OPTION_ROW_DEBUG_F8) {
                        if (mx >= 356.0f && mx < 434.0f)
                            delta = 1001;
                        else if (mx >= 434.0f && mx <= 520.0f)
                            delta = 1000;
                        else
                            delta = 1;
                    } else if (row == PORT_OPTION_ROW_RUN_SPEED || row == PORT_OPTION_ROW_FOV ||
                               row == PORT_OPTION_ROW_MOUSE_SENS) {
                        delta = (mx >= 340.0f && mx < 432.0f) ? -1 : 1;
                    } else if (row == PORT_OPTION_ROW_DEFAULTS) {
                        delta = 0;
                    }
                    port_option_request_click(row, delta);
                    return 1;
                }
            }
        }
    }
    return 0;
}

extern "C" void ingame_config_view_poll_mouse(unsigned int *menu_buttons_io) {
    static bool suppress_left_hold = false;
    static bool suppress_right_hold = false;
    if (port_overlay_open() || port_controls_listening(nullptr, nullptr)) {
        ev_moved = ev_left_click = ev_right_click = false;
        suppress_left_hold = false;
        suppress_right_hold = false;
        return;
    }
    float wx = 0.0f, wy = 0.0f;
    SDL_MouseButtonFlags state = SDL_GetMouseState(&wx, &wy);
    int iwx = (int)wx, iwy = (int)wy;
    if (last_wx >= 0 && (iwx != last_wx || iwy != last_wy))
        ev_moved = true;
    last_wx = iwx;
    last_wy = iwy;
    Frame f = mouse_frame();
    float mx = f.from_win_x(wx);
    float my = f.from_win_y(wy);
    int left_held = (state & SDL_BUTTON_MASK(SDL_BUTTON_LEFT)) != 0 ? 1 : 0;
    int right_held = (state & SDL_BUTTON_MASK(SDL_BUTTON_RIGHT)) != 0 ? 1 : 0;
    if (!left_held)
        suppress_left_hold = false;
    if (!right_held)
        suppress_right_hold = false;
    unsigned int before = menu_buttons_io != nullptr ? *menu_buttons_io : 0u;
    if (suppress_left_hold && menu_buttons_io != nullptr)
        *menu_buttons_io &= ~0x4000u; /* PAD_CROSS */
    if (suppress_right_hold && menu_buttons_io != nullptr)
        *menu_buttons_io &= ~0x2000u; /* PAD_CIRCLE */
    IngameConfig_UpdateMenuMouse(mx, my, ev_moved ? 1 : 0, ev_left_click ? 1 : 0, ev_right_click ? 1 : 0, left_held,
                                 menu_buttons_io);
    if (left_held && menu_buttons_io != nullptr && (*menu_buttons_io & 0x4000u) == 0 && (before & 0x4000u) != 0)
        suppress_left_hold = true;
    if (right_held && menu_buttons_io != nullptr && (*menu_buttons_io & 0x2000u) == 0 && (before & 0x2000u) != 0)
        suppress_right_hold = true;
    ev_moved = false;
    ev_left_click = false;
    ev_right_click = false;
}

extern "C" void ingame_config_view_draw(int x, int y, int width, int height) {
    last_vp_x = x;
    last_vp_y = y;
    last_vp_w = width;
    last_vp_h = height;
    if (!ingame_config_view_visible())
        return;
    Frame f = frame_of(x, y, width, height);
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    if (keyconf_up())
        draw_keyconf(dl, f);
    if (option_up())
        draw_option(dl, f);
    if (main_status_up())
        draw_main_status_page_btn(dl, f);
    if (pause_banner_up())
        draw_pause_banner(dl, f);
}

// The layer over the game's picture (port/include/port/overlay.h): Dear ImGui (third_party/imgui) for what is still
// drawn with it (the automap mod's full map and minimap, the extended stats mod's lines and panel, combat enemy bars,
// weapon sets, quick slots, equipment / bestiary / key config views, debug F8 window, and custom menu cursor) on the
// window's SDL_Renderer or by the Vulkan presenter. Events go to the player menu first (port/include/port/player_ui.h).
#include <SDL3/SDL.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"
#ifdef KF4_HAVE_VULKAN_PRESENTER
#include "backends/imgui_impl_vulkan.h"
#endif
#include "imgui.h"

#include "automap_view.h" // the automap mod
#include "cursor_tex.h"
#include "kf4_menu_art.h"
#include "resist_icons.h"
#include "update_badge.h" // a new release, found by the launcher
#ifdef KF4_HAVE_PLAYER_UI
#include "../ui/ui_assets.hpp" // the menu's Mincho, carried inside the game
#endif

extern "C" {
#include "port/automap.h"
#include "port/bestiary.h"
#include "port/controls.h"
#include "port/equip_ui.h"
#include "port/host.h"
#include "port/ingame_config.h"
#include "port/mod_combat_overhaul.h"
#include "port/overlay.h"
#include "port/player_ui.h"
#include "port/platform.h"
#include "port/present_vk.h"
#include "port/quick_slots.h"
#include "port/settings.h"
#include "port/stats.h"
#include "port/teleport.h"
#include "port/weapon_sets.h"

int weapon_sets_view_visible(void);
void weapon_sets_view_draw(int x, int y, int width, int height);

int quick_slots_view_visible(void);
void quick_slots_view_prepare_textures(void);
void quick_slots_view_draw(int x, int y, int width, int height);

int ingame_config_view_visible(void);
int ingame_config_view_event(const void *sdl_event);
void ingame_config_view_draw(int x, int y, int width, int height);

int bestiary_view_visible(void);
int bestiary_view_event(const void *sdl_event);
void bestiary_view_draw(int x, int y, int width, int height);

int equip_ui_view_visible(void);
void equip_ui_view_prepare_textures(void);
int equip_ui_view_event(const void *sdl_event);
void equip_ui_view_draw(int x, int y, int width, int height);
}

namespace {

SDL_Window *window;
SDL_Renderer *renderer; // NULL on the Vulkan presenter
bool ready;
bool drawn; // the Vulkan presenter: this vblank's draw lists are ImGui's draw data
bool debug_f8_open;
float applied_ui_scale = 1.0f; // settings.json's overlay scale, as the style was last made with it
float applied_scale = 1.0f;
std::string ini_path;

// KF4_OVERLAY_SHOT: what a picture shows
enum class ShotKind { ui, closed, shown, map, mini, menu, profiler };

const struct {
    const char *name;
    ShotKind kind;
} shot_names[] = {{"closed", ShotKind::closed}, {"shown", ShotKind::shown}, {"map", ShotKind::map},
                  {"mini", ShotKind::mini},     {"menu", ShotKind::menu},   {"profiler", ShotKind::profiler}};

struct Shot {
    ShotKind kind;
    uint64_t vblank;
    std::string name;   // in the picture's file name
    std::string ui_tab; // ShotKind::ui: the player menu open on that tab
};
std::vector<Shot> shots;
size_t shot_next;
bool shot_mode;

void set_debug_f8_open(bool value) {
    if (value && !port_debug_f8())
        return;
    debug_f8_open = value;
}

// ---- Looks ---------------------------------------------------------------------------------------
ImFont *enemy_name_font = nullptr;

void load_enemy_name_font() {
    ImGuiIO &io = ImGui::GetIO();
    static const char *const candidates[] = {
        "C:/Windows/Fonts/times.ttf",
        "C:/Windows/Fonts/georgia.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
        "/usr/share/fonts/TTF/DejaVuSerif.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSerif-Regular.ttf",
        "/usr/share/fonts/liberation/LiberationSerif-Regular.ttf",
    };
    for (const char *path : candidates) {
        if (FILE *file = std::fopen(path, "rb")) {
            std::fclose(file);
            if (ImFont *f = io.Fonts->AddFontFromFileTTF(path, 24.0f)) {
                enemy_name_font = f;
                return;
            }
        }
    }
    enemy_name_font = nullptr;
}

void load_font() {
    ImGuiIO &io = ImGui::GetIO();
    static const char *const candidates[] = {
        "C:/Windows/Fonts/segoeui.ttf",
        "C:/Windows/Fonts/arial.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    };
    bool loaded = false;
    for (const char *path : candidates) {
        if (FILE *file = std::fopen(path, "rb")) {
            std::fclose(file);
            if (io.Fonts->AddFontFromFileTTF(path, 18.0f)) {
                loaded = true;
                break;
            }
        }
    }
    if (!loaded)
        io.Fonts->AddFontDefault();
#ifdef KF4_HAVE_PLAYER_UI
    // the letters the system's font lacks (the Japanese disc's words, port/own_text.h) from the menu's Mincho
    if (const UiAsset *mincho = ui_asset("fonts/HolylandMincho.ttf")) {
        ImFontConfig config;
        config.MergeMode = true;
        config.FontDataOwnedByAtlas = false; // (the game's own array, never freed)
        io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(mincho->data), int(mincho->size), 18.0f, &config);
    }
#endif
}

float screen_scale() {
#ifdef _WIN32
    float scale = window != NULL ? SDL_GetWindowDisplayScale(window) : 0.0f;
    if (scale > 1.0f)
        return scale;
#endif
    return 1.0f;
}

void apply_style() {
    ImGuiStyle &style = ImGui::GetStyle();
    style = ImGuiStyle();
    ImGui::StyleColorsDark();
    style.WindowRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.WindowBorderSize = 1.0f;
    style.Colors[ImGuiCol_WindowBg].w = 0.94f;
    applied_ui_scale = port_settings.ui_scale;
    const float scale = applied_ui_scale * screen_scale();
    applied_scale = scale;
    style.ScaleAllSizes(scale);
    style.FontScaleMain = scale;
}

// ---- KF4_OVERLAY_SHOT ----------------------------------------------------------------------------
void parse_shot(const std::string &item) {
    size_t sign = item.find('@');
    if (sign == std::string::npos)
        return;
    std::string name = item.substr(0, sign);
    Shot shot = {ShotKind::ui, std::strtoull(item.c_str() + sign + 1, nullptr, 0), name, ""};
    if (name.rfind("ui-", 0) == 0) {
        shot.ui_tab = name.substr(3);
        shots.push_back(shot);
        return;
    }
    for (const auto &known : shot_names) {
        if (name == known.name) {
            shot.kind = known.kind;
            shots.push_back(shot);
            return;
        }
    }
    std::fprintf(stderr, "[overlay] KF4_OVERLAY_SHOT: no picture called %s (closed, shown, map, mini, menu, "
                         "profiler, ui-<tab>)\n",
                 name.c_str());
}

void parse_shots(const char *text) {
    std::string spec = text;
    size_t at = 0;

    while (at < spec.size()) {
        size_t end = spec.find(',', at);
        parse_shot(spec.substr(at, end == std::string::npos ? std::string::npos : end - at));
        at = end == std::string::npos ? spec.size() : end + 1;
    }
    shot_mode = !shots.empty();
}

const uint64_t SHOT_SETTLE = 4;

void shot_open() {
    if (shot_next >= shots.size())
        return;
    const Shot &shot = shots[shot_next];
    if (port_vblank_count() < shot.vblank)
        return;
    if (shot.kind == ShotKind::shown)
        return;
    static size_t ui_shown_for = SIZE_MAX;
    if (ui_shown_for != shot_next) {
        ui_shown_for = shot_next;
        if (!shot.ui_tab.empty() ? !port_player_ui_show(shot.ui_tab.c_str())
                                 : port_player_ui_open() && !port_player_ui_show(nullptr))
            std::fprintf(stderr, "[overlay] KF4_OVERLAY_SHOT: no player menu tab %s\n", shot.ui_tab.c_str());
    }
    automap_view_open_for_shot(shot.kind == ShotKind::map);
    port_player_ui_profiler_show(shot.kind == ShotKind::profiler);
}

bool shot_due() {
    return ready && shot_next < shots.size() && port_vblank_count() >= shots[shot_next].vblank + SHOT_SETTLE;
}

void shot_write(const uint32_t *pixels, int width, int height) {
    const Shot &shot = shots[shot_next];
    if (pixels != nullptr) {
        const char *dir = port_options.dump_dir ? port_options.dump_dir : ".";
        char path[4096];
        if (shot.kind == ShotKind::ui || shot.kind == ShotKind::closed || shot.kind == ShotKind::shown)
            std::snprintf(path, sizeof(path), "%s/overlay_%s.png", dir, shot.name.c_str());
        else
            std::snprintf(path, sizeof(path), "%s/overlay_%s_%llu.png", dir, shot.name.c_str(),
                          (unsigned long long)shot.vblank);
        if (port_png_write(path, pixels, (uint32_t)width, (uint32_t)height))
            std::fprintf(stderr, "[overlay] vblank %llu: %dx%d, %s\n", (unsigned long long)port_vblank_count(), width,
                         height, path);
    }
    shot_next++;
    if (shot_next == shots.size())
        port_settings_changed();
}

void shot_take() {
    if (!shot_due())
        return;
    int width = 0, height = 0;
    SDL_Surface *read = SDL_RenderReadPixels(renderer, nullptr);
    SDL_Surface *rgba = read != nullptr ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_ABGR8888) : nullptr;
    if (rgba == nullptr) {
        std::fprintf(stderr, "[overlay] cannot read the window back: %s\n", SDL_GetError());
        shot_write(nullptr, 0, 0);
    } else {
        width = rgba->w;
        height = rgba->h;
        std::vector<uint32_t> pixels((size_t)width * height);
        for (int y = 0; y < height; y++)
            std::memcpy(&pixels[(size_t)y * width], static_cast<const uint8_t *>(rgba->pixels) + (size_t)y * rgba->pitch,
                        (size_t)width * 4);
        shot_write(pixels.data(), width, height);
    }
    SDL_DestroySurface(rgba);
    SDL_DestroySurface(read);
}

bool shot_pending() {
    return shot_next < shots.size() && port_vblank_count() >= shots[shot_next].vblank;
}

bool is_input_event(Uint32 type) {
    switch (type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_TEXT_EDITING:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        return true;
    default:
        return false;
    }
}

// ---- Debug window (F8) ---------------------------------------------------------------------------
void debug_f8_window() {
    PortGameReadout game;
    kf4_game_readout(&game);
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + 24.0f * applied_scale,
                                   viewport->WorkPos.y + 24.0f * applied_scale),
                            ImGuiCond_FirstUseEver);
    bool open = debug_f8_open;
    if (!ImGui::Begin("Debug (F8)", &open, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        if (!open)
            set_debug_f8_open(false);
        return;
    }
    ImGui::Text("Map: %03d %s (tag %02X, slot %d)%s", game.map_tag & 0xFF, port_teleport_map_name(game.map_tag & 0xFF),
                game.map_tag & 0xFF, game.map_slot, game.map_loaded ? "" : " (not loaded)");
    ImGui::Text("Position: %.2f, %.2f, %.2f   heading %.3f", game.x, game.y, game.z, game.heading);
    ImGui::Text("HP %d / %d    MP %d / %d    Level %d    Gold %d", game.hp, game.hp_max, game.mp, game.mp_max,
                game.level, game.gold);
    ImGui::TextDisabled("Frame %u   vblank %llu   status %08X   menu %d", game.frame,
                        (unsigned long long)port_vblank_count(), game.status, game.menu);
    ImGui::Separator();
    ImGui::TextDisabled("Debug overlay mode active (F1 still opens full Settings).");
    if (ImGui::Button("Close (F8)"))
        open = false;
    ImGui::End();
    if (!open)
        set_debug_f8_open(false);
}

// ---- Combat floating enemy HP bar & resistance badges --------------------------------------------
using kf4_resist_icons::ResistEntry;
using kf4_resist_icons::build_sorted_resists;
using kf4_resist_icons::draw_resist_badge;
using kf4_resist_icons::scale_alpha;

void draw_floating_bar_quads(ImDrawList *draw, const ModFloatingEnemyBarInfo &info, float bx, float by, float bw,
                             float bh, float border_px) {
    ImU32 border_col = IM_COL32(22, 22, 28, 240);
    if (info.crit_flash > 0) {
        border_col = IM_COL32(255, 244, 150, 255);
    } else if (info.is_parried) {
        border_col = IM_COL32(240, 195, 64, 255);
    }
    draw->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + bh), scale_alpha(border_col, info.alpha));

    float ix = bx + border_px;
    float iy = by + border_px;
    float iw = std::fmax(1.0f, bw - border_px * 2.0f);
    float ih = std::fmax(1.0f, bh - border_px * 2.0f);
    draw->AddRectFilled(ImVec2(ix, iy), ImVec2(ix + iw, iy + ih), scale_alpha(IM_COL32(14, 14, 18, 232), info.alpha));

    if (info.trail_frac > info.hp_frac && info.trail_frac > 0.0f) {
        float tw = iw * std::fmin(1.0f, std::fmax(0.0f, info.trail_frac));
        draw->AddRectFilled(ImVec2(ix, iy), ImVec2(ix + tw, iy + ih),
                            scale_alpha(IM_COL32(255, 232, 140, 248), info.alpha));
    }
    if (info.hp_frac > 0.0f) {
        float hw = iw * std::fmin(1.0f, info.hp_frac);
        ImU32 fill_col = (info.crit_flash > (g_mod_balance.crit_flash_frames / 2)) ? IM_COL32(255, 248, 200, 255)
                                                                                   : IM_COL32(212, 36, 36, 255);
        draw->AddRectFilled(ImVec2(ix, iy), ImVec2(ix + hw, iy + ih), scale_alpha(fill_col, info.alpha));
    }
}

bool enemy_bar_label_visible() {
    return ModCombat_GetFloatingEnemyBarInfo(nullptr) != 0;
}

void draw_enemy_bar_label(int x, int y, int width, int height) {
    ModFloatingEnemyBarInfo info = {};
    if (width <= 0 || height <= 0 || ModCombat_GetFloatingEnemyBarInfo(&info) == 0) {
        return;
    }
    float proj_cx = 0.0f, proj_cy = 0.0f;
    int proj = port_interp_project_world(info.world_pt, &proj_cx, &proj_cy);
    if (proj == 0) {
        return;
    }
    if (proj == 1) {
        info.gs_x = proj_cx - info.gs_w * 0.5f;
        info.gs_y = proj_cy - info.gs_h + 1.0f;
    }

    float bar_px_x = std::floor((float)x + (info.gs_x / 640.0f) * (float)width);
    float bar_px_y = std::floor((float)y + (info.gs_y / 448.0f) * (float)height);
    float bar_px_w = std::fmax(24.0f, std::floor((info.gs_w / 640.0f) * (float)width));
    float bar_px_h = std::fmax(4.0f, std::floor((info.gs_h / 448.0f) * (float)height));
    float border_px = std::fmax(1.0f, std::floor((1.0f / 448.0f) * (float)height));

    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    draw_floating_bar_quads(draw, info, bar_px_x, bar_px_y, bar_px_w, bar_px_h, border_px);

    if (!info.show_details || info.name[0] == '\0') {
        return;
    }

    ImFont *font = enemy_name_font ? enemy_name_font : ImGui::GetFont();
    float font_size = bar_px_h * 1.25f;
    if (font_size < 12.0f)
        font_size = 12.0f;
    if (font_size > 36.0f)
        font_size = 36.0f;
    ImVec2 extent = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, info.name);
    float gap = std::fmax(2.0f, font_size * 0.12f);
    ImVec2 pos(bar_px_x, std::floor(bar_px_y - extent.y + font_size * 0.14f - gap));
    if (pos.y < (float)y + 2.0f)
        pos.y = (float)y + 2.0f;
    float shadow = std::fmax(1.0f, font_size * 0.07f);
    draw->AddText(font, font_size, ImVec2(pos.x + shadow, pos.y + shadow),
                  scale_alpha(IM_COL32(0, 0, 0, 220), info.alpha), info.name);
    draw->AddText(font, font_size, pos, scale_alpha(IM_COL32(236, 226, 204, 245), info.alpha), info.name);

    ResistEntry entries[9];
    int count = build_sorted_resists(info.resists, entries);
    if (count > 0) {
        float icon_size = std::fmax(11.0f, std::floor(font_size * 0.96f));
        float icon_gap = std::fmax(2.0f, std::floor(font_size * 0.14f));
        float icon_x = std::floor(pos.x + extent.x + std::fmax(5.0f, font_size * 0.28f));
        float icon_y = std::floor(pos.y + (extent.y - icon_size) * 0.5f);
        if (icon_y < (float)y + 1.0f) {
            icon_y = (float)y + 1.0f;
        }
        bool had_weak = false;
        for (int i = 0; i < count; i++) {
            bool weak = entries[i].value < 0;
            if (!weak && had_weak) {
                icon_x += std::fmax(2.0f, icon_gap);
                had_weak = false;
            }
            if (weak) {
                had_weak = true;
            }
            draw_resist_badge(draw, entries[i].kind, entries[i].value, icon_x, icon_y, icon_size, info.alpha);
            icon_x += icon_size + icon_gap;
        }
    }
}

// ---- Diegetic menu cursor ------------------------------------------------------------------------
bool menu_cursor_visible() {
    if (!ready || shot_mode)
        return false;
    return port_player_ui_open() || debug_f8_open ||
           (!port_controls_mouse_captured() &&
            (!port_controls_in_gameplay() || IngameConfig_IsPcMenusActive() != 0 || port_automap_full_open() != 0));
}

ImFontAtlasRectId cursor_rect_id = ImFontAtlasRectId_Invalid;

void ensure_custom_cursor_rect() {
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    if (atlas == nullptr)
        return;
    atlas->TexPixelsUseColors = true;
    if (atlas->TexData != nullptr)
        atlas->TexData->UseColors = true;
    ImFontAtlasRect r;
    if (cursor_rect_id != ImFontAtlasRectId_Invalid && atlas->GetCustomRect(cursor_rect_id, &r))
        return;
    cursor_rect_id = atlas->AddCustomRect(CURSOR_TEX_W, CURSOR_TEX_H, &r);
    if (cursor_rect_id == ImFontAtlasRectId_Invalid || atlas->TexData == nullptr)
        return;
    ImTextureData *tex = atlas->TexData;
    tex->UseColors = true;
    if (tex->Format == ImTextureFormat_RGBA32 && tex->Pixels != nullptr) {
        for (int row = 0; row < CURSOR_TEX_H; row++) {
            ImU32 *dst = (ImU32 *)tex->GetPixelsAt(r.x, r.y + row);
            std::memcpy(dst, &cursor_tex_rgba[row * CURSOR_TEX_W], sizeof(uint32_t) * CURSOR_TEX_W);
        }
    }
}

void draw_custom_cursor() {
    if (!menu_cursor_visible())
        return;
    ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    ImGuiIO &io = ImGui::GetIO();
    ImFontAtlas *atlas = io.Fonts;
    ImFontAtlasRect r;
    if (atlas == nullptr || cursor_rect_id == ImFontAtlasRectId_Invalid || !atlas->GetCustomRect(cursor_rect_id, &r))
        return;
    if (!ImGui::IsMousePosValid(&io.MousePos))
        return;
    float disp_h = io.DisplaySize.y > 0.0f ? io.DisplaySize.y : 1080.0f;
    float ui_mult = port_settings.ui_scale > 0.25f ? port_settings.ui_scale : 1.0f;
    float target_h = disp_h * 0.05f * ui_mult;
    float min_h = 52.0f * applied_scale;
    if (target_h < min_h)
        target_h = min_h;
    float target_w = target_h * ((float)CURSOR_TEX_W / (float)CURSOR_TEX_H);
    float hot_x = target_w * CURSOR_HOTSPOT_NORM_X;
    float hot_y = target_h * CURSOR_HOTSPOT_NORM_Y;
    ImVec2 p0(std::round(io.MousePos.x - hot_x), std::round(io.MousePos.y - hot_y));
    ImVec2 p1(std::round(p0.x + target_w), std::round(p0.y + target_h));
    ImDrawList *fg = ImGui::GetForegroundDrawList();
    fg->AddImage(atlas->TexRef, p0, p1, r.uv0, r.uv1, IM_COL32_WHITE);
}

} // namespace

// ---- The port's side -----------------------------------------------------------------------------
extern "C" void port_overlay_init(void *sdl_window, void *sdl_renderer) {
    if (!port_settings_active())
        return;
    window = static_cast<SDL_Window *>(sdl_window);
    renderer = static_cast<SDL_Renderer *>(sdl_renderer);
#ifdef KF4_HAVE_PLAYER_UI
    if (renderer == nullptr)
        port_player_ui_init(window); // the player menu: the Vulkan presenter draws it
#endif
    if (const char *spec = std::getenv("KF4_OVERLAY_SHOT"))
        parse_shots(spec);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    ini_path = std::string(port_data_dir()) + "/overlay.ini";
    io.IniFilename = shot_mode ? nullptr : ini_path.c_str();
    load_font();
    load_enemy_name_font();
    port_stats_overlay_fonts();
    apply_style();
    ensure_custom_cursor_rect();
    bool started;
    if (renderer != nullptr) {
        started = ImGui_ImplSDL3_InitForSDLRenderer(window, renderer) && ImGui_ImplSDLRenderer3_Init(renderer);
    } else {
#ifdef KF4_HAVE_VULKAN_PRESENTER
        started = ImGui_ImplSDL3_InitForVulkan(window) && port_vk_imgui_init();
#else
        started = false;
#endif
    }
    if (!started) {
        std::fprintf(stderr, "[overlay] Dear ImGui did not start: no automap or extended stats drawn\n");
        return;
    }
    ready = true;
}

extern "C" int port_overlay_event(const void *sdl_event) {
    const SDL_Event *event = static_cast<const SDL_Event *>(sdl_event);

    // the player menu first (F1 and its keys)
    if (port_player_ui_event(event))
        return 1;
    if (!ready)
        return 0;
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
        SDL_Scancode key = event->key.scancode;
        if (key == SDL_SCANCODE_F11) {
            port_video_set_fullscreen(!port_video_fullscreen());
            port_settings_changed();
            return 1;
        }
        if (key == SDL_SCANCODE_F8 && !ImGui::GetIO().WantTextInput) {
            if (port_debug_f8()) {
                set_debug_f8_open(!debug_f8_open);
                return 1;
            }
            if (debug_f8_open)
                set_debug_f8_open(false);
        }
        if (!port_player_ui_open() && debug_f8_open && key == SDL_SCANCODE_ESCAPE && !ImGui::GetIO().WantTextInput) {
            set_debug_f8_open(false);
            return 1;
        }
    }
    if (event->type == SDL_EVENT_KEY_UP) {
        if (event->key.scancode == SDL_SCANCODE_F11)
            return 1;
        if (event->key.scancode == SDL_SCANCODE_F8 && port_debug_f8())
            return 1;
    }
    if (!port_player_ui_open() && !debug_f8_open) {
        if (automap_view_event(event))
            return 1;
        if (ingame_config_view_event(event))
            return 1;
        if (bestiary_view_event(event))
            return 1;
        if (equip_ui_view_event(event))
            return 1;
        if (port_automap_full_open()) {
            ImGui_ImplSDL3_ProcessEvent(event);
            return is_input_event(event->type);
        }
    }
    if (debug_f8_open) {
        ImGui_ImplSDL3_ProcessEvent(event);
        return is_input_event(event->type);
    }
    return 0;
}

extern "C" int port_overlay_visible(void) {
    return port_player_ui_visible() ||
           (ready && (debug_f8_open || shot_pending() || port_stats_overlay_wants() || automap_view_visible() ||
                      weapon_sets_view_visible() || quick_slots_view_visible() || ingame_config_view_visible() ||
                      bestiary_view_visible() || equip_ui_view_visible() || enemy_bar_label_visible() ||
                      menu_cursor_visible()));
}

extern "C" int port_overlay_each_picture(void) {
    return port_player_ui_visible() || (ready && (debug_f8_open || shot_pending() || port_automap_full_open()));
}

extern "C" void *port_overlay_draw_data(void) {
    return drawn ? ImGui::GetDrawData() : nullptr;
}

extern "C" int port_overlay_shot_due(void) {
    return shot_due();
}

extern "C" void port_overlay_shot(const unsigned int *rgba, int width, int height) {
    if (shot_due())
        shot_write(rgba, width, height);
}

extern "C" int port_overlay_open(void) {
    return port_player_ui_open() || debug_f8_open;
}

extern "C" int port_overlay_holds_input(void) {
    if (port_player_ui_open())
        return 1;
    if (!ready)
        return 0;
    return debug_f8_open || port_automap_full_open();
}

extern "C" int port_overlay_paused(void) {
    bool pause = port_settings.pause_when_open || port_player_ui_setup_open();
    return ready && !shot_mode && ((port_player_ui_pauses() && pause) || port_automap_holds_game());
}

extern "C" void port_overlay_notify_controls(void) {
    port_player_ui_notice_follow(port_controls_message, 2000);
}

extern "C" void port_overlay_vblank(void) {
    port_player_ui_vblank();
    if (!ready)
        return;
    port_stats_overlay_update();
}

extern "C" void port_overlay_draw(int x, int y, int width, int height) {
    drawn = false;
    if (!ready)
        return;
    port_settings_poll();
    update_badge_poll((Uint32)SDL_GetTicks());
    shot_open();
    if (debug_f8_open && !port_debug_f8())
        set_debug_f8_open(false);
    if (!port_overlay_visible()) {
        ingame_config_view_draw(x, y, width, height);
        bestiary_view_draw(x, y, width, height);
        equip_ui_view_draw(x, y, width, height);
        return;
    }
    if (port_settings.ui_scale != applied_ui_scale)
        apply_style();

    bool show_cursor = menu_cursor_visible();
    if (show_cursor) {
        ensure_custom_cursor_rect();
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    }
    kf4_menu::prepare();
    quick_slots_view_prepare_textures();
    equip_ui_view_prepare_textures();
    ImGui::GetIO().MouseDrawCursor = false;

    if (renderer != nullptr) {
        ImGui_ImplSDLRenderer3_NewFrame();
    } else {
#ifdef KF4_HAVE_VULKAN_PRESENTER
        ImGui_ImplVulkan_NewFrame();
#endif
    }
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    if (show_cursor)
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    draw_enemy_bar_label(x, y, width, height);
    automap_view_draw(x, y, width, height);
    port_stats_overlay_draw(x, y, width, height);
    weapon_sets_view_draw(x, y, width, height);
    quick_slots_view_draw(x, y, width, height);
    ingame_config_view_draw(x, y, width, height);
    bestiary_view_draw(x, y, width, height);
    equip_ui_view_draw(x, y, width, height);
    if (debug_f8_open)
        debug_f8_window();
    draw_custom_cursor();
    ImGui::Render();
    if (renderer == nullptr) {
        drawn = true;
        return;
    }
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
    shot_take();
}

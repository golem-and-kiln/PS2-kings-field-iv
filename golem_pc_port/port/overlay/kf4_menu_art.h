// Shared renderer for King's Field IV's authentic menu assets:
// - Bitmap menu font from menu/font.tmr (PSMT4 half-width glyph sheet)
// - Smoked backdrops, scribbled spectral borders, dividers, and arrows from menu/menu.tmx
#ifndef PORT_KF4_MENU_ART_H
#define PORT_KF4_MENU_ART_H

#include "imgui.h"

namespace kf4_menu {

void prepare();
bool font_ready();

float text_w(float size, const char *text);
float text_w_range(float size, const char *start, const char *end);
const char *word_wrap_end(float size, const char *start, const char *end, float max_w);

void draw_text(ImDrawList *dl, float size, ImVec2 at, const ImVec4 &c, float alpha, const char *text);
void draw_text_outlined(ImDrawList *dl, float size, ImVec2 at, const ImVec4 &c, float alpha, const char *text);
void draw_text_wrapped(ImDrawList *dl, float size, ImVec2 at, float wrap_w, const ImVec4 &c, float alpha,
                       const char *text);
void draw_centered_text(ImDrawList *dl, float size, float cx, float y, const ImVec4 &c, float alpha, const char *text);
void truncate_text_to_w(char *buf, float size, float max_w);

void draw_smoke_bg(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float alpha, float opacity = 0.92f);
void draw_panel(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float sx, float sy, float alpha, float bg_opacity = 0.92f,
                bool double_bg = false);
void draw_slot_socket(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float sx, float sy, float alpha, bool occupied,
                      bool highlighted, bool active_gold = false);
void draw_cursor_bar(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float alpha);
void draw_divider_h(ImDrawList *dl, float x0, float x1, float y, float sy, float alpha);
void draw_divider_v(ImDrawList *dl, float x, float y0, float y1, float sx, float alpha);
void draw_arrow_v(ImDrawList *dl, ImVec2 center, float size, bool up, float alpha, bool enabled);
void draw_scrollbar_v(ImDrawList *dl, float cx, float track_top, float track_bot, float sx, float sy, float alpha,
                      int scroll, int visible_count, int total_count, bool hovered = false, bool dragging = false);
void draw_close_x(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float sy, float alpha, bool hovered);
void draw_pause_banner(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float alpha);
void draw_pad_glyph(ImDrawList *dl, ImVec2 center, float h, int binding, bool playstation, float alpha,
                    bool selected = false);

} // namespace kf4_menu

#endif

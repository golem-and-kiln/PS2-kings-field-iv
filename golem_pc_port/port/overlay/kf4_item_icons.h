// Shared cache of official King's Field IV item & magic icons decoded from menu/select2/iNNNN.mod
// and menu/select/mNNNN.mod into Dear ImGui's ImFontAtlas.
#ifndef PORT_KF4_ITEM_ICONS_H
#define PORT_KF4_ITEM_ICONS_H

#include <cstdint>
#include <vector>

#include "imgui.h"

namespace kf4_icons {

bool read_disc_member(const char *name, std::vector<uint8_t> &out);
ImFontAtlasRectId upload_rgba_to_atlas(ImFontAtlas *atlas, int w, int h, const uint32_t *rgba);

void prepare_icon(int file_number, bool is_magic);
bool has_icon(int file_number, bool is_magic);
bool draw_icon(ImDrawList *dl, int file_number, bool is_magic, ImVec2 p0, ImVec2 p1, float alpha,
               bool with_shadow = true);

} // namespace kf4_icons

#endif

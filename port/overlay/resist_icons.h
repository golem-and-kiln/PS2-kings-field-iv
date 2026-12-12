#ifndef KF4_OVERLAY_RESIST_ICONS_H
#define KF4_OVERLAY_RESIST_ICONS_H

#include <cmath>
#include "imgui.h"

namespace kf4_resist_icons {

struct ResistEntry {
    int kind;
    int value;
};

inline ImU32 scale_alpha(ImU32 col, float alpha) {
    float a = ((col >> IM_COL32_A_SHIFT) & 0xFFu) * std::fmin(1.0f, std::fmax(0.0f, alpha));
    ImU32 ia = (ImU32)(a + 0.5f);
    if (ia > 255u) {
        ia = 255u;
    }
    return (col & ~(0xFFu << IM_COL32_A_SHIFT)) | (ia << IM_COL32_A_SHIFT);
}

inline void draw_damage_type_glyph(ImDrawList *draw, int kind, float cx, float cy, float r, float alpha) {
    switch (kind) {
    case 0: { // Slash: diagonal sword blade + crossguard
        ImU32 col = scale_alpha(IM_COL32(220, 232, 245, 250), alpha);
        draw->AddLine(ImVec2(cx - r * 0.55f, cy + r * 0.55f), ImVec2(cx + r * 0.65f, cy - r * 0.65f), col,
                      std::fmax(1.8f, r * 0.28f));
        draw->AddLine(ImVec2(cx - r * 0.58f, cy + r * 0.02f), ImVec2(cx - r * 0.02f, cy + r * 0.58f),
                      scale_alpha(IM_COL32(220, 192, 120, 250), alpha), std::fmax(1.5f, r * 0.24f));
        break;
    }
    case 1: { // Strike: heavy warhammer head + handle
        ImU32 head = scale_alpha(IM_COL32(230, 210, 180, 250), alpha);
        draw->AddRectFilled(ImVec2(cx - r * 0.60f, cy - r * 0.60f), ImVec2(cx + r * 0.60f, cy - r * 0.05f), head, 1.0f);
        draw->AddLine(ImVec2(cx, cy - r * 0.05f), ImVec2(cx, cy + r * 0.68f),
                      scale_alpha(IM_COL32(180, 145, 105, 250), alpha), std::fmax(1.6f, r * 0.26f));
        break;
    }
    case 2: { // Stab: vertical spear tip
        ImU32 col = scale_alpha(IM_COL32(215, 235, 255, 250), alpha);
        draw->AddTriangleFilled(ImVec2(cx, cy - r * 0.75f), ImVec2(cx + r * 0.36f, cy + r * 0.05f),
                                ImVec2(cx - r * 0.36f, cy + r * 0.05f), col);
        draw->AddLine(ImVec2(cx, cy), ImVec2(cx, cy + r * 0.72f), scale_alpha(IM_COL32(180, 195, 215, 250), alpha),
                      std::fmax(1.5f, r * 0.22f));
        break;
    }
    case 3: { // Fire: layered orange flame + bright yellow core
        draw->AddTriangleFilled(ImVec2(cx, cy - r * 0.78f), ImVec2(cx + r * 0.56f, cy + r * 0.42f),
                                ImVec2(cx - r * 0.56f, cy + r * 0.42f),
                                scale_alpha(IM_COL32(255, 112, 40, 250), alpha));
        draw->AddCircleFilled(ImVec2(cx, cy + r * 0.28f), r * 0.46f, scale_alpha(IM_COL32(255, 112, 40, 250), alpha));
        draw->AddCircleFilled(ImVec2(cx, cy + r * 0.28f), r * 0.24f, scale_alpha(IM_COL32(255, 230, 110, 255), alpha));
        break;
    }
    case 4: { // Earth: twin faceted amber rock peaks
        draw->AddTriangleFilled(ImVec2(cx - r * 0.16f, cy - r * 0.68f), ImVec2(cx + r * 0.35f, cy + r * 0.58f),
                                ImVec2(cx - r * 0.70f, cy + r * 0.58f),
                                scale_alpha(IM_COL32(198, 148, 72, 250), alpha));
        draw->AddTriangleFilled(ImVec2(cx + r * 0.32f, cy - r * 0.34f), ImVec2(cx + r * 0.72f, cy + r * 0.58f),
                                ImVec2(cx - r * 0.08f, cy + r * 0.58f),
                                scale_alpha(IM_COL32(158, 112, 50, 250), alpha));
        break;
    }
    case 5: { // Wind: swirling cyan-jade gale arcs
        ImU32 col = scale_alpha(IM_COL32(118, 242, 200, 250), alpha);
        float th = std::fmax(1.4f, r * 0.22f);
        draw->AddBezierCubic(ImVec2(cx - r * 0.65f, cy - r * 0.22f), ImVec2(cx - r * 0.10f, cy - r * 0.68f),
                             ImVec2(cx + r * 0.55f, cy - r * 0.45f), ImVec2(cx + r * 0.25f, cy - r * 0.02f), col, th);
        draw->AddBezierCubic(ImVec2(cx - r * 0.55f, cy + r * 0.28f), ImVec2(cx + r * 0.05f, cy + r * 0.68f),
                             ImVec2(cx + r * 0.65f, cy + r * 0.38f), ImVec2(cx + r * 0.32f, cy + r * 0.08f), col, th);
        break;
    }
    case 6: { // Water: cerulean droplet
        ImU32 col = scale_alpha(IM_COL32(78, 178, 255, 250), alpha);
        draw->AddTriangleFilled(ImVec2(cx, cy - r * 0.75f), ImVec2(cx + r * 0.48f, cy + r * 0.14f),
                                ImVec2(cx - r * 0.48f, cy + r * 0.14f), col);
        draw->AddCircleFilled(ImVec2(cx, cy + r * 0.20f), r * 0.48f, col);
        draw->AddCircleFilled(ImVec2(cx - r * 0.16f, cy + r * 0.14f), r * 0.14f,
                              scale_alpha(IM_COL32(215, 245, 255, 230), alpha));
        break;
    }
    case 7: { // Light: radiant golden 4-point sunburst
        ImU32 col = scale_alpha(IM_COL32(255, 232, 118, 255), alpha);
        draw->AddTriangleFilled(ImVec2(cx, cy - r * 0.76f), ImVec2(cx + r * 0.22f, cy),
                                ImVec2(cx - r * 0.22f, cy), col);
        draw->AddTriangleFilled(ImVec2(cx, cy + r * 0.76f), ImVec2(cx - r * 0.22f, cy),
                                ImVec2(cx + r * 0.22f, cy), col);
        draw->AddTriangleFilled(ImVec2(cx - r * 0.76f, cy), ImVec2(cx, cy - r * 0.22f),
                                ImVec2(cx, cy + r * 0.22f), col);
        draw->AddTriangleFilled(ImVec2(cx + r * 0.76f, cy), ImVec2(cx, cy + r * 0.22f),
                                ImVec2(cx, cy - r * 0.22f), col);
        draw->AddCircleFilled(ImVec2(cx, cy), r * 0.24f, scale_alpha(IM_COL32(255, 252, 220, 255), alpha));
        break;
    }
    case 8: { // Dark: shadow violet crescent moon
        draw->AddCircleFilled(ImVec2(cx - r * 0.08f, cy), r * 0.62f, scale_alpha(IM_COL32(196, 112, 255, 250), alpha));
        draw->AddCircleFilled(ImVec2(cx + r * 0.24f, cy - r * 0.08f), r * 0.48f,
                              scale_alpha(IM_COL32(24, 14, 28, 255), alpha));
        break;
    }
    }
}

inline void draw_resist_badge(ImDrawList *draw, int kind, int resist_val, float x, float y, float size, float alpha) {
    bool is_weak = resist_val < 0;
    bool is_immune = resist_val >= 100;
    ImU32 bg = scale_alpha(is_weak ? IM_COL32(14, 36, 22, 236) : IM_COL32(38, 14, 16, 236), alpha);
    ImU32 border = scale_alpha(is_weak ? IM_COL32(72, 238, 120, 245) : IM_COL32(228, 78, 78, 245), alpha);
    float rounding = std::fmax(2.0f, size * 0.18f);

    draw->AddRectFilled(ImVec2(x, y), ImVec2(x + size, y + size), bg, rounding);
    draw->AddRect(ImVec2(x, y), ImVec2(x + size, y + size), border, rounding, 0, std::fmax(1.2f, size * 0.08f));

    draw_damage_type_glyph(draw, kind, x + size * 0.46f, y + size * 0.52f, size * 0.36f, alpha);

    // Compact corner marker: green up-arrow = weak, red down-arrow / diagonal slash = resist/immune.
    float cs = std::fmax(2.5f, size * 0.16f);
    if (is_weak) {
        float ax = x + size - cs - 1.5f;
        float ay = y + cs + 1.5f;
        draw->AddTriangleFilled(ImVec2(ax, ay - cs * 0.85f), ImVec2(ax + cs, ay + cs * 0.65f),
                                ImVec2(ax - cs, ay + cs * 0.65f), scale_alpha(IM_COL32(95, 255, 138, 255), alpha));
    } else if (is_immune) {
        draw->AddLine(ImVec2(x + size - cs * 2.1f - 1.5f, y + size - 2.0f),
                      ImVec2(x + size - 1.5f, y + size - cs * 2.1f - 2.0f),
                      scale_alpha(IM_COL32(255, 90, 90, 255), alpha), std::fmax(1.4f, size * 0.09f));
    } else {
        float ax = x + size - cs - 1.5f;
        float ay = y + size - cs - 1.5f;
        draw->AddTriangleFilled(ImVec2(ax, ay + cs * 0.85f), ImVec2(ax - cs, ay - cs * 0.65f),
                                ImVec2(ax + cs, ay - cs * 0.65f), scale_alpha(IM_COL32(255, 96, 96, 255), alpha));
    }
}

inline int build_sorted_resists(const short resists[9], ResistEntry out[9]) {
    int n = 0;
    for (int i = 0; i < 9; i++) {
        if (resists[i] != 0) {
            out[n++] = {i, resists[i]};
        }
    }
    // Weaknesses (< 0, most negative first), then resistances (> 0, highest first).
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            bool a_weak = out[i].value < 0;
            bool b_weak = out[j].value < 0;
            bool swap_it = false;
            if (b_weak && !a_weak) {
                swap_it = true;
            } else if (a_weak && b_weak && out[j].value < out[i].value) {
                swap_it = true;
            } else if (!a_weak && !b_weak && out[j].value > out[i].value) {
                swap_it = true;
            }
            if (swap_it) {
                ResistEntry tmp = out[i];
                out[i] = out[j];
                out[j] = tmp;
            }
        }
    }
    return n;
}

} // namespace kf4_resist_icons

#endif

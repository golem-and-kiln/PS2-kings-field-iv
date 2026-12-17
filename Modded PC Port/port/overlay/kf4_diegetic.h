// Shared King's Field IV diegetic ImDrawList primitives (weathered dark-iron/basalt sockets,
// multi-strand irregular spectral-silver filigree borders, carved bevels, and engraved stars)
// used across quick_slots_view.cpp and ingame_config_view.cpp.
#ifndef PORT_KF4_DIEGETIC_H
#define PORT_KF4_DIEGETIC_H

#include <cmath>
#include <cstdint>

#include "imgui.h"

namespace kf4d {

inline ImU32 col(const ImVec4 &c, float alpha) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

// Deterministic signed noise in [-1.0, +1.0] from an integer seed (zero per-frame flicker).
inline float jitter(uint32_t seed) {
    uint32_t x = seed * 747796405u + 2891336453u;
    uint32_t word = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
    word = (word >> 22u) ^ word;
    return ((float)(word & 0xFFFFu) / 32767.5f) - 1.0f;
}

inline void draw_filigree_edge(ImDrawList *dl, ImVec2 a, ImVec2 b, ImVec2 normal, float s, float alpha, uint32_t seed,
                               ImU32 main_col, ImU32 fine_col, int strands, float wobble_px, float overshoot_px) {
    const int segs = 14;
    float dx = b.x - a.x;
    float dy = b.y - a.y;
    float len = std::sqrt(dx * dx + dy * dy);
    if (len < 1.0f)
        return;
    ImVec2 dir(dx / len, dy / len);

    for (int st = 0; st < strands; st++) {
        ImVec2 pts[segs + 1];
        float over0 = overshoot_px * (0.45f + 0.55f * (0.5f + 0.5f * jitter(seed + (uint32_t)st * 31u + 1u)));
        float over1 = overshoot_px * (0.45f + 0.55f * (0.5f + 0.5f * jitter(seed + (uint32_t)st * 31u + 2u)));
        ImVec2 p_start(a.x - dir.x * over0, a.y - dir.y * over0);
        ImVec2 p_end(b.x + dir.x * over1, b.y + dir.y * over1);
        float phase = jitter(seed + (uint32_t)st * 53u) * 3.14159f;
        float amp = wobble_px * (st == 0 ? 0.65f : (st == 1 ? 1.15f : 1.55f));
        float bias = (st - (strands - 1) * 0.5f) * 0.55f * s;

        for (int i = 0; i <= segs; i++) {
            float t = (float)i / (float)segs;
            float base_x = p_start.x + (p_end.x - p_start.x) * t;
            float base_y = p_start.y + (p_end.y - p_start.y) * t;
            float wave = std::sin(t * 9.42f + phase) * 0.55f +
                         jitter(seed + (uint32_t)st * 131u + (uint32_t)i * 7u) * 0.65f;
            float env = 0.45f + 0.55f * (1.0f - std::fabs(t * 2.0f - 1.0f));
            float off = bias + wave * amp * env;
            pts[i] = ImVec2(base_x + normal.x * off, base_y + normal.y * off);
        }
        float thick = std::fmax(0.85f, (st == 0 ? 1.35f : 0.90f) * s);
        dl->AddPolyline(pts, segs + 1, st == 0 ? main_col : fine_col, ImDrawFlags_None, thick);
    }
    (void)alpha;
}

inline void draw_filigree_panel(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float s, float alpha, uint32_t salt,
                                float bg_alpha, bool warm_tint) {
    // Deep ambient drop shadow
    dl->AddRectFilled(ImVec2(p0.x - 2.0f * s, p0.y - 1.0f * s), ImVec2(p1.x + 4.0f * s, p1.y + 4.0f * s),
                      col(ImVec4(0.0f, 0.0f, 0.0f, 0.62f * bg_alpha), alpha));

    // Distressed obsidian / charred-umber gradient fill (sharp corners, zero pill rounding)
    ImU32 c_tl = col(ImVec4(0.035f, 0.036f, 0.042f, bg_alpha), alpha);
    ImU32 c_tr = col(ImVec4(0.050f, 0.048f, 0.046f, bg_alpha), alpha);
    ImU32 c_br = col(ImVec4(0.028f, 0.030f, 0.035f, bg_alpha), alpha);
    ImU32 c_bl = col(ImVec4(0.044f, 0.041f, 0.038f, bg_alpha), alpha);
    dl->AddRectFilledMultiColor(p0, p1, c_tl, c_tr, c_br, c_bl);

    // Subtle dark-stone vignette along inner perimeter + delicate surface wear scratches
    dl->AddRect(ImVec2(p0.x + 1.5f * s, p0.y + 1.5f * s), ImVec2(p1.x - 1.5f * s, p1.y - 1.5f * s),
                col(ImVec4(0.0f, 0.0f, 0.0f, 0.55f), alpha), 0.0f, 0, std::fmax(1.0f, 2.0f * s));
    dl->PushClipRect(p0, p1, true);
    for (int i = 0; i < 8; i++) {
        uint32_t s_i = salt * 19u + (uint32_t)i * 73u;
        float tx = 0.5f + 0.5f * jitter(s_i + 1u);
        float ty = 0.5f + 0.5f * jitter(s_i + 2u);
        float x = p0.x + (p1.x - p0.x) * tx;
        float y = p0.y + (p1.y - p0.y) * ty;
        float w = (26.0f + 44.0f * (0.5f + 0.5f * jitter(s_i + 3u))) * s;
        float dy = jitter(s_i + 4u) * 3.0f * s;
        dl->AddLine(ImVec2(x - w * 0.5f, y - dy), ImVec2(x + w * 0.5f, y + dy),
                    col(ImVec4(0.55f, 0.56f, 0.62f, 0.055f), alpha), 1.0f);
    }
    dl->PopClipRect();

    // Spectral blue (or antique gold) under-glow matching King's Field IV UI boxes
    ImVec4 glow_v = warm_tint ? ImVec4(0.76f, 0.64f, 0.30f, 0.34f) : ImVec4(0.32f, 0.58f, 0.88f, 0.34f);
    dl->AddRect(ImVec2(p0.x - 0.8f * s, p0.y - 0.8f * s), ImVec2(p1.x + 0.8f * s, p1.y + 0.8f * s), col(glow_v, alpha),
                0.0f, 0, std::fmax(1.5f, 2.6f * s));

    // Irregular silver/bone wireframe filigree wrapping the box and crossing at the 4 corners
    ImU32 main_c = col(warm_tint ? ImVec4(0.88f, 0.80f, 0.56f, 0.86f) : ImVec4(0.82f, 0.87f, 0.94f, 0.84f), alpha);
    ImU32 fine_c = col(warm_tint ? ImVec4(0.70f, 0.62f, 0.42f, 0.52f) : ImVec4(0.62f, 0.74f, 0.88f, 0.52f), alpha);
    float wob = 1.65f * s;
    float over = 4.2f * s;

    draw_filigree_edge(dl, ImVec2(p0.x, p0.y), ImVec2(p1.x, p0.y), ImVec2(0, -1), s, alpha, salt + 101u, main_c, fine_c,
                       3, wob, over);
    draw_filigree_edge(dl, ImVec2(p0.x, p1.y), ImVec2(p1.x, p1.y), ImVec2(0, 1), s, alpha, salt + 202u, main_c, fine_c,
                       3, wob, over);
    draw_filigree_edge(dl, ImVec2(p0.x, p0.y), ImVec2(p0.x, p1.y), ImVec2(-1, 0), s, alpha, salt + 303u, main_c, fine_c,
                       3, wob, over);
    draw_filigree_edge(dl, ImVec2(p1.x, p0.y), ImVec2(p1.x, p1.y), ImVec2(1, 0), s, alpha, salt + 404u, main_c, fine_c,
                       3, wob, over);

    // Subtle crossed glints at the four corners
    ImVec2 corners[4] = {p0, ImVec2(p1.x, p0.y), p1, ImVec2(p0.x, p1.y)};
    ImU32 glint_c = col(warm_tint ? ImVec4(0.98f, 0.90f, 0.62f, 0.80f) : ImVec4(0.84f, 0.93f, 1.0f, 0.78f), alpha);
    float arm = 3.2f * s;
    for (int i = 0; i < 4; i++) {
        ImVec2 c = corners[i];
        dl->AddLine(ImVec2(c.x - arm, c.y), ImVec2(c.x + arm, c.y), glint_c, std::fmax(1.0f, 1.1f * s));
        dl->AddLine(ImVec2(c.x, c.y - arm), ImVec2(c.x, c.y + arm), glint_c, std::fmax(1.0f, 1.1f * s));
    }
}

inline void draw_weathered_socket(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float s, float alpha, uint32_t salt,
                                  bool occupied, bool highlighted) {
    // Deep drop shadow behind carved stone/iron socket
    dl->AddRectFilled(ImVec2(p0.x + 1.5f * s, p0.y + 1.5f * s), ImVec2(p1.x + 2.5f * s, p1.y + 2.5f * s),
                      col(ImVec4(0.0f, 0.0f, 0.0f, 0.62f), alpha));

    float base_a = occupied ? 0.90f : 0.68f;
    ImU32 c_tl = col(ImVec4(0.025f, 0.025f, 0.030f, base_a), alpha);
    ImU32 c_tr = col(ImVec4(0.048f, 0.046f, 0.042f, base_a), alpha);
    ImU32 c_br = col(ImVec4(0.062f, 0.056f, 0.048f, base_a), alpha);
    ImU32 c_bl = col(ImVec4(0.038f, 0.036f, 0.034f, base_a), alpha);
    dl->AddRectFilledMultiColor(p0, p1, c_tl, c_tr, c_br, c_bl);

    if (highlighted) {
        // Native KF4 olive-yellow selection wash
        dl->AddRectFilled(ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x - 1.0f, p1.y - 1.0f),
                          col(ImVec4(0.55f, 0.52f, 0.22f, 0.36f), alpha));
    }

    // Subtle interior stone/iron grain lines
    dl->PushClipRect(p0, p1, true);
    for (int i = 0; i < 3; i++) {
        uint32_t s_i = salt * 41u + (uint32_t)i * 19u;
        float y = p0.y + (p1.y - p0.y) * (0.25f + 0.5f * (float)i * 0.5f + 0.08f * jitter(s_i));
        dl->AddLine(ImVec2(p0.x + 3.0f * s, y), ImVec2(p1.x - 3.0f * s, y + jitter(s_i + 1u) * 2.5f * s),
                    col(ImVec4(0.65f, 0.60f, 0.52f, 0.065f), alpha), 1.0f);
    }
    dl->PopClipRect();

    // Recessed inner bevel: deep shadow top/left, dull hammered bronze bottom/right
    float bv = std::fmax(1.0f, 1.3f * s);
    dl->AddLine(ImVec2(p0.x + bv, p0.y + bv), ImVec2(p1.x - bv, p0.y + bv), col(ImVec4(0.0f, 0.0f, 0.0f, 0.72f), alpha),
                bv);
    dl->AddLine(ImVec2(p0.x + bv, p0.y + bv), ImVec2(p0.x + bv, p1.y - bv), col(ImVec4(0.0f, 0.0f, 0.0f, 0.72f), alpha),
                bv);
    dl->AddLine(ImVec2(p0.x + bv, p1.y - bv), ImVec2(p1.x - bv, p1.y - bv),
                col(ImVec4(0.40f, 0.34f, 0.26f, 0.42f), alpha), 1.0f);
    dl->AddLine(ImVec2(p1.x - bv, p0.y + bv), ImVec2(p1.x - bv, p1.y - bv),
                col(ImVec4(0.40f, 0.34f, 0.26f, 0.42f), alpha), 1.0f);

    // Subtle spectral/bronze under-glow & irregular wireframe wrap
    ImVec4 glow_v = highlighted ? ImVec4(0.88f, 0.76f, 0.32f, 0.44f)
                                : (occupied ? ImVec4(0.38f, 0.54f, 0.74f, 0.22f) : ImVec4(0.32f, 0.32f, 0.34f, 0.14f));
    dl->AddRect(p0, p1, col(glow_v, alpha), 0.0f, 0, std::fmax(1.2f, 1.8f * s));

    ImU32 wire_main = col(
        highlighted ? ImVec4(0.95f, 0.87f, 0.48f, 0.92f)
                    : (occupied ? ImVec4(0.72f, 0.74f, 0.76f, 0.72f) : ImVec4(0.48f, 0.48f, 0.50f, 0.48f)),
        alpha);
    ImU32 wire_fine = col(
        highlighted ? ImVec4(0.78f, 0.66f, 0.28f, 0.58f)
                    : (occupied ? ImVec4(0.50f, 0.56f, 0.66f, 0.42f) : ImVec4(0.34f, 0.34f, 0.36f, 0.30f)),
        alpha);
    float wob = 1.05f * s;
    float over = 2.6f * s;

    draw_filigree_edge(dl, ImVec2(p0.x, p0.y), ImVec2(p1.x, p0.y), ImVec2(0, -1), s, alpha, salt + 11u, wire_main,
                       wire_fine, 2, wob, over);
    draw_filigree_edge(dl, ImVec2(p0.x, p1.y), ImVec2(p1.x, p1.y), ImVec2(0, 1), s, alpha, salt + 22u, wire_main,
                       wire_fine, 2, wob, over);
    draw_filigree_edge(dl, ImVec2(p0.x, p0.y), ImVec2(p0.x, p1.y), ImVec2(-1, 0), s, alpha, salt + 33u, wire_main,
                       wire_fine, 2, wob, over);
    draw_filigree_edge(dl, ImVec2(p1.x, p0.y), ImVec2(p1.x, p1.y), ImVec2(1, 0), s, alpha, salt + 44u, wire_main,
                       wire_fine, 2, wob, over);
}

inline void draw_etched_star(ImDrawList *dl, ImVec2 c, float outer_r, float inner_r, bool filled, float alpha,
                             bool hovered, bool muted) {
    const float pi_f = 3.14159265f;
    ImVec2 pts[10];
    ImVec2 sh_pts[10];
    for (int i = 0; i < 10; i++) {
        float angle = -pi_f * 0.5f + (float)i * (pi_f / 5.0f);
        float r = (i % 2 == 0) ? outer_r : inner_r;
        float cs = std::cos(angle), sn = std::sin(angle);
        pts[i] = ImVec2(c.x + cs * r, c.y + sn * r);
        sh_pts[i] = ImVec2(pts[i].x + 1.0f, pts[i].y + 1.0f);
    }

    if (filled) {
        // Soft spectral cross-glint behind the talisman (no circular badge)
        float glint_len = outer_r * (hovered ? 1.36f : 1.22f);
        float glint_w = std::fmax(1.0f, inner_r * 0.34f);
        ImU32 glint_u = col(ImVec4(0.86f, 0.78f, 0.46f, hovered ? 0.28f : 0.16f), alpha);
        dl->AddQuadFilled(ImVec2(c.x, c.y - glint_len), ImVec2(c.x + glint_w, c.y), ImVec2(c.x, c.y + glint_len),
                          ImVec2(c.x - glint_w, c.y), glint_u);
        dl->AddQuadFilled(ImVec2(c.x - glint_len * 0.92f, c.y), ImVec2(c.x, c.y - glint_w),
                          ImVec2(c.x + glint_len * 0.92f, c.y), ImVec2(c.x, c.y + glint_w), glint_u);

        // Grounded dark ink drop shadow
        ImVec2 sc(c.x + 1.0f, c.y + 1.0f);
        for (int i = 0; i < 10; i++) {
            dl->AddTriangleFilled(sc, sh_pts[i], sh_pts[(i + 1) % 10], col(ImVec4(0.0f, 0.0f, 0.0f, 0.65f), alpha));
        }

        // Alternating carved bevel facets (weathered parchment gold vs tarnished antique bronze)
        ImU32 lit_u = col(hovered ? ImVec4(0.98f, 0.91f, 0.62f, 0.98f) : ImVec4(0.88f, 0.80f, 0.48f, 0.92f), alpha);
        ImU32 shade_u = col(hovered ? ImVec4(0.76f, 0.66f, 0.36f, 0.95f) : ImVec4(0.62f, 0.52f, 0.28f, 0.90f), alpha);
        for (int i = 0; i < 10; i++) {
            dl->AddTriangleFilled(c, pts[i], pts[(i + 1) % 10], (i % 2 == 0) ? lit_u : shade_u);
        }

        // Small pale warm-ivory core sparkle
        ImVec2 inner_pts[10];
        for (int i = 0; i < 10; i++) {
            float angle = -pi_f * 0.5f + (float)i * (pi_f / 5.0f);
            float r = ((i % 2 == 0) ? outer_r : inner_r) * 0.42f;
            inner_pts[i] = ImVec2(c.x + std::cos(angle) * r, c.y + std::sin(angle) * r);
        }
        ImU32 core_u = col(ImVec4(1.0f, 0.96f, 0.82f, hovered ? 0.78f : 0.60f), alpha);
        for (int i = 0; i < 10; i++) {
            dl->AddTriangleFilled(c, inner_pts[i], inner_pts[(i + 1) % 10], core_u);
        }

        // Fine dark-umber etched outline + subtle upper-tip ivory rim glint
        dl->AddPolyline(pts, 10, col(ImVec4(0.16f, 0.12f, 0.07f, 0.74f), alpha), ImDrawFlags_Closed, 1.0f);
        ImU32 hi_u = col(ImVec4(1.0f, 0.95f, 0.76f, hovered ? 0.86f : 0.62f), alpha);
        dl->AddLine(pts[9], pts[0], hi_u, 1.0f);
        dl->AddLine(pts[0], pts[1], hi_u, 1.0f);
        dl->AddLine(pts[7], pts[8], hi_u, 1.0f);
    } else {
        // Ink drop shadow behind hollow etched sigil
        dl->AddPolyline(sh_pts, 10, col(ImVec4(0.0f, 0.0f, 0.0f, 0.58f), alpha), ImDrawFlags_Closed, 1.3f);

        // Subtle dark smoked interior blending into KF4's menu panel
        for (int i = 0; i < 10; i++) {
            dl->AddTriangleFilled(c, pts[i], pts[(i + 1) % 10], col(ImVec4(0.02f, 0.03f, 0.05f, 0.24f), alpha));
        }

        // Faint spectral-blue outer wisp rim matching KF4 menu frame threads
        ImVec4 spectral_c = muted ? ImVec4(0.36f, 0.44f, 0.54f, hovered ? 0.26f : 0.12f)
                                  : (hovered ? ImVec4(0.86f, 0.78f, 0.44f, 0.34f) : ImVec4(0.46f, 0.66f, 0.88f, 0.20f));
        dl->AddPolyline(pts, 10, col(spectral_c, alpha), ImDrawFlags_Closed, 2.2f);

        // Delicate silver-blue / dimmed / hovered gold etched stroke
        ImVec4 edge_c = hovered ? (muted ? ImVec4(0.76f, 0.68f, 0.42f, 0.82f) : ImVec4(0.96f, 0.88f, 0.56f, 0.94f))
                                : (muted ? ImVec4(0.44f, 0.50f, 0.58f, 0.32f) : ImVec4(0.62f, 0.72f, 0.84f, 0.58f));
        dl->AddPolyline(pts, 10, col(edge_c, alpha), ImDrawFlags_Closed, 1.1f);
    }
}

inline void draw_close_x(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float s, float alpha, bool hovered, uint32_t salt) {
    draw_weathered_socket(dl, p0, p1, s, alpha, salt, true, hovered);
    float pad = (p1.x - p0.x) * 0.27f;
    ImVec2 tl(p0.x + pad, p0.y + pad);
    ImVec2 br(p1.x - pad, p1.y - pad);
    ImVec2 tr(p1.x - pad, p0.y + pad);
    ImVec2 bl(p0.x + pad, p1.y - pad);
    ImU32 sh = col(ImVec4(0.0f, 0.0f, 0.0f, 0.85f), alpha);
    ImU32 fg = col(hovered ? ImVec4(1.0f, 0.90f, 0.50f, 1.0f) : ImVec4(0.84f, 0.82f, 0.76f, 0.92f), alpha);
    float th = std::fmax(1.4f, 1.7f * s);
    dl->AddLine(ImVec2(tl.x + 1.0f, tl.y + 1.0f), ImVec2(br.x + 1.0f, br.y + 1.0f), sh, th + 0.6f);
    dl->AddLine(ImVec2(tr.x + 1.0f, tr.y + 1.0f), ImVec2(bl.x + 1.0f, bl.y + 1.0f), sh, th + 0.6f);
    dl->AddLine(tl, br, fg, th);
    dl->AddLine(tr, bl, fg, th);
}

} // namespace kf4d

#endif

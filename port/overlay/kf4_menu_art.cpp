// Authentic King's Field IV bitmap font (menu/font.tmr) and native menu art (menu/menu.tmx)
// decoded from disc into Dear ImGui's ImFontAtlas.
#include "kf4_menu_art.h"
#include "kf4_item_icons.h"

#include <SDL.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

extern "C" {
#include "port/controls.h"
}

namespace kf4_menu {

namespace {

const int FONT_COLS = 16;
const int FONT_ROWS = 6;
const int CELL_W = 12; // 1px transparent padding on each side of 10x20 glyph
const int CELL_H = 22;
const int ATLAS_W = FONT_COLS * CELL_W; // 192
const int ATLAS_H = FONT_ROWS * CELL_H; // 132

ImFontAtlasRectId font_rect_id = ImFontAtlasRectId_Invalid;
ImFontAtlasRectId smoke_rect_id = ImFontAtlasRectId_Invalid;
ImFontAtlasRectId border_h_rect_id = ImFontAtlasRectId_Invalid;
ImFontAtlasRectId border_v_rect_id = ImFontAtlasRectId_Invalid;
ImFontAtlasRectId border_vs_rect_id = ImFontAtlasRectId_Invalid;
ImFontAtlasRectId div_h_rect_id = ImFontAtlasRectId_Invalid;
ImFontAtlasRectId div_v_rect_id = ImFontAtlasRectId_Invalid;
ImFontAtlasRectId arrow_v_rect_id = ImFontAtlasRectId_Invalid;
ImFontAtlasRectId pause_rect_id = ImFontAtlasRectId_Invalid;

bool load_attempted = false;

uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint64_t read_le64(const uint8_t *p) {
    return (uint64_t)read_le32(p) | ((uint64_t)read_le32(p + 4) << 32);
}

ImU32 pack_col(const ImVec4 &c, float alpha) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

bool rect_ok(ImFontAtlasRectId id, ImFontAtlasRect &out) {
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    return atlas != nullptr && id != ImFontAtlasRectId_Invalid && atlas->GetCustomRect(id, &out);
}

uint32_t rgba32(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return IM_COL32(r, g, b, a);
}

void unswizzle_clut256(const uint8_t *raw, uint8_t out[256][4]) {
    for (int base = 0; base < 256; base += 32) {
        for (int j = 0; j < 8; j++) {
            std::memcpy(out[base + j], raw + (base + j) * 4, 4);
            std::memcpy(out[base + 8 + j], raw + (base + 16 + j) * 4, 4);
            std::memcpy(out[base + 16 + j], raw + (base + 8 + j) * 4, 4);
            std::memcpy(out[base + 24 + j], raw + (base + 24 + j) * 4, 4);
        }
    }
}

uint32_t additive_to_straight(uint8_t r, uint8_t g, uint8_t b, float alpha_mul, uint8_t zero_r, uint8_t zero_g,
                              uint8_t zero_b) {
    int m = std::max({(int)r, (int)g, (int)b});
    if (m <= 0)
        return rgba32(zero_r, zero_g, zero_b, 0);
    int sr = std::min(255, (int)r * 255 / m);
    int sg = std::min(255, (int)g * 255 / m);
    int sb = std::min(255, (int)b * 255 / m);
    int sa = std::clamp((int)std::lround((float)m * alpha_mul), 0, 255);
    return rgba32((uint8_t)sr, (uint8_t)sg, (uint8_t)sb, (uint8_t)sa);
}

void load_font(ImFontAtlas *atlas) {
    std::vector<uint8_t> buf;
    if (!kf4_icons::read_disc_member("menu/font.tmr", buf) || buf.size() < 0x20060u)
        return;

    uint32_t img_size = read_le32(buf.data() + 4);
    uint32_t second_clut_off = read_le32(buf.data() + 12);
    if (img_size < 0x20000u || 0x20u + img_size > buf.size())
        img_size = 0x20000u;
    if (second_clut_off < 0x20u + img_size || (size_t)second_clut_off + 64u > buf.size())
        second_clut_off = 0x20070u;
    if ((size_t)second_clut_off + 64u > buf.size())
        return;

    uint8_t clut[16][4];
    std::memcpy(clut, buf.data() + second_clut_off, 64);

    int max_lum = 1;
    for (int i = 0; i < 16; i++)
        max_lum = std::max(max_lum, (int)clut[i][0]);

    const uint8_t *pix = buf.data() + 0x20;
    // Initialize every pixel to white RGB with 0 alpha so bilinear filtering never samples black fringes.
    std::vector<uint32_t> rgba((size_t)ATLAS_W * (size_t)ATLAS_H, rgba32(255, 255, 255, 0));

    auto put_font_px = [&](int slot, int dx, int dy, uint8_t a8) {
        int col = slot % FONT_COLS;
        int row = slot / FONT_COLS;
        int ax = col * CELL_W + 1 + dx;
        int ay = row * CELL_H + 1 + dy;
        rgba[(size_t)ay * (size_t)ATLAS_W + (size_t)ax] = rgba32(255, 255, 255, a8);
    };

    auto copy_src_glyph = [&](int src_code, int dst_slot) {
        int glyph = (src_code - 0x20) + 0x47E;
        int gc = glyph % 50;
        int gr = glyph / 50;
        for (int dy = 0; dy < 20; dy++) {
            int sy = gr * 20 + dy;
            if (sy >= 512)
                continue;
            for (int dx = 0; dx < 10; dx++) {
                int sx = gc * 10 + dx;
                if (sx >= 512)
                    continue;
                int idx = sy * 512 + sx;
                uint8_t byte = pix[idx >> 1];
                uint8_t nib = (idx & 1) ? ((byte >> 4) & 0xFu) : (byte & 0xFu);
                uint8_t a8 = (uint8_t)std::clamp((int)std::lround((float)clut[nib][0] * 255.0f / (float)max_lum),
                                                 0, 255);
                put_font_px(dst_slot, dx, dy, a8);
            }
        }
    };

    // Present ASCII range 0x20..0x7A -> slots 0..0x5A
    for (int code = 0x20; code <= 0x7A; code++)
        copy_src_glyph(code, code - 0x20);

    // Fallback/synthesized glyphs for the 4 missing ASCII codes + middot separator
    copy_src_glyph('(', '{' - 0x20);
    copy_src_glyph(')', '}' - 0x20);
    copy_src_glyph('-', '~' - 0x20);
    // Vertical bar '|'
    for (int dy = 2; dy <= 17; dy++) {
        put_font_px('|' - 0x20, 4, dy, 255);
        put_font_px('|' - 0x20, 5, dy, 255);
        if (dy == 2 || dy == 17) {
            put_font_px('|' - 0x20, 3, dy, 110);
            put_font_px('|' - 0x20, 6, dy, 110);
        }
    }
    // Middot bullet at slot 0x5F (code 0x7F)
    put_font_px(0x5F, 4, 10, 220);
    put_font_px(0x5F, 5, 10, 255);
    put_font_px(0x5F, 6, 10, 220);
    put_font_px(0x5F, 5, 9, 220);
    put_font_px(0x5F, 5, 11, 220);

    font_rect_id = kf4_icons::upload_rgba_to_atlas(atlas, ATLAS_W, ATLAS_H, rgba.data());
}

void upload_crop_256(ImFontAtlas *atlas, const uint8_t *pix, int tw, int th, const uint8_t clut[256][4], int x0,
                     int y0, int cw, int ch, ImFontAtlasRectId &out_id) {
    if (x0 + cw > tw || y0 + ch > th)
        return;
    std::vector<uint32_t> rgba((size_t)cw * (size_t)ch);
    for (int y = 0; y < ch; y++) {
        for (int x = 0; x < cw; x++) {
            uint8_t idx = pix[(size_t)(y0 + y) * (size_t)tw + (size_t)(x0 + x)];
            const uint8_t *c = clut[idx];
            rgba[(size_t)y * (size_t)cw + (size_t)x] = additive_to_straight(c[0], c[1], c[2], 0.92f, 60, 115, 185);
        }
    }
    out_id = kf4_icons::upload_rgba_to_atlas(atlas, cw, ch, rgba.data());
}

void load_menu_tmx(ImFontAtlas *atlas) {
    std::vector<uint8_t> buf;
    if (!kf4_icons::read_disc_member("menu/menu.tmx", buf) || buf.size() < 0x20u)
        return;

    uint32_t entry_count = read_le32(buf.data() + 4);
    if (entry_count == 0 || entry_count > 128 || 16u + (size_t)entry_count * 16u > buf.size())
        return;

    for (uint32_t j = 0; j < entry_count; j++) {
        uint32_t off = read_le32(buf.data() + 16u + j * 16u);
        if (off == 0 || (size_t)off + 0x20u > buf.size())
            continue;
        uint32_t img_sz = read_le32(buf.data() + off + 4);
        uint64_t tex0 = read_le64(buf.data() + off + 0x10);
        uint32_t tbp0 = (uint32_t)(tex0 & 0x3FFFu);
        uint32_t psm = (uint32_t)((tex0 >> 20) & 0x3Fu);
        int tw = 1 << (int)((tex0 >> 26) & 0xFu);
        int th = 1 << (int)((tex0 >> 30) & 0xFu);

        if ((size_t)off + 0x20u + (size_t)img_sz > buf.size())
            continue;
        const uint8_t *pix = buf.data() + off + 0x20u;
        const uint8_t *clut_raw = pix + img_sz;

        if (tbp0 == 10944u && psm == 0x13u && tw == 128 && th == 128) {
            if ((size_t)off + 0x20u + img_sz + 1024u > buf.size())
                continue;
            uint8_t clut[256][4];
            unswizzle_clut256(clut_raw, clut);
            std::vector<uint32_t> rgba((size_t)tw * (size_t)th);
            for (int i = 0; i < tw * th; i++) {
                uint8_t a8 = (uint8_t)std::clamp((int)std::lround((float)clut[pix[i]][3] * 255.0f / 128.0f), 0, 255);
                rgba[(size_t)i] = rgba32(0, 0, 0, a8);
            }
            smoke_rect_id = kf4_icons::upload_rgba_to_atlas(atlas, tw, th, rgba.data());
        } else if (tbp0 == 11584u && psm == 0x13u && tw == 512 && th == 512) {
            if ((size_t)off + 0x20u + img_sz + 1024u > buf.size())
                continue;
            uint8_t clut[256][4];
            unswizzle_clut256(clut_raw, clut);
            upload_crop_256(atlas, pix, tw, th, clut, 0, 5, 512, 51, border_h_rect_id);
            upload_crop_256(atlas, pix, tw, th, clut, 10, 56, 46, 456, border_v_rect_id);
            upload_crop_256(atlas, pix, tw, th, clut, 470, 60, 25, 136, border_vs_rect_id);
        } else if (tbp0 == 9984u && psm == 0x14u && tw == 128 && th == 32) {
            if ((size_t)off + 0x20u + img_sz + 64u > buf.size())
                continue;
            uint8_t clut[16][4];
            std::memcpy(clut, clut_raw, 64);
            std::vector<uint32_t> rgba((size_t)tw * (size_t)th);
            for (int i = 0; i < tw * th; i++) {
                uint8_t nib = (i & 1) ? ((pix[i >> 1] >> 4) & 0xFu) : (pix[i >> 1] & 0xFu);
                const uint8_t *c = clut[nib];
                rgba[(size_t)i] = additive_to_straight(c[0], c[1], c[2], 0.95f, 54, 92, 145);
            }
            div_h_rect_id = kf4_icons::upload_rgba_to_atlas(atlas, tw, th, rgba.data());
        } else if (tbp0 == 9728u && psm == 0x14u && tw == 32 && th == 128) {
            if ((size_t)off + 0x20u + img_sz + 64u > buf.size())
                continue;
            uint8_t clut[16][4];
            std::memcpy(clut, clut_raw, 64);
            std::vector<uint32_t> rgba((size_t)tw * (size_t)th);
            for (int i = 0; i < tw * th; i++) {
                uint8_t nib = (i & 1) ? ((pix[i >> 1] >> 4) & 0xFu) : (pix[i >> 1] & 0xFu);
                const uint8_t *c = clut[nib];
                rgba[(size_t)i] = additive_to_straight(c[0], c[1], c[2], 0.95f, 54, 92, 145);
            }
            div_v_rect_id = kf4_icons::upload_rgba_to_atlas(atlas, tw, th, rgba.data());
        } else if (tbp0 == 9768u && psm == 0x14u && tw == 32 && th == 32) {
            if ((size_t)off + 0x20u + img_sz + 64u > buf.size())
                continue;
            uint8_t clut[16][4];
            std::memcpy(clut, clut_raw, 64);
            std::vector<uint32_t> rgba((size_t)tw * (size_t)th);
            for (int i = 0; i < tw * th; i++) {
                uint8_t nib = (i & 1) ? ((pix[i >> 1] >> 4) & 0xFu) : (pix[i >> 1] & 0xFu);
                const uint8_t *c = clut[nib];
                uint8_t lum = (uint8_t)std::max({(int)c[0], (int)c[1], (int)c[2]});
                rgba[(size_t)i] = rgba32(255, 255, 255, lum);
            }
            arrow_v_rect_id = kf4_icons::upload_rgba_to_atlas(atlas, tw, th, rgba.data());
        }
    }
}

void load_pause_tx2(ImFontAtlas *atlas) {
    std::vector<uint8_t> buf;
    if (!kf4_icons::read_disc_member("pause.tx2", buf) || buf.size() < 0x1520u)
        return;

    uint32_t chunk_off = read_le32(buf.data() + 0x10u);
    size_t img_off = (size_t)chunk_off + 0x90u;
    size_t clut_off = img_off + 128u * 32u + 0x70u;
    if (clut_off + 1024u > buf.size())
        return;

    uint8_t clut[256][4];
    unswizzle_clut256(buf.data() + clut_off, clut);
    std::vector<uint32_t> rgba(128u * 32u);
    for (size_t i = 0; i < 128u * 32u; i++) {
        const uint8_t *c = clut[buf[img_off + i]];
        uint8_t a8 = (uint8_t)std::clamp((int)std::lround((float)c[3] * 255.0f / 128.0f), 0, 255);
        rgba[i] = rgba32(c[0], c[1], c[2], a8);
    }
    pause_rect_id = kf4_icons::upload_rgba_to_atlas(atlas, 128, 32, rgba.data());
}

uint8_t next_code(const char *&p, const char *end) {
    uint8_t b0 = (uint8_t)*p;
    if (b0 < 0x80u) {
        p++;
        if (b0 >= 0x20u && b0 <= 0x7Eu)
            return b0;
        return 0;
    }
    if ((b0 & 0xE0u) == 0xC0u && p + 2 <= end) {
        uint32_t cp = ((uint32_t)(b0 & 0x1Fu) << 6) | ((uint32_t)((uint8_t)p[1] & 0x3Fu));
        p += 2;
        if (cp == 0x00B7u)
            return 0x7Fu;
        return 0;
    }
    if ((b0 & 0xF0u) == 0xE0u && p + 3 <= end) {
        uint32_t cp = ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)((uint8_t)p[1] & 0x3Fu) << 6) |
                      ((uint32_t)((uint8_t)p[2] & 0x3Fu));
        p += 3;
        if (cp == 0x2022u)
            return 0x7Fu;
        return 0;
    }
    if ((b0 & 0xF8u) == 0xF0u && p + 4 <= end) {
        p += 4;
        return 0;
    }
    p++;
    return 0;
}

float glyph_adv(uint8_t ch, float size) {
    return (ch == ' ') ? (size * 0.36f) : (size * 0.47f);
}

void draw_range_pass(ImDrawList *dl, const ImFontAtlas *atlas, const ImFontAtlasRect &r, float size, ImVec2 at,
                     ImU32 col_u32, const char *start, const char *end) {
    float x = at.x;
    float y = at.y;
    float gw = size * 0.50f;
    float du = r.uv1.x - r.uv0.x;
    float dv = r.uv1.y - r.uv0.y;
    const char *p = start;

    while (p < end) {
        uint8_t ch = next_code(p, end);
        if (ch == 0)
            continue;
        if (ch != ' ') {
            int slot = (int)ch - 0x20;
            int col = slot % FONT_COLS;
            int row = slot / FONT_COLS;
            float u0 = r.uv0.x + du * ((float)(col * CELL_W + 1) / (float)ATLAS_W);
            float v0 = r.uv0.y + dv * ((float)(row * CELL_H + 1) / (float)ATLAS_H);
            float u1 = r.uv0.x + du * ((float)(col * CELL_W + 11) / (float)ATLAS_W);
            float v1 = r.uv0.y + dv * ((float)(row * CELL_H + 21) / (float)ATLAS_H);
            dl->AddImage(atlas->TexRef, ImVec2(x, y), ImVec2(x + gw, y + size), ImVec2(u0, v0), ImVec2(u1, v1),
                         col_u32);
        }
        x += glyph_adv(ch, size);
    }
}

void draw_text_range(ImDrawList *dl, float size, ImVec2 at, const ImVec4 &c, float alpha, const char *start,
                     const char *end) {
    if (dl == nullptr || start == nullptr || end <= start)
        return;
    ImFontAtlasRect r;
    if (!rect_ok(font_rect_id, r)) {
        float sh = std::fmax(1.0f, std::floor(size / 13.0f));
        ImFont *f = ImGui::GetFont();
        dl->AddText(f, size, ImVec2(at.x + sh, at.y + sh), pack_col(ImVec4(0.0f, 0.0f, 0.0f, 0.90f), alpha), start,
                    end);
        dl->AddText(f, size, at, pack_col(c, alpha), start, end);
        return;
    }
    const ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    float sh = std::fmax(1.0f, std::floor(size / 13.0f));
    draw_range_pass(dl, atlas, r, size, ImVec2(at.x + sh, at.y + sh), pack_col(ImVec4(0.0f, 0.0f, 0.0f, 0.92f), alpha),
                    start, end);
    draw_range_pass(dl, atlas, r, size, at, pack_col(c, alpha), start, end);
}

} // namespace

void prepare() {
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    if (atlas == nullptr)
        return;
    ImFontAtlasRect check;
    if (!load_attempted || !rect_ok(font_rect_id, check) || !rect_ok(smoke_rect_id, check) ||
        !rect_ok(border_h_rect_id, check) || !rect_ok(pause_rect_id, check)) {
        load_attempted = true;
        load_font(atlas);
        load_menu_tmx(atlas);
        load_pause_tx2(atlas);
    }
}

bool font_ready() {
    ImFontAtlasRect r;
    return rect_ok(font_rect_id, r);
}

float text_w_range(float size, const char *start, const char *end) {
    if (start == nullptr || end <= start)
        return 0.0f;
    ImFontAtlasRect r;
    if (!rect_ok(font_rect_id, r))
        return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, start, end).x;
    float w = 0.0f;
    const char *p = start;
    while (p < end) {
        uint8_t ch = next_code(p, end);
        if (ch != 0)
            w += glyph_adv(ch, size);
    }
    return w;
}

float text_w(float size, const char *text) {
    if (text == nullptr || text[0] == '\0')
        return 0.0f;
    return text_w_range(size, text, text + std::strlen(text));
}

const char *word_wrap_end(float size, const char *start, const char *end, float max_w) {
    if (start == nullptr || start >= end)
        return end;
    ImFontAtlasRect r;
    if (!rect_ok(font_rect_id, r))
        return ImGui::GetFont()->CalcWordWrapPosition(size, start, end, max_w);

    float w = 0.0f;
    const char *p = start;
    const char *last_space = nullptr;
    while (p < end) {
        if (*p == '\n')
            return p;
        const char *prev = p;
        uint8_t ch = next_code(p, end);
        if (ch == 0)
            continue;
        if (ch == ' ')
            last_space = prev;
        float adv = glyph_adv(ch, size);
        if (w + adv > max_w && prev > start) {
            return (last_space != nullptr && last_space > start) ? last_space : prev;
        }
        w += adv;
    }
    return end;
}

void draw_text(ImDrawList *dl, float size, ImVec2 at, const ImVec4 &c, float alpha, const char *text) {
    if (text == nullptr || text[0] == '\0')
        return;
    draw_text_range(dl, size, at, c, alpha, text, text + std::strlen(text));
}

void draw_text_outlined(ImDrawList *dl, float size, ImVec2 at, const ImVec4 &c, float alpha, const char *text) {
    if (dl == nullptr || text == nullptr || text[0] == '\0')
        return;
    const char *end = text + std::strlen(text);
    float halo = std::fmax(1.0f, std::floor(size * 0.09f));
    ImU32 dark = pack_col(ImVec4(0.0f, 0.0f, 0.0f, 0.96f), alpha);
    static const float offs[5][2] = {{-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f}, {1.35f, 1.35f}};

    ImFontAtlasRect r;
    if (!rect_ok(font_rect_id, r)) {
        ImFont *f = ImGui::GetFont();
        for (int i = 0; i < 5; i++)
            dl->AddText(f, size, ImVec2(at.x + offs[i][0] * halo, at.y + offs[i][1] * halo), dark, text, end);
        dl->AddText(f, size, at, pack_col(c, alpha), text, end);
        return;
    }
    const ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    for (int i = 0; i < 5; i++)
        draw_range_pass(dl, atlas, r, size, ImVec2(at.x + offs[i][0] * halo, at.y + offs[i][1] * halo), dark, text,
                        end);
    draw_range_pass(dl, atlas, r, size, at, pack_col(c, alpha), text, end);
}

void draw_text_wrapped(ImDrawList *dl, float size, ImVec2 at, float wrap_w, const ImVec4 &c, float alpha,
                       const char *text) {
    if (dl == nullptr || text == nullptr || text[0] == '\0')
        return;
    const char *s = text;
    const char *end = text + std::strlen(text);
    float pitch = std::floor(size * 1.16f + 0.5f);
    float y = at.y;

    while (s < end) {
        if (*s == '\n') {
            y += pitch;
            s++;
            continue;
        }
        const char *e = word_wrap_end(size, s, end, wrap_w);
        if (e <= s)
            e = s + 1;
        const char *trim = e;
        while (trim > s && trim[-1] == ' ')
            trim--;
        draw_text_range(dl, size, ImVec2(at.x, y), c, alpha, s, trim);
        y += pitch;
        s = e;
        if (s < end && *s == '\n')
            s++;
        while (s < end && *s == ' ')
            s++;
    }
}

void draw_centered_text(ImDrawList *dl, float size, float cx, float y, const ImVec4 &c, float alpha, const char *text) {
    float w = text_w(size, text);
    draw_text(dl, size, ImVec2(std::floor(cx - w * 0.5f), std::floor(y)), c, alpha, text);
}

void truncate_text_to_w(char *buf, float size, float max_w) {
    size_t len = std::strlen(buf);
    while (len > 3 && text_w(size, buf) > max_w) {
        buf[--len] = '\0';
        if (len > 2) {
            buf[len - 1] = '.';
            buf[len - 2] = '.';
        }
    }
}

void draw_smoke_bg(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float alpha, float opacity) {
    ImFontAtlasRect r;
    int a255 = std::clamp((int)std::lround(opacity * alpha * 255.0f), 0, 255);
    if (a255 <= 0)
        return;
    if (rect_ok(smoke_rect_id, r)) {
        dl->AddImage(ImGui::GetIO().Fonts->TexRef, p0, p1, r.uv0, r.uv1, IM_COL32(255, 255, 255, a255));
    } else {
        dl->AddRectFilled(p0, p1, IM_COL32(8, 9, 12, std::clamp((int)std::lround(opacity * 0.85f * alpha * 255.0f), 0, 255)));
    }
}

void draw_panel(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float sx, float sy, float alpha, float bg_opacity, bool double_bg) {
    float pad_x = 9.0f * sx;
    float pad_y = 9.0f * sy;
    draw_smoke_bg(dl, ImVec2(p0.x - pad_x, p0.y - pad_y), ImVec2(p1.x + pad_x, p1.y + pad_y), alpha, bg_opacity);
    if (double_bg)
        draw_smoke_bg(dl, p0, p1, alpha, bg_opacity * 0.88f);

    int border_a = std::clamp((int)std::lround(alpha * 228.0f), 0, 255);
    ImU32 bcol = IM_COL32(255, 255, 255, border_a);
    ImTextureRef tex = ImGui::GetIO().Fonts->TexRef;

    ImFontAtlasRect rh;
    if (rect_ok(border_h_rect_id, rh)) {
        float hh = 12.0f * sy;
        float ox = 4.0f * sx;
        // Top border
        dl->AddImage(tex, ImVec2(p0.x - ox, p0.y - hh), ImVec2(p1.x + ox, p0.y + hh), rh.uv0, rh.uv1, bcol);
        // Bottom border (mirrored horizontally as in equip_para[1])
        dl->AddImage(tex, ImVec2(p0.x - ox, p1.y - hh), ImVec2(p1.x + ox, p1.y + hh), ImVec2(rh.uv1.x, rh.uv0.y),
                     ImVec2(rh.uv0.x, rh.uv1.y), bcol);
    } else {
        dl->AddRect(p0, p1, pack_col(ImVec4(0.58f, 0.72f, 0.90f, 0.75f), alpha));
    }

    ImFontAtlasRect rv;
    bool tall = (p1.y - p0.y) >= 135.0f * sy;
    bool have_v = tall ? rect_ok(border_v_rect_id, rv) : rect_ok(border_vs_rect_id, rv);
    if (!have_v)
        have_v = rect_ok(border_v_rect_id, rv);
    if (have_v) {
        float hw = (tall ? 12.0f : 6.0f) * sx;
        float oy = 8.0f * sy;
        // Left border
        dl->AddImage(tex, ImVec2(p0.x - hw, p0.y - oy), ImVec2(p0.x + hw, p1.y + oy), rv.uv0, rv.uv1, bcol);
        // Right border (mirrored vertically as in equip_para[3])
        dl->AddImage(tex, ImVec2(p1.x - hw, p0.y - oy), ImVec2(p1.x + hw, p1.y + oy), ImVec2(rv.uv0.x, rv.uv1.y),
                     ImVec2(rv.uv1.x, rv.uv0.y), bcol);
    }
}

void draw_slot_socket(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float sx, float sy, float alpha, bool occupied,
                      bool highlighted, bool active_gold) {
    (void)sx;
    draw_smoke_bg(dl, p0, p1, alpha, occupied ? 0.80f : 0.56f);
    if (highlighted) {
        draw_cursor_bar(dl, ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x - 1.0f, p1.y - 1.0f), alpha);
    }
    ImVec4 halo_c = (highlighted || active_gold)
                        ? ImVec4(0.92f, 0.80f, 0.34f, highlighted ? 0.44f : 0.32f)
                        : ImVec4(0.42f, 0.62f, 0.86f, occupied ? 0.32f : 0.20f);
    ImVec4 rim_c = (highlighted || active_gold)
                       ? ImVec4(0.96f, 0.88f, 0.48f, highlighted ? 0.94f : 0.72f)
                       : (occupied ? ImVec4(0.68f, 0.78f, 0.92f, 0.70f) : ImVec4(0.46f, 0.54f, 0.66f, 0.45f));
    dl->AddRect(ImVec2(p0.x - 0.5f, p0.y - 0.5f), ImVec2(p1.x + 0.5f, p1.y + 0.5f), pack_col(halo_c, alpha), 0.0f, 0,
                std::fmax(1.5f, 2.2f * sy));
    dl->AddRect(p0, p1, pack_col(rim_c, alpha), 0.0f, 0, std::fmax(1.0f, 1.15f * sy));
}

void draw_cursor_bar(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float alpha) {
    int a255 = std::clamp((int)std::lround(alpha * 108.0f), 0, 255);
    dl->AddRectFilled(p0, p1, IM_COL32(255, 255, 120, a255));
}

void draw_divider_h(ImDrawList *dl, float x0, float x1, float y, float sy, float alpha) {
    ImFontAtlasRect r;
    if (rect_ok(div_h_rect_id, r)) {
        float hh = 7.0f * sy;
        int a255 = std::clamp((int)std::lround(alpha * 224.0f), 0, 255);
        dl->AddImage(ImGui::GetIO().Fonts->TexRef, ImVec2(x0, y - hh), ImVec2(x1, y + hh), r.uv0, r.uv1,
                     IM_COL32(255, 255, 255, a255));
    } else {
        dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), pack_col(ImVec4(0.48f, 0.66f, 0.88f, 0.52f), alpha), 1.0f);
    }
}

void draw_divider_v(ImDrawList *dl, float x, float y0, float y1, float sx, float alpha) {
    ImFontAtlasRect r;
    if (rect_ok(div_v_rect_id, r)) {
        float hw = 7.0f * sx;
        int a255 = std::clamp((int)std::lround(alpha * 224.0f), 0, 255);
        dl->AddImage(ImGui::GetIO().Fonts->TexRef, ImVec2(x - hw, y0), ImVec2(x + hw, y1), r.uv0, r.uv1,
                     IM_COL32(255, 255, 255, a255));
    } else {
        dl->AddLine(ImVec2(x, y0), ImVec2(x, y1), pack_col(ImVec4(0.48f, 0.66f, 0.88f, 0.52f), alpha), 1.0f);
    }
}

void draw_arrow_v(ImDrawList *dl, ImVec2 center, float size, bool up, float alpha, bool enabled) {
    float hs = size * 0.5f;
    ImVec2 p0(center.x - hs, center.y - hs);
    ImVec2 p1(center.x + hs, center.y + hs);
    ImFontAtlasRect r;
    if (rect_ok(arrow_v_rect_id, r)) {
        ImVec2 uv0 = up ? r.uv0 : ImVec2(r.uv0.x, r.uv1.y);
        ImVec2 uv1 = up ? r.uv1 : ImVec2(r.uv1.x, r.uv0.y);
        ImU32 col_u = enabled ? pack_col(ImVec4(0.92f, 0.92f, 0.90f, 0.96f), alpha)
                              : pack_col(ImVec4(0.40f, 0.40f, 0.42f, 0.45f), alpha);
        dl->AddImage(ImGui::GetIO().Fonts->TexRef, p0, p1, uv0, uv1, col_u);
    } else {
        ImU32 col_u = enabled ? pack_col(ImVec4(0.84f, 0.86f, 0.90f, 0.90f), alpha)
                              : pack_col(ImVec4(0.32f, 0.32f, 0.34f, 0.45f), alpha);
        if (up)
            dl->AddTriangleFilled(ImVec2(center.x, p0.y), ImVec2(p0.x, p1.y), ImVec2(p1.x, p1.y), col_u);
        else
            dl->AddTriangleFilled(ImVec2(center.x, p1.y), ImVec2(p0.x, p0.y), ImVec2(p1.x, p0.y), col_u);
    }
}

void draw_scrollbar_v(ImDrawList *dl, float cx, float track_top, float track_bot, float sx, float sy, float alpha,
                      int scroll, int visible_count, int total_count, bool hovered, bool dragging) {
    if (dl == nullptr || alpha <= 0.01f || track_bot <= track_top + 4.0f * sy)
        return;

    int max_scroll = std::max(0, total_count - visible_count);
    int clamped_scroll = std::clamp(scroll, 0, max_scroll);
    float arrow_sz = 11.5f * sy;
    draw_arrow_v(dl, ImVec2(cx, track_top - 7.5f * sy), arrow_sz, true, alpha, clamped_scroll > 0);
    draw_arrow_v(dl, ImVec2(cx, track_bot + 7.5f * sy), arrow_sz, false, alpha, clamped_scroll < max_scroll);

    // Narrow smoked groove matching KF4's dark atmospheric menus
    float gw = 3.2f * sx;
    draw_smoke_bg(dl, ImVec2(cx - gw, track_top), ImVec2(cx + gw, track_bot), alpha, 0.58f);

    // Ghostly spectral-blue vertical thread down the groove
    ImFontAtlasRect dr;
    if (rect_ok(div_v_rect_id, dr)) {
        float hw = 4.2f * sx;
        int a255 = std::clamp((int)std::lround(alpha * 145.0f), 0, 255);
        dl->AddImage(ImGui::GetIO().Fonts->TexRef, ImVec2(cx - hw, track_top), ImVec2(cx + hw, track_bot), dr.uv0,
                     dr.uv1, IM_COL32(195, 222, 255, a255));
    } else {
        dl->AddLine(ImVec2(cx, track_top), ImVec2(cx, track_bot),
                    pack_col(ImVec4(0.42f, 0.62f, 0.86f, 0.42f), alpha), std::fmax(1.5f, 2.2f * sx));
        dl->AddLine(ImVec2(cx, track_top), ImVec2(cx, track_bot),
                    pack_col(ImVec4(0.76f, 0.86f, 0.96f, 0.55f), alpha), 1.0f);
    }

    // Subtle spectral end-cap ticks
    ImU32 cap_u = pack_col(ImVec4(0.54f, 0.72f, 0.92f, 0.40f), alpha);
    dl->AddLine(ImVec2(cx - 3.0f * sx, track_top), ImVec2(cx + 3.0f * sx, track_top), cap_u, 1.0f);
    dl->AddLine(ImVec2(cx - 3.0f * sx, track_bot), ImVec2(cx + 3.0f * sx, track_bot), cap_u, 1.0f);

    // Tapered carved spectral/silver-blue crystal spindle thumb (warm antique-gold on hover/drag)
    float track_h = track_bot - track_top;
    float ratio = (total_count > visible_count && total_count > 0) ? (float)visible_count / (float)total_count : 1.0f;
    float thumb_h = std::clamp(track_h * ratio, std::fmin(18.0f * sy, track_h), track_h);
    float thumb_y =
        track_top + ((max_scroll > 0) ? ((track_h - thumb_h) * ((float)clamped_scroll / (float)max_scroll)) : 0.0f);

    float hw = std::fmax(2.2f, 2.8f * sx);
    float tip = std::fmin(4.0f * sy, thumb_h * 0.22f);
    ImVec2 pts[6] = {
        ImVec2(cx, thumb_y),
        ImVec2(cx + hw, thumb_y + tip),
        ImVec2(cx + hw, thumb_y + thumb_h - tip),
        ImVec2(cx, thumb_y + thumb_h),
        ImVec2(cx - hw, thumb_y + thumb_h - tip),
        ImVec2(cx - hw, thumb_y + tip),
    };

    bool active = hovered || dragging;
    ImVec4 glow_c = active ? ImVec4(0.95f, 0.84f, 0.42f, 0.42f) : ImVec4(0.46f, 0.68f, 0.94f, 0.26f);
    ImVec4 fill_c = active ? ImVec4(0.44f, 0.36f, 0.16f, 0.92f) : ImVec4(0.18f, 0.25f, 0.36f, 0.88f);
    ImVec4 fil_c = active ? ImVec4(1.00f, 0.95f, 0.72f, 0.95f) : ImVec4(0.84f, 0.91f, 0.98f, 0.82f);
    ImVec4 rim_c = active ? ImVec4(0.98f, 0.90f, 0.56f, 0.96f) : ImVec4(0.72f, 0.84f, 0.96f, 0.86f);

    dl->AddPolyline(pts, 6, pack_col(glow_c, alpha), ImDrawFlags_Closed, std::fmax(2.2f, 3.2f * sx));
    dl->AddConvexPolyFilled(pts, 6, pack_col(fill_c, alpha));
    dl->AddLine(ImVec2(cx, thumb_y + tip), ImVec2(cx, thumb_y + thumb_h - tip), pack_col(fil_c, alpha),
                std::fmax(1.0f, 1.3f * sx));
    dl->AddPolyline(pts, 6, pack_col(rim_c, alpha), ImDrawFlags_Closed, 1.1f);
}

void draw_close_x(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float sy, float alpha, bool hovered) {
    float pad = (p1.x - p0.x) * 0.22f;
    ImVec2 tl(p0.x + pad, p0.y + pad);
    ImVec2 br(p1.x - pad, p1.y - pad);
    ImVec2 tr(p1.x - pad, p0.y + pad);
    ImVec2 bl(p0.x + pad, p1.y - pad);
    ImU32 sh = pack_col(ImVec4(0.0f, 0.0f, 0.0f, 0.90f), alpha);
    ImU32 fg = pack_col(hovered ? ImVec4(1.0f, 0.92f, 0.52f, 1.0f) : ImVec4(0.86f, 0.85f, 0.80f, 0.94f), alpha);
    float th = std::fmax(1.5f, 1.8f * sy);
    dl->AddLine(ImVec2(tl.x + 1.2f, tl.y + 1.2f), ImVec2(br.x + 1.2f, br.y + 1.2f), sh, th + 0.7f);
    dl->AddLine(ImVec2(tr.x + 1.2f, tr.y + 1.2f), ImVec2(bl.x + 1.2f, bl.y + 1.2f), sh, th + 0.7f);
    dl->AddLine(tl, br, fg, th);
    dl->AddLine(tr, bl, fg, th);
}

void draw_pause_banner(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float alpha) {
    if (dl == nullptr || alpha <= 0.01f)
        return;
    ImFontAtlasRect r;
    if (rect_ok(pause_rect_id, r)) {
        int a255 = std::clamp((int)std::lround(alpha * 255.0f), 0, 255);
        int s255 = std::clamp((int)std::lround(alpha * 185.0f), 0, 255);
        ImTextureRef tex = ImGui::GetIO().Fonts->TexRef;
        dl->AddImage(tex, ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x + 1.0f, p1.y + 1.0f), r.uv0, r.uv1,
                     IM_COL32(0, 0, 0, s255));
        dl->AddImage(tex, p0, p1, r.uv0, r.uv1, IM_COL32(255, 255, 255, a255));
    } else {
        draw_centered_text(dl, (p1.y - p0.y) * 0.85f, (p0.x + p1.x) * 0.5f, p0.y, ImVec4(0.92f, 0.92f, 0.90f, 1.0f),
                           alpha, "PAUSE");
    }
}

void draw_pad_glyph(ImDrawList *dl, ImVec2 center, float h, int binding, bool playstation, float alpha, bool selected) {
    if (dl == nullptr || alpha <= 0.01f || h <= 2.0f)
        return;
    int kind = BINDING_KIND(binding);
    int code = BINDING_CODE(binding);
    if (kind != BINDING_PAD && kind != BINDING_TRIGGER)
        return;

    ImU32 col_shadow = pack_col(ImVec4(0.0f, 0.0f, 0.0f, 0.85f), alpha);
    ImU32 col_base = pack_col(selected ? ImVec4(0.18f, 0.19f, 0.23f, 0.96f) : ImVec4(0.13f, 0.15f, 0.19f, 0.94f),
                              alpha);
    ImU32 col_bevel = pack_col(ImVec4(0.32f, 0.36f, 0.44f, 0.42f), alpha);
    ImU32 col_rim = pack_col(selected ? ImVec4(0.98f, 0.90f, 0.54f, 0.96f) : ImVec4(0.68f, 0.76f, 0.88f, 0.86f),
                             alpha);
    ImVec4 fg_default = selected ? ImVec4(1.00f, 0.95f, 0.68f, 0.98f) : ImVec4(0.88f, 0.90f, 0.94f, 0.96f);

    auto draw_pill = [&](float width, float rounding, const char *label, const ImVec4 &fg) {
        float hw = width * 0.5f;
        float hh = h * 0.44f;
        ImVec2 p0(std::floor(center.x - hw), std::floor(center.y - hh));
        ImVec2 p1(std::floor(center.x + hw), std::floor(center.y + hh));
        dl->AddRectFilled(ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x + 1.0f, p1.y + 1.0f), col_shadow, rounding);
        dl->AddRectFilled(p0, p1, col_base, rounding);
        dl->AddRectFilled(p0, ImVec2(p1.x, std::floor((p0.y + p1.y) * 0.5f)), col_bevel, rounding,
                          ImDrawFlags_RoundCornersTop);
        dl->AddRect(p0, p1, col_rim, rounding, 0, 1.0f);
        float fs = h * 0.76f;
        while (fs > h * 0.48f && text_w(fs, label) > (width - 5.0f))
            fs -= 0.5f;
        draw_centered_text(dl, fs, center.x, center.y - fs * 0.50f, fg, alpha, label);
    };

    if (kind == BINDING_TRIGGER) {
        bool left_trig = (code == SDL_CONTROLLER_AXIS_TRIGGERLEFT);
        const char *lbl = playstation ? (left_trig ? "L2" : "R2") : (left_trig ? "LT" : "RT");
        draw_pill(h * 1.85f, 4.5f, lbl, fg_default);
        return;
    }

    // D-pad beveled direction gems
    if (code == SDL_CONTROLLER_BUTTON_DPAD_UP || code == SDL_CONTROLLER_BUTTON_DPAD_DOWN ||
        code == SDL_CONTROLLER_BUTTON_DPAD_LEFT || code == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) {
        float r = h * 0.46f;
        ImVec2 pts[5];
        if (code == SDL_CONTROLLER_BUTTON_DPAD_UP) {
            pts[0] = ImVec2(center.x, center.y - r);
            pts[1] = ImVec2(center.x + r * 0.78f, center.y - r * 0.12f);
            pts[2] = ImVec2(center.x + r * 0.78f, center.y + r * 0.84f);
            pts[3] = ImVec2(center.x - r * 0.78f, center.y + r * 0.84f);
            pts[4] = ImVec2(center.x - r * 0.78f, center.y - r * 0.12f);
        } else if (code == SDL_CONTROLLER_BUTTON_DPAD_DOWN) {
            pts[0] = ImVec2(center.x, center.y + r);
            pts[1] = ImVec2(center.x - r * 0.78f, center.y + r * 0.12f);
            pts[2] = ImVec2(center.x - r * 0.78f, center.y - r * 0.84f);
            pts[3] = ImVec2(center.x + r * 0.78f, center.y - r * 0.84f);
            pts[4] = ImVec2(center.x + r * 0.78f, center.y + r * 0.12f);
        } else if (code == SDL_CONTROLLER_BUTTON_DPAD_LEFT) {
            pts[0] = ImVec2(center.x - r, center.y);
            pts[1] = ImVec2(center.x - r * 0.12f, center.y - r * 0.78f);
            pts[2] = ImVec2(center.x + r * 0.84f, center.y - r * 0.78f);
            pts[3] = ImVec2(center.x + r * 0.84f, center.y + r * 0.78f);
            pts[4] = ImVec2(center.x - r * 0.12f, center.y + r * 0.78f);
        } else {
            pts[0] = ImVec2(center.x + r, center.y);
            pts[1] = ImVec2(center.x + r * 0.12f, center.y + r * 0.78f);
            pts[2] = ImVec2(center.x - r * 0.84f, center.y + r * 0.78f);
            pts[3] = ImVec2(center.x - r * 0.84f, center.y - r * 0.78f);
            pts[4] = ImVec2(center.x + r * 0.12f, center.y - r * 0.78f);
        }
        ImVec2 sh[5];
        for (int k = 0; k < 5; k++)
            sh[k] = ImVec2(pts[k].x + 1.0f, pts[k].y + 1.0f);
        dl->AddConvexPolyFilled(sh, 5, col_shadow);
        dl->AddConvexPolyFilled(pts, 5, col_base);
        dl->AddPolyline(pts, 5, col_rim, ImDrawFlags_Closed, 1.1f);
        return;
    }

    // Face buttons (medallions shared across Sony PS & Xbox styles)
    if (code == SDL_CONTROLLER_BUTTON_A || code == SDL_CONTROLLER_BUTTON_B ||
        code == SDL_CONTROLLER_BUTTON_X || code == SDL_CONTROLLER_BUTTON_Y) {
        float r = h * 0.48f;
        dl->AddCircleFilled(ImVec2(center.x + 1.0f, center.y + 1.0f), r, col_shadow, 20);
        dl->AddCircleFilled(center, r, col_base, 20);
        dl->AddCircleFilled(center, r * 0.76f, col_bevel, 16);
        dl->AddCircle(center, r, col_rim, 20, 1.0f);

        if (playstation) {
            float sr = r * 0.50f;
            float th = std::fmax(1.4f, h * 0.10f);
            if (code == SDL_CONTROLLER_BUTTON_A) {
                ImU32 c = pack_col(ImVec4(0.54f, 0.74f, 0.98f, 0.98f), alpha);
                dl->AddLine(ImVec2(center.x - sr, center.y - sr), ImVec2(center.x + sr, center.y + sr), c, th);
                dl->AddLine(ImVec2(center.x + sr, center.y - sr), ImVec2(center.x - sr, center.y + sr), c, th);
            } else if (code == SDL_CONTROLLER_BUTTON_B) {
                ImU32 c = pack_col(ImVec4(0.95f, 0.50f, 0.48f, 0.98f), alpha);
                dl->AddCircle(center, sr * 1.02f, c, 18, th);
            } else if (code == SDL_CONTROLLER_BUTTON_X) {
                ImU32 c = pack_col(ImVec4(0.86f, 0.58f, 0.90f, 0.98f), alpha);
                dl->AddRect(ImVec2(center.x - sr * 0.94f, center.y - sr * 0.94f),
                            ImVec2(center.x + sr * 0.94f, center.y + sr * 0.94f), c, 0.0f, 0, th);
            } else {
                ImU32 c = pack_col(ImVec4(0.46f, 0.86f, 0.66f, 0.98f), alpha);
                dl->AddTriangle(ImVec2(center.x, center.y - sr * 1.10f),
                                ImVec2(center.x + sr * 1.05f, center.y + sr * 0.82f),
                                ImVec2(center.x - sr * 1.05f, center.y + sr * 0.82f), c, th);
            }
        } else {
            const char *lbl = "A";
            ImVec4 fc(0.48f, 0.86f, 0.54f, 0.98f);
            if (code == SDL_CONTROLLER_BUTTON_B) {
                lbl = "B";
                fc = ImVec4(0.95f, 0.48f, 0.46f, 0.98f);
            } else if (code == SDL_CONTROLLER_BUTTON_X) {
                lbl = "X";
                fc = ImVec4(0.50f, 0.74f, 0.98f, 0.98f);
            } else if (code == SDL_CONTROLLER_BUTTON_Y) {
                lbl = "Y";
                fc = ImVec4(0.96f, 0.82f, 0.42f, 0.98f);
            }
            float fs = h * 0.82f;
            draw_centered_text(dl, fs, center.x, center.y - fs * 0.49f, fc, alpha, lbl);
        }
        return;
    }

    // Stick clicks
    if (code == SDL_CONTROLLER_BUTTON_LEFTSTICK || code == SDL_CONTROLLER_BUTTON_RIGHTSTICK) {
        bool left_stick = (code == SDL_CONTROLLER_BUTTON_LEFTSTICK);
        const char *lbl = playstation ? (left_stick ? "L3" : "R3") : (left_stick ? "LS" : "RS");
        float hw = h * 0.86f;
        float hh = h * 0.46f;
        ImVec2 p0(std::floor(center.x - hw), std::floor(center.y - hh));
        ImVec2 p1(std::floor(center.x + hw), std::floor(center.y + hh));
        dl->AddRectFilled(ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x + 1.0f, p1.y + 1.0f), col_shadow, hh);
        dl->AddRectFilled(p0, p1, col_base, hh);
        dl->AddRect(ImVec2(p0.x + 2.0f, p0.y + 2.0f), ImVec2(p1.x - 2.0f, p1.y - 2.0f), col_bevel, hh - 2.0f, 0, 1.0f);
        dl->AddRect(p0, p1, col_rim, hh, 0, 1.0f);
        float fs = h * 0.72f;
        draw_centered_text(dl, fs, center.x, center.y - fs * 0.50f, fg_default, alpha, lbl);
        return;
    }

    // Shoulders & Menu/Back pills
    const char *lbl = "?";
    float w = h * 1.85f;
    float round = 3.0f;
    if (code == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) {
        lbl = playstation ? "L1" : "LB";
    } else if (code == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) {
        lbl = playstation ? "R1" : "RB";
    } else if (code == SDL_CONTROLLER_BUTTON_START) {
        lbl = playstation ? "OPT" : "MENU";
        w = h * 2.35f;
        round = 4.0f;
    } else if (code == SDL_CONTROLLER_BUTTON_BACK) {
        lbl = playstation ? "SHR" : "VIEW";
        w = h * 2.35f;
        round = 4.0f;
    } else if (code == SDL_CONTROLLER_BUTTON_GUIDE) {
        lbl = playstation ? "PS" : "XB";
    }
    draw_pill(w, round, lbl, fg_default);
}

} // namespace kf4_menu

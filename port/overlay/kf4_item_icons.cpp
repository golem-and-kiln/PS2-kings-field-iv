// Shared decoder and ImFontAtlas cache for King's Field IV's painted .mod icons
// (menu/select2/iNNNN.mod for items/equipment and menu/select/mNNNN.mod for magic spells).
#include "kf4_item_icons.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

extern "C" {
#include "port/platform.h"
}

namespace kf4_icons {

namespace {

const int ICON_TEX_SIZE = 96;
const int ICON_CACHE_CAP = 128;

uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint64_t read_le64(const uint8_t *p) {
    return (uint64_t)read_le32(p) | ((uint64_t)read_le32(p + 4) << 32);
}

uint32_t make_cache_key(int file_number, bool is_magic) {
    return (is_magic ? 0x10000u : 0u) | (uint32_t)(file_number & 0xFFFF);
}

struct CachedIcon {
    uint32_t key;
    ImFontAtlasRectId rect_id;
    bool valid;
};

std::vector<CachedIcon> icon_cache;

int find_icon_index(uint32_t key) {
    for (size_t i = 0; i < icon_cache.size(); i++) {
        if (icon_cache[i].key == key)
            return (int)i;
    }
    return -1;
}

void record_icon_cache(ImFontAtlas *atlas, uint32_t key, ImFontAtlasRectId id, bool valid) {
    int idx = find_icon_index(key);
    if (idx >= 0) {
        icon_cache[(size_t)idx] = {key, id, valid};
        return;
    }
    if ((int)icon_cache.size() >= ICON_CACHE_CAP) {
        if (icon_cache[0].valid && atlas != nullptr)
            atlas->RemoveCustomRect(icon_cache[0].rect_id);
        icon_cache.erase(icon_cache.begin());
    }
    icon_cache.push_back({key, id, valid});
}

uint32_t sample_mod_rgba(const uint8_t *src, int tw, int th, float u, float v) {
    float sx = u * (float)tw - 0.5f;
    float sy = v * (float)th - 0.5f;
    int ix0 = (int)std::floor(sx);
    int iy0 = (int)std::floor(sy);
    float fx = sx - (float)ix0;
    float fy = sy - (float)iy0;

    int x0 = std::clamp(ix0, 0, tw - 1);
    int x1 = std::clamp(ix0 + 1, 0, tw - 1);
    int y0 = std::clamp(iy0, 0, th - 1);
    int y1 = std::clamp(iy0 + 1, 0, th - 1);

    const int xs[2] = {x0, x1};
    const int ys[2] = {y0, y1};
    const float wxs[2] = {1.0f - fx, fx};
    const float wys[2] = {1.0f - fy, fy};

    float r_wsum = 0.0f, g_wsum = 0.0f, b_wsum = 0.0f;
    float r_raw = 0.0f, g_raw = 0.0f, b_raw = 0.0f, a_sum = 0.0f;
    for (int j = 0; j < 2; j++) {
        for (int i = 0; i < 2; i++) {
            float w = wxs[i] * wys[j];
            size_t off = ((size_t)ys[j] * (size_t)tw + (size_t)xs[i]) * 4u;
            float sr = (float)src[off + 0];
            float sg = (float)src[off + 1];
            float sb = (float)src[off + 2];
            // PS2 GS alpha uses 0..128 for 0..100% opacity.
            float sa = std::fmin(1.0f, (float)src[off + 3] / 128.0f);
            float aw = w * sa;
            r_wsum += sr * aw;
            g_wsum += sg * aw;
            b_wsum += sb * aw;
            r_raw += sr * w;
            g_raw += sg * w;
            b_raw += sb * w;
            a_sum += aw;
        }
    }

    // Weight RGB by source alpha so zero-alpha matte pixels cannot bleed green/dark fringes on edges.
    float rf = a_sum > 1e-4f ? (r_wsum / a_sum) : r_raw;
    float gf = a_sum > 1e-4f ? (g_wsum / a_sum) : g_raw;
    float bf = a_sum > 1e-4f ? (b_wsum / a_sum) : b_raw;
    int r8 = std::clamp((int)(rf + 0.5f), 0, 255);
    int g8 = std::clamp((int)(gf + 0.5f), 0, 255);
    int b8 = std::clamp((int)(bf + 0.5f), 0, 255);
    int a8 = std::clamp((int)(a_sum * 255.0f + 0.5f), 0, 255);
    return IM_COL32(r8, g8, b8, a8);
}

ImFontAtlasRectId load_icon(ImFontAtlas *atlas, int file_number, bool is_magic) {
    if (atlas == nullptr || file_number < 0)
        return ImFontAtlasRectId_Invalid;
    uint32_t key = make_cache_key(file_number, is_magic);
    int cached = find_icon_index(key);
    if (cached >= 0) {
        if (!icon_cache[(size_t)cached].valid)
            return ImFontAtlasRectId_Invalid;
        ImFontAtlasRect check_r;
        if (atlas->GetCustomRect(icon_cache[(size_t)cached].rect_id, &check_r))
            return icon_cache[(size_t)cached].rect_id;
    }

    char path[64];
    std::vector<uint8_t> buf;
    if (is_magic) {
        std::snprintf(path, sizeof(path), "menu/select/m%04d.mod", file_number);
        if (!read_disc_member(path, buf) || buf.size() < 0x20) {
            record_icon_cache(atlas, key, ImFontAtlasRectId_Invalid, false);
            return ImFontAtlasRectId_Invalid;
        }
    } else {
        std::snprintf(path, sizeof(path), "menu/select2/i%04d.mod", file_number);
        if (!read_disc_member(path, buf) || buf.size() < 0x20) {
            std::snprintf(path, sizeof(path), "menu/select/i%04d.mod", file_number);
            if (!read_disc_member(path, buf) || buf.size() < 0x20) {
                record_icon_cache(atlas, key, ImFontAtlasRectId_Invalid, false);
                return ImFontAtlasRectId_Invalid;
            }
        }
    }

    uint32_t tex_off = read_le32(buf.data() + 12);
    if ((size_t)tex_off + 0x20u > buf.size()) {
        record_icon_cache(atlas, key, ImFontAtlasRectId_Invalid, false);
        return ImFontAtlasRectId_Invalid;
    }
    uint64_t tex0 = read_le64(buf.data() + tex_off + 0x10);
    int tw = 1 << (int)((tex0 >> 26) & 0xFu);
    int th = 1 << (int)((tex0 >> 30) & 0xFu);
    int psm = (int)((tex0 >> 20) & 0x3Fu);
    if (psm != 0 || tw < 16 || tw > 512 || th < 16 || th > 512 ||
        (size_t)tex_off + 0x20u + (size_t)tw * (size_t)th * 4u > buf.size()) {
        record_icon_cache(atlas, key, ImFontAtlasRectId_Invalid, false);
        return ImFontAtlasRectId_Invalid;
    }

    const uint8_t *src = buf.data() + tex_off + 0x20;
    int min_x = tw, max_x = -1, min_y = th, max_y = -1;
    for (int y = 0; y < th; y++) {
        for (int x = 0; x < tw; x++) {
            uint8_t a = src[((size_t)y * (size_t)tw + (size_t)x) * 4u + 3u];
            if (a > 16) {
                min_x = std::min(min_x, x);
                max_x = std::max(max_x, x);
                min_y = std::min(min_y, y);
                max_y = std::max(max_y, y);
            }
        }
    }

    // KF4 menu/select*.mod icons render onto a 1:1 square quad in UV [0..1]x[0..1],
    // so crop in normalized UV space to preserve original in-game aspect ratio.
    float cu0 = 0.0f, cv0 = 0.0f, crop = 1.0f;
    if (max_x >= min_x && max_y >= min_y) {
        float u0 = (float)min_x / (float)tw;
        float u1 = (float)(max_x + 1) / (float)tw;
        float v0 = (float)min_y / (float)th;
        float v1 = (float)(max_y + 1) / (float)th;
        float cx = 0.5f * (u0 + u1);
        float cy = 0.5f * (v0 + v1);
        float span = std::fmax(u1 - u0, v1 - v0);
        crop = std::fmin(1.0f, std::fmax(0.44f, span * 1.16f));
        cu0 = std::fmax(0.0f, std::fmin(1.0f - crop, cx - 0.5f * crop));
        cv0 = std::fmax(0.0f, std::fmin(1.0f - crop, cy - 0.5f * crop));
    }

    std::vector<uint32_t> dst((size_t)ICON_TEX_SIZE * (size_t)ICON_TEX_SIZE);
    for (int dy = 0; dy < ICON_TEX_SIZE; dy++) {
        float v = cv0 + (((float)dy + 0.5f) / (float)ICON_TEX_SIZE) * crop;
        for (int dx = 0; dx < ICON_TEX_SIZE; dx++) {
            float u = cu0 + (((float)dx + 0.5f) / (float)ICON_TEX_SIZE) * crop;
            dst[(size_t)dy * (size_t)ICON_TEX_SIZE + (size_t)dx] = sample_mod_rgba(src, tw, th, u, v);
        }
    }

    ImFontAtlasRectId id = upload_rgba_to_atlas(atlas, ICON_TEX_SIZE, ICON_TEX_SIZE, dst.data());
    record_icon_cache(atlas, key, id, id != ImFontAtlasRectId_Invalid);
    return id;
}

} // namespace

bool read_disc_member(const char *name, std::vector<uint8_t> &out) {
    uint32_t lsn = 0, size = 0;
    if (name == nullptr || !port_disc_find_member(name, &lsn, &size) || size == 0)
        return false;
    uint32_t sectors = (size + DISC_SECTOR_SIZE - 1u) / DISC_SECTOR_SIZE;
    // port_disc_read always writes full 2048-byte sectors; size the buffer to whole sectors first.
    out.resize((size_t)sectors * DISC_SECTOR_SIZE);
    if (!port_disc_read(lsn, sectors, out.data())) {
        out.clear();
        return false;
    }
    out.resize(size);
    return true;
}

ImFontAtlasRectId upload_rgba_to_atlas(ImFontAtlas *atlas, int w, int h, const uint32_t *rgba) {
    if (atlas == nullptr || rgba == nullptr || w <= 0 || h <= 0)
        return ImFontAtlasRectId_Invalid;
    atlas->TexPixelsUseColors = true;
    if (atlas->TexData != nullptr)
        atlas->TexData->UseColors = true;
    ImFontAtlasRect r;
    ImFontAtlasRectId id = atlas->AddCustomRect(w, h, &r);
    if (id == ImFontAtlasRectId_Invalid || atlas->TexData == nullptr)
        return ImFontAtlasRectId_Invalid;
    ImTextureData *tex = atlas->TexData;
    tex->UseColors = true;
    if (tex->Format != ImTextureFormat_RGBA32 || tex->Pixels == nullptr) {
        atlas->RemoveCustomRect(id);
        return ImFontAtlasRectId_Invalid;
    }
    for (int row = 0; row < h; row++) {
        ImU32 *dst = (ImU32 *)tex->GetPixelsAt(r.x, r.y + row);
        std::memcpy(dst, &rgba[(size_t)row * (size_t)w], sizeof(uint32_t) * (size_t)w);
    }
    return id;
}

void prepare_icon(int file_number, bool is_magic) {
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    if (atlas != nullptr && file_number >= 0)
        load_icon(atlas, file_number, is_magic);
}

bool has_icon(int file_number, bool is_magic) {
    if (file_number < 0)
        return false;
    int idx = find_icon_index(make_cache_key(file_number, is_magic));
    return idx >= 0 && icon_cache[(size_t)idx].valid;
}

bool draw_icon(ImDrawList *dl, int file_number, bool is_magic, ImVec2 p0, ImVec2 p1, float alpha,
               bool with_shadow) {
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    if (dl == nullptr || atlas == nullptr || file_number < 0)
        return false;
    uint32_t key = make_cache_key(file_number, is_magic);
    int idx = find_icon_index(key);
    if (idx < 0 || !icon_cache[(size_t)idx].valid)
        return false;
    ImFontAtlasRect r;
    if (!atlas->GetCustomRect(icon_cache[(size_t)idx].rect_id, &r))
        return false;

    if (with_shadow) {
        ImVec2 c(0.5f * (p0.x + p1.x), 0.5f * (p0.y + p1.y));
        float rad = 0.42f * (p1.x - p0.x);
        int sh_a = std::clamp((int)(0.44f * alpha * 255.0f + 0.5f), 0, 255);
        dl->AddCircleFilled(ImVec2(c.x + 1.0f, c.y + 1.5f), rad, IM_COL32(0, 0, 0, sh_a), 18);
    }

    int a255 = std::clamp((int)(alpha * 255.0f + 0.5f), 0, 255);
    dl->AddImage(atlas->TexRef, p0, p1, r.uv0, r.uv1, IM_COL32(255, 255, 255, a255));
    return true;
}

} // namespace kf4_icons

// Bestiary PC overlay view (port/include/port/bestiary.h):
// Routes mouse wheel list scrolling and 3D preview zoom events cleanly while the
// screen itself renders 100% natively in game/bestiary.c.
#include <SDL3/SDL.h>

#include <cmath>

#include "imgui.h"

extern "C" {
#include "port/bestiary.h"
#include "port/host.h"
#include "port/overlay.h"
#include "port/platform.h"
#include "port/present_vk.h"
}

namespace {

const uint64_t BESTIARY_FRESH_VBLANKS = 3;

int last_vp_x = 0, last_vp_y = 0, last_vp_w = 0, last_vp_h = 0;

struct Frame {
    float x0, y0, sx, sy;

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

bool screen_state_fresh(const PortBestiaryViewState **out) {
    const PortBestiaryViewState *st = Bestiary_GetViewState();
    uint64_t now = port_vblank_count();
    if (st == nullptr || !st->open || st->fade_alpha <= 0.005f)
        return false;
    if (now < st->vblank || now - st->vblank > BESTIARY_FRESH_VBLANKS)
        return false;
    if (out != nullptr)
        *out = st;
    return true;
}

} // namespace

extern "C" int bestiary_view_visible(void) {
    return 0;
}

extern "C" int bestiary_view_event(const void *sdl_event) {
    const SDL_Event *event = static_cast<const SDL_Event *>(sdl_event);
    const PortBestiaryViewState *st = nullptr;

    if (event == nullptr || port_overlay_open() || !screen_state_fresh(&st) || st->fade_alpha <= 0.1f)
        return 0;

    if (event->type == SDL_EVENT_MOUSE_WHEEL && event->wheel.y != 0) {
        float wx = 0.0f, wy = 0.0f;
        SDL_GetMouseState(&wx, &wy);
        Frame f = mouse_frame();
        float mx = f.from_win_x(wx);
        float my = f.from_win_y(wy);

        if (mx >= PORT_BESTIARY_PREVIEW_X0 && mx <= PORT_BESTIARY_PREVIEW_X0 + PORT_BESTIARY_PREVIEW_W &&
            my >= PORT_BESTIARY_PREVIEW_Y0 && my <= PORT_BESTIARY_PREVIEW_Y0 + PORT_BESTIARY_PREVIEW_H) {
            Bestiary_PushWheelDelta((float)event->wheel.y, 1);
            return 1;
        }
        if (mx >= PORT_BESTIARY_LIST_X0 && mx <= PORT_BESTIARY_LIST_X0 + PORT_BESTIARY_LIST_W &&
            my >= PORT_BESTIARY_LIST_Y0 && my <= PORT_BESTIARY_LIST_Y0 + PORT_BESTIARY_LIST_H) {
            Bestiary_PushWheelDelta((float)event->wheel.y, 0);
            return 1;
        }
    }
    return 0;
}

extern "C" void bestiary_view_draw(int x, int y, int width, int height) {
    last_vp_x = x;
    last_vp_y = y;
    last_vp_w = width;
    last_vp_h = height;
}

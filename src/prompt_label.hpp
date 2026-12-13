// SPDX-License-Identifier: MIT
// Copyright (c) 2026 glawks
// The rematch prompt in Oxanium: a line of text drawn through OpenRAC's overlay from a glyph atlas
// made at build time (tools/generate_fonts.py). Adapted from Expanded Quick Select's
// overlay_label.hpp.
#pragma once
#include "openrac/mod.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
namespace npfonts {
struct Glyph { int x, y, w, h, left, top; float advance; };
struct Atlas { int w = 0, h = 0, line = 0; const Glyph* glyphs = nullptr; const unsigned char* runs = nullptr; std::size_t size = 0; };
}  // namespace npfonts
#include "nativeplus_fonts_generated.h"
static_assert(npfonts::oxanium.w > 0 && npfonts::oxanium.h > 0 && npfonts::oxanium.line > 0,
              "Oxanium atlas must be present in the build");

namespace encore {

class PromptLabel {
    std::mutex mutex;
    std::string message;  // what to draw now ("" none)
    int image = 0;
    bool ready = false;

    static const npfonts::Glyph& glyph(unsigned char c) {
        return npfonts::oxanium.glyphs[(c >= 32 && c <= 126 ? c : '?') - 32];
    }
    static int upload(openrac::Mod& mod) {
        const auto& a = npfonts::oxanium;
        if (!a.glyphs || !a.runs || a.w <= 0 || a.h <= 0 || a.line <= 0 || !mod.has_overlay_images()) return 0;
        const auto pixels = static_cast<std::size_t>(a.w) * a.h;
        std::vector<std::uint8_t> rgba(pixels * 4, 255);
        std::size_t pos = 0;
        if (a.size % 2) return 0;
        for (std::size_t i = 0; i < a.size; i += 2) {
            const auto n = a.runs[i];
            if (!n || pos + n > pixels) return 0;
            for (unsigned j = 0; j < n; ++j) { rgba[4 * pos + 3] = a.runs[i + 1]; ++pos; }
        }
        return pos == pixels ? mod.overlay_image_create(a.w, a.h, rgba.data(), true) : 0;
    }
    static void render_cb(void* user, const openrac_overlay* o) { static_cast<PromptLabel*>(user)->draw(o); }

    // Centred low on the screen (the overlay's 512 by 448 space), with a dark copy under it.
    void draw(const openrac_overlay* o) {
        if (!openrac::overlay_has_images(o) || openrac::overlay_layer(o) != OPENRAC_OVERLAY_LAYER_TOP) return;
        std::string text;
        {
            std::lock_guard<std::mutex> guard(mutex);
            if (!ready) return;
            text = message;
        }
        if (text.empty()) return;
        const auto& a = npfonts::oxanium;
        const float aspect = o->aspect > 0.1f ? o->aspect : 16.f / 9.f;
        constexpr float height = 18.f;
        const float sy = height / a.line, sx = sy * 512.f / (448.f * aspect);
        float width = 0;
        for (unsigned char c : text) width += glyph(c).advance * sx;
        const float start = std::max(2.f, 256.f - width * .5f);
        const float y = 448.f * 0.76f;
        const float xpixel = 512.f / (448.f * aspect);
        auto pass = [&](float dx, float dy, std::uint32_t colour) {
            float pen = start + dx;
            for (unsigned char c : text) {
                const auto& g = glyph(c);
                if (g.w && g.h) {
                    const float l = pen + g.left * sx, t = y + dy + g.top * sy, r = l + g.w * sx, b = t + g.h * sy;
                    if (l >= 0 && t >= 0 && r <= 512 && b <= 448) {
                        const float xy[] = {l, t, r, t, l, b, r, b};
                        const float u = float(g.x) / a.w, v = float(g.y) / a.h;
                        const float u2 = float(g.x + g.w) / a.w, v2 = float(g.y + g.h) / a.h;
                        const float uv[] = {u, v, u2, v, u, v2, u2, v2};
                        o->image_quad(o->context, image, xy, uv, colour);
                    }
                }
                pen += g.advance * sx;
            }
        };
        pass(xpixel, 1.f, 0xE6u);             // shadow: black, 90%
        pass(0.f, 0.f, 0xffffff00u | 0xFFu);  // white
    }

public:
    // Whether the font can be drawn (OpenRAC with overlay images); else the game's HUD text is used.
    bool init(openrac::Mod& mod) {
        image = upload(mod);
        if (image > 0) {
            const bool registered = mod.on_overlay_phases(render_cb, this, OPENRAC_OVERLAY_PLAYING);
            {
                std::lock_guard<std::mutex> guard(mutex);
                ready = registered;
            }
            if (!registered) {
                mod.overlay_image_destroy(image);
                image = 0;
            }
        }
        return ready;
    }
    bool show(const std::string& text) {
        std::lock_guard<std::mutex> guard(mutex);
        if (!ready) return false;
        message = text;
        return true;
    }
};

}  // namespace encore

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by
// khorne-hub (https://github.com/khorne-hub/4u-native); see ADDITIONAL-TERMS and THIRD_PARTY_NOTICES.
//
// The look of the in-game menu: see menu_gui.h. The design is that of the menu of my MH3U port; the colours are this game's:
// warm brown and amber of its menus and carpets, the teal and cyan of its title, and parchment for the text.
#include "menu_gui.h"

#include "gpu/backend/vulkan_access.h"
#include "monster_hp.h"

#define IMGUI_DEFINE_MATH_OPERATORS
#define IMGUI_IMPL_VULKAN_NO_PROTOTYPES
#include "imgui.h"
#include "imgui_impl_vulkan.h"
#ifdef C4U_D3D12_RHI
#include "gpu/backend/d3d12_access.h"
#include "imgui_impl_dx12.h"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <unordered_map>

extern const unsigned char kCinzelTtf[];
extern const unsigned int kCinzelTtfSize;

namespace rhi = ::mh4n::gpu::rhi;

namespace ingame {

Layout LayoutOf(float sw, float sh, bool picker) {
    Layout l;
    float h = std::max(sh * 0.86f, 300.0f);
    float w = std::min(std::max(std::min(sw * 0.78f, h * 1.5f), 420.0f), sw);
    h = std::min(h, sh);
    const float cx = sw / 2, cy = sh / 2;
    l.panel = {cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2};
    const float u = h / 640.0f;
    l.u = u;
    const float pad = 34.0f * u;
    const Rect inner = {l.panel.x0 + pad, l.panel.y0 + 22.0f * u, l.panel.x1 - pad, l.panel.y1 - 22.0f * u};
    l.header = {inner.x0, inner.y0, inner.x1, inner.y0 + 58.0f * u};
    l.tabs = {inner.x0, l.header.y1 + 6.0f * u, inner.x1, l.header.y1 + 6.0f * u + 46.0f * u};
    l.keys = {inner.x0, inner.y1 - 34.0f * u, inner.x1, inner.y1};
    l.help = {inner.x0, l.keys.y0 - 66.0f * u, inner.x1, l.keys.y0 - 8.0f * u};
    l.rows = {inner.x0, l.tabs.y1 + 14.0f * u, inner.x1, l.help.y0 - 8.0f * u};
    l.row_h = 55.0f * u;
    if (picker) {
        l.row_h = 37.0f * u;
        l.keys.y0 -= 12.0f * u;
        l.help.y0 -= 12.0f * u;
        l.help.y1 -= 12.0f * u;
        l.rows.y1 -= 12.0f * u;
    }
    return l;
}

Rect PickerControl(const Layout& l, int index) {
    if (index == 0) return l.tabs;
    constexpr float edges[] = {0.0f, 0.26f, 0.60f, 0.80f, 1.0f};
    const float gap = 4.0f * l.u;
    return {l.keys.x0 + l.keys.W() * edges[index - 1] + gap, l.keys.y0,
            l.keys.x0 + l.keys.W() * edges[index] - gap, l.keys.y1};
}

SearchKeyboardLayout SearchKeyboardOf(float sw, float sh) {
    const float u = std::min(sw * 0.84f / 1000.0f, sh * 0.83f / 530.0f);
    const float w = 1000 * u, h = 530 * u, bottom = sh - 20 * u;
    const float x = (sw - w) / 2, y = bottom - h;
    const float left = x + 29 * u, right = x + w - 29 * u;
    return {{x, y, x + w, bottom}, {left, y + 15 * u, right, y + 58 * u},
            {left, y + 65 * u, right, y + 132 * u}, {left, y + 148 * u, right, bottom - 65 * u},
            {left, bottom - 54 * u, right, bottom - 11 * u}, u};
}

Rect SearchKeyboardLayout::Key(int index) const {
    const int row = index / 10, col = index % 10;
    constexpr float special[] = {1.5f, 1.5f, 3.4f, 1.6f, 1.9f, 1.6f};
    const float gap = 8 * unit, h = (keys.H() - 4 * gap) / 5;
    const float y = keys.y0 + row * (h + gap);
    float x = keys.x0, w = (keys.W() - 9 * gap) / 10;
    if (row == 4) {
        const float step = (keys.W() - 5 * gap) / 11.5f;
        for (int i = 0; i < col; ++i) x += special[i] * step + gap;
        w = special[col] * step;
    } else x += col * (w + gap);
    return {x, y, x + w, y + h};
}

Layout SettingsLayoutOf(float sw, float sh) {
    Layout l;
    const float width = sw * 0.94f, height = sh * 0.94f;
    const float x = (sw - width) / 2, y = (sh - height) / 2;
    l.u = std::min(height / 640.0f, width / 840.0f);
    const float u = l.u;
    l.panel = {x, y, x + width, y + height};
    l.header = {x + 22 * u, y, x + width - 22 * u, y + 58 * u};
    l.keys = {l.header.x0, y + height - 51 * u, l.header.x1, y + height - 9 * u};
    l.sidebar = {x, l.header.y1, x + std::min(width * 0.25f, 174 * u), l.keys.y0 - 8 * u};
    const float left = l.sidebar.x1 + 20 * u;
    l.tabs = {left, l.header.y1 + 10 * u, l.header.x1, l.header.y1 + 52 * u};
    l.help = {left, l.keys.y0 - 74 * u, l.header.x1, l.keys.y0 - 8 * u};
    l.rows = {left, l.tabs.y1 + 8 * u, l.header.x1, l.help.y0 - 8 * u};
    l.row_h = 52 * u;
    return l;
}

Rect SectionRect(const Layout& l, int index) {
    const float dy = (46 + 49 * index) * l.u;
    return {l.sidebar.x0 + 10 * l.u, l.sidebar.y0 + dy, l.sidebar.x1 - 10 * l.u, l.sidebar.y0 + dy + 44 * l.u};
}

Rect GroupRect(const Layout& l, int index, int count) {
    const float x = l.tabs.x0 + 27 * l.u;
    const float w = (l.tabs.W() - 54 * l.u) / std::max(1, count);
    return {x + index * w + 3 * l.u, l.tabs.y0, x + (index + 1) * w - 3 * l.u, l.tabs.y1};
}

Rect RowControl(const Layout& l, const Rect& row, ViewRow::Kind kind) {
    const float width = kind == ViewRow::Toggle ? 89 * l.u : kind == ViewRow::Button ? 137 * l.u : row.W() * 0.42f;
    return {row.x1 - 10 * l.u - width, row.y0 + 6 * l.u, row.x1 - 10 * l.u, row.y1 - 6 * l.u};
}

Rect SliderTrack(const Layout& l, const Rect& control) {
    const float y = (control.y0 + control.y1) / 2;
    return {control.x0 + 7 * l.u, y - 3 * l.u, control.x1 - 64 * l.u, y + 3 * l.u};
}

Rect ModalLayout::Row(int visible) const {
    const float y = rows.y0 + visible * row_height;
    return {rows.x0, y, rows.x1, y + row_height - 4};
}

ModalLayout ModalOf(const Layout& l, int count, int selection) {
    ModalLayout m;
    const float w = l.panel.W() * 0.65f, u = l.u;
    m.count = std::min(count, 7);
    m.first = std::clamp(selection - m.count + 1, 0, std::max(0, count - m.count));
    m.row_height = 43 * u;
    const float h = (134 + m.count * 43) * u;
    const float x = (l.panel.x0 + l.panel.x1 - w) / 2, y = (l.panel.y0 + l.panel.y1 - h) / 2;
    m.panel = {x, y, x + w, y + h};
    m.rows = {x + 18 * u, y + 114 * u, x + w - 18 * u, y + h - 16 * u};
    return m;
}

HudPlacement HudPlacementOf(const HudView& view, float width, float height) {
    const float u = std::max(0.7f, height / 720.0f);
    const float bu = u * 0.6f * std::clamp(view.bar_scale, 0.4f, 2.0f);
    const bool detailed = std::any_of(view.bars.begin(), view.bars.end(),
                                     [](const HudBar& bar) { return !bar.parts.empty(); });
    const float w = std::min(width, (detailed ? 400.0f : 340.0f) * bu);
    const float margin = 16.0f * u;
    const float anchor = view.bar_pos == 1 ? margin : view.bar_pos == 2 ? (width - w) / 2 : width - margin - w;
    float life_h = 0.0f;
    for (const HudBar& bar : view.bars) {
        const auto rows = (bar.parts.size() + 1) / 2;
        life_h += (64.0f + (bar.size_text.empty() ? 0.0f : 20.0f)
                   + (rows ? 24.0f + 18.0f * rows : 0.0f) + 8.0f) * bu;
    }
    const auto place = [&](float x, float y, float h, float default_y) {
        const float max_x = std::max(0.0f, width - w);
        const float max_y = std::max(0.0f, height - h);
        const float left = x < 0 ? std::clamp(anchor, 0.0f, max_x) : x * max_x;
        const float top = y < 0 ? std::clamp(default_y, 0.0f, max_y) : y * max_y;
        return Rect{left, top, left + w, top + h};
    };
    HudPlacement bounds;
    bounds.unit = bu;
    bounds.life = place(view.life_x, view.life_y, std::max(0.0f, life_h - 8.0f * bu), margin);
    const float meter_h = 44.0f * bu;
    float meter_y = view.bars.empty() ? margin : bounds.life.y0 + life_h;
    if (meter_y + meter_h > height && bounds.life.y0 >= meter_h + 8.0f * bu) {
        meter_y = bounds.life.y0 - meter_h - 8.0f * bu;
    }
    bounds.damage = place(view.damage_x, view.damage_y, meter_h, meter_y);
    if (view.damage_x < 0 && !view.bars.empty()) {
        bounds.damage.x0 = bounds.life.x0;
        bounds.damage.x1 = bounds.life.x1;
    }
    return bounds;
}

SetupLayout SetupLayoutOf(float sw, float sh) {
    SetupLayout s;
    s.l = LayoutOf(sw, sh);
    const Layout& l = s.l;
    const float u = l.u;
    const float x0 = l.header.x0, x1 = l.header.x1;
    const float c0 = l.header.y1 + 22.0f * u;
    s.intro = {x0, c0, x1, c0 + 118.0f * u};
    const float row1 = c0 + 132.0f * u, row2 = row1 + 100.0f * u;
    s.base_label_y = row1 + 8.0f * u;
    s.base_field = {x0, row1 + 26.0f * u, x1 - 190.0f * u, row1 + 76.0f * u};
    s.base_browse = {x1 - 170.0f * u, row1 + 26.0f * u, x1, row1 + 76.0f * u};
    s.update_label_y = row2 + 8.0f * u;
    s.update_field = {x0, row2 + 26.0f * u, x1 - 190.0f * u, row2 + 76.0f * u};
    s.update_browse = {x1 - 170.0f * u, row2 + 26.0f * u, x1, row2 + 76.0f * u};
    s.hint = {x0, row2 + 92.0f * u, x1, row2 + 122.0f * u};
    s.primary = {x1 - 210.0f * u, l.keys.y1 - 46.0f * u, x1, l.keys.y1};
    s.secondary = {s.primary.x0 - 18.0f * u - 170.0f * u, s.primary.y0, s.primary.x0 - 18.0f * u, s.primary.y1};
    s.step_y = c0 + 14.0f * u;
    s.bar = {x0, c0 + 44.0f * u, x1 - 110.0f * u, c0 + 72.0f * u};
    s.eta_y = c0 + 98.0f * u;
    s.log = {x0, c0 + 120.0f * u, x1, s.primary.y0 - 16.0f * u};
    return s;
}

void WindowOf(const Layout& l, std::size_t total, int sel, int* first, int* fit, int scroll) {
    const int f = std::max(1, static_cast<int>(std::floor(l.rows.H() / l.row_h)));
    int start = scroll >= 0 ? scroll : (sel < f ? 0 : sel + 1 - f);
    start = std::min(start, std::max(0, static_cast<int>(total) - f));
    *first = std::max(0, start);
    *fit = f;
}

namespace {

// The palette of this game: the amber of its logo and carpets (accent), the parchment of its dialogues (text), the teal and
// cyan of its title screen (values and the bar under the marked row), and the dark brown of its menus (the panel).
constexpr std::uint32_t kGold = 0xF2A22C;
constexpr std::uint32_t kGoldDim = 0x9C6A2A;
constexpr std::uint32_t kCream = 0xEFE2B9;
constexpr std::uint32_t kBlue = 0x35C6DD;
constexpr std::uint32_t kBlueDeep = 0x0C6F8C;
constexpr std::uint32_t kInk = 0x1A1208;
constexpr std::uint32_t kPanelTop = 0x26170A;
constexpr std::uint32_t kPanelBottom = 0x0D0804;
constexpr std::uint32_t kGlow = 0x8A5A1E;
constexpr std::uint32_t kCap = 0x2E2012;
constexpr std::uint32_t kWell = 0x0A0603;

ImU32 C(std::uint32_t rgb, float a = 1.0f) {
    return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, static_cast<int>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f));
}

enum class Align { Left, Right, Center };

struct Painter {
    ImDrawList* dl = nullptr;
    ImFont* font = nullptr;  // Cinzel
    ImFont* text = nullptr;  // the plain font, for the help
    float fade = 1.0f;

    ImVec2 Size(ImFont* f, float size, const char* t) const { return f->CalcTextSizeA(size, 3.0e38f, 0.0f, t); }
    // draws `t` with its anchor at (x, y_centre); returns the text's rectangle
    Rect Write(ImFont* f, float size, float x, float y, Align a, ImU32 col, const char* t) const {
        const ImVec2 s = Size(f, size, t);
        const float left = a == Align::Left ? x : a == Align::Right ? x - s.x : x - s.x / 2;
        dl->AddText(f, size, ImVec2(left, y - s.y / 2), col, t);
        return {left, y - s.y / 2, left + s.x, y + s.y / 2};
    }
    void GradV(const Rect& r, ImU32 top, ImU32 bottom) const {
        dl->AddRectFilledMultiColor(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), top, top, bottom, bottom);
    }
    void GradH(const Rect& r, ImU32 left, ImU32 right) const {
        dl->AddRectFilledMultiColor(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), left, right, right, left);
    }
    void Triangle(float cx, float cy, float size, int dir, ImU32 col) const {  // dir: -1 left, 1 right, -2 up, 2 down
        float dx = 0, dy = 0;
        if (dir == -1) dx = -1;
        else if (dir == 1) dx = 1;
        else dy = dir < -1 ? -1.0f : 1.0f;
        const float nx = -dy, ny = dx;
        const ImVec2 tip(cx + dx * size, cy + dy * size);
        const ImVec2 base(cx - dx * size * 0.6f, cy - dy * size * 0.6f);
        dl->AddTriangleFilled(tip, ImVec2(base.x + nx * size * 0.85f, base.y + ny * size * 0.85f),
                              ImVec2(base.x - nx * size * 0.85f, base.y - ny * size * 0.85f), col);
    }
    void Diamond(float cx, float cy, float r, ImU32 fill, ImU32 stroke = 0) const {
        const ImVec2 pts[4] = {{cx, cy - r}, {cx + r, cy}, {cx, cy + r}, {cx - r, cy}};
        dl->AddConvexPolyFilled(pts, 4, fill);
        if (stroke) dl->AddPolyline(pts, 4, stroke, 1.0f, ImDrawFlags_Closed);
    }
    void Frame(const Rect& r, float rounding, ImU32 col, float thickness) const {  // a stroke inside the rectangle
        const float h = thickness / 2;
        dl->AddRect(ImVec2(r.x0 + h, r.y0 + h), ImVec2(r.x1 - h, r.y1 - h), col, rounding, thickness, 0);
    }
    void Fill(const Rect& r, float rounding, ImU32 col) const { dl->AddRectFilled(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), col, rounding); }
};

Rect Shrink(const Rect& r, float dx, float dy) { return {r.x0 + dx, r.y0 + dy, r.x1 - dx, r.y1 - dy}; }

// The panel behind everything: gradient, warm glow, lattice, rosette, borders and studs.
void Backdrop(const Painter& p, const Layout& l, float fade) {
    const float u = l.u;
    const Rect panel = l.panel;
    const float ph = panel.H(), pw = panel.W();
    p.GradV(panel, C(kPanelTop, 0.97f * fade), C(kPanelBottom, 0.98f * fade));
    p.GradV({panel.x0, panel.y0, panel.x1, panel.y0 + ph * 0.38f}, C(kGlow, 0.20f * fade), C(kGlow, 0.0f));
    // the lattice: two sets of diagonals, a net of diamonds
    const Rect clip = Shrink(panel, 2 * u, 2 * u);
    p.dl->PushClipRect(ImVec2(clip.x0, clip.y0), ImVec2(clip.x1, clip.y1), true);
    const float step = 44.0f * u;
    const ImU32 line = C(kGold, 0.055f * fade);
    for (float x = panel.x0 - ph; x < panel.x1; x += step) {
        p.dl->AddLine(ImVec2(x, panel.y1), ImVec2(x + ph, panel.y0), line, 1.0f);
        p.dl->AddLine(ImVec2(x, panel.y0), ImVec2(x + ph, panel.y1), line, 1.0f);
    }
    // a rosette of rings and rays, big and faint, behind the lower right
    const ImVec2 c(panel.x1 - pw * 0.16f, panel.y1 - ph * 0.22f);
    const float radii[4] = {0.26f, 0.34f, 0.46f, 0.50f};
    for (int k = 0; k < 4; ++k) {
        p.dl->AddCircle(c, ph * radii[k], C(kGold, 0.07f * fade), 96, k % 2 == 0 ? 1.4f * u : 0.8f * u);
    }
    for (int i = 0; i < 36; ++i) {
        const float a = static_cast<float>(i) / 36.0f * 6.2831853f;
        const float s0 = ph * 0.34f, s1 = ph * (i % 3 == 0 ? 0.52f : 0.46f);
        p.dl->AddLine(ImVec2(c.x + std::cos(a) * s0, c.y + std::sin(a) * s0), ImVec2(c.x + std::cos(a) * s1, c.y + std::sin(a) * s1),
                      C(kGold, 0.06f * fade), 1.0f);
    }
    p.dl->PopClipRect();
    // the borders: a heavy amber one and a fine teal one inside
    p.Frame(panel, 3.0f * u, C(kGold, fade), 2.2f * u);
    p.Frame(Shrink(panel, 9 * u, 9 * u), 2.0f * u, C(kBlueDeep, 0.9f * fade), 1.0f);
    // corner studs and the middle ones
    const ImVec2 corners[4] = {{panel.x0, panel.y0}, {panel.x1, panel.y0}, {panel.x0, panel.y1}, {panel.x1, panel.y1}};
    for (const ImVec2& corner : corners) {
        const float sx = corner.x < (panel.x0 + panel.x1) / 2 ? 1.0f : -1.0f;
        const float sy = corner.y < (panel.y0 + panel.y1) / 2 ? 1.0f : -1.0f;
        const ImVec2 at(corner.x + sx * 9 * u, corner.y + sy * 9 * u);
        p.Diamond(at.x, at.y, 6.5f * u, C(kGold, fade), C(kInk, fade));
        p.dl->AddLine(at, ImVec2(at.x + sx * 40 * u, at.y), C(kGold, fade), 1.6f * u);
        p.dl->AddLine(at, ImVec2(at.x, at.y + sy * 40 * u), C(kGold, fade), 1.6f * u);
    }
    const float mx = (panel.x0 + panel.x1) / 2;
    p.Diamond(mx, panel.y0, 7.0f * u, C(kGold, fade), C(kInk, fade));
    p.Diamond(mx, panel.y1, 7.0f * u, C(kGold, fade), C(kInk, fade));
}

// The line under the title: amber, fading out at both ends, with a diamond in the middle.
void Rule(const Painter& p, float y, float left, float right, float u, float fade) {
    const float mid = (left + right) / 2;
    p.GradH({left, y, mid, y + 1.6f * u}, C(kGold, 0.0f), C(kGold, fade));
    p.GradH({mid, y, right, y + 1.6f * u}, C(kGold, fade), C(kGold, 0.0f));
    p.Diamond(mid, y + 0.8f * u, 5.0f * u, C(kGold, fade));
}

// One key of the bottom line: a small rounded cap with its name, then what it does. Returns the width it took.
float KeyHint(const Painter& p, float x, float y, const char* cap, const char* text, float u, float fade) {
    const float size = 15.0f * u;
    const bool cross = std::string_view(cap) == "ps-cross", circle = std::string_view(cap) == "ps-circle";
    const bool square = std::string_view(cap) == "ps-square";
    const ImVec2 s = cross || circle || square ? ImVec2(12 * u, size) : p.Size(p.font, size, cap);
    const float cap_w = std::max(s.x + 14.0f * u, 26.0f * u);
    const Rect cap_rect = {x, y - 13.0f * u, x + cap_w, y + 13.0f * u};
    p.Fill(cap_rect, 6.0f * u, C(kCap, fade));
    p.Frame(cap_rect, 6.0f * u, C(kGoldDim, fade), 1.0f);
    const float cx = (cap_rect.x0 + cap_rect.x1) / 2, radius = 5 * u;
    if (cross) {
        p.dl->AddLine({cx - radius, y - radius}, {cx + radius, y + radius}, C(kGold, fade), 1.5f);
        p.dl->AddLine({cx - radius, y + radius}, {cx + radius, y - radius}, C(kGold, fade), 1.5f);
    } else if (circle) p.dl->AddCircle({cx, y}, radius, C(kGold, fade), 16, 1.5f);
    else if (square) p.Frame({cx - radius, y - radius, cx + radius, y + radius}, 0, C(kGold, fade), 1.5f);
    else p.Write(p.font, size, cx, y, Align::Center, C(kGold, fade), cap);
    const Rect t = p.Write(p.text, 15.0f * u, cap_rect.x1 + 7.0f * u, y, Align::Left, C(kCream, 0.8f * fade), text);
    return t.x1 + 22.0f * u - x;
}

float Approach(float value, float target, float dt, float rate) {
    return value + (target - value) * (1.0f - std::exp(-dt * rate));
}

class Renderer final : public GuiRenderer {
public:
    Renderer(std::shared_ptr<rhi::Backend> backend, std::function<void()> redraw) : backend_(std::move(backend)), redraw_(std::move(redraw)) {}

    ~Renderer() override {
        if (context_) {
            ImGui::SetCurrentContext(context_);
            if (initialised_) {
                backend_->WaitIdle();
#ifdef C4U_D3D12_RHI
                if (dx12_heap_) ImGui_ImplDX12_Shutdown();
                else
#endif
                ImGui_ImplVulkan_Shutdown();
            }
            ImGui::DestroyContext(context_);
        }
        if (pass_ != VK_NULL_HANDLE) vkDestroyRenderPass(rhi::Handles(*backend_).device, pass_, nullptr);
    }

    bool Init(int format) {
        context_ = ImGui::CreateContext();
        ImGui::SetCurrentContext(context_);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;  // the font is in the program
        font_ = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kCinzelTtf), static_cast<int>(kCinzelTtfSize), 0.0f, &cfg);
        text_ = io.Fonts->AddFontDefault();
        if (!font_ || !text_) return false;
#ifdef C4U_D3D12_RHI
        const auto dx = rhi::d3d12::NativeHandles(*backend_);
        if (dx.device) initialised_ = InitDx12(dx);
        else
#endif
        initialised_ = InitVulkan(format);
        last_ = std::chrono::steady_clock::now();
        return initialised_;
    }

    bool InitVulkan(int format) {
        const rhi::VulkanHandles h = rhi::Handles(*backend_);
        // a render pass with the target's one colour attachment: the pipelines of ImGui are made for it, and the pass the
        // compositor draws in (one colour attachment of this format, one sample, one subpass) is compatible with it
        VkAttachmentDescription attachment = {};
        attachment.format = static_cast<VkFormat>(format);
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkAttachmentReference reference = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass = {};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &reference;
        VkRenderPassCreateInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        info.attachmentCount = 1;
        info.pAttachments = &attachment;
        info.subpassCount = 1;
        info.pSubpasses = &subpass;
        if (vkCreateRenderPass(h.device, &info, nullptr, &pass_) != VK_SUCCESS) return false;

        instance_ = h.instance;
        const auto loader = [](const char* name, void* user) -> PFN_vkVoidFunction {
            return vkGetInstanceProcAddr(static_cast<VkInstance>(user), name);
        };
        if (!ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_1, loader, instance_)) return false;

        ImGui_ImplVulkan_InitInfo init = {};
        init.ApiVersion = VK_API_VERSION_1_1;
        init.Instance = h.instance;
        init.PhysicalDevice = h.physical_device;
        init.Device = h.device;
        init.QueueFamily = h.queue_family_index;
        init.Queue = h.queue;
        init.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE;
        init.MinImageCount = 2;
        init.ImageCount = 5;  // a set of vertex buffers per frame that may be in flight
        init.PipelineInfoMain.RenderPass = pass_;
        init.PipelineInfoMain.Subpass = 0;
        init.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
        return ImGui_ImplVulkan_Init(&init);
    }

    bool Draw(void* recorder, const View& view, std::uint32_t width, std::uint32_t height) override {
        return Frame(recorder, width, height, [&](float dt) { Build(view, static_cast<float>(width), static_cast<float>(height), dt); });
    }
    bool DrawHud(void* recorder, const HudView& view, std::uint32_t width, std::uint32_t height) override {
        return Frame(recorder, width, height, [&](float dt) { BuildHud(view, static_cast<float>(width), static_cast<float>(height), dt); });
    }
    bool DrawSetup(void* recorder, const SetupView& view, std::uint32_t width, std::uint32_t height) override {
        return Frame(recorder, width, height, [&](float dt) { BuildSetup(view, static_cast<float>(width), static_cast<float>(height), dt); });
    }

    template <class Build>
    bool Frame(void* recorder, std::uint32_t width, std::uint32_t height, Build&& build) {
        if (!initialised_) return false;
        ImGui::SetCurrentContext(context_);
        const auto now = std::chrono::steady_clock::now();
        const float dt = std::clamp(std::chrono::duration<float>(now - last_).count(), 0.001f, 0.1f);
        last_ = now;
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
        io.DeltaTime = dt;
#ifdef C4U_D3D12_RHI
        if (dx12_heap_) ImGui_ImplDX12_NewFrame();
        else
#endif
        ImGui_ImplVulkan_NewFrame();
        ImGui::NewFrame();
        build(dt);
        ImGui::Render();
        ImDrawData* data = ImGui::GetDrawData();
        if (data == nullptr || data->CmdLists.Size == 0) return true;

        // the textures first (the font's glyphs): an upload is a submission of its own to the queue, under its lock
        ImVector<ImTextureData*>* textures = data->Textures;
        if (textures != nullptr) {
            bool uploads = false;
            for (const ImTextureData* tex : *textures) {
                uploads |= tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates;
            }
            if (uploads) {
                rhi::QueueLock lock(*backend_);
                for (ImTextureData* tex : *textures) {
                    if (tex->Status == ImTextureStatus_OK) continue;
#ifdef C4U_D3D12_RHI
                    if (dx12_heap_) ImGui_ImplDX12_UpdateTexture(tex);
                    else
#endif
                    ImGui_ImplVulkan_UpdateTexture(tex);
                }
            }
        }
        data->Textures = nullptr;
        auto& commands = *static_cast<rhi::Recorder*>(recorder);
#ifdef C4U_D3D12_RHI
        if (dx12_heap_) {
            auto* list = rhi::d3d12::CommandList(commands);
            ID3D12DescriptorHeap* heaps[]{dx12_heap_.get()};
            list->SetDescriptorHeaps(1, heaps);
            ImGui_ImplDX12_RenderDrawData(data, list);
        } else
#endif
        ImGui_ImplVulkan_RenderDrawData(data, rhi::CommandBuffer(commands));
        data->Textures = textures;
        return true;
    }

private:
#ifdef C4U_D3D12_RHI
    bool InitDx12(rhi::d3d12::Handles handles) {
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        desc.NumDescriptors = static_cast<UINT>(dx12_descriptors_.size());
        desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        ID3D12DescriptorHeap* heap = nullptr;
        if (FAILED(handles.device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap)))) return false;
        dx12_heap_.reset(heap);
        dx12_descriptor_size_ = handles.device->GetDescriptorHandleIncrementSize(desc.Type);
        ImGui_ImplDX12_InitInfo init;
        init.Device = handles.device;
        init.CommandQueue = handles.queue;
        init.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        init.NumFramesInFlight = 8; // three DXGI buffers with up to two overlay draws on each
        init.SrvDescriptorHeap = heap;
        init.UserData = this;
        init.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* cpu,
                                     D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
            auto& self = *static_cast<Renderer*>(info->UserData);
            const auto found = std::ranges::find(self.dx12_descriptors_, false);
            IM_ASSERT(found != self.dx12_descriptors_.end());
            const auto offset = (found - self.dx12_descriptors_.begin()) * self.dx12_descriptor_size_;
            *found = true;
            cpu->ptr = self.dx12_heap_->GetCPUDescriptorHandleForHeapStart().ptr + offset;
            gpu->ptr = self.dx12_heap_->GetGPUDescriptorHandleForHeapStart().ptr + offset;
        };
        init.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu,
                                    D3D12_GPU_DESCRIPTOR_HANDLE) {
            auto& self = *static_cast<Renderer*>(info->UserData);
            const auto offset = cpu.ptr - self.dx12_heap_->GetCPUDescriptorHandleForHeapStart().ptr;
            self.dx12_descriptors_[offset / self.dx12_descriptor_size_] = false;
        };
        return ImGui_ImplDX12_Init(&init);
    }

    struct HeapRelease { void operator()(ID3D12DescriptorHeap* heap) const { heap->Release(); } };
    std::unique_ptr<ID3D12DescriptorHeap, HeapRelease> dx12_heap_;
    std::array<bool, 64> dx12_descriptors_{};
    UINT dx12_descriptor_size_ = 0;
#endif
    std::shared_ptr<rhi::Backend> backend_;
    std::function<void()> redraw_;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkRenderPass pass_ = VK_NULL_HANDLE;
    ImGuiContext* context_ = nullptr;
    ImFont* font_ = nullptr;
    ImFont* text_ = nullptr;
    std::unordered_map<std::uint32_t, float> trails_;  // the pale trail of each monster's bar (BuildHud)
    bool initialised_ = false;
    std::chrono::steady_clock::time_point last_;
    // animation state (this thread's)
    float fade_ = 0.0f;
    float blink_ = 0.0f;

    float setup_progress_ = 0.0f;

    // A button of the first start's screen.
    void Button(const Painter& p, const Rect& r, const std::string& text, bool primary, bool enabled, bool focus, bool hover, float u, float fade) {
        const float lift = hover && enabled ? 1.0f : 0.0f;
        if (primary && enabled) {
            p.GradV(r, C(kGold, fade), C(0xB9741C, fade));
            p.Frame(r, 9.0f * u, C(kInk, fade), 1.0f);
        } else {
            p.Fill(r, 9.0f * u, C(hover && enabled ? 0x3A2A18 : kCap, fade));
        }
        p.Frame(r, 9.0f * u, C(enabled ? kGold : kGoldDim, (enabled ? 1.0f : 0.5f) * fade), focus ? 2.4f * u : 1.0f);
        const ImU32 colour = !enabled ? C(kCream, 0.3f * fade) : primary ? C(kInk, fade) : C(kGold, fade);
        p.Write(font_, 21.0f * u, (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 - lift, Align::Center, colour, text.c_str());
    }

    void BuildSetup(const SetupView& v, float sw, float sh, float dt) {
        if (!v.open) return;
        SetupLayout s = SetupLayoutOf(sw, sh);
        const Layout& l = s.l;
        const float u = l.u;
        if (v.progress_only) {
            s.l.panel.y1 = s.eta_y + 30.0f * u;
            const float shift = (sh - s.l.panel.y0 - s.l.panel.y1) / 2;
            s.l.panel.y0 += shift;
            s.l.panel.y1 += shift;
            s.l.header.y0 += shift;
            s.l.header.y1 += shift;
            s.step_y += shift;
            s.eta_y += shift;
            s.bar.y0 += shift;
            s.bar.y1 += shift;
        }
        bool moving = false;
        fade_ = Approach(fade_, 1.0f, dt, 10.0f);
        if (fade_ > 0.995f) fade_ = 1.0f; else moving = true;
        const float fade = fade_;
        Painter p;
        p.dl = ImGui::GetForegroundDrawList();
        p.font = font_;
        p.text = text_;
        p.fade = fade;
        blink_ += dt;
        p.dl->AddRectFilled(ImVec2(0, 0), ImVec2(sw, sh), C(kPanelBottom, 1.0f));  // nothing of the test picture shows through
        Backdrop(p, l, fade);
        const float hy = (l.header.y0 + l.header.y1) / 2;
        const Rect brand = p.Write(font_, 32.0f * u, l.header.x0, hy - 2 * u, Align::Left, C(kGold, fade), "Caravan4URecomp");
        p.Write(font_, 17.0f * u, brand.x1 + 18.0f * u, hy + 6 * u, Align::Left, C(kCream, 0.55f * fade), v.title.c_str());
        Rule(p, l.header.y1 - 2 * u, l.header.x0, l.header.x1, u, fade);

        const auto wrapped = [&](const Rect& r, const std::string& text, float size, ImU32 colour) {
            p.dl->AddText(text_, size, ImVec2(r.x0, r.y0), colour, text.c_str(), nullptr, r.W());
        };
        if (v.stage == 0) {
            wrapped(s.intro, v.intro, 19.0f * u, C(kCream, 0.9f * fade));
            const auto row = [&](const char* label, float label_y, const Rect& field, const Rect& browse, const std::string& path, int index) {
                p.Write(font_, 21.0f * u, l.header.x0, label_y, Align::Left, C(kCream, 0.92f * fade), label);
                p.Fill(field, 8.0f * u, C(kWell, 0.85f * fade));
                p.Frame(field, 8.0f * u, C(path.empty() ? kGoldDim : kBlueDeep, fade), 1.0f);
                p.dl->PushClipRect(ImVec2(field.x0 + 10 * u, field.y0), ImVec2(field.x1 - 10 * u, field.y1), true);
                if (path.empty()) {
                    p.Write(p.text, 18.0f * u, field.x0 + 16 * u, (field.y0 + field.y1) / 2, Align::Left, C(kCream, 0.35f * fade), v.placeholder.c_str());
                } else {
                    // the end of a long path is what tells the files apart
                    const float room = field.W() - 32.0f * u;
                    std::string shown = path;
                    while (shown.size() > 8 && p.Size(p.text, 18.0f * u, shown.c_str()).x > room) shown.erase(0, 4), shown.insert(0, "...");
                    p.Write(p.text, 18.0f * u, field.x0 + 16 * u, (field.y0 + field.y1) / 2, Align::Left, C(kBlue, fade), shown.c_str());
                }
                p.dl->PopClipRect();
                Button(p, browse, v.browse, false, true, v.focus == index, v.hover == index, u, fade);
            };
            row(v.base_label.c_str(), s.base_label_y, s.base_field, s.base_browse, v.base_path, 0);
            row(v.update_label.c_str(), s.update_label_y, s.update_field, s.update_browse, v.update_path, 1);
            p.Write(p.text, 17.0f * u, s.hint.x0, (s.hint.y0 + s.hint.y1) / 2, Align::Left, C(kCream, 0.6f * fade), v.hint.c_str());
        } else if (v.stage == 1 || v.stage == 3) {
            p.Write(font_, 26.0f * u, l.header.x0, s.step_y, Align::Left, C(kGold, fade), v.step.c_str());
            if (v.progress_only && v.progress < 0) {
                p.Write(p.text, 19.0f * u, l.header.x0, s.eta_y, Align::Left, C(kCream, 0.75f * fade), v.eta.c_str());
                if (moving && redraw_) redraw_();
                return;
            }
            const float target = v.progress < 0 ? 0.0f : std::clamp(v.progress, 0.0f, 1.0f);
            setup_progress_ = Approach(setup_progress_, target, dt, 6.0f);
            if (std::fabs(setup_progress_ - target) > 0.002f) moving = true; else setup_progress_ = target;
            p.Fill(s.bar, 8.0f * u, C(kWell, fade));
            p.Frame(s.bar, 8.0f * u, C(kGoldDim, fade), 1.0f);
            const float fx = s.bar.x0 + s.bar.W() * setup_progress_;
            if (fx - s.bar.x0 > 2.0f) p.GradH(Shrink({s.bar.x0, s.bar.y0, fx, s.bar.y1}, 2 * u, 2 * u), C(kBlueDeep, fade), C(kGold, fade));
            p.Diamond(fx, (s.bar.y0 + s.bar.y1) / 2, 11.0f * u, C(kGold, fade), C(kInk, fade));
            char percent[16];
            std::snprintf(percent, sizeof percent, "%d%%", static_cast<int>(std::lround(setup_progress_ * 100.0f)));
            p.Write(font_, 24.0f * u, l.header.x1, (s.bar.y0 + s.bar.y1) / 2, Align::Right, C(kBlue, fade), percent);
            p.Write(p.text, 19.0f * u, l.header.x0, s.eta_y, Align::Left, C(kCream, 0.75f * fade), v.eta.c_str());
            if (v.progress_only) {
                if (moving && redraw_) redraw_();
                return;
            }
            // what the tool says, the last lines
            p.Fill(s.log, 8.0f * u, C(kWell, 0.7f * fade));
            p.Frame(s.log, 8.0f * u, C(kBlueDeep, fade), 1.0f);
            p.dl->PushClipRect(ImVec2(s.log.x0 + 6 * u, s.log.y0 + 4 * u), ImVec2(s.log.x1 - 6 * u, s.log.y1 - 4 * u), true);
            const float line_h = 22.0f * u;
            const int fit = std::max(1, static_cast<int>((s.log.H() - 12.0f * u) / line_h));
            const int first = std::max(0, static_cast<int>(v.log.size()) - fit);
            for (int i = first; i < static_cast<int>(v.log.size()); ++i) {
                const float y = s.log.y0 + 12.0f * u + line_h * static_cast<float>(i - first) + line_h / 2;
                p.Write(p.text, 15.5f * u, s.log.x0 + 14 * u, y, Align::Left, C(kCream, 0.55f * fade), v.log[static_cast<std::size_t>(i)].c_str());
            }
            p.dl->PopClipRect();
        } else {  // failed
            p.Write(font_, 26.0f * u, l.header.x0, s.step_y, Align::Left, C(0xFF7B6B, fade), v.step.c_str());
            wrapped({s.intro.x0, s.intro.y0 + 36 * u, s.intro.x1, s.intro.y1 + 40 * u}, v.error, 19.0f * u, C(kCream, 0.92f * fade));
            p.Fill(s.log, 8.0f * u, C(kWell, 0.7f * fade));
            p.Frame(s.log, 8.0f * u, C(kBlueDeep, fade), 1.0f);
            p.dl->PushClipRect(ImVec2(s.log.x0 + 6 * u, s.log.y0 + 4 * u), ImVec2(s.log.x1 - 6 * u, s.log.y1 - 4 * u), true);
            const float line_h = 22.0f * u;
            const int fit = std::max(1, static_cast<int>((s.log.H() - 12.0f * u) / line_h));
            const int first = std::max(0, static_cast<int>(v.log.size()) - fit);
            for (int i = first; i < static_cast<int>(v.log.size()); ++i) {
                const float y = s.log.y0 + 12.0f * u + line_h * static_cast<float>(i - first) + line_h / 2;
                p.Write(p.text, 15.5f * u, s.log.x0 + 14 * u, y, Align::Left, C(kCream, 0.55f * fade), v.log[static_cast<std::size_t>(i)].c_str());
            }
            p.dl->PopClipRect();
        }
        if (!v.primary.empty()) Button(p, s.primary, v.primary, true, v.primary_enabled, v.focus == 2, v.hover == 2, u, fade);
        if (!v.secondary.empty()) Button(p, s.secondary, v.secondary, false, true, v.focus == 3, v.hover == 3, u, fade);
        if (moving && redraw_) redraw_();
    }

    // The life of the monster being fought, top right: a dark plate with the menu's gold edge; the name and the life in numbers, and
    // the bar (a dark well, the life in green, amber or red by how much is left, a lighter top, a pale trail that catches up slowly
    // with what was just lost, marks at a quarter, a half and three quarters, a gold edge).
    void BuildHud(const HudView& view, float sw, float sh, float dt) {
        std::unordered_map<std::uint32_t, float> trails;
        for (const HudBar& bar : view.bars) {
            const float frac = std::clamp(static_cast<float>(bar.hp) / static_cast<float>(std::max(1, bar.max)), 0.0f, 1.0f);
            const auto old = trails_.find(bar.id);
            float trail = old == trails_.end() ? frac : old->second;
            if (frac >= trail) trail = frac;
            else if (bar.since_hit > 0.35f) trail = frac + (trail - frac) * std::exp(-3.2f * dt);
            if (trail - frac < 0.002f) trail = frac;
            trails[bar.id] = trail;
        }
        trails_ = std::move(trails);
        if (view.bars.empty() && !view.meter.show) Port::MonsterHp::PanelBottom().store(0.0f);
        if (view.bars.empty() && view.end_wait <= 0.0f && !view.end_asked && view.map_hint.empty() && !view.meter.show) return;
        const float u = std::max(0.7f, sh / 720.0f);
        Painter p;
        p.dl = ImGui::GetForegroundDrawList();
        p.font = font_;
        p.text = text_;
        const HudPlacement bounds = HudPlacementOf(view, sw, sh);
        const float bu = bounds.unit;
        const float px0 = bounds.life.x0, pw = bounds.life.W(), row_h = 64.0f * bu;
        float y = bounds.life.y0;
        for (const HudBar& bar : view.bars) {
            const float frac = std::clamp(static_cast<float>(bar.hp) / static_cast<float>(std::max(1, bar.max)), 0.0f, 1.0f);
            const float trail = trails_[bar.id];
            const float head_height = row_h + (bar.size_text.empty() ? 0.0f : 20.0f * bu);
            const int part_rows = static_cast<int>((bar.parts.size() + 1) / 2);
            const float height = head_height + (part_rows ? (24.0f + 18.0f * part_rows) * bu : 0.0f);
            const Rect plate = {px0, y, px0 + pw, y + height};
            p.GradV(plate, C(kPanelTop, 0.88f), C(kPanelBottom, 0.9f));
            p.Frame(plate, 6.0f * bu, C(kGold, 0.9f), 1.6f * bu);
            p.Frame(Shrink(plate, 4 * bu, 4 * bu), 4.0f * bu, C(kBlueDeep, 0.8f), 1.0f);
            const float cy = plate.y0 + 19.0f * bu;
            p.Write(font_, 19.0f * bu, plate.x0 + 16 * bu, cy, Align::Left, bar.dead ? C(kCream, 0.5f) : C(kCream), bar.name.c_str());
            char life[48];
            std::snprintf(life, sizeof life, "%d / %d", bar.hp, bar.max);
            p.Write(font_, 18.0f * bu, plate.x1 - 16 * bu, cy, Align::Right, C(kGold), life);
            const Rect well = {plate.x0 + 14 * bu, plate.y0 + 36.0f * bu, plate.x1 - 14 * bu, plate.y0 + 54.0f * bu};
            p.Fill(well, 4.0f * bu, C(kWell));
            const auto part = [&](float f) { return Shrink({well.x0, well.y0, well.x0 + well.W() * f, well.y1}, 1.5f * bu, 1.5f * bu); };
            if (trail > frac) p.Fill(part(trail), 3.0f * bu, C(kCream));
            if (frac > 0.0f) {
                const Rect fill = part(frac);
                const std::uint32_t colour = frac > 0.5f ? 0x7FE08A : frac > 0.25f ? kGold : 0xFF7B6B;
                p.Fill(fill, 3.0f * bu, C(colour));
                p.Fill({fill.x0, fill.y0, fill.x1, fill.y0 + fill.H() * 0.42f}, 3.0f * bu, IM_COL32(255, 255, 255, 46));
            }
            for (const float tick : {0.25f, 0.5f, 0.75f}) {
                const float x = well.x0 + well.W() * tick;
                p.dl->AddLine(ImVec2(x, well.y0 + 3 * bu), ImVec2(x, well.y1 - 3 * bu), IM_COL32(0, 0, 0, 110), 1.0f);
            }
            p.Frame(well, 4.0f * bu, C(kGoldDim), 1.0f);
            if (view.bar_percent) {
                char pc[16];
                std::snprintf(pc, sizeof pc, "%d%%", static_cast<int>(frac * 100.0f + 0.5f));
                p.Write(font_, 12.0f * bu, (well.x0 + well.x1) / 2, (well.y0 + well.y1) / 2, Align::Center, C(kCream), pc);
            }
            if (!bar.size_text.empty()) {  // the size, and at the right the crown it would give, drawn as a shape
                const float sy = plate.y0 + 68.0f * bu;
                p.Write(font_, 14.0f * bu, plate.x0 + 16 * bu, sy, Align::Left, C(kCream, 0.85f), bar.size_text.c_str());
                if (!bar.crown_text.empty()) {
                    const std::uint32_t metal = bar.crown_silver ? 0xD8DEE6 : kGold;
                    const float right = plate.x1 - 16 * bu;
                    p.Write(font_, 14.0f * bu, right, sy, Align::Right, C(metal), bar.crown_text.c_str());
                    const float words = font_->CalcTextSizeA(14.0f * bu, FLT_MAX, 0.0f, bar.crown_text.c_str()).x;
                    const float cw = 18.0f * bu, ch = 12.0f * bu, cx0 = right - words - 6.0f * bu - cw, cy0 = sy - ch / 2;
                    const auto at = [&](float fx, float fy) { return ImVec2(cx0 + cw * fx, cy0 + ch * fy); };
                    p.dl->AddTriangleFilled(at(0.0f, 0.0f), at(0.34f, 0.68f), at(0.0f, 0.68f), C(metal));
                    p.dl->AddTriangleFilled(at(0.5f, 0.0f), at(0.82f, 0.68f), at(0.18f, 0.68f), C(metal));
                    p.dl->AddTriangleFilled(at(1.0f, 0.0f), at(1.0f, 0.68f), at(0.66f, 0.68f), C(metal));
                    p.dl->AddRectFilled(at(0.0f, 0.66f), at(1.0f, 1.0f), C(metal));
                }
            }
            if (part_rows) {
                const float py = plate.y0 + head_height + 5.0f * bu;
                p.Write(font_, 13.0f * bu, plate.x0 + 16 * bu, py, Align::Left, C(kCream), bar.breaks_text.c_str());
                p.Write(font_, 11.0f * bu, plate.x1 - 16 * bu, py, Align::Right, C(kGoldDim),
                        view.spanish ? "Desequilibrio / Rotura" : "Stagger / Break");
                for (std::size_t i = 0; i < bar.parts.size(); ++i) {
                    const auto& zone = bar.parts[i];
                    const float x = plate.x0 + (16 + 188 * (i % 2)) * bu;
                    const float zy = py + (18 + 18 * (i / 2)) * bu;
                    const auto percent = [](int value) { return value < 0 ? std::string("-") : std::to_string(value) + "%"; };
                    const std::string progress = percent(zone.stagger) + " / " + percent(zone.break_progress);
                    const auto colour = C(zone.last_hit ? kGold : kCream, zone.last_hit ? 1.0f : 0.85f);
                    p.Write(text_, 14.0f * bu, x, zy, Align::Left, colour, zone.name.c_str());
                    p.Write(text_, 14.0f * bu, x + 180 * bu, zy, Align::Right, colour, progress.c_str());
                }
            }
            y += height + 8.0f * bu;
        }
        if (view.meter.show) {  // the damage meter: three columns under the life plate (or at the top when only the meter is on)
            const Rect& mp = bounds.damage;
            p.GradV(mp, C(kPanelTop, 0.88f), C(kPanelBottom, 0.9f));
            p.Frame(mp, 6.0f * bu, C(kGold, 0.9f), 1.6f * bu);
            p.Frame(Shrink(mp, 4 * bu, 4 * bu), 4.0f * bu, C(kBlueDeep, 0.8f), 1.0f);
            const char* labels[3] = {view.spanish ? "DAÑO" : "DAMAGE", "DPS", view.spanish ? "ÚLTIMO" : "LAST"};
            const std::string* values[3] = {&view.meter.total, &view.meter.dps, &view.meter.last};
            for (int i = 0; i < 3; ++i) {
                const float cx = mp.x0 + pw * static_cast<float>(2 * i + 1) / 6.0f;
                p.Write(font_, 12.0f * bu, cx, mp.y0 + 13.0f * bu, Align::Center, C(kGoldDim), labels[i]);
                p.Write(font_, 17.0f * bu, cx, mp.y0 + 31.0f * bu, Align::Center, C(kCream), values[i]->c_str());
            }
        }
        if (view.moving_panel >= 0) {
            const Rect& active = view.moving_panel == 0 ? bounds.life : bounds.damage;
            p.Frame(active, 6.0f * bu, C(kBlue), 2.5f);
            const char* hint = view.spanish ? "Arrastra o mueve con flechas o mando | Tab/A: panel | Esc/B: listo"
                                            : "Drag or move with arrows or gamepad | Tab/A: panel | Esc/B: done";
            const float size = std::min(17.0f * u, sw / 64.0f);
            const Rect banner = {sw * 0.04f, sh - 48.0f * u, sw * 0.96f, sh - 12.0f * u};
            p.Fill(banner, 6.0f, C(kWell, 0.94f));
            p.Write(text_, size, sw / 2, (banner.y0 + banner.y1) / 2, Align::Center, C(kCream), hint);
        }
        if (!view.bars.empty() || view.meter.show) {
            float bottom = 0.0f;
            if (view.moving_panel < 0) {
                const bool life_right = view.life_x < 0 ? view.bar_pos == 0 : bounds.life.x1 > sw * 0.85f;
                const bool meter_right = view.damage_x < 0 ? life_right : bounds.damage.x1 > sw * 0.85f;
                if (life_right && !view.bars.empty() && bounds.life.y0 < sh * 0.22f) bottom = bounds.life.y1 + 8.0f * bu;
                if (meter_right && view.meter.show && bounds.damage.y0 < sh * 0.22f) bottom = std::max(bottom, bounds.damage.y1 + 8.0f * bu);
            }
            Port::MonsterHp::PanelBottom().store(bottom * 240.0f / std::max(1.0f, sh));
        }
        if (!view.map_hint.empty()) {  // over the world map's Solo / multiplayer button (the bar below the map: its middle is at 200, 220.7 of the 400 x 240 top screen)
            const float unit = sh / 240.0f;
            // two lines ("Open with" / "Y or N"), the plate as wide as the longer one, at the button's right end so its words still read
            const std::size_t cut = view.map_hint.find('\n');
            const std::string line1 = view.map_hint.substr(0, cut), line2 = cut == std::string::npos ? "" : view.map_hint.substr(cut + 1);
            const float fs = 5.6f * unit;
            // (a marker, character 1, in the second line stands for a triangle, drawn as a shape: the font has none)
            const std::size_t mark = line2.find(char(1));
            const std::string after = mark == std::string::npos ? "" : line2.substr(mark + 1);
            const float tri = fs * 0.7f, gap = fs * 0.28f;
            const auto width_of = [&](const std::string& t) { return font_->CalcTextSizeA(fs, FLT_MAX, 0.0f, t.c_str()).x; };
            const float l2w = mark == std::string::npos ? width_of(line2) : tri + gap + width_of(after);
            const float tw = std::max(width_of(line1), l2w);
            const float w = tw + 5.0f * unit, h = (line2.empty() ? 9.0f : 15.5f) * unit;
            const float cy = 173.8f * unit, x1 = sw / 2 + 54.5f * unit;
            const Rect plate = {x1 - w, cy - h / 2, x1, cy + h / 2};
            const float cx = (plate.x0 + plate.x1) / 2;
            p.GradV(plate, C(kPanelTop, 0.92f), C(kPanelBottom, 0.94f));
            p.Frame(plate, 2.5f * unit, C(kGold, 0.95f), 1.2f);
            if (line2.empty()) {
                p.Write(font_, fs, cx, cy, Align::Center, C(kCream), line1.c_str());
            } else {
                p.Write(font_, fs, cx, cy - 3.6f * unit, Align::Center, C(kCream), line1.c_str());
                if (mark == std::string::npos) {
                    p.Write(font_, fs, cx, cy + 3.6f * unit, Align::Center, C(kGold), line2.c_str());
                } else {
                    const float x0 = cx - l2w / 2, ty = cy + 3.6f * unit;
                    p.dl->AddTriangle(ImVec2(x0 + tri / 2, ty - tri * 0.5f), ImVec2(x0, ty + tri * 0.42f), ImVec2(x0 + tri, ty + tri * 0.42f),
                                      C(kGold), std::max(1.0f, fs * 0.14f));
                    p.Write(font_, fs, x0 + tri + gap, ty, Align::Left, C(kGold), after.c_str());
                }
            }
        }
        if (view.end_wait > 0.0f || view.end_asked) {  // the hold that ends the wait after a quest: a bar in the top middle
            const float frac = view.end_asked ? 1.0f : std::clamp(view.end_wait, 0.0f, 1.0f);
            const float w = 380.0f * u, h = 58.0f * u;
            const Rect plate = {(sw - w) / 2, 16.0f * u, (sw + w) / 2, 16.0f * u + h};
            p.GradV(plate, C(kPanelTop, 0.88f), C(kPanelBottom, 0.9f));
            p.Frame(plate, 6.0f * u, C(kGold, 0.9f), 1.6f * u);
            p.Frame(Shrink(plate, 4 * u, 4 * u), 4.0f * u, C(kBlueDeep, 0.8f), 1.0f);
            p.Write(font_, 18.0f * u, (plate.x0 + plate.x1) / 2, plate.y0 + 18.0f * u, Align::Center, C(kCream), view.end_text.c_str());
            const Rect well = {plate.x0 + 14 * u, plate.y0 + 33.0f * u, plate.x1 - 14 * u, plate.y0 + 48.0f * u};
            p.Fill(well, 4.0f * u, C(kWell));
            if (frac > 0.0f) {
                const Rect fill = Shrink({well.x0, well.y0, well.x0 + well.W() * frac, well.y1}, 1.5f * u, 1.5f * u);
                p.Fill(fill, 3.0f * u, C(view.end_asked ? 0x7FE08A : kGold));
                p.Fill({fill.x0, fill.y0, fill.x1, fill.y0 + fill.H() * 0.42f}, 3.0f * u, IM_COL32(255, 255, 255, 46));
            }
            p.Frame(well, 4.0f * u, C(kGoldDim), 1.0f);
        }
    }

    void BuildPicker(const Painter& p, const Layout& l, const View& view) {
        if (view.rows.size() < kPickerControls) return;
        const float u = l.u, fade = p.fade;
        const float header_y = (l.header.y0 + l.header.y1) / 2;
        p.Write(font_, 30.0f * u, l.header.x0, header_y, Align::Left, C(kGold, fade), view.title.c_str());
        const Rect search = PickerControl(l, 0);
        const ViewRow& field = view.rows.front();
        p.Fill(search, 6.0f * u, C(kWell, fade));
        p.Frame(search, 6.0f * u, C(view.sel == 0 ? kBlue : field.caret ? kGold : kGoldDim, fade), 1.4f);
        p.dl->PushClipRect({search.x0 + 10.0f * u, search.y0}, {search.x1 - 10.0f * u, search.y1}, true);
        const float field_y = (search.y0 + search.y1) / 2, size = 22 * u;
        const float prefix = p.Size(text_, size, field.value.substr(0, field.caret_bytes).c_str()).x;
        const float text_x = field.caret ? std::min(search.x0 + 14 * u, search.x1 - 20 * u - prefix) : search.x0 + 14 * u;
        p.Write(text_, size, text_x, field_y,
                                   Align::Left, C(kCream, field.value.empty() ? 0.55f * fade : fade),
                                   field.value.empty() ? field.label.c_str() : field.value.c_str());
        if (field.caret && !field.value.empty()) {
            p.dl->AddLine({text_x + prefix + u, field_y - size / 2}, {text_x + prefix + u, field_y + size / 2}, C(kGold, fade), 1.5f);
        }
        p.dl->PopClipRect();

        int first = 0, fit = 0;
        const int total = static_cast<int>(view.rows.size()) - kPickerControls;
        WindowOf(l, total, std::max(0, view.sel - kPickerControls), &first, &fit, view.scroll);
        for (int i = first; i < std::min(total, first + fit); ++i) {
            const ViewRow& row = view.rows[i + kPickerControls];
            const float top = l.rows.y0 + (i - first) * l.row_h;
            const Rect rect{l.rows.x0, top, l.rows.x1 - 12.0f * u, top + l.row_h};
            const float cy = (rect.y0 + rect.y1) / 2;
            if (row.selected || view.hover_row == i + kPickerControls) {
                p.Fill(Shrink(rect, 0.0f, 1.0f * u), 4.0f * u, C(kGold, (row.selected ? 0.95f : 0.16f) * fade));
            }
            const Rect id = p.Write(text_, 17.0f * u, rect.x1 - 10.0f * u, cy, Align::Right,
                                    C(row.selected ? kInk : kBlue, fade), row.value.c_str());
            const float left = rect.x0 + 10.0f * u;
            const float width = std::max(1.0f, id.x0 - 12.0f * u - left);
            const float size = 21.0f * u;
            const float fit_size = size * std::min(1.0f, width / std::max(1.0f, p.Size(text_, size, row.label.c_str()).x));
            p.Write(text_, fit_size, left, cy, Align::Left, C(row.selected ? kInk : kCream, fade), row.label.c_str());
        }
        if (total > fit) {
            const float size = std::max(5.0f * u, l.rows.H() * fit / total);
            const float y = l.rows.y0 + (l.rows.H() - size) * first / (total - fit);
            p.Fill({l.rows.x1 - 5.0f * u, l.rows.y0, l.rows.x1, l.rows.y1}, 2.0f * u, C(kWell, fade));
            p.Fill({l.rows.x1 - 5.0f * u, y, l.rows.x1, y + size}, 2.0f * u, C(kGoldDim, fade));
        }
        const std::string detail = view.message.empty() ? view.notice : view.message;
        Fit(p, text_, {l.help.x0 + 8 * u, l.help.y0, l.help.x1 - 8 * u, l.help.y0 + 27 * u},
            17.5f * u, Align::Left, C(kGold, fade), detail);
        if (!view.section_previous.empty()) {
            float x = l.help.x0 + 8 * u;
            for (const auto& [cap, what] : view.keys)
                x += KeyHint(p, x, l.help.y1 - 12 * u, cap.c_str(), what.c_str(), u * 0.78f, fade);
        }
        for (int i = 1; i < kPickerControls; ++i) {
            const Rect rect = PickerControl(l, i);
            const ViewRow& row = view.rows[i];
            if (i >= 3) {
                Button(p, rect, row.value, i == 3, row.enabled, view.sel == i, false, u, fade);
                continue;
            }
            p.Fill(rect, 5.0f * u, C(kWell, fade));
            p.Frame(rect, 5.0f * u, C(view.sel == i ? kGold : kGoldDim, fade), 1.0f);
            const float y = (rect.y0 + rect.y1) / 2;
            if (i == 1) {
                p.Write(text_, 20.0f * u, rect.x0 + 12.0f * u, y, Align::Center, C(kGold, fade), "-");
                p.Write(text_, 20.0f * u, rect.x1 - 12.0f * u, y, Align::Center, C(kGold, fade), "+");
            } else {
                p.Triangle(rect.x0 + 12.0f * u, y, 6.0f * u, -1, C(kGold, fade));
                p.Triangle(rect.x1 - 12.0f * u, y, 6.0f * u, 1, C(kGold, fade));
            }
            const std::string caption = i == 1 ? row.label + " " + row.value : row.value;
            const float nominal = 19.0f * u;
            const float fitted = nominal * std::min(1.0f, (rect.W() - 44.0f * u) /
                                                  std::max(1.0f, p.Size(text_, nominal, caption.c_str()).x));
            p.Write(text_, std::max(1.0f, fitted), (rect.x0 + rect.x1) / 2, y, Align::Center, C(kCream, fade), caption.c_str());
        }
    }

    void Fit(const Painter& p, ImFont* font, const Rect& r, float size, Align align, ImU32 color, const std::string& text) {
        if (text.empty() || r.W() <= 0.0f || r.H() <= 0.0f) return;
        ImVec2 measure = font->CalcTextSizeA(size, FLT_MAX, r.W(), text.c_str());
        while (measure.y > r.H() && size > 2.0f) {
            size *= 0.90f;
            measure = font->CalcTextSizeA(size, FLT_MAX, r.W(), text.c_str());
        }
        const float x = align == Align::Left ? r.x0 : align == Align::Right ? r.x1 - measure.x : (r.x0 + r.x1 - measure.x) / 2;
        p.dl->AddText(font, size, {x, (r.y0 + r.y1 - measure.y) / 2}, color, text.c_str(), nullptr, r.W());
    }

    void BuildModal(const Painter& p, const Layout& layout, const View& view) {
        if (view.modal_options.empty()) return;
        const float u = layout.u;
        const auto m = ModalOf(layout, static_cast<int>(view.modal_options.size()), view.modal_selection);
        p.Fill(layout.panel, 8 * u, C(kInk, 0.79f));
        p.Fill(m.panel, 9 * u, C(kPanelTop));
        p.Frame(m.panel, 9 * u, C(kGold), std::max(1.0f, u));
        Fit(p, font_, {m.rows.x0, m.panel.y0 + 11 * u, m.rows.x1, m.panel.y0 + 54 * u},
            26 * u, Align::Left, C(kGold), view.modal_title);
        Fit(p, text_, {m.rows.x0, m.panel.y0 + 54 * u, m.rows.x1, m.rows.y0 - 6 * u},
            18 * u, Align::Left, C(kCream), view.modal_detail);
        for (int i = 0; i < m.count; ++i) {
            const int at = m.first + i;
            const Rect r = m.Row(i);
            const bool active = at == view.modal_selection;
            p.Fill(r, 5 * u, C(active ? kBlueDeep : kWell));
            if (active) p.Frame(r, 5 * u, C(kBlue), std::max(1.0f, 1.5f * u));
            Fit(p, font_, Shrink(r, 10 * u, 3 * u), 19 * u, Align::Left, C(at == view.modal_current ? kGold : kCream),
                view.modal_options[static_cast<std::size_t>(at)]);
        }
        if (m.first > 0) p.Triangle(m.panel.x1 - 8 * u, m.rows.y0, 4 * u, -2, C(kGold));
        if (m.first + m.count < static_cast<int>(view.modal_options.size()))
            p.Triangle(m.panel.x1 - 8 * u, m.rows.y1 - 6 * u, 4 * u, 2, C(kGold));
    }

    void DrawSearchKeyboard(const Painter& p, float sw, float sh, const View& view) {
        if (view.keyboard_keys.empty() || view.rows.empty()) return;
        const auto k = SearchKeyboardOf(sw, sh);
        const float u = k.unit;
        p.dl->AddRectFilled({0, 0}, {sw, sh}, C(kInk, 0.73f));
        p.Fill(k.panel, 10 * u, C(kPanelTop));
        p.Frame(k.panel, 10 * u, C(kGoldDim), std::max(1.0f, 1.6f * u));
        Fit(p, font_, k.title, 29 * u, Align::Left, C(kGold), view.rows.front().label);
        p.Fill(k.field, 7 * u, C(kWell));
        p.Frame(k.field, 7 * u, C(kBlueDeep), 1.0f);
        const auto& field = view.rows.front();
        const float cy = (k.field.y0 + k.field.y1) / 2, size = 32 * u;
        const float left = k.field.x0 + 17 * u, right = k.field.x1 - 17 * u;
        const float prefix = p.Size(text_, size, field.value.substr(0, field.caret_bytes).c_str()).x;
        const float x = std::min(left, right - prefix - 4 * u);
        p.dl->PushClipRect({left, k.field.y0}, {right, k.field.y1}, true);
        p.Write(text_, size, x, cy, Align::Left, C(kCream), field.value.c_str());
        if (std::fmod(blink_, 1.0f) < 0.62f)
            p.dl->AddLine({x + prefix + u, cy - 12 * u}, {x + prefix + u, cy + 12 * u}, C(kGold), 1.5f);
        p.dl->PopClipRect();
        for (int i = 0; i < kSearchKeyCount; ++i) {
            const Rect rect = k.Key(i);
            const bool selected = i == view.keyboard_selection;
            p.Fill(rect, 6 * u, C(selected ? kGold : i == 45 ? kBlueDeep : kCap));
            p.Frame(rect, 6 * u, C(selected ? kGold : kGoldDim), 1.0f);
            Fit(p, i < 40 ? text_ : font_, Shrink(rect, 5 * u, 2 * u), (i < 40 ? 26 : 19) * u,
                Align::Center, C(selected ? kInk : kCream), view.keyboard_keys[static_cast<std::size_t>(i)]);
        }
        float hint_x = k.hints.x0;
        for (const auto& [cap, what] : view.keyboard_hints)
            hint_x += KeyHint(p, hint_x, (k.hints.y0 + k.hints.y1) / 2, cap.c_str(), what.c_str(), u, 1.0f);
    }

    void DrawSettingsRow(const Painter& p, const Layout& l, const ViewRow& row, const Rect& r, bool hover) {
        const float u = l.u, cy = (r.y0 + r.y1) / 2;
        const Rect control = RowControl(l, r, row.kind);
        p.Fill(Shrink(r, 0, 2 * u), 6 * u, C(row.selected ? kBlueDeep : hover ? kCap : kWell, row.selected ? 0.42f : 0.8f));
        if (row.selected) p.Frame(Shrink(r, 0, 2 * u), 6 * u, C(kBlue), std::max(1.0f, 1.4f * u));
        const ImU32 label = C(row.enabled ? kCream : kGoldDim);
        const ImU32 value = C(row.selected ? kCream : kBlue);
        if (row.kind == ViewRow::Info) {
            Fit(p, text_, Shrink(r, 12 * u, 5 * u), 18 * u, Align::Left, C(row.color == 1 ? kGold : kCream, 0.85f), row.label);
            return;
        }
        const Rect label_rect{r.x0 + 11 * u, r.y0 + 3 * u, control.x0 - 9 * u, r.y1 - 3 * u};
        Fit(p, font_, label_rect, 21 * u, Align::Left, label, row.label);
        if (row.kind == ViewRow::Slider) {
            const Rect track = SliderTrack(l, control);
            const float x = track.x0 + track.W() * std::clamp(row.frac, 0.0f, 1.0f);
            p.Fill(track, 3 * u, C(kCap));
            p.Fill({track.x0, track.y0, x, track.y1}, 3 * u, C(kBlueDeep));
            p.Diamond(x, cy, 6.5f * u, C(kGold));
            Fit(p, text_, {track.x1 + 10 * u, control.y0, control.x1, control.y1}, 17 * u, Align::Right, value, row.value);
        } else if (row.kind == ViewRow::Room) {
            Fit(p, text_, Shrink(control, 7 * u, 4 * u), 17 * u, Align::Right, value, row.value);
        } else {
            const bool toggle_on = row.kind == ViewRow::Toggle && row.on;
            p.Fill(control, 5 * u, C(toggle_on ? kBlueDeep : kCap));
            p.Frame(control, 5 * u, C(row.caret || toggle_on ? kBlue : kGoldDim, row.enabled ? 0.8f : 0.3f), 1.0f);
            if (row.kind == ViewRow::Text) {
                const float size = 18 * u, left = control.x0 + 8 * u, right = control.x1 - 8 * u;
                if (row.caret) {
                    const float prefix = p.Size(text_, size, row.value.substr(0, row.caret_bytes).c_str()).x;
                    const float x = std::min(left, right - prefix - 4 * u);
                    p.dl->PushClipRect({left, control.y0}, {right, control.y1}, true);
                    p.Write(text_, size, x, cy, Align::Left, value, row.value.c_str());
                    if (std::fmod(blink_, 1.0f) < 0.6f)
                        p.dl->AddLine({x + prefix + u, cy - 8 * u}, {x + prefix + u, cy + 8 * u}, C(kGold), 1.4f);
                    p.dl->PopClipRect();
                } else {
                    Fit(p, text_, {left, control.y0 + 3 * u, right, control.y1 - 3 * u}, size, Align::Left, value, row.value);
                }
            } else {
                Rect inside = Shrink(control, 7 * u, 3 * u);
                if (row.kind == ViewRow::Choice) {
                    inside.x1 -= 16 * u;
                    p.Triangle(control.x1 - 12 * u, cy, 5 * u, 2, value);
                }
                Fit(p, font_, inside, 19 * u, Align::Center, value, row.value);
            }
        }
    }

    void Build(const View& view, float sw, float sh, float dt) {
        if (!view.open) { fade_ = 0.0f; return; }
        const Layout l = view.picker ? LayoutOf(sw, sh, true) : SettingsLayoutOf(sw, sh);
        const float u = l.u;
        fade_ = Approach(fade_, 1.0f, dt, 18.0f);
        if (fade_ > 0.995f) fade_ = 1.0f;
        blink_ += dt;
        Painter p{ImGui::GetForegroundDrawList(), font_, text_, fade_};
        p.dl->AddRectFilled({0, 0}, {sw, sh}, C(kInk, 0.7f * fade_));
        if (view.picker) {
            p.Fill(l.panel, 8 * u, C(kInk));
            p.Frame(l.panel, 8 * u, C(kGoldDim), 1.0f);
            BuildPicker(p, l, view);
        } else {
            p.Fill(l.panel, 8 * u, C(kInk));
            p.Fill(l.sidebar, 6 * u, C(kPanelTop));
            p.GradH({l.panel.x0, l.header.y0, l.panel.x1, l.header.y1}, C(kPanelTop), C(kInk));
            p.Frame(l.panel, 8 * u, C(kGoldDim), 1.0f);
            p.dl->AddLine({l.panel.x0, l.header.y1}, {l.panel.x1, l.header.y1}, C(kGoldDim, 0.6f), 1.0f);
            const float center = (l.header.y0 + l.header.y1) / 2;
            p.Write(font_, 27 * u, l.header.x0, center, Align::Left, C(kGold), "Caravan4URecomp");
            p.Write(font_, 22 * u, l.header.x1, center, Align::Right, C(kCream), view.title.c_str());
            const Rect title{l.sidebar.x0 + 10 * u, l.sidebar.y0 + 4 * u, l.sidebar.x1 - 10 * u, l.sidebar.y0 + 40 * u};
            Fit(p, font_, {title.x0 + 27 * u, title.y0, title.x1 - 27 * u, title.y1}, 16 * u, Align::Center, C(kGold), view.sections);
            p.Write(text_, 15 * u, title.x0, (title.y0 + title.y1) / 2, Align::Left, C(kGold), view.section_previous.c_str());
            p.Write(text_, 15 * u, title.x1, (title.y0 + title.y1) / 2, Align::Right, C(kGold), view.section_next.c_str());
            for (int i = 0; i < static_cast<int>(view.tabs.size()); ++i) {
                const Rect r = SectionRect(l, i);
                if (i == view.tab || i == view.hover_tab) p.Fill(r, 5 * u, C(i == view.tab ? kWell : kCap));
                if (i == view.tab) p.Fill({r.x0, r.y0 + 2 * u, r.x0 + 3 * u, r.y1 - 2 * u}, 2 * u, C(kGold));
                Fit(p, font_, Shrink(r, 10 * u, 3 * u), 20 * u, Align::Left, C(i == view.tab ? kGold : kCream), view.tabs[static_cast<std::size_t>(i)]);
            }
            const int group_count = static_cast<int>(view.groups.size());
            const float tabs_y = (l.tabs.y0 + l.tabs.y1) / 2;
            if (group_count > 1) {
                p.Write(text_, 15 * u, l.tabs.x0, tabs_y, Align::Left, C(kGold), view.group_previous.c_str());
                p.Write(text_, 15 * u, l.tabs.x1, tabs_y, Align::Right, C(kGold), view.group_next.c_str());
            }
            for (int i = 0; i < group_count; ++i) {
                const Rect r = GroupRect(l, i, group_count);
                p.Fill(r, 6 * u, C(kPanelTop));
                p.Frame(r, 6 * u, C(i == view.group ? kGold : kGoldDim), 1.0f);
                Fit(p, font_, Shrink(r, 7 * u, 2 * u), 19 * u, Align::Center,
                    C(i == view.group ? kGold : kCream), view.groups[static_cast<std::size_t>(i)]);
            }
            int first = 0, fit = 0;
            WindowOf(l, view.rows.size(), view.sel, &first, &fit, view.scroll);
            for (int slot = 0; slot < fit && first + slot < static_cast<int>(view.rows.size()); ++slot) {
                const float y = l.rows.y0 + slot * l.row_h;
                DrawSettingsRow(p, l, view.rows[static_cast<std::size_t>(first + slot)],
                                {l.rows.x0, y, l.rows.x1 - 9 * u, y + l.row_h}, first + slot == view.hover_row);
            }
            if (static_cast<int>(view.rows.size()) > fit) {
                const float gutter = l.rows.x1 - 5 * u;
                const float span = l.rows.H() * fit / view.rows.size();
                const float top = l.rows.y0 + (l.rows.H() - span) * first / (view.rows.size() - fit);
                p.Fill({gutter, l.rows.y0, l.rows.x1, l.rows.y1}, 2 * u, C(kPanelTop));
                p.Fill({gutter, top, l.rows.x1, top + span}, 2 * u, C(kGoldDim));
            }
            std::string help = view.message;
            const int help_row = view.mouse && view.hover_row >= 0 ? view.hover_row : view.sel;
            if (help.empty() && help_row >= 0 && help_row < static_cast<int>(view.rows.size())) help = view.rows[help_row].help;
            if (!view.notice.empty()) help += (help.empty() ? "" : "\n") + view.notice;
            if (!help.empty()) {
                p.Fill(l.help, 6 * u, C(kPanelTop));
                p.Fill({l.help.x0, l.help.y0, l.help.x0 + 2 * u, l.help.y1}, u, C(kBlue));
                Fit(p, text_, Shrink(l.help, 10 * u, 4 * u), 17 * u, Align::Left, C(kCream), help);
            }
            p.dl->AddLine({l.panel.x0, l.keys.y0 - 5 * u}, {l.panel.x1, l.keys.y0 - 5 * u}, C(kGoldDim, 0.55f), 1.0f);
            float x = l.keys.x0;
            const float y = (l.keys.y0 + l.keys.y1) / 2;
            for (const auto& [cap, what] : view.keys) x += KeyHint(p, x, y, cap.c_str(), what.c_str(), u, 1.0f);
        }
        BuildModal(p, l, view);
        DrawSearchKeyboard(p, sw, sh, view);
        if (redraw_ && (fade_ < 1.0f || std::any_of(view.rows.begin(), view.rows.end(), [](const ViewRow& r) { return r.caret; }))) redraw_();
    }
};

}  // namespace

std::unique_ptr<GuiRenderer> MakeGuiRenderer(std::shared_ptr<rhi::Backend> backend, int format, std::function<void()> redraw) {
    auto renderer = std::make_unique<Renderer>(std::move(backend), std::move(redraw));
    if (!renderer->Init(format)) return nullptr;
    return renderer;
}

}  // namespace ingame

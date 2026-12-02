// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by
// khorne-hub (https://github.com/khorne-hub/4u-native); see ADDITIONAL-TERMS and THIRD_PARTY_NOTICES.
//
// The in-game settings menu of the Windows shell (F1, or L3 + R3 on a controller). It is drawn over the game
// with the presenter's UI layer, with raw clears only (vkCmdClearAttachments: no pipeline, no shader, no ImGui), in
// a 5 x 7 font made of squares. It has the graphics, game, audio and online settings, a browser of the public rooms
// of a lobby (Azahar's web API) and the hosting and joining of network rooms (mh4n/rooms.h) while the game runs.
//
// The menu knows nothing of the shell: win_main.cpp gives it a `Host` that answers "what is this setting now" and
// "apply this setting" (which also saves it to the settings file).
#pragma once

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <SDL3/SDL.h>

#include "gpu/backend/rhi.h"
#include "addr_parse.h"
#include "menu_gui.h"
#include "menu_text.h"
#include "mh4n/rooms.h"

namespace ingame {

// ---- the font and the drawing ----------------------------------------------------------------------------------------

// 5 columns x 7 rows, '1' is a lit square; lower case is drawn as upper case; anything unknown is a question mark.
inline const char* Glyph(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    switch (c) {
    case 'A': return "01110" "10001" "10001" "11111" "10001" "10001" "10001";
    case 'B': return "11110" "10001" "10001" "11110" "10001" "10001" "11110";
    case 'C': return "01110" "10001" "10000" "10000" "10000" "10001" "01110";
    case 'D': return "11110" "10001" "10001" "10001" "10001" "10001" "11110";
    case 'E': return "11111" "10000" "10000" "11110" "10000" "10000" "11111";
    case 'F': return "11111" "10000" "10000" "11110" "10000" "10000" "10000";
    case 'G': return "01110" "10001" "10000" "10111" "10001" "10001" "01111";
    case 'H': return "10001" "10001" "10001" "11111" "10001" "10001" "10001";
    case 'I': return "01110" "00100" "00100" "00100" "00100" "00100" "01110";
    case 'J': return "00111" "00010" "00010" "00010" "00010" "10010" "01100";
    case 'K': return "10001" "10010" "10100" "11000" "10100" "10010" "10001";
    case 'L': return "10000" "10000" "10000" "10000" "10000" "10000" "11111";
    case 'M': return "10001" "11011" "10101" "10101" "10001" "10001" "10001";
    case 'N': return "10001" "11001" "10101" "10011" "10001" "10001" "10001";
    case 'O': return "01110" "10001" "10001" "10001" "10001" "10001" "01110";
    case 'P': return "11110" "10001" "10001" "11110" "10000" "10000" "10000";
    case 'Q': return "01110" "10001" "10001" "10001" "10101" "10010" "01101";
    case 'R': return "11110" "10001" "10001" "11110" "10100" "10010" "10001";
    case 'S': return "01111" "10000" "10000" "01110" "00001" "00001" "11110";
    case 'T': return "11111" "00100" "00100" "00100" "00100" "00100" "00100";
    case 'U': return "10001" "10001" "10001" "10001" "10001" "10001" "01110";
    case 'V': return "10001" "10001" "10001" "10001" "10001" "01010" "00100";
    case 'W': return "10001" "10001" "10001" "10101" "10101" "11011" "10001";
    case 'X': return "10001" "10001" "01010" "00100" "01010" "10001" "10001";
    case 'Y': return "10001" "10001" "01010" "00100" "00100" "00100" "00100";
    case 'Z': return "11111" "00001" "00010" "00100" "01000" "10000" "11111";
    case '0': return "01110" "10001" "10011" "10101" "11001" "10001" "01110";
    case '1': return "00100" "01100" "00100" "00100" "00100" "00100" "01110";
    case '2': return "01110" "10001" "00001" "00010" "00100" "01000" "11111";
    case '3': return "11110" "00001" "00001" "01110" "00001" "00001" "11110";
    case '4': return "00010" "00110" "01010" "10010" "11111" "00010" "00010";
    case '5': return "11111" "10000" "11110" "00001" "00001" "10001" "01110";
    case '6': return "00110" "01000" "10000" "11110" "10001" "10001" "01110";
    case '7': return "11111" "00001" "00010" "00100" "01000" "01000" "01000";
    case '8': return "01110" "10001" "10001" "01110" "10001" "10001" "01110";
    case '9': return "01110" "10001" "10001" "01111" "00001" "00010" "01100";
    case '.': return "00000" "00000" "00000" "00000" "00000" "01100" "01100";
    case ',': return "00000" "00000" "00000" "00000" "01100" "00100" "01000";
    case ':': return "00000" "01100" "01100" "00000" "01100" "01100" "00000";
    case ';': return "00000" "01100" "01100" "00000" "01100" "00100" "01000";
    case '-': return "00000" "00000" "00000" "11111" "00000" "00000" "00000";
    case '_': return "00000" "00000" "00000" "00000" "00000" "00000" "11111";
    case '/': return "00001" "00001" "00010" "00100" "01000" "10000" "10000";
    case '\\': return "10000" "10000" "01000" "00100" "00010" "00001" "00001";
    case '(': return "00010" "00100" "01000" "01000" "01000" "00100" "00010";
    case ')': return "01000" "00100" "00010" "00010" "00010" "00100" "01000";
    case '[': return "01110" "01000" "01000" "01000" "01000" "01000" "01110";
    case ']': return "01110" "00010" "00010" "00010" "00010" "00010" "01110";
    case '+': return "00000" "00100" "00100" "11111" "00100" "00100" "00000";
    case '*': return "00000" "10101" "01110" "11111" "01110" "10101" "00000";
    case '%': return "11001" "11010" "00010" "00100" "01000" "01011" "10011";
    case '!': return "00100" "00100" "00100" "00100" "00100" "00000" "00100";
    case '\'': return "00100" "00100" "01000" "00000" "00000" "00000" "00000";
    case '"': return "01010" "01010" "00000" "00000" "00000" "00000" "00000";
    case '=': return "00000" "00000" "11111" "00000" "11111" "00000" "00000";
    case '<': return "00010" "00100" "01000" "10000" "01000" "00100" "00010";
    case '>': return "01000" "00100" "00010" "00001" "00010" "00100" "01000";
    case '#': return "01010" "01010" "11111" "01010" "11111" "01010" "01010";
    case '@': return "01110" "10001" "10111" "10101" "10111" "10000" "01110";
    case '&': return "01100" "10010" "10100" "01000" "10101" "10010" "01101";
    case '|': return "00100" "00100" "00100" "00100" "00100" "00100" "00100";
    case ' ': return nullptr;
    default: return "01110" "10001" "00001" "00010" "00100" "00000" "00100";  // ?
    }
}

// One line of the panel. Colours: 0 text, 1 title, 2 dim, 3 good, 4 bad.
struct Line {
    std::string text;
    int color = 0;
    bool selected = false;
    bool operator==(const Line& o) const { return text == o.text && color == o.color && selected == o.selected; }
};

constexpr int kCols = 64;      // characters across the panel
constexpr int kMaxRows = 22;    // lines of the panel

// The panel as the present thread draws it: the main thread hands over the lines, the present thread reads them.
class Overlay {
public:
    // The first start's screen, drawn instead of the menu while it is open.
    void SetSetup(bool open, SetupView view) {
        std::lock_guard lock(mutex_);
        setup_open_ = open;
        setup_ = std::move(view);
    }
    bool GuiFailed() const { return gui_failed_.load(); }

    void Set(bool open, std::vector<Line> lines, View view) {
        std::lock_guard lock(mutex_);
        open_ = open;
        lines_ = std::move(lines);
        view_ = std::move(view);
    }

    // The monster life panel over the game (never while the menu or the first-start screen is open: they draw their own frame).
    void DrawHud(void* recorder, std::uint32_t width, std::uint32_t height, const HudView& hud) const {
        {
            std::lock_guard lock(mutex_);
            if (open_ || setup_open_) return;
        }
        if (make_gui_ && !gui_failed_.load()) {
            if (!gui_) gui_ = make_gui_();
            if (!gui_) gui_failed_ = true;
        }
        if (gui_) gui_->DrawHud(recorder, hud, width, height);
    }

    // The look of the menu (menu_gui.h): made on the present thread when the first frame needs it. If it can't be made,
    // the menu is drawn with plain rectangles and the 5 x 7 font below.
    void UseGui(std::function<std::unique_ptr<GuiRenderer>()> make) { make_gui_ = std::move(make); }
    // On the present thread or after it stopped (the renderer waits for the device).
    void ResetGui() {
        gui_.reset();
        make_gui_ = nullptr;
    }

    // Where the panel is in a target of this size (the drawing and the mouse use the same numbers).
    struct Geometry {
        int unit, pad, panel_w, panel_h, x0, y0;
    };
    static Geometry GeometryOf(std::uint32_t width, std::uint32_t height, std::size_t line_count) {
        Geometry g;
        g.unit = std::max(2, static_cast<int>(height) / 260);
        while (g.unit > 1 && (kCols * 6 + 6) * g.unit > static_cast<int>(width)) --g.unit;
        g.pad = 3 * g.unit;
        g.panel_w = kCols * 6 * g.unit + 2 * g.pad;
        g.panel_h = static_cast<int>(line_count) * 10 * g.unit + 2 * g.pad;
        g.x0 = std::max(0, (static_cast<int>(width) - g.panel_w) / 2);
        g.y0 = std::max(0, (static_cast<int>(height) - g.panel_h) / 2);
        return g;
    }

    void Draw(mh4n::gpu::rhi::Recorder& commands, std::uint32_t width, std::uint32_t height) const {
        std::vector<Line> lines;
        View view;
        SetupView setup;
        bool setup_open = false;
        {
            std::lock_guard lock(mutex_);
            setup_open = setup_open_;
            if (setup_open) setup = setup_;
            else if (!open_) return;
            lines = lines_;
            view = view_;
        }
        if (make_gui_ && !gui_failed_.load()) {
            if (!gui_) gui_ = make_gui_();
            if (!gui_) gui_failed_ = true;
        }
        if (setup_open) {  // (the first start without the look is the console's, which the shell falls back to)
            if (gui_) gui_->DrawSetup(&commands, setup, width, height);
            return;
        }
        if (gui_ && gui_->Draw(&commands, view, width, height)) return;
        struct Sq {
            int x, y, w, h;
        };
        const Geometry geometry = GeometryOf(width, height, lines.size());
        const int unit = geometry.unit, pad = geometry.pad, panel_w = geometry.panel_w, panel_h = geometry.panel_h;
        const int x0 = geometry.x0, y0 = geometry.y0;

        std::vector<Sq> border = {{x0 - unit, y0 - unit, panel_w + 2 * unit, panel_h + 2 * unit}};
        std::vector<Sq> fill = {{x0, y0, panel_w, panel_h}};
        std::vector<Sq> bars;
        std::vector<Sq> text[5];
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const int ty = y0 + pad + static_cast<int>(i) * 10 * unit;
            if (lines[i].selected) bars.push_back({x0 + unit, ty - unit, panel_w - 2 * unit, 9 * unit});
            int pen = x0 + pad;
            int shown = 0;
            for (const char c : lines[i].text) {
                if (shown++ >= kCols) break;
                if (const char* glyph = Glyph(c)) {
                    for (int row = 0; row < 7; ++row) {  // a lit run of a row is one rectangle
                        int col = 0;
                        while (col < 5) {
                            if (glyph[row * 5 + col] != '1') {
                                ++col;
                                continue;
                            }
                            int end = col;
                            while (end < 5 && glyph[row * 5 + end] == '1') ++end;
                            text[std::clamp(lines[i].color, 0, 4)].push_back({pen + col * unit, ty + row * unit, (end - col) * unit, unit});
                            col = end;
                        }
                    }
                }
                pen += 6 * unit;
            }
        }
        const auto fill_rects = [&](const std::vector<Sq>& squares, float r, float g, float b) {
            std::vector<mh4n::gpu::rhi::Rect> rects;
            for (const Sq& q : squares) {
                const int xa = std::max(0, q.x), ya = std::max(0, q.y);
                const int xb = std::min<int>(static_cast<int>(width), q.x + q.w), yb = std::min<int>(static_cast<int>(height), q.y + q.h);
                if (xb <= xa || yb <= ya) continue;
                rects.push_back({xa, ya, static_cast<std::uint32_t>(xb - xa), static_cast<std::uint32_t>(yb - ya)});
            }
            commands.ClearColorRects(rects, {r, g, b, 1.0f});
        };
        fill_rects(border, 0.75f, 0.78f, 0.90f);
        fill_rects(fill, 0.04f, 0.06f, 0.14f);
        fill_rects(bars, 0.16f, 0.30f, 0.70f);
        fill_rects(text[0], 0.95f, 0.95f, 0.95f);
        fill_rects(text[1], 1.00f, 0.85f, 0.25f);
        fill_rects(text[2], 0.55f, 0.58f, 0.66f);
        fill_rects(text[3], 0.45f, 1.00f, 0.50f);
        fill_rects(text[4], 1.00f, 0.45f, 0.45f);
    }

private:
    mutable std::mutex mutex_;
    bool open_ = false;
    std::vector<Line> lines_;
    View view_;
    std::function<std::unique_ptr<GuiRenderer>()> make_gui_;
    mutable std::unique_ptr<GuiRenderer> gui_;
    mutable std::atomic<bool> gui_failed_{false};
    bool setup_open_ = false;
    SetupView setup_;
};

// ---- the menu --------------------------------------------------------------------------------------------------------

// What the shell gives the menu. `value` answers with a setting's text now; `apply` changes it for the game that is
// running and saves it to the settings file.
struct Host {
    std::function<std::string(const std::string&)> value;
    std::function<void(const std::string&, const std::string&)> apply;
    std::function<void()> quit;
    /// A one-off action by name ("open_textures"); answers with the line the menu shows.
    std::function<std::string(const std::string&)> action;
    std::function<void(bool)> tick;
};

// The pages: five tabs, and two that belong to the Online tab (the public rooms and a room's password).
enum class Page { Graphics, Game, Controls, Audio, Online, Saves, Mods, System, Rooms, Password, Items, Import, Count };
inline constexpr Page kPages[] = {Page::Graphics, Page::Game, Page::Controls, Page::Online, Page::Saves, Page::Mods, Page::System};
constexpr int kTabCount = static_cast<int>(std::size(kPages));
inline int TabOf(Page page) {
    if (page == Page::Items) page = Page::Mods;
    if (page == Page::Import) page = Page::Saves;
    if (page == Page::Rooms || page == Page::Password) page = Page::Online;
    for (int i = 0; i < kTabCount; ++i) if (kPages[i] == page) return i;
    return 0;
}
inline const char* const kTabNames[kTabCount] = {"Graphics", "Game", "Controls", "Online", "Saves", "Mods", "System"};

// The 3DS buttons the controls page lists, in the order of the page (the shell's settings are key_<lower case name> and
// pad_<lower case name>).
inline const char* const kBindNames[] = {"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "Start", "Select", "Up", "Down", "Left", "Right"};
constexpr int kBindCount = 14;
// The keys the program itself uses while the game runs: F1 opens the menu, F2 the touch popup, F8 marks the log, F11 (and Alt+Enter) full
// screen, Esc cancels. None of them can be the skip key (they would do two things at once).
inline bool ReservedKey(SDL_Keycode key) {
    return key == SDLK_F1 || key == SDLK_F2 || key == SDLK_F3 || key == SDLK_F8 || key == SDLK_F11 || key == SDLK_ESCAPE;
}

inline std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct Item {
    enum Kind { Info, Group, Choice, Action, Text, Link };
    Kind kind = Info;
    std::string id;  // what keeps the selection on the same item when the rows around it change
    std::string label, value;
    int color = 0;
    std::function<void(int)> change;  // Choice: left (-1) and right (+1)
    std::function<void()> act;        // Choice, Action, Link: Enter or A
    std::string* target = nullptr;    // Text: the string typed into
    std::size_t max_length = 0;
    bool secret = false;
    std::function<void()> done;       // Text: after the text is accepted
    std::string help;                 // what the row says about itself when it is marked
    std::string cap;                  // Action: the word on its button
    bool toggle = false, on = false;  // Choice that is an on / off switch
    bool slider = false;              // Choice shown as a slider (numbers)
    float frac = 0.0f;
    bool room = false;                // a row of the list of public rooms
    bool locked = false;              // ... with a password
    bool restart = false;             // the change waits for a restart
    std::function<void(float)> set_frac;  // a slider set by the mouse
    std::function<void()> erase;      // Backspace or Delete on the row (a backup to delete)
    std::vector<std::string> options;
    std::function<void(int)> pick_option;
    int option = -1;
    bool Selectable() const { return kind != Info && kind != Group; }
};

// A text with its bytes outside ASCII (the font has none) made safe to show: a UTF-8 character becomes one '?'.
inline std::string Plain(std::string out) {
    for (char& c : out) if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    return out;
}

class Menu {
public:
    Menu(Host host, Overlay& overlay) : host_(std::move(host)), overlay_(overlay) {
        nick_ = host_.value("nick");
        addr_ = host_.value("join_address");
        host_port_ = host_.value("host_port");
        if (host_port_.empty()) host_port_ = "24872";
    }

    bool open = false;  // main thread

    bool Editing() const { return edit_ != nullptr; }

    // The shell tells the menu something (a mod that was dropped on the window): shown on the menu's message line.
    void Notify(const std::string& text) { Say(text); }

    // The answer to a request of the give-items page (Port::Hooks::GiveResult's fields; why: its Why).
    void ItemResult(int why, int item, int asked, int added, bool box) {
        RefreshLanguage();
        std::string name = "#" + std::to_string(item);
        for (const auto& [id, text] : item_names_) {
            if (id == item) name = text;
        }
        if (why == 0) {
            const std::string where = Tr(box ? "to the item box" : "to the pouch");
            Say(std::string(Tr("Added")) + " " + std::to_string(added) + " x " + name + " " + where +
                (added < asked ? std::string(" (") + Tr("there was no room for more") + ")" : std::string()));
        } else if (why == 1) {
            Say("The item box can only be filled in a village or the Gathering Hall.");
        } else if (why == 2) {
            Say("The pouch can only be filled during a quest, with no menu or box of the game open.");
        } else if (why == 3) {
            Say("That item can't be given there (quest supplies only go to the pouch; things to appraise nowhere).");
        } else {
            Say(box ? "There is no room for it in the item box." : "There is no room for it in the pouch.");
        }
    }

    // A folder to import saves from was chosen and searched: its page.
    void ShowImport(SDL_Window* window) {
        window_ = window;
        open = true;
        SetPage(Page::Import);
    }

    // Opens the menu on the Mods page with a line (a mod was dropped on the window).
    void ShowMods(SDL_Window* window, const std::string& text) {
        window_ = window;
        open = true;
        SetPage(Page::Mods);
        if (text.rfind("Installed", 0) == 0) NeedRestart("Mods");
        Say(text);
    }

    void Toggle(SDL_Window* window) {
        open = !open;
        if (!open) {
            EndEdit(window, false);
            CancelInteraction();
        }
        dirty_ = true;
    }

    // Every SDL event, on the main thread. The menu opens and closes with F1 or L3 + R3 (both stick clicks). While it is open:
    //  - keyboard: arrows, Enter, Escape, Backspace, Q and E (or Page Up and Down in a list) for the pages, and the text of
    //    a field;
    //  - controller: D-pad or left stick (they repeat while held), A, B, LB and RB for the pages, Start to close; a text field
    //    is typed with the D-pad (up / down changes the last letter, right adds one, left deletes) and A accepts, B cancels;
    //  - mouse: moving over a row selects it, a click does what Enter does (on an arrow, a step; on a slider, it sets the
    //    value; on a field, it starts typing), a click on a tab changes the page, the right button goes back, the wheel moves.
    void OnEvent(const SDL_Event& e, SDL_Window* window) {
        window_ = window;
        if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_GAMEPAD_REMOVED) {
            if (open) EndEdit(window, false);
            CancelInteraction();
            dirty_ = true;
            return;
        }
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F1) {
            input_ = Input::Keyboard;
            Toggle(window);
            return;
        }
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
            // MODIFIED: a button DOWN that is already down, or that comes within 40 ms of the same button's last press, is a
            // duplicate (a pad SDL lists twice, or a chattering Bluetooth report: the menu jumped two rows / tabs a press) and is
            // dropped. L3 + R3: both pressed within 400 ms of each other (not "both held": a lost UP no longer blocks it).
            const bool down = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
            const Uint8 button = e.gbutton.button;
            const Uint64 ticks = SDL_GetTicks();
            if (button < 32) {
                if (down) {
                    if ((pad_held_ >> button & 1u) != 0 || ticks - pad_last_down_[button] < 40) {
                        if (pad_dupes_logged_++ < 20) std::fprintf(stderr, "mh4u-win: menu: duplicate pad button %d dropped (pad %d)\n", button, static_cast<int>(e.gbutton.which));
                        return;
                    }
                    pad_held_ |= 1u << button;
                    pad_last_down_[button] = ticks;
                } else {
                    pad_held_ &= ~(1u << button);
                }
            }
            if (button == SDL_GAMEPAD_BUTTON_LEFT_STICK) l3_ = down;
            if (button == SDL_GAMEPAD_BUTTON_RIGHT_STICK) r3_ = down;
            if (down && (button == SDL_GAMEPAD_BUTTON_LEFT_STICK || button == SDL_GAMEPAD_BUTTON_RIGHT_STICK)) {
                const Uint64 other = pad_last_down_[button == SDL_GAMEPAD_BUTTON_LEFT_STICK ? SDL_GAMEPAD_BUTTON_RIGHT_STICK : SDL_GAMEPAD_BUTTON_LEFT_STICK];
                if (other != 0 && ticks - other < 400) {
                    pad_last_down_[SDL_GAMEPAD_BUTTON_LEFT_STICK] = pad_last_down_[SDL_GAMEPAD_BUTTON_RIGHT_STICK] = 0;
                    Toggle(window);
                    return;
                }
            }
        }
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
            if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) dpad_move_ = 0;
            if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) dpad_change_ = 0;
            return;
        }
        if (!open) return;
        if (e.type == SDL_EVENT_KEY_DOWN) SetInput(Input::Keyboard);
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) UsePad(e.gbutton.which);
        if (capture_ >= 0 && Capture(e)) return;
        if (e.type == SDL_EVENT_TEXT_INPUT && edit_ != nullptr) {
            InsertText(e.text.text);
            return;
        }
        if (e.type == SDL_EVENT_KEY_DOWN && edit_ && (e.key.mod & SDL_KMOD_CTRL) != 0 && e.key.key == SDLK_V) {
            char* clipboard = SDL_GetClipboardText();
            if (clipboard) { InsertText(clipboard); SDL_free(clipboard); }
            return;
        }
        Act act;
        switch (e.type) {
        case SDL_EVENT_KEY_DOWN:
            switch (e.key.key) {
            case SDLK_TAB:
                if (page_ == Page::Items && edit_ == nullptr && !e.key.repeat) {
                    FocusPicker(0);
                    BeginEdit(window, TextField("Search item", &item_search_, 24));
                    dirty_ = true;
                }
                return;
            case SDLK_UP: act.move = -1; break;
            case SDLK_DOWN: act.move = 1; break;
            case SDLK_LEFT: act.change = -1; break;
            case SDLK_RIGHT: act.change = 1; break;
            case SDLK_PAGEUP:
            case SDLK_PAGEDOWN: {
                const int direction = e.key.key == SDLK_PAGEUP ? -1 : 1;
                if (modal_.options.empty() && GroupNames().size() > 1) act.group_step = direction;
                else act.move = direction * 5;
                break;
            }
            case SDLK_HOME: if (edit_) { edit_caret_ = 0; dirty_ = true; } return;
            case SDLK_END: if (edit_) { edit_caret_ = edit_->size(); dirty_ = true; } return;
            case SDLK_Q: act.tab_step = -1; break;
            case SDLK_E: act.tab_step = 1; break;
            case SDLK_LEFTBRACKET: act.group_step = -1; break;
            case SDLK_RIGHTBRACKET: act.group_step = 1; break;
            case SDLK_RETURN:
            case SDLK_KP_ENTER: act.enter = !e.key.repeat; break;
            case SDLK_ESCAPE: act.back = !e.key.repeat; break;
            case SDLK_BACKSPACE: act.erase = true; break;
            case SDLK_DELETE: act.delete_forward = true; break;
            default: return;
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            act.pad = true;
            switch (e.gbutton.button) {
            case SDL_GAMEPAD_BUTTON_DPAD_UP: act.move = dpad_move_ = -1; break;
            case SDL_GAMEPAD_BUTTON_DPAD_DOWN: act.move = dpad_move_ = 1; break;
            case SDL_GAMEPAD_BUTTON_DPAD_LEFT: act.change = dpad_change_ = -1; break;
            case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: act.change = dpad_change_ = 1; break;
            case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: act.tab_step = -1; break;
            case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: act.tab_step = 1; break;
            case SDL_GAMEPAD_BUTTON_SOUTH: act.enter = true; break;
            case SDL_GAMEPAD_BUTTON_EAST: act.back = true; break;
            case SDL_GAMEPAD_BUTTON_WEST:
                if (search_keyboard_) PressSearchKey(43, window);
                else if (page_ == Page::Items) OpenSearchKeyboard(window);
                return;
            case SDL_GAMEPAD_BUTTON_NORTH:
                if (search_keyboard_) PressSearchKey(40, window);
                else if (page_ == Page::Items) {
                    item_count_ = item_count_ == 99 ? 1 : 99;
                    dirty_ = true;
                    Tick(true);
                }
                return;
            case SDL_GAMEPAD_BUTTON_BACK:
                if (search_keyboard_) FinishPickerSearch(window, false);
                return;
            case SDL_GAMEPAD_BUTTON_START:
                if (search_keyboard_) FinishPickerSearch(window, true);
                else Toggle(window);
                return;
            default: return;
            }
            if (act.move != 0 || act.change != 0) next_repeat_ms_ = SDL_GetTicks() + 380;
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {  // the left stick, like the D-pad (it repeats while held)
            if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                const int index = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? 0 : 1;
                if (e.gaxis.value < 8000) trigger_pressed_[index] = false;
                if (e.gaxis.value < 18000 || trigger_pressed_[index]) return;
                trigger_pressed_[index] = true;
                UsePad(e.gaxis.which);
                act.group_step = index == 0 ? -1 : 1;
                break;
            }
            if (e.gaxis.axis != SDL_GAMEPAD_AXIS_LEFTX && e.gaxis.axis != SDL_GAMEPAD_AXIS_LEFTY) return;
            const int dir = e.gaxis.value > 16000 ? 1 : (e.gaxis.value < -16000 ? -1 : 0);
            int& held = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY ? stick_move_ : stick_change_;
            if (dir == held) return;
            held = dir;
            if (dir == 0) return;
            UsePad(e.gaxis.which);
            act.pad = true;
            (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY ? act.move : act.change) = dir;
            next_repeat_ms_ = SDL_GetTicks() + 380;
            break;
        }
        case SDL_EVENT_MOUSE_MOTION: {
            if (std::fabs(e.motion.xrel) + std::fabs(e.motion.yrel) >= 2.0f) SetInput(Input::Mouse);
            if (scroll_drag_ && (e.motion.state & SDL_BUTTON_LMASK)) {
                ScrollTo(window, e.motion.y);
                return;
            }
            const Hit hit = HitTest(window, e.motion.x, e.motion.y);
            const int tab = hit.kind == Hit::Tab ? hit.index : -1;
            const int row = hit.kind == Hit::Row ? hit.index : -1;
            if (tab != hover_tab_ || row != hover_row_) {
                hover_tab_ = tab;
                hover_row_ = row;
                dirty_ = true;
            }
            if (drag_ >= 0 && (e.motion.state & SDL_BUTTON_LMASK)) {  // a slider being dragged
                act.hit = drag_;
                act.slider = SliderFraction(window, e.motion.x, drag_);
            } else {
                return;
            }
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            SetInput(Input::Mouse);
            if (e.button.button == SDL_BUTTON_RIGHT || e.button.button == SDL_BUTTON_X1) {
                act.back = true;
            } else if (e.button.button == SDL_BUTTON_LEFT) {
                const Hit hit = HitTest(window, e.button.x, e.button.y);
                if (hit.kind == Hit::Scroll) {
                    scroll_drag_ = true;
                    ScrollTo(window, e.button.y);
                    return;
                }
                pressed_mouse_ = hit;
                pressed_clicks_ = e.button.clicks;
                if (hit.kind == Hit::Row && hit.frac >= 0.0f) {
                    act.hit = hit.index;
                    act.slider = hit.frac;
                    drag_ = hit.index;
                } else {
                    return;
                }
            } else {
                return;
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            if (e.button.button != SDL_BUTTON_LEFT) return;
            if (std::exchange(scroll_drag_, false)) return;
            const Hit hit = HitTest(window, e.button.x, e.button.y);
            const Hit pressed = std::exchange(pressed_mouse_, {});
            if (std::exchange(drag_, -1) >= 0 || hit.kind != pressed.kind || hit.index != pressed.index ||
                hit.id != pressed.id || hit.zone != pressed.zone || hit.activate != pressed.activate) return;
            if (edit_ != nullptr && !search_keyboard_ && hit.kind != Hit::None) EndEdit(window, true);
            if (hit.kind == Hit::Tab) act.tab = hit.index;
            else if (hit.kind == Hit::Group) act.group = hit.index;
            else if (hit.kind == Hit::Modal) { act.modal_hit = hit.index; act.enter = true; }
            else if (hit.kind == Hit::Keyboard) { act.keyboard_hit = hit.index; act.enter = true; }
            else if (hit.kind == Hit::Row) {
                act.hit = hit.index;
                act.id = hit.id;
                act.zone = hit.zone;
                act.click = true;
                act.double_click = pressed_clicks_ >= 2;
                act.enter = hit.activate;
            } else return;
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL: {
            SetInput(Input::Mouse);
            if (search_keyboard_) return;
            if (!modal_.options.empty()) {
                act.move = e.wheel.y > 0 ? -1 : e.wheel.y < 0 ? 1 : 0;
                break;
            }
            // MODIFIED: the wheel scrolls the list (one row a notch, the fractions of a smooth wheel or a touchpad added up) without
            // moving the marked row; any key or pad move goes back to following the marked row.
            wheel_rows_ += e.wheel.y;
            const int wheel_step = static_cast<int>(wheel_rows_);
            if (wheel_step == 0) return;
            wheel_rows_ -= static_cast<float>(wheel_step);
            const int total = static_cast<int>(view_.rows.size()) - ListStart();
            float density = 1.0f;
            const Layout l = CurrentLayout(window, &density);
            int first = 0, fit = 1;
            VisibleRows(l, &first, &fit, scroll_);
            if (total <= fit) return;
            scroll_ = std::clamp(first - wheel_step, 0, total - fit);
            hover_row_ = -1;
            dirty_ = true;
            return;
        }
        default:
            return;
        }
        Do(act, window);
    }

    // Once per loop, on the main thread. True when the picture of the menu changed.
    bool Update() {
        const auto now = std::chrono::steady_clock::now();
        if (open && window_ != nullptr && input_ == Input::Pad) {  // D-pad and stick held: repeat
            const int move = dpad_move_ != 0 ? dpad_move_ : stick_move_;
            const int change = dpad_change_ != 0 ? dpad_change_ : stick_change_;
            const Uint64 ticks = SDL_GetTicks();
            if ((move != 0 || change != 0) && ticks >= next_repeat_ms_) {
                Act act;
                act.pad = true;
                act.move = move;
                act.change = change;
                next_repeat_ms_ = ticks + 90;
                Do(act, window_);
            }
        }
        if (!dirty_ && now < next_refresh_) return false;
        next_refresh_ = now + std::chrono::milliseconds(300);
        dirty_ = false;
        std::vector<Line> lines;
        View view;
        if (open) Render(&lines, &view);
        if (open == shown_open_ && lines == shown_ && view == shown_view_) return false;
        shown_open_ = open;
        shown_ = lines;
        shown_view_ = view;
        overlay_.Set(open, std::move(lines), std::move(view));
        return true;
    }

private:
    enum class Input { Mouse, Keyboard, Pad };
    Input input_ = Input::Keyboard;
    SDL_GamepadType input_pad_ = SDL_GAMEPAD_TYPE_UNKNOWN;
    void SetInput(Input input) {
        if (input_ != input) { input_ = input; dirty_ = true; }
    }
    void UsePad(SDL_JoystickID id) {
        const auto type = SDL_GetGamepadTypeForID(id);
        if (type != input_pad_) { input_pad_ = type; dirty_ = true; }
        SetInput(Input::Pad);
    }
    void Tick(bool change = false) { if (host_.tick) host_.tick(change); }

    struct Act {
        int move = 0, change = 0;
        int tab = -1, tab_step = 0;    // a page chosen by name (the mouse) or stepped to (LB, RB, Q, E)
        int group = -1, group_step = 0, modal_hit = -1;
        int keyboard_hit = -1;
        int hit = -1, zone = 0;        // an item under the mouse, and its arrow (-1 left, 1 right)
        std::string id;
        float slider = -1.0f;          // a slider set by the mouse
        bool enter = false, back = false, erase = false, pad = false, hover = false;
        bool delete_forward = false;
        bool click = false, double_click = false;
    };

    // What is under a point of the window (in window units): a tab, or a row (as an index of the page's items).
    struct Hit {
        enum Kind { None, Tab, Group, Row, Modal, Scroll, Keyboard } kind = None;
        int index = -1;
        int zone = 0;
        float frac = -1.0f;  // a press on a slider's bar
        bool activate = false;
        std::string id;
    };
    Hit pressed_mouse_;
    bool scroll_drag_ = false;
    Uint8 pressed_clicks_ = 0;
    bool trigger_pressed_[2] = {};
    bool search_keyboard_ = false;
    int keyboard_page_ = 0, keyboard_selection_ = 14;
    struct Modal {
        std::string title, detail;
        std::vector<std::string> options;
        int selection = 0, current = -1;
        std::function<void(int)> apply;
    } modal_;

    void CancelInteraction() {
        modal_ = {};
        search_keyboard_ = false;
        capture_ = -1;
        drag_ = -1;
        scroll_drag_ = false;
        pressed_mouse_ = {};
        dpad_move_ = dpad_change_ = stick_move_ = stick_change_ = 0;
        pad_held_ = 0;
        std::fill(std::begin(pad_last_down_), std::end(pad_last_down_), 0);
        trigger_pressed_[0] = trigger_pressed_[1] = false;
    }
    void Ask(const std::string& title, std::string detail, const std::string& action, std::function<void()> accept) {
        modal_ = {Tr(title), std::move(detail), {Tr("Cancel"), Tr(action)}, 0, -1,
                  [accept = std::move(accept)](int index) { if (index == 1) accept(); }};
    }
    void OpenChoice(const Item& item) {
        modal_ = {Tr(item.label), {}, {}, std::max(0, item.option), item.option, item.pick_option};
        for (const std::string& option : item.options) {
            Item display;
            display.id = item.id;
            display.value = option;
            modal_.options.push_back(Shown(display, std::atoi(host_.value("scale_auto").c_str())));
        }
    }
    void HandleModal(const Act& act) {
        if (act.back) { modal_ = {}; return; }
        const int max = static_cast<int>(modal_.options.size()) - 1;
        const int old = modal_.selection;
        modal_.selection = std::clamp(act.modal_hit >= 0 ? act.modal_hit : old + (act.move ? act.move : act.change), 0, max);
        if (act.enter) {
            auto chosen = std::exchange(modal_, {});
            if (chosen.apply) chosen.apply(chosen.selection);
            Tick(true);
        } else if (old != modal_.selection) Tick();
    }

    // The pixel size of the window and the layout the drawing uses in it.
    Layout CurrentLayout(SDL_Window* window, float* density) const {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        *density = SDL_GetWindowPixelDensity(window);
        return view_.picker ? LayoutOf(static_cast<float>(w), static_cast<float>(h), true)
                            : SettingsLayoutOf(static_cast<float>(w), static_cast<float>(h));
    }

    int ListStart() const { return view_.picker ? kPickerControls : 0; }
    void VisibleRows(const Layout& l, int* first, int* fit, int scroll) const {
        const int offset = ListStart();
        const int total = std::max(0, static_cast<int>(view_.rows.size()) - offset);
        WindowOf(l, total, std::max(0, view_.sel - offset), first, fit, scroll);
    }
    void ScrollTo(SDL_Window* window, float y) {
        float density = 1.0f;
        const Layout l = CurrentLayout(window, &density);
        int first = 0, fit = 1;
        VisibleRows(l, &first, &fit, scroll_);
        const int max = std::max(0, static_cast<int>(view_.rows.size()) - ListStart() - fit);
        const float fraction = std::clamp((y * density - l.rows.y0) / std::max(1.0f, l.rows.H()), 0.0f, 1.0f);
        scroll_ = static_cast<int>(std::lround(max * fraction));
        hover_row_ = -1;
        dirty_ = true;
    }

    Hit HitTest(SDL_Window* window, float x, float y) const {
        Hit hit;
        float density = 1.0f;
        const Layout l = CurrentLayout(window, &density);
        const float px = x * density, py = y * density;
        if (search_keyboard_) {
            const auto keyboard = SearchKeyboardOf(l.panel.x0 + l.panel.x1, l.panel.y0 + l.panel.y1);
            for (int i = 0; i < kSearchKeyCount; ++i) if (keyboard.Key(i).Contains(px, py)) {
                hit.kind = Hit::Keyboard;
                hit.index = i;
                return hit;
            }
            return hit;
        }
        if (!modal_.options.empty()) {
            const auto modal = ModalOf(l, static_cast<int>(modal_.options.size()), modal_.selection);
            for (int i = 0; i < modal.count; ++i) if (modal.Row(i).Contains(px, py)) {
                hit.kind = Hit::Modal;
                hit.index = modal.first + i;
                return hit;
            }
            return hit;
        }
        if (view_.picker) {
            for (int i = 0; i < kPickerControls; ++i) {
                const Rect rect = PickerControl(l, i);
                if (!rect.Contains(px, py)) continue;
                hit.kind = Hit::Row;
                hit.index = i;
                hit.activate = true;
                if (i < static_cast<int>(view_.rows.size())) hit.id = view_.rows[i].id;
                if (i == 2 || (i == 1 && std::min(px - rect.x0, rect.x1 - px) < 28.0f * l.u)) {
                    hit.zone = px < (rect.x0 + rect.x1) / 2 ? -1 : 1;
                }
                return hit;
            }
        } else {
            for (int i = 0; i < static_cast<int>(view_.tabs.size()); ++i) if (SectionRect(l, i).Contains(px, py)) {
                hit.kind = Hit::Tab; hit.index = i; return hit;
            }
            for (int i = 0; i < static_cast<int>(view_.groups.size()); ++i) if (GroupRect(l, i, static_cast<int>(view_.groups.size())).Contains(px, py)) {
                hit.kind = Hit::Group; hit.index = i; return hit;
            }
        }
        if (!l.rows.Contains(px, py)) return hit;
        int first = 0, fit = 1;
        VisibleRows(l, &first, &fit, view_.scroll);
        if (static_cast<int>(view_.rows.size()) - ListStart() > fit && px >= l.rows.x1 - 9 * l.u) {
            hit.kind = Hit::Scroll;
            return hit;
        }
        const int slot = static_cast<int>((py - l.rows.y0) / l.row_h);
        const int index = ListStart() + first + slot;
        if (slot < 0 || slot >= fit || index < 0 || index >= static_cast<int>(view_.rows.size())) return hit;
        const ViewRow& row = view_.rows[static_cast<std::size_t>(index)];
        if (row.kind == ViewRow::Info || !row.enabled) return hit;
        hit.kind = Hit::Row;
        hit.index = index;
        hit.id = row.id;
        if (view_.picker) { hit.activate = true; return hit; }
        const float u = l.u;
        const float top = l.rows.y0 + slot * l.row_h;
        const Rect control = RowControl(l, {l.rows.x0, top, l.rows.x1 - 9 * u, top + l.row_h}, row.kind);
        hit.activate = control.Contains(px, py) || row.kind == ViewRow::Room;
        if (row.kind == ViewRow::Slider && hit.activate) {
            const Rect track = SliderTrack(l, control);
            if (px >= track.x0 - 5 * u && px <= track.x1 + 5 * u) hit.frac = std::clamp((px - track.x0) / std::max(1.0f, track.W()), 0.0f, 1.0f);
            hit.activate = false;
        }
        return hit;
    }

    float SliderFraction(SDL_Window* window, float x, int row) const {
        float density = 1.0f;
        const Layout l = CurrentLayout(window, &density);
        (void)row;
        const Rect rows{l.rows.x0, l.rows.y0, l.rows.x1 - 9 * l.u, l.rows.y1};
        const Rect track = SliderTrack(l, RowControl(l, rows, ViewRow::Slider));
        return std::clamp((x * density - track.x0) / std::max(1.0f, track.W()), 0.0f, 1.0f);
    }

    void SetPage(Page page) {
        if (edit_ != nullptr) EndEdit(window_, false);
        search_keyboard_ = false;
        modal_ = {};
        capture_ = -1;
        drag_ = -1;
        scroll_drag_ = false;
        pressed_mouse_ = {};
        page_ = page;
        scroll_ = -1;
        hover_row_ = -1;
        message_.clear();
        message_until_ = {};
        dirty_ = true;
    }

    void Do(const Act& a, SDL_Window* window) {
        dirty_ = true;
        if (search_keyboard_) { HandleSearchKeyboard(a, window); return; }
        if (!modal_.options.empty()) { HandleModal(a); return; }
        if (page_ == Page::Items) {
            if (a.tab_step != 0) { ChangePickerQuantity(a.tab_step); return; }
            if (a.group_step != 0) {
                const int target = a.group_step > 0 ? 1 : 0;
                if (target != item_to_) { item_to_ = target; Tick(true); }
                return;
            }
            if (a.pad && edit_ == &item_search_) {
                if (a.enter) { OpenSearchKeyboard(window); return; }
                if (a.move || a.change || a.back) EndEdit(window, true);
            }
        }
        if (!a.click && (a.move != 0 || a.change != 0 || a.enter || a.tab >= 0)) scroll_ = -1;
        if (edit_ != nullptr) {  // typing into a field
            static const std::string kLetters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .:-_";
            const auto erase_char = [&] {
                std::size_t last = edit_->size() - 1;
                while (last > 0 && (static_cast<unsigned char>((*edit_)[last]) & 0xC0) == 0x80) --last;
                edit_->resize(last);
            };
            if (a.pad) {
                if (a.move != 0 && !edit_->empty()) {  // the last letter, one step through the list
                    const std::size_t at = kLetters.find(edit_->back());
                    const int n = static_cast<int>(kLetters.size());
                    const int next = at == std::string::npos ? 0 : (static_cast<int>(at) - a.move + n) % n;
                    erase_char();
                    edit_->push_back(kLetters[static_cast<std::size_t>(next)]);
                } else if (a.change > 0 && edit_->size() < edit_max_) {
                    edit_->push_back(edit_->empty() || std::isdigit(static_cast<unsigned char>(edit_->back())) ? '1' : 'a');
                } else if (a.change < 0 && !edit_->empty()) {
                    erase_char();
                } else if (a.move != 0 && edit_->empty() && edit_->size() < edit_max_) {
                    edit_->push_back('a');
                }
                edit_caret_ = edit_->size();
            } else {
                if (a.change < 0) edit_caret_ = PreviousCharacter(*edit_, edit_caret_);
                if (a.change > 0) edit_caret_ = NextCharacter(*edit_, edit_caret_);
                if (a.erase && edit_caret_ > 0) {
                    const auto previous = PreviousCharacter(*edit_, edit_caret_);
                    edit_->erase(previous, edit_caret_ - previous);
                    edit_caret_ = previous;
                    SearchChanged();
                }
                if (a.delete_forward && edit_caret_ < edit_->size()) {
                    edit_->erase(edit_caret_, NextCharacter(*edit_, edit_caret_) - edit_caret_);
                    SearchChanged();
                }
            }
            if (page_ == Page::Items && edit_ == &item_search_ && (a.enter || (!a.pad && a.move > 0))) {
                FinishPickerSearch(window, true);
            } else if (a.enter) EndEdit(window, true);
            if (a.back) {
                EndEdit(window, false);
                if (page_ == Page::Items) SetPage(Page::Mods);
            }
            return;
        }
        if (a.tab >= 0) {  // a tab clicked
            SetPage(kPages[std::clamp(a.tab, 0, kTabCount - 1)]);
            Tick(true);
            return;
        }
        if (a.tab_step != 0) {  // LB, RB, Q, E
            SetPage(kPages[(TabOf(page_) + a.tab_step + kTabCount) % kTabCount]);
            Tick(true);
            return;
        }
        if (a.group >= 0 || a.group_step != 0) {
            const int count = static_cast<int>(GroupNames().size());
            auto& group = group_[static_cast<int>(page_)];
            if (count > 1) {
                const int next = a.group >= 0 ? std::clamp(a.group, 0, count - 1) : (group + a.group_step + count) % count;
                if (next != group) {
                    group = next;
                    sel_[static_cast<int>(page_)] = 0;
                    sel_id_[static_cast<int>(page_)].clear();
                    SetPage(page_);
                    Tick(true);
                }
            }
            return;
        }
        std::vector<Item> items = Build();
        int& sel = sel_[static_cast<int>(page_)];
        SyncSelection(items);
        const int previous_selection = sel;
        const auto clamp_to_item = [&] {
            sel = std::clamp(sel, 0, std::max(0, static_cast<int>(items.size()) - 1));
            if (!items.empty()) sel_id_[static_cast<int>(page_)] = items[static_cast<std::size_t>(sel)].id;
        };
        if (a.hit >= 0 && scroll_ < 0) {
            // MODIFIED: the mouse marking a row must not move the list: pin the window where it is until a key or the pad moves the mark again
            float density = 1.0f;
            const Layout l = CurrentLayout(window, &density);
            int first = 0, fit = 1;
            VisibleRows(l, &first, &fit, -1);
            scroll_ = first;
        }
        if (a.hit >= 0) {  // the mouse: the row under it
            if (a.hit >= static_cast<int>(items.size()) || !items[static_cast<std::size_t>(a.hit)].Selectable()) return;
            if (!a.id.empty() && items[static_cast<std::size_t>(a.hit)].id != a.id) return;
            sel = a.hit;
            clamp_to_item();
            if (a.hover) return;
            Item& item = items[static_cast<std::size_t>(a.hit)];
            if (page_ == Page::Items && a.hit >= kPickerControls && a.click) {
                picker_item_ = std::atoi(item.id.c_str() + 5);
                if (!a.double_click) return;
            }
            if (a.slider >= 0.0f) {
                if (item.set_frac) item.set_frac(a.slider);
                return;
            }
            if (a.zone != 0 && item.change) {
                item.change(a.zone);
                return;
            }
        }
        if (a.move != 0 && page_ == Page::Items && !items.empty()) {
            std::vector<int> order{0};
            for (int i = kPickerControls; i < static_cast<int>(items.size()); ++i)
                if (items[i].Selectable()) order.push_back(i);
            for (int i = 1; i < kPickerControls; ++i) order.push_back(i);
            const int count = static_cast<int>(order.size());
            const int at = static_cast<int>(std::find(order.begin(), order.end(), sel) - order.begin());
            sel = order[((at + a.move) % count + count) % count];
        } else if (a.move != 0 && !items.empty()) {
            const int dir = a.move < 0 ? -1 : 1;
            for (int steps = 0; steps < std::abs(a.move); ++steps) {
                for (std::size_t tries = 0; tries < items.size(); ++tries) {
                    sel = (sel + dir + static_cast<int>(items.size())) % static_cast<int>(items.size());
                    if (items[static_cast<std::size_t>(sel)].Selectable()) break;
                }
            }
        }
        clamp_to_item();
        if (sel != previous_selection && (a.move != 0 || a.click)) Tick();
        if (!items.empty()) {
            Item& item = items[static_cast<std::size_t>(sel)];
            if (page_ == Page::Items && item.id.starts_with("give_")) {
                picker_item_ = std::atoi(item.id.c_str() + 5);
                ChangePickerQuantity(a.change);
            }
            if (a.change != 0 && item.change) item.change(a.change);
            if (a.erase && item.erase) item.erase();
            if (a.enter) {
                if (item.kind == Item::Text) {
                    if (page_ == Page::Items && a.pad) OpenSearchKeyboard(window);
                    else BeginEdit(window, item);
                } else if (item.pick_option && !item.toggle && !item.slider) {
                    OpenChoice(item);
                } else if (item.act) {
                    item.act();
                }
            }
        }
        if (a.back) {
            if (page_ == Page::Import) {
                SetPage(Page::Saves);
            } else if (page_ == Page::Items) {
                SetPage(Page::Mods);
            } else if (page_ == Page::Password) {
                SetPage(Page::Rooms);
            } else if (page_ == Page::Rooms) {
                SetPage(Page::Online);
            } else {
                Toggle(window);
            }
        }
    }

    SDL_Window* window_ = nullptr;
    bool l3_ = false, r3_ = false;  // the stick clicks held: both open and close the menu
    int dpad_move_ = 0, dpad_change_ = 0, stick_move_ = 0, stick_change_ = 0;
    Uint64 next_repeat_ms_ = 0;
    Uint32 pad_held_ = 0;            // pad buttons seen down (duplicate filter in OnEvent)
    Uint64 pad_last_down_[32] = {};  // SDL_GetTicks of each button's last accepted press
    int pad_dupes_logged_ = 0;
    float wheel_rows_ = 0.0f;       // the wheel's turn not yet worth a row
    int scroll_ = -1;               // first row shown after a wheel scroll (-1: follow the marked row)
    int drag_ = -1;                 // the slider (an item's index) the mouse holds
    int hover_tab_ = -1, hover_row_ = -1;
    View view_;                     // what the last frame of the menu showed (the mouse reads its layout)

    Host host_;
    Overlay& overlay_;
    Page page_ = Page::Graphics;
    int sel_[static_cast<int>(Page::Count)] = {};
    int group_[static_cast<int>(Page::Count)] = {};
    std::string sel_id_[static_cast<int>(Page::Count)];
    bool dirty_ = true;
    std::chrono::steady_clock::time_point next_refresh_{};
    bool shown_open_ = false;
    std::vector<Line> shown_;
    View shown_view_;

    // the give-items page
    std::string item_search_, item_names_lang_;
    std::vector<std::pair<int, std::string>> item_names_;
    int item_count_ = 1, item_to_ = 0, picker_item_ = -1;

    // online
    std::string nick_, addr_, password_, host_port_, host_password_, join_password_;
    std::string message_;
    std::chrono::steady_clock::time_point message_until_{};
    mh4n::rooms::LobbyRoom pending_;

    struct Fetch {
        std::mutex mutex;
        bool busy = false, fetched = false;
        mh4n::rooms::LobbyList list;
    };
    std::shared_ptr<Fetch> fetch_ = std::make_shared<Fetch>();

    // typing
    std::string* edit_ = nullptr;
    std::string edit_backup_;
    std::size_t edit_max_ = 0;
    std::size_t edit_caret_ = 0;
    std::function<void()> edit_done_;

    // Settings saved that only the next start takes: the menu lists them until the game is closed.
    std::vector<std::string> restart_;
    std::map<std::string, std::string> restart_baseline_;
    void NeedRestart(const std::string& what) {
        if (std::find(restart_.begin(), restart_.end(), what) == restart_.end()) restart_.push_back(what);
        Say("Saved. This change applies the next time you start the game.");
    }

    // The language of the menu: the setting, or (auto) the one of Windows.
    void RefreshLanguage() {
        const std::string l = host_.value("language");
        g_spanish = l == "es" || (l != "en" && host_.value("system_language") == "es");
    }

    void Say(const std::string& text) {
        message_ = Tr(text);
        message_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(8);
        dirty_ = true;
    }

    void BeginEdit(SDL_Window* window, const Item& item) {
        if (item.target == nullptr) return;
        edit_ = item.target;
        edit_backup_ = *edit_;
        edit_max_ = item.max_length;
        edit_caret_ = edit_->size();
        edit_done_ = item.done;
        SDL_StartTextInput(window);
    }
    static std::size_t PreviousCharacter(const std::string& text, std::size_t pos) {
        if (pos > 0) --pos;
        while (pos > 0 && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80) --pos;
        return pos;
    }
    static std::size_t NextCharacter(const std::string& text, std::size_t pos) {
        if (pos < text.size()) ++pos;
        while (pos < text.size() && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80) ++pos;
        return pos;
    }
    void SearchChanged() {
        if (edit_ == &item_search_) { scroll_ = -1; picker_item_ = -1; }
    }
    void InsertText(const char* text) {
        const std::string input = Plain(text);
        std::size_t count = std::min(input.size(), edit_max_ - std::min(edit_max_, edit_->size()));
        while (count > 0 && count < input.size() && (static_cast<unsigned char>(input[count]) & 0xC0) == 0x80) --count;
        edit_->insert(edit_caret_, input, 0, count);
        edit_caret_ += count;
        SearchChanged();
        if (count > 0 && search_keyboard_) Tick(true);
        dirty_ = true;
    }
    void EndEdit(SDL_Window* window, bool accept) {
        if (edit_ == nullptr) return;
        if (!accept) *edit_ = edit_backup_;
        std::function<void()> done = std::move(edit_done_);
        edit_ = nullptr;
        edit_done_ = nullptr;
        SDL_StopTextInput(window);
        if (accept && done) done();
    }
    void FocusPicker(int choice) {
        const int page = static_cast<int>(Page::Items);
        sel_[page] = choice;
        sel_id_[page].clear();
        dirty_ = true;
    }
    void ChangePickerQuantity(int delta) {
        const int next = std::clamp(item_count_ + delta, 1, 99);
        if (next != item_count_) {
            item_count_ = next;
            Tick(true);
        }
    }
    void OpenSearchKeyboard(SDL_Window* window) {
        if (edit_ == nullptr) BeginEdit(window, TextField("Search item", &item_search_, 24));
        edit_backup_ = item_search_;
        search_keyboard_ = true;
        keyboard_page_ = 0;
        keyboard_selection_ = 14;
        FocusPicker(0);
        Tick(true);
    }
    void FinishPickerSearch(SDL_Window* window, bool accept) {
        const bool on_screen = search_keyboard_;
        EndEdit(window, accept);
        search_keyboard_ = false;
        scroll_ = -1;
        picker_item_ = -1;
        const auto items = accept ? Build() : std::vector<Item>{};
        FocusPicker(static_cast<int>(items.size()) > kPickerControls && items[kPickerControls].Selectable() ? kPickerControls : 0);
        if (on_screen) Tick(true);
    }
    static std::string SearchKeyText(int page, int index) {
        static const char* const rows[][4] = {
            {"1234567890", "qwertyuiop", "asdfghjklñ", "zxcvbnm,.-"},
            {"1234567890", "QWERTYUIOP", "ASDFGHJKLÑ", "ZXCVBNM,.-"},
            {"!?¡¿.,:;'\"", "áéíóúüàèçê", "ÁÉÍÓÚÜÀÈÇÊ", "()[]+-=*/_"},
        };
        const std::string row = rows[page][index / 10];
        std::size_t pos = 0;
        for (int i = 0; i < index % 10; ++i) pos = NextCharacter(row, pos);
        return row.substr(pos, NextCharacter(row, pos) - pos);
    }
    void PressSearchKey(int key, SDL_Window* window) {
        switch (key) {
        case 40: keyboard_page_ = keyboard_page_ == 0 ? 1 : 0; break;
        case 41: keyboard_page_ = keyboard_page_ == 2 ? 0 : 2; break;
        case 42: InsertText(" "); return;
        case 43:
            if (edit_caret_ > 0) {
                const auto prev = PreviousCharacter(item_search_, edit_caret_);
                item_search_.erase(prev, edit_caret_ - prev);
                edit_caret_ = prev;
                SearchChanged();
            }
            break;
        case 44: FinishPickerSearch(window, false); return;
        case 45: FinishPickerSearch(window, true); return;
        default:
            const auto text = SearchKeyText(keyboard_page_, key);
            InsertText(text.c_str());
            if (keyboard_page_ == 1 && key / 10 != 0) keyboard_page_ = 0;
            return;
        }
        dirty_ = true;
        Tick(true);
    }
    void HandleSearchKeyboard(const Act& a, SDL_Window* window) {
        if (a.back) { FinishPickerSearch(window, false); return; }
        if (a.tab_step != 0 || a.group_step != 0) { PressSearchKey(41, window); return; }
        if (a.erase || a.delete_forward) { PressSearchKey(43, window); return; }
        if (a.keyboard_hit >= 0) keyboard_selection_ = a.keyboard_hit;
        if (a.enter) {
            PressSearchKey(a.pad || a.keyboard_hit >= 0 ? keyboard_selection_ : 45, window);
            return;
        }
        int row = keyboard_selection_ / 10;
        const int col = keyboard_selection_ % 10;
        const int previous = keyboard_selection_;
        if (a.move) {
            float density = 1.0f;
            const auto l = CurrentLayout(window, &density);
            const auto keyboard = SearchKeyboardOf(l.panel.x0 + l.panel.x1, l.panel.y0 + l.panel.y1);
            const auto center = [&](int key) {
                const auto rect = keyboard.Key(key);
                return (rect.x0 + rect.x1) / 2;
            };
            const float x = center(previous);
            row = (row + (a.move > 0 ? 1 : 4)) % 5;
            keyboard_selection_ = row * 10;
            const int limit = std::min(kSearchKeyCount, (row + 1) * 10);
            for (int key = row * 10 + 1; key < limit; ++key)
                if (std::fabs(center(key) - x) < std::fabs(center(keyboard_selection_) - x)) keyboard_selection_ = key;
        } else if (a.change) {
            const int count = row == 4 ? 6 : 10;
            keyboard_selection_ = row * 10 + (col + a.change + count) % count;
        }
        if (keyboard_selection_ != previous) Tick();
    }

    // ---- items -----------------------------------------------------------------------------------------------------------
    Item Choice(const std::string& label, const std::string& key, std::vector<std::string> options, bool restart = false,
                bool restart_to_default = false) {
        Item item;
        item.kind = Item::Choice;
        item.id = key;
        item.label = label;
        std::string now = host_.value(key);
        std::size_t index = 0;
        bool found = false;
        for (std::size_t i = 0; i < options.size(); ++i) {
            if (options[i] == now) {
                index = i;
                found = true;
            }
        }
        item.value = found ? options[index] : (now.empty() ? options[0] : now);
        item.toggle = options.size() == 2 && ((options[0] == "on" && options[1] == "off") || (options[0] == "off" && options[1] == "on"));
        item.on = item.value == "on";
        item.slider = key == "volume" || key == "popup_size" || key == "skip_end_hold" || key.rfind("hud_scale", 0) == 0;
        item.frac = options.size() > 1 ? static_cast<float>(found ? index : 0) / static_cast<float>(options.size() - 1) : 0.0f;
        if (item.slider && options.size() > 1) {  // where the number is between the first and the last, even if it is between steps
            const float from = static_cast<float>(std::atof(options.front().c_str())), to = static_cast<float>(std::atof(options.back().c_str()));
            if (to > from) item.frac = std::clamp((static_cast<float>(std::atof(item.value.c_str())) - from) / (to - from), 0.0f, 1.0f);
        }
        item.restart = restart;
        const std::string name = label;
        auto apply_at = [this, key, options, restart, restart_to_default, name](int next) {
            const auto& value = options[static_cast<std::size_t>(next)];
            const auto previous = host_.value(key);
            if (previous == value) return;
            host_.apply(key, value);
            // a change that the running game can't take is saved and said to wait: nothing restarts by itself
            if (restart) {
                const auto first = restart_baseline_.try_emplace(key, previous).first;
                if (first->second == value) {
                    std::erase(restart_, name);
                    restart_baseline_.erase(first);
                    Say("Saved.");
                } else NeedRestart(name);
            } else if (restart_to_default && value == "default") {
                NeedRestart(name);
            } else if (restart_to_default) {
                std::erase(restart_, name);
            }
            Tick(true);
            dirty_ = true;
        };
        auto step = [apply_at, options, index, found](int dir) {
            const int n = static_cast<int>(options.size());
            apply_at((static_cast<int>(found ? index : 0) + dir + n) % n);
        };
        item.change = step;
        item.act = [step] { step(1); };
        item.set_frac = [apply_at, options, index, found](float frac) {
            const float from = std::strtof(options.front().c_str(), nullptr), to = std::strtof(options.back().c_str(), nullptr);
            const float target = from + (to - from) * frac;
            const auto nearest = std::min_element(options.begin(), options.end(), [&](const auto& a, const auto& b) {
                return std::abs(std::strtof(a.c_str(), nullptr) - target) < std::abs(std::strtof(b.c_str(), nullptr) - target);
            });
            const int next = static_cast<int>(nearest - options.begin());
            if (next != static_cast<int>(found ? index : 0)) apply_at(next);
        };
        if (!item.toggle && !item.slider) {
            item.options = options;
            item.option = found ? static_cast<int>(index) : -1;
            item.pick_option = std::move(apply_at);
        }
        return item;
    }
    static Item Info(const std::string& text, int color = 2) {
        Item item;
        item.label = text;
        item.color = color;
        return item;
    }
    static void NextGroup(std::vector<Item>& items) {
        Item marker;
        marker.kind = Item::Group;
        items.push_back(std::move(marker));
    }
    std::vector<const char*> GroupNames() const {
        switch (page_) {
        case Page::Graphics: return {"Performance", "Screen", "HD textures", "Effects"};
        case Page::Game: return {"Quality of life", "Hunting HUD", "Audio"};
        case Page::Controls: return {"Bindings", "Shortcuts"};
        case Page::Online: return {"Join", "Host"};
        case Page::Saves: return {"Backups and restore", "Import"};
        case Page::Mods: return {"Life and damage", "Items and cheats", "Installed"};
        case Page::System: return {"Preferences"};
        default: return {};
        }
    }
    static Item Action(const std::string& label, std::function<void()> act, const std::string& cap = "Accept") {
        Item item;
        item.kind = Item::Action;
        item.id = label;
        item.label = label;
        item.cap = cap;
        item.act = std::move(act);
        return item;
    }
    static Item TextField(const std::string& label, std::string* target, std::size_t max_length, bool secret = false,
                          std::function<void()> done = nullptr) {
        Item item;
        item.kind = Item::Text;
        item.id = label;
        item.label = label;
        item.target = target;
        item.max_length = max_length;
        item.secret = secret;
        item.done = std::move(done);
        return item;
    }

    static std::vector<std::string> Numbers(int from, int to, int step) {
        std::vector<std::string> v;
        for (int n = from; n <= to; n += step) v.push_back(std::to_string(n));
        return v;
    }

    // What a row says about itself when it is marked.
    static std::string HelpFor(const std::string& id) {
        static const std::pair<const char*, const char*> kHelp[] = {
            {"fullscreen", "Borderless fullscreen on the display the window is on. F11 or Alt+Enter does the same."},
            {"vsync", "Shows each frame when your display refreshes. Off lets the game run above your display's rate, and the picture may tear."},
            {"mode", "Popup: the top screen fills the window and the touch screen pops up over it when the game needs it. The others show both screens all the time."},
            {"aspect", "Default keeps the 3DS's own 5:3 shape (black bars at the sides on a wide screen). Stretch fills the whole window. The ratios draw the picture in that shape."},
            {"widescreen", "Draws the top screen wider (more of the scene at the sides, not stretched): Match fits your window, or pick a shape. Experimental: check hunts, cutscenes and menus. Needs a restart."},
            {"qol_flex_cancel", "After a potion or a ration, moving, rolling or any other action ends the flex at once. What you drank still works; standing still, the flex plays whole."},
            {"qol_sharpen_cancel", "B while sharpening rolls out of it, as in later Monster Hunter games."},
            {"qol_rewards_no_limit", "The rewards screen after a quest no longer counts down: take your time choosing."},
            {"rewards_send_all", "Choosing Send to Item Box on the rewards screen, or for what the Felyne comrades bring, sends everything that fits at once."},
            {"key_quests", "The quest boards mark each star's key quests with a diamond: empty and red while to be done, filled and green once cleared."},
            {"antialiasing", "The game's own anti-aliasing, which smooths the edges. Off saves its pass; at a high internal resolution the edges stay fine."},
            {"bloom", "The glow over the bright parts of the picture. Off: sharper, with more contrast, and a little faster."},
            {"motion_blur", "The blending of earlier frames that some effects add."},
            {"depth_of_field", "The focus blur of cutscenes. For now they stay sharp with it. Off skips its work, a little faster."},
            {"radial_blur", "The zoom blur around a roaring monster, and in the cutscenes that use it."},
            {"haze", "The heat shimmer of hot areas."},
            {"dither", "The game's dither pattern, which hides banding on the 3DS's screens. Above 1x internal resolution it can show as a fine grid: turn it off."},
            {"fov", "How much of the scene you see: higher shows more around the hunter, lower less. 1.0 is the 3DS's. It applies at once."},
            {"kick", "A 3DS button for the kick, which on a 3DS only the touch screen's panel does. With the Circle Pad Pro bindings, ZR is the usual one. Off: only the touch panel."},
            {"target", "A 3DS button for the target camera panel: a press puts the camera on the monster, or goes through the large monsters and then off. ZL is the usual one. Off: only the touch panel."},
            {"skip_end", "Buttons held together to end the wait before the return (the carving time) as if it had run out. Online it ends once every player with the port has held them. ZL and ZR are the Circle Pad Pro's: they are the keys or buttons you set in Controls."},
            {"skip_end_hold", "How many seconds those buttons are held, so nobody ends the quest by accident."},
            {"hide_help", "Hides the game's help box (the black box with a line of text a menu shows for the selected row). It overlaps some menus and, on the title screen, made the touch screen pop up for a single line."},
            {"touch_show", "When the touch screen's popup appears: when the game needs it (auto), always, or never. F2 shows or hides it by hand."},
            {"popup_size", "The height of the touch screen's popup, as a percentage of the window's height."},
            {"popup_corner", "The corner of the window where the touch screen's popup sits."},
            {"upscaler", "AMD FidelityFX Super Resolution 1.0: the game is drawn at a lower internal resolution and brought up to your window's size, sharpened. Costs the GPU much less than drawing at the full resolution. Best with Internal resolution on auto."},
            {"fsr_quality", "How much lower the internal resolution is than your window with FSR on and Internal resolution on auto: Ultra quality 1.3x, Quality 1.5x, Balanced 1.7x, Performance 2x. Needs a restart."},
            {"hd_texture_max", "A texture of an HD pack larger than this (on its longer side) is reduced before it is loaded: it takes less video memory and loads faster, with less detail. Off: no limit. Needs a restart."},
            {"scale", "How sharp the 3D scene, the HUD and the text are drawn: a multiple of the 3DS top screen's 400 x 240. Auto picks the one closest to your window."},
            {"fps_counter", "Shows the game's frame rate in the top-left corner."},
            {"hud_parts", "A size of its own for each part of the hunting HUD (clock, bars, sharpness, party, map, target camera, item bar), on top of the general one. Off: only the general size is used."},
            {"hud_scale", "A mod of this program: draws the hunting HUD smaller, from 100% (the game's own size) down to 40%. Each part keeps to its corner, so the smaller it is the closer to the edges. It only changes how the HUD is drawn, so it is fine online."},
            {"qol_hold_gather", "Hold A to carve, gather, mine and catch bugs again and again until you let go, instead of pressing it each time. It only changes the controls, so it is fine online."},
            {"invincible", "A cheat: your hunter takes no damage (the health bar does not go down). It changes the game's memory: it can break an online hunt or a save. Use it at your own risk."},
            {"monster_hp_size", "The size of the monster's life plate, in percent of its normal size (50 to 200)."},
            {"monster_hp_pos", "Where the monster's life plate (and the damage meter under it) goes: top right, top left or top middle."},
            {"monster_hp_percent", "Writes the percent of life left over the bar of the monster's plate."},
            {"monster_parts", "Shows each zone's stagger and break progress and highlights the last hit. It only reads the game memory."},
            {"monster_size", "Under the monster's life bar: its size and the crown it would give on the guild card. It only reads the game memory, so it is fine online."},
            {"damage_meter", "A mod of this program: under the monster's life plate it shows the damage the monster has taken (total, damage a second over the last 10 seconds, and the last hit). It counts every drop of the monster's life, whoever dealt it, so online it also counts the other hunters. It only reads the game memory, so it is fine online."},
            {"damage_mult", "A cheat: the damage of your own hits on large monsters is multiplied (1x is off). It changes the game's memory: it can break an online hunt or a save. Use it at your own risk."},
            {"inf_items", "A cheat: what you use one at a time in a hunt is not used up (a potion, a bomb, ammo). Combining, moving or selling items counts as usual. It changes the game's memory: it can break an online hunt or a save. Use it at your own risk."},
            {"inf_sharpness", "A cheat: your weapon does not lose sharpness. Sharpening still works as usual. It changes how the game runs: it can break an online hunt. Use it at your own risk."},
            {"monster_hp", "A mod of this program, not a graphics option: it shows the life of the large monster you hurt last, top right, with its name, and how much it drops as you hit it. It only reads the game memory and changes nothing, so it is fine online."},
            {"Open the HD textures folder", "Opens the folder for HD texture packs (Azahar or Citra format). They are read when the game starts."},
            {"fps", "Caps the game's frame rate. Default is the game's own, Display matches your screen, Unlimited uses all the CPU."},
            {"effects", "Turns the game's particle effects on or off. Default leaves the game's own setting."},
            {"volume", "The volume of the game."},
            {"language", "The language of this menu. Auto follows Windows."},
            {"Nickname", "Your name in network rooms: 4 to 20 letters, digits, spaces, dots, underscores or dashes."},
            {"Public rooms >", "Lists the rooms of the community lobby (the same rooms Azahar uses). Everyone needs Monster Hunter 4 Ultimate USA 1.3.0."},
            {"Address HOST:PORT", "The address of a room, like 203.0.113.7:24872."},
            {"Room password", "The password of the room you join, if it has one. It is not saved."},
            {"Join this address", "Joins the room at that address. Then, in the game, go to the Gathering Hall and choose Local Play."},
            {"Host port (UDP)", "The UDP port your room listens on. Open it on your router so others can join."},
            {"Host password", "An optional password for the room you host. It is not saved."},
            {"host", "Opens a room on your PC and copies the address to send to your friends: a Radmin VPN, Hamachi, ZeroTier or Tailscale address if you have one (no router to open), else your local network's."},
            {"paste_join", "Joins the room whose address you copied (Ctrl+C on your friend's message)."},
            {"copy_address", "Copies the address to send to your friends again."},
            {"Leave the room", "Leaves the room you are in."},
            {"auto_backup", "Backs up your saves each time the game starts, if they changed since the last backup. The newest 5 automatic backups are kept; yours are never deleted."},
            {"Back up my saves now", "Copies your saves to the backups folder."},
            {"Resume the game", "Closes the menu and goes back to the game."},
            {"Quit the game", "Closes the game."},
            {"refresh", "Gets the list of rooms again."},
            {"Password", "The password of this room."},
            {"Join", "Joins the room with that password."},
        };
        for (const auto& [key, text] : kHelp) {
            if (id == key) return text;
        }
        return {};
    }

    std::vector<Item> Build() {
        RefreshLanguage();
        std::vector<Item> items;
        switch (page_) {
        case Page::Graphics:
            if (host_.value("graphics_backend_available") == "on") {
                auto backend = Choice("Graphics backend", "graphics_backend", {"vulkan", "d3d12"}, true);
                backend.help = Tr("Active: ") + host_.value("graphics_backend_active");
                items.push_back(std::move(backend));
            }
            items.push_back(Choice("Internal resolution", "scale", {"auto", "1", "2", "3", "4", "5", "6", "7", "8"}, true));
            items.push_back(Choice("Frame rate limit", "fps", {"default", "display", "30", "60", "82", "120", "180", "240", "300", "360", "unlimited"}));
            items.push_back(Choice("VSync", "vsync", {"on", "off"}));
#ifdef C4U_FIDELITYFX_EXPERIMENT
            if (host_.value("frame_generation_available") == "on") {
                auto fg = Choice("FSR Frame Generation", "frame_generation", {"off", "on"}, true);
                fg.help = Tr("Active at startup: ") + Tr(host_.value("frame_generation_active") == "on" ? "On" : "Off");
                items.push_back(std::move(fg));
            }
#endif
            items.push_back(Choice("FPS counter", "fps_counter", {"off", "on"}));
            NextGroup(items);
            items.push_back(Choice("Fullscreen", "fullscreen", {"on", "off"}));
            items.push_back(Choice("Screen layout", "mode", {"popup", "stacked", "overlay", "single", "side", "large"}));
            if (host_.value("mode") == "popup") {  // the top screen full, the touch screen over it when it is wanted
                items.push_back(Choice("Touch screen shows", "touch_show", {"auto", "always", "hidden"}));
                items.push_back(Choice("Touch popup size", "popup_size", Numbers(20, 70, 5)));
                items.push_back(Choice("Touch popup corner", "popup_corner", {"bottom-right", "bottom-left", "top-right", "top-left"}));
            }
            items.push_back(Choice("Hide the help boxes", "hide_help", {"off", "on"}));
            items.push_back(Choice("Widescreen", "widescreen", {"off", "match", "16:9", "16:10", "21:9"}, true));
#ifndef C4U_NO_FSR  // (a diagnostic build has no FSR: not even the rows)
            items.push_back(Choice("Upscaler (AMD FSR 1.0)", "upscaler", {"off", "fsr"}));
            items.push_back(Choice("FSR quality", "fsr_quality", {"quality", "ultra", "balanced", "performance"}, true));
#endif
            NextGroup(items);
            items.push_back(Choice("HD textures", "hd_textures", {"off", "on"}, true));
            items.push_back(Choice("HD texture size limit", "hd_texture_max", {"off", "4096", "2048", "1024", "512"}, true));
            items.push_back(Action("Open the HD textures folder", [this] {
                if (host_.action) Say(host_.action("open_textures"));
            }, "Open"));
            NextGroup(items);
            items.push_back(Choice("Anti-aliasing", "antialiasing", {"on", "off"}));
            items.push_back(Choice("Bloom", "bloom", {"on", "off"}));
            items.push_back(Choice("Motion blur", "motion_blur", {"on", "off"}));
            items.push_back(Choice("Depth of field", "depth_of_field", {"on", "off"}));
            items.push_back(Choice("Radial blur", "radial_blur", {"on", "off"}));
            items.push_back(Choice("Heat haze", "haze", {"on", "off"}));
            items.push_back(Choice("Dither", "dither", {"on", "off"}));
            items.push_back(Choice("Field of view", "fov", {"0.7", "0.8", "0.9", "1.0", "1.1", "1.2", "1.3", "1.4", "1.5"}));
            items.push_back(Choice("Particle effects", "effects", {"default", "on", "off"}, false, true));
            break;
        case Page::Game:
            BuildGame(items);
            break;
        case Page::Controls:
            BuildControls(items);
            break;
        case Page::Saves:
            BuildSaves(items);
            break;
        case Page::Mods:
            BuildMods(items);
            break;
        case Page::Audio:
            items.push_back(Choice("Volume", "volume", Numbers(0, 100, 5)));
            break;
        case Page::Online:
            BuildOnline(items);
            break;
        case Page::Items:
            BuildItems(items);
            break;
        case Page::Import:
            BuildImport(items);
            break;
        case Page::System:
            items.push_back(Choice("Language", "language", {"auto", "en", "es"}));
            items.push_back(Action("Resume the game", [this] { Toggle(window_); }, "Resume"));
            items.push_back(Action("Quit the game", [this] {
                Ask("Quit the game?", "", "Quit", [this] { host_.quit(); });
            }, "Quit"));
            items.push_back(Info("Every change is saved as soon as you make it."));
            items.push_back(Info("Open this menu with F1, or L3 + R3 on a controller."));
            break;
        case Page::Rooms:
            BuildRooms(items);
            break;
        case Page::Password: {
            items.push_back(Info(Tr("Room: ") + Plain(pending_.name), 1));
            items.push_back(TextField("Password", &join_password_, 32, true));
            items.push_back(Action("Join", [this] {
                JoinRoom(pending_.address, pending_.port, join_password_);
                join_password_.clear();
                SetPage(Page::Online);
            }, "Join"));
            break;
        }
        default: break;
        }
        auto begin = items.begin();
        auto end = std::find_if(begin, items.end(), [](const Item& row) { return row.kind == Item::Group; });
        for (int remaining = group_[static_cast<int>(page_)]; remaining > 0 && end != items.end(); --remaining) {
            begin = end + 1;
            end = std::find_if(begin, items.end(), [](const Item& row) { return row.kind == Item::Group; });
        }
        const auto begin_index = begin - items.begin();
        items.erase(end, items.end());
        items.erase(items.begin(), items.begin() + begin_index);
        for (Item& i : items) {
            if (i.help.empty()) i.help = HelpFor(i.id);
        }
        return items;
    }

    // ---- the controls page: every 3DS button with its key and its controller button; Enter on a row, then press the key
    // or the controller's button to use (a keyboard key sets the key, a controller's button or trigger sets the pad's). ----
    int capture_ = -1;  // the button (an index of kBindNames) waiting for a key or a controller's button

    void BuildControls(std::vector<Item>& items) {
        std::vector<Item> shortcuts;
        items.push_back(Info(capture_ >= 0 ? "Now press a key or a controller button.  Esc or the right mouse button cancels, Backspace puts it back."
                                           : "Enter on a button, then press the key or the controller's button you want for it.",
                             capture_ >= 0 ? 1 : 2));
        shortcuts.push_back(Choice("Kick button", "kick", {"off", "ZL", "ZR", "L", "R"}));
        shortcuts.push_back(Choice("Target camera button", "target", {"off", "ZL", "ZR", "L", "R"}));
        shortcuts.push_back(Choice("End the wait after a quest", "skip_end", {"ZL+ZR", "L+R", "L+R+X", "L+R+Y", "START+L+R", "off"}));
        shortcuts.push_back(Choice("Hold time to end the wait", "skip_end_hold", {"0.5", "1.0", "1.5", "2.0", "3.0", "4.0", "5.0"}));
        {   // MODIFIED: the skip control for cutscenes: a key and a controller button that also keep their own job in the game
            Item item;
            item.kind = Item::Action;
            item.room = true;
            item.id = "bind_skip";
            item.label = Tr("Skip a cutscene");
            item.value = capture_ == kBindCount ? Tr("Press a key or a button...") : host_.value("skip_binding");
            item.color = capture_ == kBindCount ? 1 : 0;
            item.act = [this] {
                capture_ = kBindCount;
                dirty_ = true;
            };
            item.help = Tr("The key and the controller's button that tap the Skip button of a cutscene. They keep doing what they do in the game too.");
            shortcuts.push_back(std::move(item));
        }
        for (int i = 0; i < kBindCount; ++i) {
            Item item;
            item.kind = Item::Action;
            item.room = true;  // (drawn as a label and a text on the right)
            item.id = std::string("bind_") + kBindNames[i];
            item.label = std::string(kBindNames[i]) + (i >= 10 ? " (D-pad)" : "");
            item.value = capture_ == i ? Tr("Press a key or a button...") : host_.value("bind:" + std::to_string(i));
            item.color = capture_ == i ? 1 : 0;
            item.act = [this, i] {
                capture_ = i;
                dirty_ = true;
            };
            item.help = Tr("The key and the controller's button of this 3DS button. A keyboard key you press replaces the key, a controller button or trigger replaces the controller's.");
            items.push_back(std::move(item));
        }
        items.push_back(Action("Put every control back as it was", [this] {
            Ask("Reset controls?", "", "Reset", [this] {
                capture_ = -1;
                if (host_.action) Say(host_.action("reset_controls"));
            });
        }, "Reset"));
        items.push_back(Info("The sticks: W A S D and the left stick (circle pad), O L K ; and the right stick (C-stick)."));
        NextGroup(items);
        for (Item& shortcut : shortcuts) items.push_back(std::move(shortcut));
        items.push_back(Info("F1 (the menu), F2, F3, F8 and F11 are the program's own keys."));
    }

    // What a host action answers, said in the language: a known sentence, or a sentence that ends with a name.
    void SayHost(const std::string& text) {
        static const char* const kPrefixes[] = {"Backed up as "};
        for (const char* prefix : kPrefixes) {
            if (text.rfind(prefix, 0) == 0) {
                Say(Tr(prefix) + text.substr(std::strlen(prefix)));
                return;
            }
        }
        Say(text);
    }

    // ---- the saves page: backups of the hunter's saves, and putting one back (at the next start) ----
    static std::vector<std::string> SplitLines(const std::string& text, char sep = '\n') {
        std::vector<std::string> out;
        std::size_t from = 0;
        while (from <= text.size()) {
            const std::size_t to = text.find(sep, from);
            const std::string part = text.substr(from, to == std::string::npos ? std::string::npos : to - from);
            if (!part.empty()) out.push_back(part);
            if (to == std::string::npos) break;
            from = to + 1;
        }
        return out;
    }

    void BuildSaves(std::vector<Item>& items) {
        const std::vector<std::string> info = SplitLines(host_.action ? host_.action("save_info") : "", '|');  // files|MB
        if (info.size() >= 2) items.push_back(Info(Tr("Your saves: ") + info[0] + " " + Tr("files") + ", " + info[1] + " MB.", 3));
        else items.push_back(Info("There are no saves yet. They appear when the game saves.", 2));
        const std::string pending = host_.action ? host_.action("save_pending") : "";
        if (!pending.empty()) {
            items.push_back(Info(Tr("A restore is waiting: ") + pending + ". " + Tr("It is done the next time the game starts (the saves now are backed up first)."), 1));
            items.push_back(Action("Cancel the restore", [this] {
                if (host_.action) Say(host_.action("save_unstage"));
            }, "Cancel"));
        }
        {
            Item item = Action("Back up my saves now", [this] { if (host_.action) SayHost(host_.action("save_backup")); }, "Back up");
            item.id = "save_backup";
            items.push_back(item);
        }
        items.push_back(Choice("Back up automatically at start", "auto_backup", {"on", "off"}));
        const std::vector<std::string> backups = SplitLines(host_.action ? host_.action("save_list") : "");
        items.push_back(Info(backups.empty() ? "No backups yet."
                                             : "Backups, newest first.", 2));
        for (const std::string& line : backups) {  // name|stamp|label|MB
            const std::vector<std::string> f = SplitLines(line, '|');
            if (f.size() < 4) continue;
            const std::string name = f[0];
            const std::string label = f[1] + (f[2] == "-" ? "" : " (" + Tr(f[2]) + ")");
            auto restore = Action(label, [this, name, label] {
                Ask("Restore backup?", label, "Restore", [this, name] { Say(host_.action ? host_.action("save_stage:" + name) : ""); });
            }, "Restore");
            restore.id = "backup_restore_" + name;
            restore.help = f[3] + " MB. " + Tr("It is done the next time the game starts (the saves now are backed up first).");
            items.push_back(std::move(restore));
            auto remove = Action(label, [this, name, label] {
                Ask("Delete backup?", label, "Delete", [this, name] { Say(host_.action ? host_.action("save_delete:" + name) : ""); });
            }, "Delete");
            remove.id = "backup_delete_" + name;
            items.push_back(std::move(remove));
        }
        items.push_back(Action("Open the backups folder", [this] { if (host_.action) Say(host_.action("open_backups")); }, "Open"));
        NextGroup(items);
        items.push_back(Action("Import saves from a folder...", [this] { if (host_.action) Say(host_.action("import_pick")); }, "Choose"));
        if (host_.action && !host_.action("import_pending").empty()) {
            items.push_back(Info("Import ready. Restart the game to apply it.", 1));
            items.push_back(Action("Cancel the import", [this] { if (host_.action) Say(host_.action("import_cancel")); }, "Cancel"));
        }
        items.push_back(Action("Open the saves folder", [this] { if (host_.action) Say(host_.action("open_saves")); }, "Open"));
        items.push_back(Action("Open the guild cards and quests folder", [this] { if (host_.action) Say(host_.action("open_extra")); }, "Open"));
    }

    // ---- the import page: what was found in the chosen folder -----------------------------------------------------------
    void BuildImport(std::vector<Item>& items) {
        const std::vector<std::string> lines = SplitLines(host_.action ? host_.action("import_list") : "");
        // the first line: "odd|cut|folder"; then "index|kind|why|date|files|folder"
        const std::vector<std::string> head = lines.empty() ? std::vector<std::string>() : SplitLines(lines[0], '|');
        items.push_back(Info("It goes in at the next start, after a backup.", 2));
        for (std::size_t i = 1; i < lines.size(); ++i) {
            std::vector<std::string> f;
            for (std::size_t from = 0;;) {  // (an empty "why" is a field too)
                const std::size_t to = lines[i].find('|', from);
                f.push_back(lines[i].substr(from, to == std::string::npos ? std::string::npos : to - from));
                if (to == std::string::npos) break;
                from = to + 1;
            }
            if (f.size() < 6) continue;
            const std::string index = f[0], why = f[2];
            const bool hunter = f[1] == "hunter", quests = f[1] == "quests";
            // (short: the day tells one copy from another; the whole time and the folder are in the row's help)
            std::string label = Tr(hunter ? "Hunter" : quests ? "Event and DLC quests only" : "Cards and quests");
            label += hunter ? ": " + f[4] : " (" + f[4] + ")";
            label += "  " + (f[3].size() >= 10 ? f[3].substr(5, 5) : f[3]);
            Item row = Action(label, [this, index, why, label, origin = f[5]] {
                if (why == "no-system") {
                    Say("It can't be imported: the \"system\" file is not beside it.");
                } else if (why == "no-extra") {
                    Say("It can't be imported yet: make your hunter and save once first.");
                } else if (why == "incomplete") {
                    Say("It can't be imported: you have no cards or quests yet, so all 10 files are needed.");
                } else {
                    Ask("Import saves?", label + "\n" + origin, "Import", [this, index] {
                        SayHost(host_.action ? host_.action("import_apply:" + index) : "");
                    });
                }
            }, "Import");
            row.id = "import_" + index;
            row.help = f[3] + "   " + Plain(f[5]);
            items.push_back(std::move(row));
        }
        if (lines.size() < 2) items.push_back(Info("No saves of this game were found in that folder.", 1));
        if (head.size() >= 2 && head[0] != "0") {
            items.push_back(Info(head[0] + " " + Tr("file(s) named like a save have another size."), 2));
        }
        if (head.size() >= 2 && head[1] == "1") items.push_back(Info("The folder is too big: choose a smaller one.", 1));
        items.push_back(Action("Choose another folder", [this] { if (host_.action) Say(host_.action("import_pick")); }, "Choose"));
    }

    // ---- the give-items page (a cheat): a name or a number typed, how many, where to --------------------------------------
    // Lower case, the accents of the Latin letters off (the field types plain ASCII; the names have accents).
    static std::string Fold(const std::string& in) {
        std::string out;
        for (std::size_t i = 0; i < in.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(in[i]);
            if (c < 0x80) {
                out.push_back(static_cast<char>(std::tolower(c)));
            } else if (c == 0xC3 && i + 1 < in.size()) {
                const unsigned char d = static_cast<unsigned char>(in[++i]) | 0x20;  // (the small letter of the pair)
                if (d >= 0xA0 && d <= 0xA5) out.push_back('a');
                else if (d == 0xA7) out.push_back('c');
                else if (d >= 0xA8 && d <= 0xAB) out.push_back('e');
                else if (d >= 0xAC && d <= 0xAF) out.push_back('i');
                else if (d == 0xB1) out.push_back('n');
                else if (d >= 0xB2 && d <= 0xB6) out.push_back('o');
                else if (d >= 0xB9 && d <= 0xBC) out.push_back('u');
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
        return out;
    }

    void LoadItemNames() {
        const std::string lang = g_spanish ? "spa" : "eng";
        if (item_names_lang_ == lang || !host_.action) return;
        item_names_lang_ = lang;
        item_names_.clear();
        for (const std::string& line : SplitLines(host_.action("item_names:" + lang))) {  // "number|name"
            const std::size_t bar = line.find('|');
            if (bar != std::string::npos) item_names_.emplace_back(std::atoi(line.c_str()), line.substr(bar + 1));
        }
    }

    // A row that steps through a few values kept by the menu (not a setting of the file).
    Item Stepper(const std::string& label, int* index, std::vector<std::string> options) {
        Item item;
        item.kind = Item::Choice;
        item.id = label;
        item.label = label;
        const int n = static_cast<int>(options.size());
        *index = std::clamp(*index, 0, n - 1);
        item.value = options[static_cast<std::size_t>(*index)];
        item.change = [this, index, n](int dir) {
            *index = (*index + dir + n) % n;
            dirty_ = true;
        };
        item.act = [change = item.change] { change(1); };
        return item;
    }

    void BuildItems(std::vector<Item>& items) {
        LoadItemNames();
        items.push_back(TextField("Search item", &item_search_, 24));
        Item quantity;
        quantity.kind = Item::Choice;
        quantity.id = quantity.label = "How many";
        quantity.value = std::to_string(item_count_);
        quantity.change = [this](int delta) { item_count_ = std::clamp(item_count_ + delta, 1, 99); };
        quantity.act = [this] { item_count_ = item_count_ == 99 ? 1 : 99; };
        items.push_back(std::move(quantity));
        items.push_back(Stepper("Put them in", &item_to_, {"Item box", "Pouch"}));
        items.push_back(Action("Add", [this] { AddPickedItem(picker_item_); }, "Add"));
        items.push_back(Action("Close", [this] { SetPage(Page::Mods); }, "Close"));

        const std::string wanted = Fold(item_search_);
        int typed = 0;
        if (!wanted.empty() && wanted.size() <= 6 && wanted.find_first_not_of("0123456789") == std::string::npos) {
            typed = std::atoi(wanted.c_str());
        }
        std::vector<std::pair<int, std::string>> found, inside;  // names that begin with it first
        for (const auto& [id, name] : item_names_) {
            const std::size_t at = wanted.empty() ? 0 : Fold(name).find(wanted);
            if (typed == id && typed > 0) found.insert(found.begin(), {id, name});
            else if (at == 0) found.emplace_back(id, name);
            else if (at != std::string::npos) inside.emplace_back(id, name);
        }
        found.insert(found.end(), inside.begin(), inside.end());
        if (item_names_.empty() && typed > 0) found.emplace_back(typed, "item");
        if (std::none_of(found.begin(), found.end(), [this](const auto& item) { return item.first == picker_item_; })) {
            picker_item_ = found.empty() ? -1 : found.front().first;
        }
        if (found.empty()) items.push_back(Info(item_names_.empty() ? "No item names: type an item's number." : "No item has that name.", 1));
        for (const auto& [id, name] : found) {
            Item row = Action(name, [this, id] { AddPickedItem(id); });
            row.id = "give_" + std::to_string(id);
            row.room = true;
            row.value = "#" + std::to_string(id);
            items.push_back(std::move(row));
        }
    }

    void AddPickedItem(int id) {
        if (id < 0 || !host_.action) return;
        const std::string said = host_.action("give:" + std::to_string(id) + ":" + std::to_string(item_count_) +
                                              (item_to_ == 0 ? ":box" : ":pouch"));
        if (!said.empty()) Say(said);
    }

    void BuildGame(std::vector<Item>& items) {
        items.push_back(Choice("Hold A to gather (comfort)", "qol_hold_gather", {"off", "on"}));
        items.push_back(Choice("Cancel the flex after a drink (comfort)", "qol_flex_cancel", {"off", "on"}));
        items.push_back(Choice("Cancel sharpening with B (comfort)", "qol_sharpen_cancel", {"off", "on"}));
        items.push_back(Choice("No time limit on the rewards (comfort)", "qol_rewards_no_limit", {"off", "on"}));
        items.push_back(Choice("Send all the rewards to the box (comfort)", "rewards_send_all", {"off", "on"}));
        items.push_back(Choice("Mark the key quests (comfort)", "key_quests", {"off", "on"}));
        NextGroup(items);
        items.push_back(Choice("Hunting HUD size (mod)", "hud_scale", Numbers(40, 100, 5)));
        items.push_back(Choice("Adjust each HUD part", "hud_parts", {"off", "on"}));
        if (host_.value("hud_parts") == "on") {
            items.push_back(Choice("   Clock", "hud_scale_clock", Numbers(40, 100, 5)));
            items.push_back(Choice("   Health and stamina bars", "hud_scale_bars", Numbers(40, 100, 5)));
            items.push_back(Choice("   Sharpness and weapon gauge", "hud_scale_sharpness", Numbers(40, 100, 5)));
            items.push_back(Choice("   Party name plates", "hud_scale_party", Numbers(40, 100, 5)));
            items.push_back(Choice("   Area map", "hud_scale_map", Numbers(40, 100, 5)));
            items.push_back(Choice("   Target camera", "hud_scale_target", Numbers(40, 100, 5)));
            items.push_back(Choice("   Item bar", "hud_scale_items", Numbers(40, 100, 5)));
        }
        NextGroup(items);
        items.push_back(Choice("Volume", "volume", Numbers(0, 100, 5)));
    }

    void BuildMods(std::vector<Item>& items) {
        const std::vector<std::string> mods = SplitLines(host_.action ? host_.action("mods_list") : "");  // name|flags|on
        items.push_back(Choice("Monster life bar (mod)", "monster_hp", {"off", "on"}));
        items.push_back(Choice("Damage meter (mod)", "damage_meter", {"off", "on"}));
        items.push_back(Action("Move the panels", [this] {
            if (host_.action) host_.action("move_panels");
            Toggle(window_);
        }, "Move"));
        items.push_back(Action("Reset panel positions", [this] {
            Ask("Reset panel positions?", "", "Reset", [this] {
                if (host_.action) Say(host_.action("reset_panels"));
            });
        }, "Reset"));
        if (host_.value("monster_hp") == "on" || host_.value("damage_meter") == "on") {
            items.push_back(Choice("   Life bar size", "monster_hp_size", Numbers(50, 200, 10)));
            items.push_back(Choice("   Life bar position", "monster_hp_pos", {"right", "left", "middle"}));
        }
        if (host_.value("monster_hp") == "on") {
            items.push_back(Choice("   Percent of life on the bar", "monster_hp_percent", {"off", "on"}));
            items.push_back(Choice("   Size and crown", "monster_size", {"off", "on"}));
            items.push_back(Choice("   Part breaks", "monster_parts", {"off", "on"}));
        }
        NextGroup(items);
        {
            Item give = Action("Give items (cheat) >", [this] {
                SetPage(Page::Items);
                FocusPicker(0);
                if (input_ != Input::Pad) BeginEdit(window_, TextField("Search item", &item_search_, 24));
            }, "Open");
            give.help = Tr("A cheat: puts the item you choose in the item box (in a village) or in your pouch (in a quest). It changes the game's memory and your save keeps it: back up your saves first.");
            items.push_back(std::move(give));
        }
        items.push_back(Choice("Invincible (cheat)", "invincible", {"off", "on"}));
        items.push_back(Choice("Infinite items (cheat)", "inf_items", {"off", "on"}));
        items.push_back(Choice("Infinite sharpness (cheat)", "inf_sharpness", {"off", "on"}));
        items.push_back(Choice("Damage multiplier (cheat)", "damage_mult", {"1", "1.5", "2", "3", "5", "10"}));
        NextGroup(items);
        items.push_back(Info("Mods you add change the game's files. A change applies the next time the game starts.", 2));
        if (mods.empty()) {
            items.push_back(Info("No mods yet. Drop a mod's folder or .zip on this window, or open the folder and copy it there.", 1));
        }
        for (std::size_t i = 0; i < mods.size(); ++i) {
            const std::vector<std::string> f = SplitLines(mods[i], '|');
            if (f.size() < 3) continue;
            const std::string name = f[0];
            const bool code = f[1].find('c') != std::string::npos, on = f[2] == "1";
            Item item;
            item.kind = Item::Choice;
            item.id = "mod_" + name;
            item.label = Plain(name) + (code ? " (code)" : "");
            item.toggle = true;
            item.on = on;
            item.value = on ? "on" : "off";
            const auto set = [this, name, code](bool want) {
                if (want && code) {
                    Say("This mod changes the game's code: it needs the game's library built with it, which this program does not do.");
                    return;
                }
                if (host_.action) host_.action(std::string("mods_set:") + name + ":" + (want ? "on" : "off"));
                NeedRestart("Mods");
                dirty_ = true;
            };
            item.change = [set, on](int dir) { set(dir > 0 ? true : dir < 0 ? false : !on); };
            item.act = [set, on] { set(!on); };
            item.help = code ? Tr("A code mod: it changes the game's code, so the game's library would have to be built with it. It can be turned off here, not on.")
                             : Tr("Turns this mod on or off. Where two mods change the same file, the one lower in the list wins.");
            items.push_back(std::move(item));
            if (i > 0) {
                Item up = Action("  " + Plain(name) + Tr(": move up"), [this, name] { if (host_.action) host_.action("mods_move:" + name + ":-1"); NeedRestart("Mods"); }, "Up");
                up.id = "modup_" + name;
                items.push_back(std::move(up));
            }
            if (i + 1 < mods.size()) {
                Item down = Action("  " + Plain(name) + Tr(": move down"), [this, name] { if (host_.action) host_.action("mods_move:" + name + ":1"); NeedRestart("Mods"); }, "Down");
                down.id = "moddown_" + name;
                items.push_back(std::move(down));
            }
        }
        items.push_back(Action("Open the mods folder", [this] { if (host_.action) Say(host_.action("open_mods")); }, "Open"));
    }

    // While a button waits for its key: true when the event was taken.
    bool Capture(const SDL_Event& e) {
        const bool skip_capture = capture_ == kBindCount;  // MODIFIED: the skip control (skip_key / skip_pad), not a 3DS button's
        const std::string name = skip_capture ? "skip" : Lower(kBindNames[capture_]);
        const std::string key_setting = skip_capture ? "skip_key" : "key_" + name;
        const std::string pad_setting = skip_capture ? "skip_pad" : "pad_" + name;
        const auto finish = [this] {
            capture_ = -1;
            dirty_ = true;
        };
        if (e.type == SDL_EVENT_KEY_DOWN) {
            if (e.key.repeat) return true;
            if (e.key.key == SDLK_ESCAPE) {
                finish();
            } else if (e.key.key == SDLK_BACKSPACE || e.key.key == SDLK_DELETE) {
                host_.apply(key_setting, "");
                host_.apply(pad_setting, "");
                Say("Put back as it was.");
                finish();
            } else if (e.key.key == SDLK_F1) {
                return false;  // F1 closes the menu
            } else if (ReservedKey(e.key.key)) {
                Say(Tr("That key is used by the program (menu, touch popup, log mark, full screen). Press another one."));
            } else {
                const char* key = skip_capture ? SDL_GetKeyName(e.key.key) : SDL_GetScancodeName(e.key.scancode);
                if (key != nullptr && *key != '\0') {
                    host_.apply(key_setting, key);
                    Say(Tr("Saved: ") + key);
                }
                finish();
            }
            return true;
        }
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            if (e.button.button == SDL_BUTTON_RIGHT) finish();
            return true;
        }
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            if (e.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE) {
                finish();  // (the Guide button cancels: a controller alone can get out)
            } else {
                host_.apply(pad_setting, "b" + std::to_string(static_cast<int>(e.gbutton.button)));
                Say("Saved.");
                finish();
            }
            return true;
        }
        if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
            if (std::abs(static_cast<int>(e.gaxis.value)) > 26000) {
                host_.apply(pad_setting, "a" + std::to_string(static_cast<int>(e.gaxis.axis)) + (e.gaxis.value > 0 ? "+" : "-"));
                Say("Saved.");
                finish();
            }
            return true;
        }
        return e.type == SDL_EVENT_GAMEPAD_BUTTON_UP || e.type == SDL_EVENT_TEXT_INPUT;
    }

    void BuildOnline(std::vector<Item>& items) {
        using mh4n::rooms::State;
        const mh4n::rooms::Status st = mh4n::rooms::GetStatus();
        if (st.state == State::Joined || st.state == State::Moderator) {
            items.push_back(Info(Tr("In room: ") + Plain(st.room.name) + " (" + std::to_string(st.members.size()) + " " + Tr("members") + ")", 3));
            std::string who;
            for (const auto& m : st.members) who += (who.empty() ? "" : ", ") + Plain(m.nickname);
            items.push_back(Info("  " + who));
        } else if (st.state == State::Joining) {
            items.push_back(Info(Tr("Joining ") + Plain(st.host) + (st.waiting_for_console ? Tr(" (waiting for the game)") : "..."), 1));
        } else if (st.error != mh4n::rooms::Error::None) {
            items.push_back(Info(Tr("Not in a room: ") + mh4n::rooms::ErrorMessage(st.error), 4));
        } else {
            items.push_back(Info("Not in a room."));
        }
        items.push_back(TextField("Nickname", &nick_, 20, false, [this] { host_.apply("nick", nick_); }));
        {
            Item paste = Action("Join with the copied address", [this] {
                const std::string text = host_.action ? host_.action("paste") : std::string();
                std::string host;
                unsigned port = 0;
                if (!netaddr::ParseHostPort(text, host, port, mh4n::rooms::kDefaultPort)) {
                    Say("Copy the address your friend sent (like 26.1.2.3:24872) and try again.");
                    return;
                }
                addr_ = host + ":" + std::to_string(port);
                host_.apply("join_address", addr_);
                JoinRoom(host, static_cast<std::uint16_t>(port), password_);
            }, "Join");
            paste.id = "paste_join";
            items.push_back(paste);
        }
        {
            Item i = Action("Public rooms >", [this] {
                SetPage(Page::Rooms);
                StartFetch(false);
            }, "Open");
            items.push_back(i);
        }
        // by hand: an address typed, a port, passwords
        items.push_back(TextField("Address HOST:PORT", &addr_, 64, false, [this] { host_.apply("join_address", addr_); }));
        items.push_back(TextField("Room password", &password_, 32, true));
        items.push_back(Action("Join this address", [this] {
            std::string host;
            unsigned port = 0;
            if (!netaddr::ParseHostPort(addr_, host, port, mh4n::rooms::kDefaultPort)) {
                Say("Type the address as HOST:PORT.");
                return;
            }
            JoinRoom(host, static_cast<std::uint16_t>(port), password_);
        }, "Join"));
        items.push_back(Action("Leave the room", [this] {
            mh4n::rooms::Leave();
            Say("Left the room.");
        }, "Leave"));
        items.push_back(Info("Then, in the game: Gathering Hall, Local Play."));
        NextGroup(items);
        if (st.hosting) {
            const auto shared = ShareAddresses();
            items.push_back(Info(Tr("Hosting. Send one of these addresses to your friends:"), 3));
            for (const auto& [ip, where, vpn] : shared) {
                (void)vpn;
                items.push_back(Info("  " + ip + ":" + std::to_string(st.hosted_port) + "  (" + Tr(where) + ")", 3));
            }
            if (shared.empty()) items.push_back(Info(Tr("No VPN or local network found: friends need your public IP and the port open on your router."), 4));
            Item copy = Action("Copy the address", [this, port = st.hosted_port] { CopyAddress(port); }, "Copy");
            copy.id = "copy_address";
            items.push_back(copy);
        }
        items.push_back(TextField("Host port (UDP)", &host_port_, 5, false, [this] { host_.apply("host_port", host_port_); }));
        items.push_back(TextField("Host password", &host_password_, 32, true));
        {   // the easy way: one click to host (the address to send is copied), one click to join with a pasted address
            Item host = Action(st.hosting ? "Close the room I host" : "Host a room", [this, hosting = st.hosting] {
                if (hosting) {
                    mh4n::rooms::Leave();
                    mh4n::rooms::CloseRoom();
                    Say("Room closed.");
                    return;
                }
                const int port = std::atoi(host_port_.c_str());
                if (port <= 0 || port > 65535 || !mh4n::rooms::ValidNickname(nick_)) {
                    Say(mh4n::rooms::ValidNickname(nick_) ? "The port must be 1 to 65535." : "Nickname: 4 to 20 letters, digits, spaces, dots, underscores or dashes.");
                    return;
                }
                mh4n::rooms::HostRequest room;
                room.port = static_cast<std::uint16_t>(port);
                room.name = "Caravan4URecomp room";
                room.slots = 16;
                room.password = host_password_;
                room.host_username = nick_;
                std::string error;
                if (!mh4n::rooms::Host(room, &error)) {
                    Say(error);
                    return;
                }
                JoinRoom("127.0.0.1", room.port, host_password_);
                share_at_ = {};  // look at the adapters again
                CopyAddress(static_cast<unsigned>(port));
            }, st.hosting ? "Close" : "Host");
            host.id = "host";
            items.push_back(host);
        }
    }

    // The addresses a friend can reach this PC on (ip, where, virtual network), asked of the shell and kept a few seconds.
    struct Shared {
        std::string ip, where;
        bool vpn = false;
    };
    std::vector<Shared> shared_;
    std::chrono::steady_clock::time_point share_at_{};
    std::vector<Shared> ShareAddresses() {
        const auto now = std::chrono::steady_clock::now();
        if (share_at_ == std::chrono::steady_clock::time_point{} || now - share_at_ > std::chrono::seconds(4)) {
            share_at_ = now;
            shared_.clear();
            const std::string text = host_.action ? host_.action("addresses") : std::string();
            std::size_t from = 0;
            while (from < text.size()) {
                std::size_t end = text.find('\n', from);
                if (end == std::string::npos) end = text.size();
                const std::string line = text.substr(from, end - from);
                from = end + 1;
                const auto p1 = line.find('|'), p2 = line.rfind('|');
                if (p1 == std::string::npos || p2 == p1) continue;
                shared_.push_back({line.substr(0, p1), line.substr(p1 + 1, p2 - p1 - 1), line.substr(p2 + 1) == "1"});
            }
        }
        return shared_;
    }

    // Copies the best address (a virtual network's, else the local network's) with the port, and says so.
    void CopyAddress(unsigned port) {
        const auto shared = ShareAddresses();
        if (shared.empty()) {
            Say(Tr("Hosting. No VPN or local network found: friends need your public IP and the port open on your router."));
            return;
        }
        const std::string text = shared.front().ip + ":" + std::to_string(port);
        if (host_.action) host_.action("copy:" + text);
        Say(Tr("Hosting. Address copied: ") + text + " (" + Tr(shared.front().where) + "). " + Tr("Send it to your friends."));
    }

    void StartFetch(bool force) {
        std::shared_ptr<Fetch> fetch = fetch_;
        {
            std::lock_guard lock(fetch->mutex);
            if (fetch->busy || (fetch->fetched && !force)) return;
            fetch->busy = true;
        }
        std::string url = host_.value("lobby");
        std::thread([fetch, url] {
            mh4n::rooms::LobbyList list = mh4n::rooms::FetchLobby(url, mh4n::rooms::kMh4uUsa, 10000);
            std::lock_guard lock(fetch->mutex);
            fetch->list = std::move(list);
            fetch->busy = false;
            fetch->fetched = true;
        }).detach();
    }

    void BuildRooms(std::vector<Item>& items) {
        std::shared_ptr<Fetch> fetch = fetch_;
        std::lock_guard lock(fetch->mutex);
        Item refresh = Action(fetch->busy ? "Refreshing..." : "Refresh the list", [this] { StartFetch(true); }, "Refresh");
        refresh.id = "refresh";
        items.push_back(refresh);
        if (fetch->busy && !fetch->fetched) {
            items.push_back(Info("Loading the list of rooms...", 1));
            return;
        }
        if (!fetch->list.ok) {
            items.push_back(Info(Plain(fetch->list.error), 4));
            return;
        }
        items.push_back(Info("* marks the rooms set up for MH4U, and they come first. You need MH4U USA 1.3.0."));
        for (const mh4n::rooms::LobbyRoom& room : fetch->list.rooms) {
            Item i;
            i.kind = Item::Action;
            i.room = true;
            i.label = (room.preferred ? "* " : "") + Plain(room.name);  // * = a room set up for MH4U
            i.value = std::to_string(room.players.size()) + "/" + std::to_string(room.max_players);
            i.locked = room.password;
            i.color = room.preferred ? 0 : 2;
            i.id = room.address + ":" + std::to_string(room.port) + room.name;
            i.help = "Joins this room. Rooms with a password ask for it first.";
            i.act = [this, room] {
                if (room.password) {
                    pending_ = room;
                    join_password_.clear();
                    SetPage(Page::Password);
                } else {
                    JoinRoom(room.address, room.port, "");
                    SetPage(Page::Online);
                }
            };
            items.push_back(i);
        }
    }

    void JoinRoom(const std::string& host, std::uint16_t port, const std::string& password) {
        if (!mh4n::rooms::ValidNickname(nick_)) {
            Say("Nickname: 4 to 20 letters, digits, spaces, dots, underscores or dashes.");
            return;
        }
        mh4n::rooms::JoinRequest request;
        request.host = host;
        request.port = port;
        request.nickname = nick_;
        request.password = password;
        std::string error;
        if (!mh4n::rooms::Join(request, &error)) {
            Say(error);
        } else {
            Say(Tr("Joining ") + host + ":" + std::to_string(port) + "...");
        }
    }

    // The selection follows its item by id when the rows change (a status line appears above it), else it is clamped to a
    // row that can be chosen.
    void SyncSelection(const std::vector<Item>& items) {
        int& sel = sel_[static_cast<int>(page_)];
        std::string& id = sel_id_[static_cast<int>(page_)];
        if (!id.empty()) {
            for (std::size_t i = 0; i < items.size(); ++i) {
                if (items[i].id == id && items[i].Selectable()) {
                    sel = static_cast<int>(i);
                    return;
                }
            }
        }
        sel = std::clamp(sel, 0, std::max(0, static_cast<int>(items.size()) - 1));
        if (!items.empty() && !items[static_cast<std::size_t>(sel)].Selectable()) {  // the first thing that can be chosen
            for (std::size_t i = 0; i < items.size(); ++i) {
                if (items[i].Selectable()) {
                    sel = static_cast<int>(i);
                    break;
                }
            }
        }
        if (!items.empty()) id = items[static_cast<std::size_t>(sel)].id;
    }

    // The text of an option's value: its name in the language, or the value with a capital.
    // "3x  (1200 x 720)": the multiple of the 3DS's top screen (400 x 240) and the size it comes to; auto says which it chose.
    static std::string ScaleText(const std::string& value, int auto_scale) {
        const bool automatic = value == "auto";
        const int n = automatic ? auto_scale : std::atoi(value.c_str());
        if (n < 1) return Tr("auto");
        const std::string size = std::to_string(n) + "x  (" + std::to_string(400 * n) + " \xC3\x97 " + std::to_string(240 * n) + ")";
        return automatic ? Tr("Auto") + "  " + size : size;
    }

    static std::string Shown(const Item& item, int auto_scale) {
        if (item.id == "language") return item.value == "en" ? "English" : item.value == "es" ? "Espa\xC3\xB1ol" : Tr("auto");
        if (item.id == "scale") return ScaleText(item.value, auto_scale);
        const std::string t = Tr(item.value);
        return t != item.value ? t : Capital(item.value);
    }

    static std::string Capital(std::string s) {
        if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
        return s;
    }

    // ---- the picture -----------------------------------------------------------------------------------------------------
    // The page as the look draws it (a View) and, for when that can't be drawn, as plain lines of text.
    void Render(std::vector<Line>* out_lines, View* out_view) {
        static const char* const kTitles[] = {"Graphics", "Game", "Controls", "Audio", "Online", "Saves", "Mods", "System", "Public rooms", "Room password", "Give items (cheat)", "Import saves"};
        RefreshLanguage();
        std::vector<Item> items = Build();
        SyncSelection(items);
        const int sel = sel_[static_cast<int>(page_)];
        const auto now = std::chrono::steady_clock::now();

        View view;
        view.open = true;
        view.picker = page_ == Page::Items;
        view.title = Tr(kTitles[static_cast<int>(page_)]);
        view.sections = Tr("Sections");
        for (int t = 0; t < kTabCount; ++t) view.tabs.push_back(Tr(kTabNames[t]));
        for (const auto name : GroupNames()) view.groups.push_back(Tr(name));
        view.group = group_[static_cast<int>(page_)];
        if (input_ == Input::Pad) {
            const auto pad = host_.value("controller_family");
            const bool ps = input_pad_ == SDL_GAMEPAD_TYPE_PS3 || input_pad_ == SDL_GAMEPAD_TYPE_PS4 || input_pad_ == SDL_GAMEPAD_TYPE_PS5 ||
                            (input_pad_ == SDL_GAMEPAD_TYPE_UNKNOWN && pad == "ps");
            const bool nintendo = input_pad_ == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO ||
                                  input_pad_ == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT ||
                                  input_pad_ == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT ||
                                  input_pad_ == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR ||
                                  (input_pad_ == SDL_GAMEPAD_TYPE_UNKNOWN && pad == "nintendo");
            view.section_previous = ps ? "L1" : nintendo ? "L" : "LB";
            view.section_next = ps ? "R1" : nintendo ? "R" : "RB";
            view.group_previous = ps ? "L2" : nintendo ? "ZL" : "LT";
            view.group_next = ps ? "R2" : nintendo ? "ZR" : "RT";
            view.keys = {{view.section_previous + "/" + view.section_next, Tr("Section")}, {Tr("D-pad"), Tr("Navigate")},
                         {ps ? "ps-cross" : nintendo ? "B" : "A", Tr("Accept")}, {ps ? "ps-circle" : nintendo ? "A" : "B", Tr("Back")}};
            if (view.groups.size() > 1) view.keys.insert(view.keys.begin() + 1, {view.group_previous + "/" + view.group_next, Tr("Group")});
            if (view.picker) {
                const std::string accept = ps ? "ps-cross" : nintendo ? "B" : "A";
                const std::string back = ps ? "ps-circle" : nintendo ? "A" : "B";
                view.keys = {{ps ? "ps-square" : nintendo ? "Y" : "X", Tr("Search")},
                             {view.section_previous + "/" + view.section_next, Tr("How many")},
                             {view.group_previous + "/" + view.group_next, Tr("Put them in")},
                             {accept, Tr("Accept")}, {back, Tr("Back")}};
                view.keyboard_hints = {{Tr("D-pad"), Tr("Navigate")}, {accept, Tr("Press key")},
                                       {ps ? "ps-square" : nintendo ? "Y" : "X", Tr("Delete")},
                                       {ps ? "Options" : nintendo ? "+" : "Menu", Tr("Accept")}, {back, Tr("Back")}};
            }
        } else if (input_ == Input::Mouse) {
            view.keys = {{Tr("Click"), Tr("Select")}, {Tr("Wheel"), Tr("Scroll")}, {Tr("Right click"), Tr("Back")}};
        } else {
            view.keys = {{"Q/E", Tr("Section")}, {Tr("PgUp/PgDn"), Tr("Group")}, {Tr("Arrows"), Tr("Navigate")}, {"Enter", Tr("Accept")}, {"Esc", Tr("Back")}};
        }
        view.modal_title = modal_.title;
        view.modal_detail = modal_.detail;
        view.modal_options = modal_.options;
        view.modal_selection = modal_.selection;
        view.modal_current = modal_.current;
        if (search_keyboard_) {
            for (int key = 0; key < 40; ++key) view.keyboard_keys.push_back(SearchKeyText(keyboard_page_, key));
            for (const auto* label : {"Shift", "#+=", "Space", "Delete", "Cancel", "Accept"}) view.keyboard_keys.push_back(Tr(label));
            view.keyboard_selection = keyboard_selection_;
            if (input_ != Input::Pad) view.keyboard_hints = {{"Enter", Tr("Accept")}, {"Esc", Tr("Back")}};
        }
        view.tab = TabOf(page_);
        view.sel = sel;
        view.scroll = scroll_;
        view.hover_tab = hover_tab_;
        view.hover_row = hover_row_;
        view.mouse = input_ == Input::Mouse;
        for (std::size_t i = 0; i < items.size(); ++i) {
            const Item& item = items[i];
            ViewRow r;
            r.id = item.id;
            r.label = Tr(item.label);
            r.help = Tr(item.help);
            r.selected = static_cast<int>(i) == sel && item.Selectable();
            if (view.picker && item.id.starts_with("give_")) r.selected = std::atoi(item.id.c_str() + 5) == picker_item_;
            switch (item.kind) {
            case Item::Group: break;
            case Item::Info:
                r.kind = ViewRow::Info;
                r.color = item.color;
                break;
            case Item::Choice:
                if (item.toggle) {
                    r.kind = ViewRow::Toggle;
                    r.on = item.on;
                    r.value = Tr(item.on ? "On" : "Off");
                } else if (item.slider) {
                    r.kind = ViewRow::Slider;
                    r.frac = item.frac;
                    r.value = item.value + (item.id == "volume" || item.id == "popup_size" || item.id.rfind("hud_scale", 0) == 0 ? "%" : item.id == "skip_end_hold" ? " s" : "");
                } else {
                    r.kind = ViewRow::Choice;
                    r.value = Shown(item, std::atoi(host_.value("scale_auto").c_str()));
                }
                if (item.restart) r.label += " *";
                break;
            case Item::Action:
            case Item::Link:
                if (item.room) {
                    r.kind = ViewRow::Room;
                    r.value = item.value + (item.locked ? "  (" + Tr("password") + ")" : "");
                    r.enabled = item.color != 2;
                } else {
                    r.kind = ViewRow::Button;
                    r.value = Tr(item.cap);
                    if (view.picker && i == 3) r.enabled = picker_item_ >= 0;
                }
                break;
            case Item::Text: {
                r.kind = ViewRow::Text;
                std::string shown = *item.target;
                if (item.secret) shown.assign(shown.size(), '*');
                r.value = shown;
                r.caret = edit_ == item.target;
                if (r.caret) r.caret_bytes = edit_caret_;
                break;
            }
            }
            view.rows.push_back(std::move(r));
        }
        if (!restart_.empty()) {
            std::string what;
            for (const std::string& r : restart_) what += (what.empty() ? "" : ", ") + Tr(r);
            view.notice = Tr("Waiting for a restart of the game: ") + what + ".";
        }
        if (now < message_until_) view.message = message_;
        view_ = view;

        // the plain version: one line a row, as the first look of the menu
        std::vector<Line> lines;
        std::string tabs_line;
        for (int t = 0; t < kTabCount; ++t) tabs_line += (t == view.tab ? "[" : " ") + std::string(kTabNames[t]) + (t == view.tab ? "]" : " ");
        lines.push_back({"CARAVAN4URECOMP - " + view.title, 1, false});
        lines.push_back({tabs_line + "   (Q / E: pages)", 2, false});
        const int rows = kMaxRows - 7;
        const int n = static_cast<int>(items.size());
        const int first = std::clamp(sel - rows / 2, 0, std::max(0, n - rows));
        for (int i = first; i < std::min(n, first + rows); ++i) {
            const Item& item = items[static_cast<std::size_t>(i)];
            const bool selected = i == sel;
            std::string text;
            if (item.kind == Item::Choice) {
                std::string label = item.label;
                label.resize(std::max<std::size_t>(label.size() + 1, 30), ' ');
                text = label + (selected ? "< " + item.value + " >" : item.value);
            } else if (item.kind == Item::Text) {
                std::string label = item.label;
                label.resize(std::max<std::size_t>(label.size(), 22), ' ');
                std::string shown = *item.target;
                if (item.secret) shown.assign(shown.size(), '*');
                if (edit_ == item.target && selected) shown += "_";
                text = label + shown;
            } else if (item.room) {
                text = item.label + "  " + item.value;
            } else {
                text = item.label;
            }
            lines.push_back({Plain(text), selected ? 0 : item.color, selected});
        }
        lines.push_back({"", 0, false});
        if (!view.notice.empty()) lines.push_back({Plain(view.notice), 1, false});
        lines.push_back({Plain(view.message), 1, false});
        lines.push_back({edit_ != nullptr ? "ENTER/A: OK  ESC/B: CANCEL  PAD: UP/DN=LETTER R=ADD L=DEL"
                                          : "ARROWS/DPAD/MOUSE: MOVE  ENTER/A/CLICK: OK  ESC/B/RCLICK: BACK",
                         2, false});
        *out_lines = std::move(lines);
        *out_view = std::move(view);
    }
};

}  // namespace ingame

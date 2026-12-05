// The hooks' platform on the native runtime (N1-20). See the header next to this file.
//
// The Azahar build's platform (platform_azahar.cpp of the port) is the model for what each method
// answers; the pinned Azahar sources were read for the two things it takes from the emulator:
// GameSeconds is Timing::GetGlobalTicks() over BASE_CLOCK_RATE_ARM11 (core_timing.cpp: the ticks the
// emulated CPU has run, so it stops with the emulation), which here is the game clock's reading over
// the same rate; IsRunning is System::IsPoweredOn().
#include "mh4n/rooms.h"
#include "platform/platform_native.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <thread>
#include <utility>

#include "../common/utf8.h"
#include "game_addr.h"
#include "hooks.h"
#include "mh4n/clock.h"
#include "mh4n/cpu.h"
#include "mh4n/log.h"
#include "mh4n/options.h"
#include "mh4n/registry.h"
#include "services/nwm/local_play.h"

extern "C" {
#include "recomp.h"
}

// Last, so that the names windows.h defines as macros reach none of the headers above.
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace mh4n::platform {

namespace {

constexpr const char* kLog = "Platform";

MH4N_OPTION("runner", "--set", "MS|fN:KEY=VALUE",
            "at that game time (ms) or game frame (fN), change one of the hooks' options that can change "
            "while the game runs, e.g. 0:fps=120 or f600:fps=60 (repeatable)");
MH4N_OPTION("runner", "--options", "FILE",
            "the host's own settings in the layout of mh4u-app.ini ([Section] lines, key = value lines); "
            "aspect_ratio is the one the hooks read and set");

// Names of the aspect ratios the hooks may set (the port's Settings::AspectRatio names, as
// platform_azahar.cpp lists them).
constexpr const char* kAspectRatios[] = {"default", "16:9", "4:3", "21:9", "16:10", "stretch"};

bool KnownAspectRatio(const std::string& value) {
    return std::find(std::begin(kAspectRatios), std::end(kAspectRatios), value) != std::end(kAspectRatios);
}

std::string Trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(first, last - first + 1));
}

bool IsAscii(const std::string& text) {
    return std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

#if defined(_WIN32)
// GetShortPathNameW for a UTF-8 folder; nothing when Windows has no short name for it (8.3 names can be
// turned off for a volume, and the folder must exist).
std::optional<std::string> WindowsShortPath(const std::string& folder) {
    std::wstring wide = utf8::ToWide(folder);
    for (wchar_t& c : wide) {
        if (c == L'/') {
            c = L'\\';
        }
    }
    const DWORD needed = GetShortPathNameW(wide.c_str(), nullptr, 0);  // with the terminating null
    if (needed == 0) {
        return std::nullopt;
    }
    std::wstring buffer(needed, L'\0');
    const DWORD written = GetShortPathNameW(wide.c_str(), buffer.data(), needed);
    if (written == 0 || written >= needed) {
        return std::nullopt;  // failed, or the name grew between the two calls
    }
    buffer.resize(written);
    return utf8::FromWide(buffer);
}
#endif

// Platforms by runtime, for NativePlatform::Find.
std::mutex g_registry_mutex;
std::map<Runtime*, NativePlatform*>& Registry() {
    static std::map<Runtime*, NativePlatform*> registry;
    return registry;
}

}  // namespace

ShortPathFunction HostShortPathFunction() {
#if defined(_WIN32)
    return WindowsShortPath;
#else
    return {};
#endif
}

std::string ResolveUserDir(const std::string& user_dir, const ShortPathFunction& short_path,
                           std::string* warning) {
    if (user_dir.empty() || IsAscii(user_dir) || !short_path) {
        return user_dir;
    }
    // The call takes the folder without its trailing separator (as a name, not as a directory entry).
    std::string folder = user_dir;
    std::string separator;
    while (folder.size() > 1 && (folder.back() == '/' || folder.back() == '\\')) {
        separator = std::string(1, folder.back());
        folder.pop_back();
    }
    if (separator.empty()) {
        separator = "/";
    }
    const std::optional<std::string> short_name = short_path(folder);
    if (short_name && !short_name->empty() && IsAscii(*short_name)) {
        std::string result = *short_name;
        while (result.size() > 1 && (result.back() == '/' || result.back() == '\\')) {
            result.pop_back();
        }
        return result + separator;
    }
    if (warning != nullptr) {
        *warning = "the --user folder " + folder +
                   " has a character outside ASCII in its name and Windows has no short (8.3) name for it "
                   "(short names can be turned off for a volume, and the folder must exist): the hooks open "
                   "mh4u.ini through an ANSI path and cannot read it from there, so they run on their "
                   "defaults; use a --user folder whose path is ASCII, or turn on short names for the "
                   "volume (fsutil 8dot3name)";
    }
    return kNoUserDir;
}

bool ParseAppOptions(std::string_view text, std::map<std::string, std::string>* options,
                     std::string* error) {
    std::map<std::string, std::string> parsed;
    std::size_t line_number = 0;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string line = Trim(text.substr(pos, end - pos));
        pos = end + 1;
        ++line_number;
        if (line.empty() || line[0] == '#' || line[0] == ';') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            continue;  // a section header: the keys are looked up without it
        }
        const auto eq = line.find('=');
        const std::string key = eq == std::string::npos ? std::string() : Trim(line.substr(0, eq));
        if (key.empty()) {
            *error = "line " + std::to_string(line_number) + ": expected key = value";
            return false;
        }
        parsed[key] = Trim(line.substr(eq + 1));
    }
    *options = std::move(parsed);
    return true;
}

// ---- NativePlatform ----------------------------------------------------------------------------------

NativePlatform::NativePlatform(Runtime& runtime, std::string user_dir,
                               std::map<std::string, std::string> app_options, ShortPathFunction short_path)
    : runtime_(runtime), user_dir_(std::move(user_dir)), app_options_(std::move(app_options)) {
    const auto it = app_options_.find("aspect_ratio");
    if (it != app_options_.end() && KnownAspectRatio(it->second)) {
        aspect_ratio_ = it->second;
    }
    if (user_dir_.empty()) {
        // The hooks would open ./mh4u.ini: a stray file in the current directory would silently change
        // fps and widescreen. Hand them a folder that holds nothing (D44).
        user_dir_ = kNoUserDir;
        MH4N_LOG(Info, kLog, "no --user folder: the hooks use their defaults and read no mh4u.ini");
    } else {
        std::string warning;
        user_dir_ = ResolveUserDir(user_dir_, short_path, &warning);
        if (!warning.empty()) {
            MH4N_LOG(Warning, kLog, "{}", warning);
        }
    }
    {
        std::lock_guard lock(g_registry_mutex);
        Registry()[&runtime_] = this;
    }
    wifi_listener_ = rooms::Default().AddWifiListener([this](const rooms::WifiPacket& packet) {
        if (static_cast<u8>(packet.type) != 0x4d || packet.data.size() != 29 ||
            std::memcmp(packet.data.data(), "ESKP", 4) != 0 || packet.data[4] != 2) {
            return;
        }
        const auto read = [&](std::size_t offset) {
            u64 word = 0;
            for (unsigned i = 0; i < 8; ++i) word |= static_cast<u64>(packet.data[offset + i]) << (8 * i);
            return word;
        };
        const std::lock_guard lock(mutex_);
        if (packet.connection_id < peers_connection_) {
            return;
        }
        if (packet.connection_id != peers_connection_) {
            peers_connection_ = packet.connection_id;
            peers_.clear();
        }
        peers_[packet.transmitter] = {read(5), read(13), read(21), std::chrono::steady_clock::now()};
    });
    presence_ = std::thread([this] {
        while (!stop_presence_.load()) {
            SendEndSkipPresence();
            for (int i = 0; i < 5 && !stop_presence_.load(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }
    });
}

NativePlatform::~NativePlatform() {
    stop_presence_.store(true);
    if (presence_.joinable()) {
        presence_.join();
    }
    rooms::Default().RemoveWifiListener(wifi_listener_);
    {
        std::lock_guard lock(g_registry_mutex);
        auto& registry = Registry();
        const auto it = registry.find(&runtime_);
        if (it != registry.end() && it->second == this) {
            registry.erase(it);
        }
    }
    // The hooks keep the pointer they were given: back to their null platform.
    Port::Hooks::SetPlatform(nullptr);
}

void NativePlatform::Log(Port::LogLevel level, const std::string& message) {
    // The category is the Azahar build's (LOG_*(Frontend, ...)).
    switch (level) {
    case Port::LogLevel::Debug:
        MH4N_LOG(Debug, "Frontend", "{}", message);
        break;
    case Port::LogLevel::Info:
        MH4N_LOG(Info, "Frontend", "{}", message);
        break;
    case Port::LogLevel::Warning:
        MH4N_LOG(Warning, "Frontend", "{}", message);
        break;
    case Port::LogLevel::Error:
        MH4N_LOG(Error, "Frontend", "{}", message);
        break;
    }
}

void NativePlatform::SetRefreshRate(double hz) {
    {
        std::lock_guard lock(mutex_);
        refresh_hz_ = hz;
    }
    // 0 is the default (59.83 Hz); the GSP's sink turns the rate into the VBlank period.
    runtime_.SetRefreshRate(hz);
}

void NativePlatform::SetTopScreenRows(std::uint32_t rows) {
    std::lock_guard lock(mutex_);
    top_rows_ = rows;
}

double NativePlatform::GameSeconds() {
    // The game clock, not the host's: it stands still while the clock is paused and counts the
    // game's ticks whatever the host's speed.
    return static_cast<double>(runtime_.Clock().Now()) / static_cast<double>(kTicksPerSecond);
}

bool NativePlatform::IsRunning() {
    return runtime_.MainThread() != nullptr && !runtime_.ExitStatus().has_value();
}

void NativePlatform::RefreshScreenLayout() {
    // Nothing to redo until the renderer (N2b) has a layout; the count is for it and the tests.
    std::lock_guard lock(mutex_);
    ++layout_refreshes_;
}

void NativePlatform::SetScreenOverlay(const Port::ScreenOverlay& overlay) {
    std::lock_guard lock(mutex_);
    overlay_ = overlay;
}

void NativePlatform::SetTopScreenWidth(std::uint32_t width) {
    std::lock_guard lock(mutex_);
    top_width_ = width;
}

bool NativePlatform::SetOption(const std::string& key, const std::string& value) {
    if (key != "aspect_ratio" || !KnownAspectRatio(value)) {
        return false;
    }
    std::lock_guard lock(mutex_);
    aspect_ratio_ = value;
    return true;
}

std::string NativePlatform::GetOption(const std::string& key) {
    if (key != "aspect_ratio") {
        return {};
    }
    std::lock_guard lock(mutex_);
    return aspect_ratio_;
}

void NativePlatform::InstallNetSync(Port::NetSyncMode mode, double slack_ms, std::vector<std::string>& log) {
    // Local only until N4: there is no room to keep the clocks of other consoles together with, so
    // nothing is installed. The lines are those the Azahar build's Install writes for the same
    // options (the port's netsync.cpp), so that the hooks' log reads the same in both.
    constexpr double kDefaultSlackMs = 200.0;  // netsync.h
    if (mode == Port::NetSyncMode::Off) {
        log.push_back("net sync off");
        return;
    }
    if (mode == Port::NetSyncMode::All) {
        log.push_back("net sync with every port console in the room");
    }
    if (slack_ms > 0.0 && slack_ms != kDefaultSlackMs) {
        log.push_back("net sync slack " + [&] {
            char buffer[32];
            std::snprintf(buffer, sizeof buffer, "%.0f", slack_ms);
            return std::string(buffer);
        }() + " ms");
    }
}

void NativePlatform::SendEndSkipPresence() {
    auto& room = rooms::Default();
    const u64 connection = room.WifiConnection().id;
    if (connection == 0) {
        return;
    }
    EndVote vote;
    {
        std::lock_guard lock(mutex_);
        if (end_skip_connection_ == connection &&
            (end_skip_vote_ || std::chrono::steady_clock::now() < vote_linger_)) {
            vote = end_skip_;
        }
    }
    rooms::WifiPacket packet;
    packet.type = static_cast<rooms::WifiPacket::Type>(0x4d);
    packet.destination = rooms::kBroadcastMac;
    packet.data = {'E', 'S', 'K', 'P', 2};
    for (const u64 word : {vote.token, vote.ready, vote.commit}) {
        for (unsigned i = 0; i < 8; ++i) packet.data.push_back(static_cast<u8>(word >> (8 * i)));
    }
    room.SendWifi(packet, connection);
    // v1 peers must still see us. They will leave the original timer alone in a mixed group.
    packet.data = {'E', 'S', 'K', 'P', 1, 0, 0, 0, 0};
    room.SendWifi(std::move(packet), connection);
}

void NativePlatform::VoteEndSkip(bool vote) {
    const LocalPlayGroup group = vote ? GetLocalPlayGroup(runtime_) : LocalPlayGroup{};
    static std::atomic<u64> next_token{
        static_cast<u64>(std::chrono::steady_clock::now().time_since_epoch().count()) | 1u};
    {
        std::lock_guard lock(mutex_);
        if (end_skip_vote_ == vote) return;
        end_skip_vote_ = vote;
        end_skip_logged_.clear();
        end_skip_trace_at_ = {};
        if (vote) {
            end_skip_ = {next_token.fetch_add(1, std::memory_order_relaxed)};
            end_skip_group_ready_ = group.ready;
            end_skip_connection_ = group.connection_id;
            end_skip_revision_ = group.revision;
            end_skip_host_ = group.host;
            end_skip_players_ = group.players;
            vote_linger_ = {};
        } else if (end_skip_.commit != 0) {
            vote_linger_ = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        } else {
            end_skip_ = {};
        }
    }
    SendEndSkipPresence();
}

bool NativePlatform::EndSkipAgreed() {
    const LocalPlayGroup group = GetLocalPlayGroup(runtime_);
    std::string_view status;
    std::string diagnostics;
    bool send = false;
    bool agreed = false;
    u64 round = 0;
    {
        std::lock_guard lock(mutex_);
        if (!end_skip_vote_) return false;
        const auto now = std::chrono::steady_clock::now();
        if (group.connection_id != end_skip_connection_ || group.revision != end_skip_revision_) {
            status = "Local Play session ended; letting the countdown run";
            send = end_skip_.token != 0;
            end_skip_ = {};
            vote_linger_ = {};
        } else if (!end_skip_group_ready_ || !group.ready || group.host != end_skip_host_ ||
            group.players != end_skip_players_) {
            status = "Local Play group changed or is incomplete; letting the countdown run";
        } else if (group.players.size() <= 1) {
            return true;
        } else {
            round = 14695981039346656037ull;
            for (const auto& mac : group.players) {
                const auto peer = peers_connection_ == group.connection_id ? peers_.find(mac) : peers_.end();
                const u64 token = mac == group.self ? end_skip_.token :
                    peer != peers_.end() && now - peer->second.heard < std::chrono::seconds(3) ? peer->second.token : 0;
                if (token == 0) {
                    round = 0;
                    break;
                }
                for (const u8 byte : mac) round = (round ^ byte) * 1099511628211ull;
                round = (round ^ token) * 1099511628211ull;
            }
            if (end_skip_.ready != round) {
                end_skip_.ready = round;
                send = true;
            }
            if (round == 0) {
                status = "waiting for all Local Play votes";
            } else if (group.self == group.host) {
                agreed = std::all_of(group.players.begin(), group.players.end(), [&](const auto& mac) {
                    return mac == group.self || peers_.at(mac).ready == round;
                });
                if (agreed) {
                    end_skip_.commit = round;
                    send = true;
                }
                status = agreed ? "host committed the Local Play vote" : "waiting for Local Play acknowledgments";
            } else {
                agreed = peers_.at(group.host).commit == round;
                status = agreed ? "host confirmed the Local Play vote" : "waiting for the Local Play host";
            }
        }
        if (status != end_skip_logged_ || now >= end_skip_trace_at_) {
            end_skip_trace_at_ = now + std::chrono::seconds(1);
            std::string expected, observed;
            for (const auto& mac : end_skip_players_) {
                if (!expected.empty()) expected += ", ";
                expected += rooms::FormatMac(mac);
            }
            for (const auto& [mac, node] : group.slots) {
                const auto peer = peers_connection_ == group.connection_id ? peers_.find(mac) : peers_.end();
                std::string_view phase = "no recent v2 presence";
                if (mac == group.self) {
                    phase = "local";
                } else if (peer != peers_.end() && now - peer->second.heard < std::chrono::seconds(3)) {
                    if (peer->second.token == 0) phase = "no vote";
                    else if (round != 0 && peer->second.commit == round) phase = "commit";
                    else if (round != 0 && peer->second.ready == round) phase = "ack";
                    else if (round != 0 && peer->second.ready != 0) phase = "ack differs";
                    else phase = "voted";
                }
                if (!observed.empty()) observed += ", ";
                observed += fmt::format("{} {}={}", node, rooms::FormatMac(mac), phase);
            }
            diagnostics = fmt::format("[{}] end skip detail: {}, session {} (voted {}), group {} (voted {}), "
                                      "host {}, ready {}, expected [{}], slots {} mask {:#06x} [{}], round {:016x}",
                                      rooms::NetClock(), status, group.connection_id, end_skip_connection_,
                                      group.revision, end_skip_revision_, rooms::FormatMac(group.host), group.ready,
                                      expected, group.total, group.occupied, observed, round);
        }
        if (status == end_skip_logged_) status = {};
        else end_skip_logged_ = status;
    }
    if (send) SendEndSkipPresence();
    if (!status.empty()) MH4N_LOG(Info, kLog, "end skip: {}", status);
    if (!diagnostics.empty()) MH4N_LOG(Info, kLog, "{}", diagnostics);
    return agreed;
}

std::uint32_t NativePlatform::TopScreenRows() const {
    std::lock_guard lock(mutex_);
    return top_rows_;
}

std::uint32_t NativePlatform::TopScreenWidth() const {
    std::lock_guard lock(mutex_);
    return top_width_;
}

Port::ScreenOverlay NativePlatform::Overlay() const {
    std::lock_guard lock(mutex_);
    return overlay_;
}

std::uint64_t NativePlatform::LayoutRefreshes() const {
    std::lock_guard lock(mutex_);
    return layout_refreshes_;
}

double NativePlatform::RequestedRefreshRate() const {
    std::lock_guard lock(mutex_);
    return refresh_hz_;
}

bool NativePlatform::EndSkipVote() const {
    std::lock_guard lock(mutex_);
    return end_skip_vote_;
}

std::map<std::string, std::string> NativePlatform::AppOptions() const {
    std::lock_guard lock(mutex_);
    return app_options_;
}

std::shared_ptr<NativePlatform> NativePlatform::Find(Runtime& runtime) {
    // The runtime owns the platform (Own); the registry only points at it.
    std::lock_guard lock(g_registry_mutex);
    const auto it = Registry().find(&runtime);
    if (it == Registry().end()) {
        return nullptr;
    }
    return it->second->weak_from_this().lock();
}

// ---- --set ---------------------------------------------------------------------------------------------

#if MH4N_HAVE_SCHEDULE

namespace {

struct PendingChange {
    Schedule::OptionChange change;
    bool done = false;
};

struct ChangeSet {
    Runtime* runtime = nullptr;
    u64 start_tick = 0;
    ApplyOption apply;
    std::vector<PendingChange> changes;

    void Run(PendingChange& pending) {
        if (pending.done) {
            return;
        }
        pending.done = true;
        const double ms = static_cast<double>(runtime->Clock().Now() - start_tick) /
                          (static_cast<double>(kTicksPerSecond) / 1000.0);
        if (!apply(pending.change.key, pending.change.value)) {
            const std::string message = "--set: " + pending.change.key +
                                        " is not an option that can change while the game runs";
            MH4N_LOG(Error, kLog, "{}", message);
            runtime->RequestExit(2, message);
            return;
        }
        MH4N_LOG(Info, kLog, "set {} = {} at {:.0f} ms", pending.change.key, pending.change.value, ms);
    }
};

}  // namespace

void ScheduleOptionChanges(Runtime& runtime, const std::vector<Schedule::OptionChange>& changes,
                           ApplyOption apply) {
    auto set = std::make_shared<ChangeSet>();
    set->runtime = &runtime;
    set->start_tick = runtime.Clock().Now();
    set->apply = std::move(apply);
    for (const Schedule::OptionChange& change : changes) {
        set->changes.push_back({change, false});
    }
    runtime.Own(set);

    bool any_frame = false;
    for (PendingChange& pending : set->changes) {
        if (pending.change.when.by_frame) {
            any_frame = true;
            continue;
        }
        // Due when the game time in ms has reached the change's: the first tick at or after it.
        const double ticks = std::ceil(pending.change.when.ms * (static_cast<double>(kTicksPerSecond) / 1000.0));
        if (!(ticks > 0.0)) {
            continue;  // 0 ms: applied below, before the program runs
        }
        const u64 due = ticks >= 1.0e18 ? u64{1000000000000000000} : static_cast<u64>(ticks);
        runtime.Scheduler().ScheduleAt(set->start_tick + due, [set, &pending] { set->Run(pending); });
    }
    if (any_frame) {
        runtime.OnFrame([set](u32 frame, u64) {
            for (PendingChange& pending : set->changes) {
                if (!pending.done && pending.change.when.by_frame && frame >= pending.change.when.frame) {
                    set->Run(pending);
                }
            }
        });
    }
    // The changes for time 0, in the order given, before anything runs.
    for (PendingChange& pending : set->changes) {
        if (!pending.change.when.by_frame && !(std::ceil(pending.change.when.ms) > 0.0)) {
            set->Run(pending);
        }
    }
}

#endif  // MH4N_HAVE_SCHEDULE

// ---- the started step ----------------------------------------------------------------------------------

std::shared_ptr<NativePlatform> InstallPlatform(Runtime& runtime) {
    const Options& options = runtime.GetOptions();

    std::map<std::string, std::string> app_options;
    if (const auto path = options.Get("--options")) {
        // The file of the player's command line (UTF-8 text, D45): opened through the wide-character path.
        std::ifstream file(utf8::PathFromUtf8(*path), std::ios::binary);
        std::string error;
        std::ostringstream text;
        if (!file) {
            error = "--options: cannot read " + *path;
        } else {
            text << file.rdbuf();
            if (!ParseAppOptions(text.str(), &app_options, &error)) {
                error = "--options " + *path + ": " + error;
            } else if (const auto it = app_options.find("aspect_ratio");
                       it != app_options.end() && !KnownAspectRatio(it->second)) {
                error = "--options " + *path + ": aspect_ratio " + it->second + " is not one of default, 16:9, 4:3, 21:9, 16:10, stretch";
            }
        }
        if (!error.empty()) {
            MH4N_LOG(Error, kLog, "{}", error);
            runtime.RequestExit(2, error);
            return nullptr;
        }
    }

    // The hooks open <UserDir()>mh4u.ini: the separator is part of what they get, as from Azahar.
    // Without --user it is empty, and NativePlatform turns that into kNoUserDir.
    std::string user_dir = runtime.UserFolder();
    if (!user_dir.empty() && user_dir.back() != '/' && user_dir.back() != '\\') {
        user_dir.push_back('/');
    }
    auto platform = std::make_shared<NativePlatform>(runtime, std::move(user_dir), std::move(app_options));
    runtime.Own(platform);
    Port::Hooks::SetPlatform(platform.get());

    return platform;
}

bool InstallOptionChanges(Runtime& runtime) {
    const Options& options = runtime.GetOptions();
#if MH4N_HAVE_SCHEDULE
    Schedule::Plan plan;
    for (const std::string& arg : options.All("--set")) {
        std::string error;
        if (!Schedule::ParseOptionChange(arg, plan, error)) {
            error = "--set " + arg + ": " + error;
            MH4N_LOG(Error, kLog, "{}", error);
            runtime.RequestExit(2, error);
            return false;
        }
    }
    if (!plan.option_changes.empty()) {
        ScheduleOptionChanges(runtime, plan.option_changes, [](const std::string& key, const std::string& value) {
            return Port::Hooks::SetOption(key, value);
        });
    }
#else
    if (options.Has("--set")) {
        const std::string message = "--set needs port/src/schedule.cpp, which is not around native/";
        MH4N_LOG(Error, kLog, "{}", message);
        runtime.RequestExit(2, message);
        return false;
    }
#endif
    return true;
}

void InstallHooks(const RCodeInfo& info) {
    for (const std::string& line : Port::Hooks::Install(info)) {
        // The Azahar build logs these as LOG_INFO(Core_ARM11, "hooks: {}", line).
        MH4N_LOG(Info, "Core.ARM11", "hooks: {}", line);
    }
}

namespace {

// Phase `started`: the code library is loaded and the main thread exists but has not run. As in the
// Azahar build (ARM_Recomp::LoadCode): the platform, then the hooks on the library. The --set changes
// come last: Hooks::Install reads its options afresh, so a change for 0 ms made before it is lost.
void StartedStep(Runtime& runtime) {
    if (!InstallPlatform(runtime)) {
        return;
    }
    if (const CodeLibrary* library = runtime.GetCodeHost().Library()) {
        // the port's addresses in the library's game version (game_addr.h), before the hooks use them
        std::vector<u32> usa, here;
        for (const auto& [u, h] : library->PortAddresses()) {
            usa.push_back(u);
            here.push_back(h);
        }
        const std::vector<u32> missing = Port::SetGameAddresses(usa.data(), here.data(), static_cast<u32>(usa.size()));
        for (const u32 address : missing) {
            MH4N_LOG(Warning, kLog, "the code library has no address for the port's 0x{:08X} (config/port_addresses.txt): "
                     "USA v1.3.0's is used", address);
        }
        InstallHooks(library->Info());
    }
    InstallOptionChanges(runtime);
}

MH4N_REGISTER(BootStep, "platform.hooks", BootStep{Phase::Started, StartedStep});

}  // namespace

}  // namespace mh4n::platform

// hooks.cpp calls recompiled game functions from its hooks (CallGame) through the runtime contract's
// rc_call, which the program that links the hooks provides: the Azahar build defines it in
// the port's arm_recomp.cpp. Here a guest function is called on the guest thread whose context the hook
// received (RCtx::user, set by the code host), exactly as the code library's own indirect calls are
// routed (CodeHostCallbacks::Call). A code library keeps its own rc_call hidden.
extern "C" void rc_call(RCtx* ctx, u32 target) {
    auto* thread = static_cast<mh4n::GuestThread*>(ctx->user);
    thread->Host().Call(*thread, target);
}

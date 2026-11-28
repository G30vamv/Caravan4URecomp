// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
//
// `Caravan4URecomp --saves <verb> [argument ...]`: what the in-game menu does with the saves, for the launcher. No window, no log
// file, no game: it runs the same functions (save_manager.h, save_import.h) and answers on the standard output, one line each,
// "c4u|field|field...". A change is only made while no game holds the saves.
//
//   status                      info|files|bytes, pending|name, importpending, backup|name|stamp|label|bytes (newest first)
//   backup                      a copy of the saves now ("player's own": never removed by the automatic cleaning)
//   restore NAME / unrestore    asks for (cancels) a restore, done at the next start of the game
//   delete NAME                 removes a backup
//   import-scan DIR             scan|odd files|1 when cut short, set|kind|why not|day|files|folder
//   import DIR KIND SETFOLDER   puts that set aside, to be brought in at the next start
//   import-cancel
//
// The last line is "c4u|ok|text" or "c4u|error|text" (exit code 0 or 1).
#pragma once

#include <chrono>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

#include "mh4n/save_journal.h"
#include "save_import.h"
#include "save_manager.h"
#include "utf8_path.h"

namespace savecli {

namespace fs = std::filesystem;

inline void Line(const std::string& text) {
    std::fputs(("c4u|" + text + "\n").c_str(), stdout);
}
inline int Done(const std::string& text) {
    Line("ok|" + text);
    std::fflush(stdout);
    return 0;
}
inline int Refused(const std::string& why) {
    Line("error|" + why);
    std::fflush(stdout);
    return 1;
}

inline std::string Day(fs::file_time_type time) {
    const auto system = std::chrono::system_clock::now() +
                        std::chrono::duration_cast<std::chrono::system_clock::duration>(time - fs::file_time_type::clock::now());
    const std::time_t seconds = std::chrono::system_clock::to_time_t(system);
    std::tm tm{};
    localtime_s(&tm, &seconds);
    char text[24] = {};
    std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", &tm);
    return text;
}

inline int Status(const fs::path& user) {
    const savemgr::Tree now = savemgr::MeasureSaves(user);
    Line("info|" + std::to_string(now.files) + "|" + std::to_string(now.bytes));
    if (const std::string pending = savemgr::Pending(user); !pending.empty()) Line("pending|" + pending);
    if (!saveimport::Pending(user).empty()) Line("importpending");
    for (const savemgr::Backup& b : savemgr::List(user)) {
        Line("backup|" + b.name + "|" + b.stamp + "|" + b.label + "|" + std::to_string(b.bytes));
    }
    return Done("");
}

inline int ImportScan(const fs::path& user, const fs::path& from) {
    std::error_code ec;
    if (!fs::is_directory(savemgr::Long(from), ec)) return Refused("not-a-folder");
    const saveimport::Found found = saveimport::Scan(from);
    Line("scan|" + std::to_string(found.odd) + "|" + (found.cut ? "1" : "0"));
    for (const saveimport::Set& set : found.sets) {
        std::string files;
        if (set.hunter) {
            for (const std::string& file : set.files) {
                if (file != "system") files += (files.empty() ? "" : ", ") + file;
            }
        } else {
            files = std::to_string(set.files.size());
        }
        Line(std::string("set|") + (set.hunter ? "hunter" : "extra") + "|" + saveimport::WhyNot(user, set) + "|" + Day(set.newest) + "|" + files + "|" +
             u8p::Utf8(set.dir));
    }
    return Done("");
}

// `args`: what follows --saves, in UTF-8. `user`: the user folder of the settings file.
inline int Run(const fs::path& user, const std::vector<std::string>& args) {
    if (args.empty()) return Refused("no-command");
    const std::string& verb = args[0];
    std::error_code ec;
    if (user.empty() || !fs::is_directory(savemgr::Long(user), ec)) return Refused("no-user-folder");

    // reading needs no lock: it can be asked while a game runs
    if (verb == "status") return Status(user);
    if (verb == "import-scan") return args.size() == 2 ? ImportScan(user, fs::path(u8p::PathOf(args[1]))) : Refused("usage");

    savemgr::UserLock lock;
    if (!lock.Acquire(user, 0)) return Refused("game-open");
    // as at a start of the game: a save that was cut off while being written goes back first, and half-restored saves are left alone
    if (mh4n::save_journal::Recover(user).stuck) return Refused("save-cut-short");
    if (savemgr::RestoreUnfinished(user)) return Refused("restore-unfinished");

    if (verb == "backup" && args.size() == 1) {
        std::string error;
        const std::string made = savemgr::MakeBackup(user, "", &error);
        return made.empty() ? Refused(error) : Done(made);
    }
    if (verb == "restore" && args.size() == 2) return savemgr::StageRestore(user, args[1]) ? Done(args[1]) : Refused("not-restorable");
    if (verb == "unrestore" && args.size() == 1) {
        savemgr::CancelRestore(user);
        return savemgr::Pending(user).empty() ? Done("") : Refused("not-cancelled");
    }
    if (verb == "delete" && args.size() == 2) {
        if (savemgr::Pending(user) == args[1]) return Refused("waiting-to-be-restored");
        return savemgr::Delete(user, args[1]) ? Done(args[1]) : Refused("not-deleted");
    }
    if (verb == "import" && args.size() == 4) {
        const fs::path from(u8p::PathOf(args[1]));
        const saveimport::Found found = saveimport::Scan(from);
        for (const saveimport::Set& set : found.sets) {
            if ((set.hunter ? "hunter" : "extra") != args[2] || u8p::Utf8(set.dir) != args[3]) continue;
            std::string error;
            return saveimport::Stage(user, set, &error) ? Done("") : Refused(error);
        }
        return Refused("set-not-found");
    }
    if (verb == "import-cancel" && args.size() == 1) {
        saveimport::Cancel(user);
        return saveimport::Pending(user).empty() ? Done("") : Refused("not-cancelled");
    }
    return Refused("usage");
}

}  // namespace savecli

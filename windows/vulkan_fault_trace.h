// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

class VulkanFaultTrace {
public:
    explicit VulkanFaultTrace(std::filesystem::path file) : file_(std::move(file)) {}

    void Phase(bool game, const char* phase) {
        std::lock_guard lock(mutex_);
        (game ? game_phase_ : window_phase_) = phase;
        if (lost_) Write(std::string(game ? "Game: " : "Window: ") + phase);
    }

    void Fault(const std::string& message) {
        std::lock_guard lock(mutex_);
        if (!lost_) {
            lost_ = true;
            std::error_code error;
            std::filesystem::create_directories(file_.parent_path(), error);
            if (!error) report_.open(file_, std::ios::out | std::ios::trunc);
            if (!report_) std::fputs("Vulkan trace: could not open the crash file; using the game log\n", stderr);
            Write(std::string("Window: ") + window_phase_);
            Write(std::string("Game: ") + game_phase_);
        }
        Write(message);
    }

private:
    void Write(const std::string& line) {
        std::fprintf(stderr, "Vulkan trace: %s\n", line.c_str());
        std::fflush(stderr);
        if (report_) report_ << line << std::endl;
    }
    std::mutex mutex_;
    std::filesystem::path file_;
    std::ofstream report_;
    const char* window_phase_ = "startup";
    const char* game_phase_ = "not started";
    bool lost_ = false;
};

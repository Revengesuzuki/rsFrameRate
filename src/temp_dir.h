// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <chrono>
#include <filesystem>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>

namespace rsfr {

// On Windows a path with more than 260 characters needs this in front. Godot writes files with such names into its shader cache.
inline std::filesystem::path longPath(const std::filesystem::path& path) {
#if defined(_WIN32)
    std::filesystem::path full = std::filesystem::absolute(path).lexically_normal().make_preferred();
    const std::wstring& text = full.native();
    if (text.starts_with(L"\\\\?\\")) return full;
    return text.starts_with(L"\\\\") ? std::filesystem::path(L"\\\\?\\UNC" + text.substr(1)) : std::filesystem::path(L"\\\\?\\" + text);
#else
    return path;
#endif
}

// Another program, such as a virus scanner, may hold a file for a moment.
inline void removeAll(const std::filesystem::path& path) {
    const auto whole = longPath(path);
    for (int i = 0; i < 20; ++i) {
        std::error_code error, ignored;
        std::filesystem::remove_all(whole, error);
        if (!std::filesystem::exists(whole, ignored)) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

// A private folder that is removed at the end.
class TempDir {
public:
    TempDir() {
        std::random_device random;
        const auto base = std::filesystem::temp_directory_path();
        for (int i = 0; i < 100; ++i) {
            path = base / ("rsframerate-" + std::to_string(random()));
            if (!std::filesystem::create_directory(path)) continue;
            std::filesystem::permissions(path, std::filesystem::perms::owner_all);  // what the game prints is nobody else's business
            return;
        }
        throw std::runtime_error("can't create a temporary folder in " + base.string());
    }
    ~TempDir() {
        removeAll(path);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    std::filesystem::path path;
};

}  // namespace rsfr

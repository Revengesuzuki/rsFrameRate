// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>

namespace rsfr {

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
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    std::filesystem::path path;
};

}  // namespace rsfr

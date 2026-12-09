#include "temp_file_guard.hpp"

#include <random>

#include "index/cache.hpp"

std::optional<std::filesystem::path> hyper::generate_temp_path(const std::filesystem::path& target_path)  {
    static std::mt19937_64 generator(std::random_device{}());

    const auto parent = target_path.parent_path();
    const auto prefix = target_path.filename().string() + ".tmp.";

    for (int attempt = 0; attempt < 16; ++attempt) {
        auto candidate = parent / (prefix + std::to_string(generator()));
        std::error_code error;
        if (!std::filesystem::exists(candidate, error) && !error) {
            return std::move(candidate);
        }
        if (error) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}
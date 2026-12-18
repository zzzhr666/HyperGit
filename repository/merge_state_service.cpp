#include "merge_state_service.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include "repository.hpp"
#include "utility/temp_file_guard.hpp"

namespace {
    constexpr std::string_view MergeHeadFileName = "MERGE_HEAD";
    constexpr std::size_t Sha256HexSize = 64;
}

std::optional<hyper::ObjectId> hyper::read_merge_head(const Repository& repository) {
    const auto file_path = repository.metadata_dir / MergeHeadFileName;
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(file_path, ec);
    if (ec) {
        return std::nullopt;
    }
    if (!std::filesystem::is_regular_file(status)) {
        return std::nullopt;
    }
    const auto file_size = std::filesystem::file_size(file_path, ec);
    if (ec) {
        return std::nullopt;
    }
    const auto expect_file_size = Sha256HexSize + 1;
    if (file_size != expect_file_size) {
        return std::nullopt;
    }
    std::string hex;
    hex.resize(expect_file_size);
    std::ifstream file(file_path, std::ios::binary);
    if (!file.is_open()) {
        return std::nullopt;
    }
    file.read(hex.data(), static_cast<std::streamsize>(hex.size()));
    file.close();
    if (!file.good()) {
        return std::nullopt;
    }
    if (hex.back() != '\n') {
        return std::nullopt;
    }
    hex.pop_back();
    return ObjectId::from_hex(hex);
}

bool hyper::write_merge_head(const Repository& repository, const ObjectId& target) {
    const auto file_path = repository.metadata_dir / MergeHeadFileName;
    auto tmp_file = generate_temp_path(file_path);
    if (!tmp_file) {
        return false;
    }
    TempFileGuard guard(tmp_file.value());
    std::ofstream file(tmp_file.value(), std::ios::binary);
    if (!file.is_open()) {
        return false;
    }
    auto hex = target.to_hex().append("\n");
    file.write(hex.data(), static_cast<std::streamsize>(hex.size()));
    file.close();
    if (!file.good()) {
        return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp_file.value(), file_path, ec);
    if (ec) {
        return false;
    }
    guard.release();
    return true;
}

bool hyper::clear_merge_head(const Repository& repository) {
    const auto file_path = repository.metadata_dir / MergeHeadFileName;
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(file_path, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        return true;
    }
    if (ec) {
        return false;
    }
    if (!std::filesystem::exists(status)) {
        return true;
    }
    return std::filesystem::is_regular_file(status) && std::filesystem::remove(file_path, ec) && !ec;
}

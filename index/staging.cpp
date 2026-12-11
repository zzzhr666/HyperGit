#include "index/staging.hpp"

#include <algorithm>
#include <chrono>
#include <limits>

#include "index/cache_file.hpp"
#include "object/blob.hpp"
#include "repository/repository_path.hpp"
#include "repository/repository.hpp"

namespace {
    std::optional<std::int64_t> modified_time_ns(const std::filesystem::path& path) {
        std::error_code ec;
        const auto file_time = std::filesystem::last_write_time(path, ec);
        if (ec) {
            return std::nullopt;
        }
        const auto system_time = std::chrono::clock_cast<std::chrono::system_clock>(file_time);
        return std::chrono::floor<std::chrono::nanoseconds>(system_time).time_since_epoch().count();
    }
}

hyper::Index::Index(std::filesystem::path work_tree, std::filesystem::path metadata_dir, ObjectStore object_store)
    : work_tree_(std::move(work_tree)), metadata_dir_(std::move(metadata_dir)), object_store_(std::move(object_store)) {}

std::optional<hyper::CacheEntry> hyper::Index::stage_file(const std::filesystem::path& working_directory, const std::filesystem::path& input_path) const {
    std::error_code ec;
    if (const auto link_status = std::filesystem::symlink_status(working_directory / input_path, ec); ec || std::filesystem::is_symlink(link_status)) {
        return std::nullopt;
    }
    const auto relative_path = detail::to_repository_path(work_tree_, working_directory, input_path);
    if (!relative_path.has_value()) {
        return std::nullopt;
    }

    if (!relative_path->empty() &&
        *relative_path->begin() == RepositoryDirectoryName) {
        return std::nullopt;
    }

    const auto file_path = work_tree_ / *relative_path;

    if (!std::filesystem::is_regular_file(file_path, ec) || ec) {
        return std::nullopt;
    }

    const auto file_size = std::filesystem::file_size(file_path, ec);
    if (ec || file_size > std::numeric_limits<std::uint64_t>::max()) {
        return std::nullopt;
    }

    const auto modified_time = modified_time_ns(file_path);
    if (!modified_time.has_value()) {
        return std::nullopt;
    }

    const auto obj_id = write_blob_from_file(object_store_, file_path);
    if (!obj_id.has_value()) {
        return std::nullopt;
    }

    const auto status = std::filesystem::status(file_path, ec);
    if (ec) {
        return std::nullopt;
    }
    const auto permissions = status.permissions();
    const auto owner_executable = (permissions & std::filesystem::perms::owner_exec) != std::filesystem::perms::none;
    const auto group_executable = (permissions & std::filesystem::perms::group_exec) != std::filesystem::perms::none;
    const auto others_executable = (permissions & std::filesystem::perms::others_exec) != std::filesystem::perms::none;

    const auto mode = owner_executable || group_executable || others_executable ? FileMode::Executable : FileMode::Regular;
    return CacheEntry{
        .modified_time_ns = *modified_time,
        .file_size = static_cast<std::uint64_t>(file_size),
        .mode = mode,
        .obj_id = obj_id->data(),
        .path = *relative_path,
    };
}

bool hyper::Index::update(const std::span<const CacheEntry> upserts, const std::span<const std::filesystem::path> removals) const {
    if (upserts.empty() && removals.empty()) {
        return true;
    }
    const auto index_path = metadata_dir_ / IndexFileName;
    auto index = CacheIndex{};
    if (std::error_code ec; !std::filesystem::exists(index_path, ec)) {
        if (ec) {
            return false;
        }
        if (upserts.empty()) {
            return true;
        }
        index.header.signature = FormatSignature;
        index.header.version = CurVersion;
    } else {
        if (!std::filesystem::is_regular_file(index_path, ec) || ec) {
            return false;
        }
        auto index_opt = cache::read_cache_file(index_path);
        if (!index_opt.has_value()) {
            return false;
        }
        index = std::move(index_opt.value());
        for (auto& removal : removals) {
            auto it = std::ranges::lower_bound(index.entries, removal, {}, &CacheEntry::path);
            if (it == index.entries.end() || it->path != removal) {
                continue;
            }
            index.entries.erase(it);
        }
    }


    for (const auto& entry : upserts) {
        if (auto pos = std::ranges::lower_bound(index.entries, entry.path, {}, &CacheEntry::path); pos != index.entries.end() && pos->path == entry.path) {
            *pos = entry;
        } else {
            index.entries.insert(pos, entry);
        }
    }
    return cache::write_cache_file(index_path, index);
}

std::optional<hyper::CacheIndex> hyper::Index::read() const {
    return cache::read_cache_file(metadata_dir_ / IndexFileName);
}

bool hyper::Index::replace(std::span<const CacheEntry> entries) const {
    const auto file_path = metadata_dir_ / IndexFileName;
    return cache::write_cache_file(file_path, CacheIndex{
                                       .header = CacheHeader{
                                           .signature = FormatSignature,
                                           .version = CurVersion,
                                       },
                                       .entries = std::vector<CacheEntry>{entries.begin(), entries.end()},
                                   });
}

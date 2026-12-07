#include "hypergit/index/staging.hpp"

#include <algorithm>
#include <chrono>
#include <limits>

#include "hypergit/index/cache_file.hpp"
#include "hypergit/object/blob.hpp"
#include "hypergit/repository/repository.hpp"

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

std::optional<hyper::CacheEntry> hyper::stage_file(const Repository& repository,
                                                   const std::filesystem::path& working_directory, const std::filesystem::path& input_path) {
    std::error_code ec;
    if (const auto link_status = std::filesystem::symlink_status(working_directory / input_path, ec); ec || std::filesystem::is_symlink(link_status)) {
        return std::nullopt;
    }
    const auto relative_path = to_repo_path(repository, working_directory, input_path);
    if (!relative_path.has_value()) {
        return std::nullopt;
    }

    if (!relative_path->empty() &&
        *relative_path->begin() == RepositoryDirectoryName) {
        return std::nullopt;
    }

    const auto file_path = repository.work_tree / *relative_path;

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

    const auto obj_id = write_blob_from_file(repository.objects_dir, file_path);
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

    const auto mode = owner_executable || group_executable || others_executable ? FileMode::Executable:FileMode::Regular;
    return CacheEntry{
        .modified_time_ns = *modified_time,
        .file_size = static_cast<std::uint64_t>(file_size),
        .mode = mode,
        .obj_id = obj_id->data(),
        .path = *relative_path,
    };
}

bool hyper::update_index(const Repository& repository, std::span<const CacheEntry> new_entries) {
    if (new_entries.empty()) {
        return true;
    }
    const auto index_path = repository.metadata_dir / IndexFileName;
    auto index = CacheIndex{};
    if (std::error_code ec; !std::filesystem::exists(index_path, ec)) {
        if (ec) {
            return false;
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
    }


    for (const auto& entry : new_entries) {
        if (auto pos = std::ranges::lower_bound(index.entries, entry.path, {}, &CacheEntry::path); pos != index.entries.end() && pos->path == entry.path) {
            *pos = entry;
        } else {
            index.entries.insert(pos, entry);
        }
    }
    return cache::write_cache_file(index_path, index);
}

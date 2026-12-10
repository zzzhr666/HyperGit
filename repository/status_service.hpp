#pragma once
#include <filesystem>
#include <optional>
#include <vector>
#include <cstdint>

namespace hyper {
    struct Repository;

    enum class WorkTreeChangeKind :std::uint8_t {
        Modified,
        Deleted,
    };

    struct WorkTreeChange {
        std::filesystem::path path;
        WorkTreeChangeKind kind;
    };

    std::optional<std::vector<WorkTreeChange>>read_work_tree_changes(const Repository& repository);

    enum class IndexChangeKind : std::uint8_t {
        Added,
        Modified,
        Deleted,
    };

    struct IndexChange {
        std::filesystem::path path;
        IndexChangeKind kind;
    };

    std::optional<std::vector<IndexChange>>read_index_change_from_HEAD(const Repository& repository);

    std::optional<std::vector<std::filesystem::path>>read_untracked_files(const Repository& repository);
}

#pragma once
#include <filesystem>
#include <optional>
#include <vector>

namespace hyper {
    struct Repository;

    enum class WorkTreeChangeKind {
        Modified,
        Deleted,
    };

    struct WorkTreeChange {
        std::filesystem::path path;
        WorkTreeChangeKind kind;
    };

    std::optional<std::vector<WorkTreeChange>>read_work_tree_changes(const Repository& repository);
}

#include "status_service.hpp"

#include "repository.hpp"
#include "object/blob.hpp"

std::optional<std::vector<hyper::WorkTreeChange>> hyper::read_work_tree_changes(const Repository& repository) {
    const auto index_path = repository.metadata_dir / IndexFileName;
    std::error_code ec;
    if (!std::filesystem::exists(index_path, ec)) {
        if (ec) {
            return std::nullopt;
        }
        return std::vector<WorkTreeChange>{};
    }
    auto index = repository.index().read();
    if (!index.has_value()) {
        return std::nullopt;
    }
    std::vector<WorkTreeChange> work_tree_changes;
    for (auto& entry : index.value().entries) {
        auto file_path = repository.work_tree / entry.path;
        const bool exists = std::filesystem::exists(file_path, ec);
        if (ec) {
            return std::nullopt;
        }
        if (!exists) {
            work_tree_changes.emplace_back(entry.path, WorkTreeChangeKind::Deleted);
            continue;
        }
        auto cur_obj_id = calculate_blob_id_from_file(file_path);
        if (!cur_obj_id.has_value()) {
            return std::nullopt;
        }
        if (cur_obj_id.value() != ObjectId::from_digest(entry.obj_id)) {
            work_tree_changes.emplace_back(entry.path, WorkTreeChangeKind::Modified);
        }
    }
    return work_tree_changes;
}

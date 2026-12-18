#include "commit_service.hpp"

#include "merge_state_service.hpp"
#include "repository.hpp"
#include "object/commit.hpp"
#include "object/tree.hpp"

std::optional<hyper::ObjectId> hyper::create_commit_from_index(const Repository& repository, std::string_view message, CommitSignature author,
                                                               CommitSignature committer, std::span<const ObjectId> additional_parents) {
    auto reference = repository.references();
    auto head_path = reference.read_head();
    if (!head_path.has_value()) {
        return std::nullopt;
    }
    auto ref_value_opt = reference.read(head_path.value());
    if (!ref_value_opt.has_value()) {
        return std::nullopt;
    }
    auto& [object_id] = ref_value_opt.value();
    std::vector<ObjectId> parents;
    if (object_id.has_value()) {
        parents.emplace_back(object_id.value());
    }
    if (auto merge_head = read_merge_head(repository); merge_head.has_value()) {
        parents.emplace_back(merge_head.value());
    }
    parents.insert(parents.end(), additional_parents.begin(), additional_parents.end());
    auto index_opt = repository.index().read();
    if (!index_opt.has_value()) {
        return std::nullopt;
    }
    auto object_store = repository.objects();
    auto tree_id = write_tree_from_index(object_store, index_opt.value().entries);
    if (!tree_id.has_value()) {
        return std::nullopt;
    }
    auto commit = Commit{
        .tree = tree_id.value(),
        .parents = parents,
        .author = std::move(author),
        .committer = std::move(committer),
        .message = std::string{message},
    };
    auto object_id_opt = write_commit(object_store, commit);
    if (!object_id_opt.has_value()) {
        return std::nullopt;
    }
    if (!reference.update(head_path.value(), object_id_opt.value())) {
        return std::nullopt;
    }
    if (!clear_merge_head(repository)) {
        return std::nullopt;
    }
    return object_id_opt;
}

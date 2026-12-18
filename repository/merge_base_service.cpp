#include "merge_base_service.hpp"

#include <queue>
#include <unordered_set>

#include "object/commit.hpp"

namespace {
    std::optional<std::unordered_set<std::string>> collect_ancestors(const hyper::ObjectStore& object_store, const hyper::ObjectId& child) {
        std::unordered_set<std::string> ancestors;
        std::queue<hyper::ObjectId> pending;
        pending.push(child);
        while (!pending.empty()) {
            auto current = pending.front();
            pending.pop();
            if (const auto inserted = ancestors.emplace(current.to_hex()).second; !inserted) {
                continue;
            }
            const auto commit = hyper::read_commit(object_store, current);
            if (!commit.has_value()) {
                return std::nullopt;
            }
            for (const auto& parent : commit.value().parents) {
                pending.push(parent);
            }
        }
        return ancestors;
    }

    std::optional<bool> is_ancestor(const hyper::ObjectStore& object_store, const hyper::ObjectId& ancestor, const hyper::ObjectId& descendant) {
        std::unordered_set<std::string> visited;
        std::queue<hyper::ObjectId> pending;
        pending.push(descendant);
        while (!pending.empty()) {
            const auto current = pending.front();
            pending.pop();
            if (!visited.emplace(current.to_hex()).second) {
                continue;
            }
            const auto commit = hyper::read_commit(object_store, current);
            if (!commit.has_value()) {
                return std::nullopt;
            }
            if (current == ancestor) {
                return true;
            }
            for (const auto& parent : commit.value().parents) {
                pending.push(parent);
            }
        }
        return false;
    }
}

std::optional<hyper::MergeBaseResult> hyper::find_merge_base(const ObjectStore& object_store, const ObjectId& ours, const ObjectId& theirs) {
    const auto ours_ancestors_opt = collect_ancestors(object_store, ours);
    if (!ours_ancestors_opt.has_value()) {
        return std::nullopt;
    }
    const auto& ours_ancestors = ours_ancestors_opt.value();
    if (ours_ancestors.contains(theirs.to_hex())) {
        return MergeBaseResult{
            .kind = MergeBaseKind::Unique,
            .base = theirs
        };
    }
    const auto theirs_ancestors_opt = collect_ancestors(object_store, theirs);
    if (!theirs_ancestors_opt.has_value()) {
        return std::nullopt;
    }
    const auto& theirs_ancestors = theirs_ancestors_opt.value();
    if (theirs_ancestors.contains(ours.to_hex())) {
        return MergeBaseResult{
            .kind = MergeBaseKind::Unique,
            .base = ours
        };
    }
    std::vector<std::string> candidates;
    for (const auto& id : ours_ancestors) {
        if (theirs_ancestors.contains(id)) {
            candidates.emplace_back(id);
        }
    }
    if (candidates.empty()) {
        return MergeBaseResult{
            .kind = MergeBaseKind::Unrelated,
        };
    }
    std::vector<std::string> res;
    for (const auto& candidate : candidates) {
        bool is_old = false;
        for (const auto& other_candidate : candidates) {
            if (other_candidate == candidate) {
                continue;
            }
            auto candidate_id = ObjectId::from_hex(candidate);
            if (!candidate_id.has_value()) {
                return std::nullopt;
            }
            auto other_candidate_id = ObjectId::from_hex(other_candidate);
            if (!other_candidate_id.has_value()) {
                return std::nullopt;
            }
            auto valid = is_ancestor(object_store, candidate_id.value(), other_candidate_id.value());
            if (!valid.has_value()) {
                return std::nullopt;
            }
            if (valid.value()) {
                is_old = true;
                break;
            }
        }
        if (!is_old) {
            res.emplace_back(candidate);
        }
    }
    if (res.size() != 1) {
        return MergeBaseResult{
            .kind = MergeBaseKind::Multiple,
        };
    }
    const auto merge_base = ObjectId::from_hex(res.front());
    if (!merge_base.has_value()) {
        return std::nullopt;
    }
    return MergeBaseResult{
        .kind = MergeBaseKind::Unique,
        .base = merge_base.value(),
    };
}

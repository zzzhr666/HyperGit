#include "history_service.hpp"

#include <algorithm>
#include <cstddef>
#include <queue>
#include <unordered_map>
#include <unordered_set>

#include "repository.hpp"

namespace {
    struct NewerCommitFirst {
        bool operator()(const hyper::CommitRecord& lhs, const hyper::CommitRecord& rhs) const {
            if (lhs.commit.committer.timestamp == rhs.commit.committer.timestamp) {
                return lhs.id < rhs.id;
            }
            return lhs.commit.committer.timestamp < rhs.commit.committer.timestamp;
        }
    };


    std::optional<std::vector<hyper::CommitRecord>> parse_dag_commits(const hyper::Repository& repository, hyper::ObjectId current_id) {
        std::vector<hyper::CommitRecord> commit_logs;
        std::unordered_map<std::string, hyper::CommitRecord> commit_map;
        std::unordered_map<std::string, std::size_t> remaining_children;
        std::priority_queue<hyper::CommitRecord, std::vector<hyper::CommitRecord>, NewerCommitFirst> heap;
        std::queue<hyper::ObjectId> commit_queue;
        std::unordered_set<std::string> visited;
        visited.insert(current_id.to_hex());

        commit_queue.push(current_id);
        while (!commit_queue.empty()) {
            const auto top = commit_queue.front();
            commit_queue.pop();
            const auto top_hex = top.to_hex();
            remaining_children.try_emplace(top_hex, 0);
            auto commit = hyper::read_commit(repository.objects(), top);
            if (!commit.has_value()) {
                return std::nullopt;
            }
            for (const auto& parent : commit->parents) {
                const auto parent_hex = parent.to_hex();
                ++remaining_children[parent_hex];
                if (visited.insert(parent_hex).second) {
                    commit_queue.push(parent);
                }
            }
            commit_map.try_emplace(top_hex, hyper::CommitRecord{.id = top, .commit = std::move(commit.value())});
        }
        for (const auto& [id, commit] : commit_map) {
            if (remaining_children.at(id) == 0) {
                heap.emplace(commit);
            }
        }
        while (!heap.empty()) {
            auto current = heap.top();
            heap.pop();
            for (const auto& parent : current.commit.parents) {
                const auto parent_hex = parent.to_hex();
                if (auto& child_count = remaining_children.at(parent_hex); --child_count > 0) {
                    continue;
                }
                heap.emplace(commit_map.at(parent_hex));
            }
            commit_logs.emplace_back(std::move(current));
        }
        if (commit_logs.size() != commit_map.size()) {
            return std::nullopt;
        }
        return commit_logs;
    }
}

std::optional<std::vector<hyper::CommitRecord>> hyper::read_history_from_head(const Repository& repository, HistoryOrder order) {
    const auto head_path = repository.references().read_head();
    if (!head_path.has_value()) {
        return std::nullopt;
    }
    auto obj_id_opt = repository.references().read(head_path.value());
    if (!obj_id_opt.has_value()) {
        return std::nullopt;
    }
    const auto& [obj_id] = obj_id_opt.value();
    if (!obj_id.has_value()) {
        return std::vector<CommitRecord>{};
    }

    auto commits = parse_dag_commits(repository, obj_id.value());
    if (!commits.has_value()) {
        return std::nullopt;
    }
    switch (order) {
    case HistoryOrder::NewestFirst:
        break;
    case HistoryOrder::OldestFirst:
        std::ranges::reverse(commits.value());
        break;
    default:
        return std::nullopt;
    }
    return commits;
}

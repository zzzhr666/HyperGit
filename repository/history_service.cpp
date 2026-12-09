#include "history_service.hpp"

#include <algorithm>

#include "repository.hpp"

std::optional<std::vector<hyper::CommitRecord>> hyper::read_history_from_head(const Repository& repository, HistoryOrder order) {
    const auto head_path = repository.references().read_head();
    if (!head_path.has_value()) {
        return std::nullopt;
    }
    auto obj_id_opt = repository.references().read(head_path.value());
    if (!obj_id_opt.has_value()) {
        return std::nullopt;
    }
    std::vector<CommitRecord> commits;
    const auto& [obj_id] = obj_id_opt.value();
    if (!obj_id.has_value()) {
        return commits;
    }

    auto current_id = obj_id;
    while (true) {
        auto commit = read_commit(repository.objects(), current_id.value());
        if (!commit.has_value()) {
            return std::nullopt;
        }
        commits.emplace_back(current_id.value(), commit.value());
        if (commit.value().parents.empty()) {
            break;
        }
        if (commit.value().parents.size() > 1) { //暂时只允许线性历史
            return std::nullopt;
        }
        current_id = commit.value().parents.front();
    }
    switch (order) {
    case HistoryOrder::NewestFirst:
        break;
    case HistoryOrder::OldestFirst:
        std::ranges::reverse(commits);
        break;
    default:
        return std::nullopt;
    }
    return commits;
}

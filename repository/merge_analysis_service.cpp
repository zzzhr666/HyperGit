#include "merge_analysis_service.hpp"

#include "merge_base_service.hpp"

std::optional<hyper::MergeAnalysis> hyper::analyze_merge(const ObjectStore& object_store, const ObjectId& ours, const ObjectId& theirs) {
    auto result_opt = find_merge_base(object_store, ours, theirs);
    if (!result_opt.has_value()) {
        return std::nullopt;
    }
    switch (const auto& [kind, base] = result_opt.value(); kind) {
    case MergeBaseKind::Unique:
        if (!base.has_value()) {
            return std::nullopt;
        }
        if (base.value() == theirs) {
            return MergeAnalysis{
                .kind = MergeAnalysisKind::AlreadyUpToDate,
                .merge_base = base,
            };
        }
        if (base.value() == ours) {
            return MergeAnalysis{
                .kind = MergeAnalysisKind::FastForward,
                .merge_base = base,
            };
        }
        return MergeAnalysis{
            .kind = MergeAnalysisKind::ThreeWayMerge,
            .merge_base = base,
        };
    case MergeBaseKind::Unrelated:
        return MergeAnalysis{
            .kind = MergeAnalysisKind::UnrelatedHistories,
        };
    case MergeBaseKind::Multiple:
        return MergeAnalysis{
            .kind = MergeAnalysisKind::MultipleMergeBases,
        };
    default:
        return std::nullopt;
    }
}

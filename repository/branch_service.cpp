#include "branch_service.hpp"

#include "repository.hpp"

bool hyper::create_branch(const Repository& repository, const std::string_view name) {
    const auto ref_path = std::filesystem::path{"refs"} / "heads" / name;
    auto ref_value = repository.references().read(ref_path);
    if (!ref_value.has_value()) {
        return false;
    }
    const auto [object_id] = ref_value.value();
    if (object_id.has_value()) {
        return false;
    }
    const auto head_opt = repository.references().read_head();
    if (!head_opt.has_value()) {
        return false;
    }
    const auto head = repository.references().read(head_opt.value());
    if (!head.has_value() || !head.value().object_id.has_value()) {
        return false;
    }
    return repository.references().update(ref_path, head.value().object_id.value());
}

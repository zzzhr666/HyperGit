#pragma once
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

#include "object/object_id.hpp"

namespace hyper {
    struct ReferenceValue {
        std::optional<ObjectId> object_id;
    };

    struct LocalBranch {
        std::filesystem::path name;
        bool is_current{};
    };

    class ReferenceStore {
    public:
        explicit ReferenceStore(std::filesystem::path metadata_dir);

        std::optional<std::filesystem::path> read_head() const;

        std::optional<std::vector<LocalBranch>> list_local_branches() const;

        std::optional<ReferenceValue> read(const std::filesystem::path& reference_path) const;

        bool update(const std::filesystem::path& reference_path, const ObjectId& object_id) const;

        bool write_head(const std::filesystem::path& reference_path) const;

    private:
        std::filesystem::path metadata_dir_;
    };

}

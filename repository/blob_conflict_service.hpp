#pragma once
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>


namespace hyper {
    enum class BlobConflictKind : std::uint8_t {
        Text,
        Binary,
    };

    struct BlobConflictContent {
        BlobConflictKind kind;
        std::vector<std::byte> content;
    };

    BlobConflictContent create_blob_conflict_content(std::span<const std::byte> ours, std::span<const std::byte> theirs, std::string_view ours_label,
                                                     std::string_view theirs_label);
}

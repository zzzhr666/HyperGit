#pragma once
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace hyper {
    inline constexpr std::string_view BlobObjectTypeName = "blob";
    inline constexpr std::string_view TreeObjectTypeName = "tree";
    inline constexpr std::string_view CommitObjectTypeName = "commit";

    enum class ObjectType {
        Blob,
        Tree,
        Commit,
    };

    constexpr std::string_view object_type_name(const ObjectType type) noexcept {
        switch (type) {
        case ObjectType::Blob:
            return BlobObjectTypeName;
        case ObjectType::Tree:
            return TreeObjectTypeName;
        case ObjectType::Commit:
            return CommitObjectTypeName;
        }
        return {};
    }

    struct ObjectView {
        ObjectType type;
        std::span<const std::byte> payload;
    };

    std::vector<std::byte> encode_object(ObjectType type, std::span<const std::byte> payload);

    std::optional<ObjectView> parse_object(std::span<const std::byte> encoded);
}

#pragma once
#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "object_id.hpp"
#include "index/cache.hpp"
#include "storage/object_store.hpp"


namespace hyper {
    constexpr std::array TreeHead{
        std::byte{'t'}, std::byte{'r'}, std::byte{'e'}, std::byte{'e'}, std::byte{' '},
    };

    enum class TreeEntryMode : std::uint32_t {
        RegularBlob = 0100644,
        ExecutableBlob = 0100755,
        Directory = 0040000,
    };

    struct TreeEntry {
        TreeEntryMode mode;
        std::string name;
        ObjectId object_id;
    };


    class Tree {
    public:
        bool insert(const TreeEntry& entry);

        [[nodiscard]] std::span<const TreeEntry> entries() const noexcept {
            return entries_;
        }

    private:
        std::vector<TreeEntry> entries_;
    };

    std::optional<std::vector<std::byte>> encode_tree(const Tree& tree);

    std::optional<Tree> decode_tree(std::span<const std::byte> encoded);

    std::optional<ObjectId> write_tree(const ObjectStore& object_store, const Tree& tree);

    std::optional<Tree> read_tree(const ObjectStore& object_store, const ObjectId& object_id);

    std::optional<ObjectId> write_tree_from_index(const ObjectStore& object_store, std::span<const CacheEntry> entries);
}

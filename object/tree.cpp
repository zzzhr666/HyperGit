#include "tree.hpp"

#include <algorithm>
#include <charconv>
#include <unordered_map>

#include "serialization/binary_reader.hpp"
#include "serialization/binary_writer.hpp"
#include "storage/object_store.hpp"


namespace {
    std::optional<std::string> to_mode_text(hyper::TreeEntryMode mode) {
        std::string buffer;
        buffer.resize(12);
        const auto value = static_cast<std::uint32_t>(mode);
        const auto [end,err] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, 8);
        if (err != std::errc{}) {
            return std::nullopt;
        }
        return std::string{buffer.data(), end};
    }

    std::optional<hyper::TreeEntryMode> from_mode_text(const std::vector<std::byte>& mode_text) {
        std::uint32_t value{};
        const auto start = reinterpret_cast<const char*>(mode_text.data());
        const auto end = start + mode_text.size();
        if (auto [ptr,ec] = std::from_chars(start, end, value, 8); ec != std::errc{} || ptr != end) {
            return std::nullopt;
        }
        return static_cast<hyper::TreeEntryMode>(value);
    }

    bool is_valid_tree_entry_name(const std::string_view name) {
        return !name.empty() && name != "." && name != ".." &&
            name.find('\0') == std::string_view::npos &&
            name.find('/') == std::string_view::npos &&
            name.find('\\') == std::string_view::npos;
    }

    bool encode_tree_entry(hyper::BinaryWriter& writer, const hyper::TreeEntry& entry) {
        auto mode_opt = to_mode_text(entry.mode);
        if (!mode_opt.has_value()) {
            return false;
        }
        if (!is_valid_tree_entry_name(entry.name)) {
            return false;
        }
        const auto& mode = mode_opt.value();
        const auto prefix = mode + ' ' + entry.name + '\0';
        const auto ptr = reinterpret_cast<const std::byte*>(prefix.data());
        writer.write_bytes(std::vector(ptr, ptr + prefix.size()));
        writer.write_bytes(entry.object_id.data());
        return true;
    }

    constexpr std::array<hyper::TreeEntryMode, 3> TreeEntryModes{{hyper::TreeEntryMode::RegularBlob, hyper::TreeEntryMode::ExecutableBlob, hyper::TreeEntryMode::Directory}};

    constexpr bool is_valid_tree_entry_mode(hyper::TreeEntryMode value) {
        return std::ranges::any_of(TreeEntryModes, [value](const hyper::TreeEntryMode& mode) {
            return value == mode;
        });
    }

    std::optional<hyper::TreeEntry> parse_entry(hyper::BinaryReader& reader) {
        const auto mode_opt = reader.read_until(std::byte{' '});
        if (!mode_opt.has_value()) {
            return std::nullopt;
        }
        const auto mode = from_mode_text(mode_opt.value());
        if (!mode.has_value() || !is_valid_tree_entry_mode(mode.value())) {
            return std::nullopt;
        }
        const auto& valid_mode = mode.value();
        const auto canonical_mode_text = to_mode_text(valid_mode);
        if (!canonical_mode_text.has_value() ||
            mode_opt->size() != canonical_mode_text->size() ||
            !std::equal(
                mode_opt->begin(),
                mode_opt->end(),
                reinterpret_cast<const std::byte*>(canonical_mode_text->data())
            )) {
            return std::nullopt;
        }
        const auto name_opt = reader.read_until(std::byte{'\0'});
        if (!name_opt.has_value()) {
            return std::nullopt;
        }
        const auto& name = name_opt.value();
        const auto obj_id_opt = reader.read_bytes(32);
        if (!obj_id_opt.has_value()) {
            return std::nullopt;
        }
        const auto& obj_id = obj_id_opt.value();
        const auto object_id = hyper::ObjectId::from_digest(obj_id);
        if (!object_id.has_value()) {
            return std::nullopt;
        }
        return hyper::TreeEntry{
            .mode = valid_mode,
            .name = std::string{reinterpret_cast<const char*>(name.data()), name.size()},
            .object_id = object_id.value(),
        };
    }


    constexpr std::strong_ordering compare_base_name(const hyper::TreeEntry& lhs,
                                                     const hyper::TreeEntry& rhs) noexcept {
        const std::size_t common_len = std::min(lhs.name.size(), rhs.name.size());

        // 比较前缀
        for (std::size_t i = 0; i < common_len; ++i) {
            const auto a = static_cast<unsigned char>(lhs.name[i]);
            const auto b = static_cast<unsigned char>(rhs.name[i]);
            if (a != b) {
                return a <=> b; // 大部分比较在这里直接结束
            }
        }

        // 若前缀相同但长度不同
        if (lhs.name.size() != rhs.name.size()) {
            const int next_lhs = (lhs.name.size() == common_len)
                                     ? (lhs.mode == hyper::TreeEntryMode::Directory ? static_cast<int>('/') : -1)
                                     : static_cast<int>(static_cast<unsigned char>(lhs.name[common_len]));

            const int next_rhs = (rhs.name.size() == common_len)
                                     ? (rhs.mode == hyper::TreeEntryMode::Directory ? static_cast<int>('/') : -1)
                                     : static_cast<int>(static_cast<unsigned char>(rhs.name[common_len]));

            return next_lhs <=> next_rhs;
        }

        const bool lhs_is_directory = lhs.mode == hyper::TreeEntryMode::Directory;
        const bool rhs_is_directory = rhs.mode == hyper::TreeEntryMode::Directory;

        if (lhs_is_directory == rhs_is_directory) {
            return std::strong_ordering::equal;
        }
        return lhs_is_directory ? std::strong_ordering::greater : std::strong_ordering::less;
    }


    std::optional<hyper::Tree> build_tree(hyper::BinaryReader& reader) {
        hyper::Tree tree;
        while (!reader.empty()) {
            auto entry = parse_entry(reader);
            if (!entry.has_value()) {
                return std::nullopt;
            }
            if (!tree.insert(entry.value())) {
                return std::nullopt;
            }
        }
        return tree;
    }

    std::optional<hyper::TreeEntryMode> mapping_file_mode_to_entry_mode(hyper::FileMode mode) noexcept {
        switch (mode) {
        case hyper::FileMode::Executable:
            return hyper::TreeEntryMode::ExecutableBlob;
        case hyper::FileMode::Regular:
            return hyper::TreeEntryMode::RegularBlob;
        default:
            return std::nullopt;
        }
    }

    using EntryPointers = std::vector<const hyper::CacheEntry*>;

    std::optional<hyper::ObjectId> write_tree_directory(const std::filesystem::path& objects_root, const EntryPointers& entries, std::size_t depth) {
        hyper::Tree tree;
        std::unordered_map<std::string, const hyper::CacheEntry*> files;
        std::unordered_map<std::string, EntryPointers> directories;
        for (const auto& entry : entries) {
            auto component = entry->path.begin();
            for (std::size_t i = 0; i < depth; ++i) {
                if (component == entry->path.end()) {
                    return std::nullopt;
                }
                ++component;
            }
            if (component == entry->path.end()) {
                return std::nullopt;
            }
            auto utf8 = component->generic_u8string();
            auto name = std::string{reinterpret_cast<const char*>(utf8.data()), utf8.size()};
            auto next_component = component;
            ++next_component;
            if (next_component == entry->path.end()) {
                if (directories.contains(name)) {
                    return std::nullopt;
                }
                auto [it,ok] = files.emplace(name, entry);
                if (!ok) {
                    return std::nullopt;
                }
            } else {
                if (files.contains(name)) {
                    return std::nullopt;
                }
                directories[name].push_back(entry);
            }
        }
        for (const auto& [name,entry] : files) {
            auto obj_id = hyper::ObjectId::from_digest(entry->obj_id);
            if (!obj_id.has_value()) {
                return std::nullopt;
            }
            auto mode_opt = mapping_file_mode_to_entry_mode(entry->mode);
            if (!mode_opt.has_value()) {
                return std::nullopt;
            }
            auto new_entry = hyper::TreeEntry{
                .mode = mode_opt.value(),
                .name = name,
                .object_id = obj_id.value(),
            };
            if (!tree.insert(new_entry)) {
                return std::nullopt;
            }
        }
        for (const auto& [name,child_entries] : directories) {
            auto child_id = write_tree_directory(objects_root, child_entries, depth + 1);
            if (!child_id.has_value()) {
                return std::nullopt;
            }
            auto new_entry = hyper::TreeEntry{
                .mode = hyper::TreeEntryMode::Directory,
                .name = name,
                .object_id = child_id.value(),
            };
            if (!tree.insert(new_entry)) {
                return std::nullopt;
            }
        }
        return hyper::write_tree(objects_root, tree);
    }
}

bool hyper::Tree::insert(const TreeEntry& entry) {
    if (!is_valid_tree_entry_mode(entry.mode) || !is_valid_tree_entry_name(entry.name)) {
        return false;
    }
    const auto pos = std::ranges::lower_bound(entries_, entry, [](const TreeEntry& lhs, const TreeEntry& rhs)-> bool {
        return compare_base_name(lhs, rhs) == std::strong_ordering::less;
    });
    if (pos != entries_.end() && pos->name == entry.name) {
        return false;
    }
    if (pos != entries_.begin() && std::prev(pos)->name == entry.name) {
        return false;
    }
    entries_.insert(pos, entry);
    return true;
}

std::optional<std::vector<std::byte>> hyper::encode_tree(const Tree& tree) {
    BinaryWriter payload_writer;
    for (const auto& entry : tree.entries()) {
        if (!encode_tree_entry(payload_writer, entry)) {
            return std::nullopt;
        }
    }

    const auto payload_size = std::to_string(payload_writer.size());
    BinaryWriter result_writer;
    result_writer.write_bytes(TreeHead);
    result_writer.write_bytes(std::span{reinterpret_cast<const std::byte*>(payload_size.data()), payload_size.size(),});
    result_writer.write_bytes(std::array{std::byte{'\0'}});
    result_writer.write_bytes(payload_writer.bytes());

    const auto result = result_writer.bytes();
    return std::vector<std::byte>{result.begin(), result.end()};
}

std::optional<hyper::Tree> hyper::decode_tree(std::span<const std::byte> encoded) {
    BinaryReader reader{encoded};
    const auto header = reader.read_bytes(TreeHead.size());
    if (!header.has_value()) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < TreeHead.size(); ++i) {
        if (header.value()[i] != TreeHead[i]) {
            return std::nullopt;
        }
    }
    const auto null_it = std::ranges::find(encoded, std::byte{'\0'});
    if (null_it == encoded.end()) {
        return std::nullopt;
    }
    const auto header_end = encoded.begin() + TreeHead.size();
    const auto size_len = static_cast<std::size_t>(std::distance(header_end, null_it));
    if (size_len == 0) {
        return std::nullopt;
    }
    const auto first = reinterpret_cast<const char*>(std::to_address(header_end));
    const auto last = first + size_len;
    std::size_t expected{};
    if (const auto [ptr,ec] = std::from_chars(first, last, expected); ec != std::errc() || ptr != last) {
        return std::nullopt;
    }
    if (std::to_string(expected) != std::string_view(first, size_len)) {
        return std::nullopt;
    }
    const auto payload_start = null_it + 1;
    if (std::distance(payload_start, encoded.end()) != expected) {
        return std::nullopt;
    }

    const auto payload_offset = static_cast<std::size_t>(
        std::distance(encoded.begin(), payload_start)
    );
    BinaryReader payload_reader{encoded.subspan(payload_offset, expected)};
    return build_tree(payload_reader);
}

std::optional<hyper::ObjectId> hyper::write_tree(const std::filesystem::path& objects_root, const Tree& tree) {
    auto tree_opt = encode_tree(tree);
    if (!tree_opt.has_value()) {
        return std::nullopt;
    }
    return write_object(objects_root, tree_opt.value());
}

std::optional<hyper::Tree> hyper::read_tree(const std::filesystem::path& objects_root, const ObjectId& object_id) {
    auto obj_opt = read_object(objects_root, object_id);
    if (!obj_opt.has_value()) {
        return std::nullopt;
    }
    return decode_tree(obj_opt.value());
}

std::optional<hyper::ObjectId> hyper::write_tree_from_index(const std::filesystem::path& objects_root, std::span<const CacheEntry> entries) {
    EntryPointers entry_pointers;
    entry_pointers.reserve(entries.size());
    for (const auto& entry : entries) {
        entry_pointers.emplace_back(&entry);
    }
    return write_tree_directory(objects_root, entry_pointers, 0);
}

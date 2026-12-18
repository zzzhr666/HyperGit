#include "blob_conflict_service.hpp"

#include "serialization/binary_writer.hpp"

namespace {
    constexpr std::string_view separate_line = "=======\n";
    constexpr std::string_view to_left_arrow = "<<<<<<< ";
    constexpr std::string_view to_right_arrow = ">>>>>>> ";
}

hyper::BlobConflictContent hyper::create_blob_conflict_content(std::span<const std::byte> ours, std::span<const std::byte> theirs, std::string_view ours_label,
                                                               std::string_view theirs_label) {
    constexpr std::byte nul{'\0'};
    auto ours_it = std::ranges::find(ours, nul);
    auto theirs_it = std::ranges::find(theirs, nul);
    if (ours_it != ours.end() || theirs_it != theirs.end()) {
        return {.kind = BlobConflictKind::Binary};
    }
    BinaryWriter writer;
    writer.write_text(to_left_arrow);
    writer.write_text(ours_label);
    writer.write_text("\n");
    writer.write_bytes(ours);
    if (!ours.empty() && ours.back() != std::byte{'\n'}) {
        writer.write_text("\n");
    }
    writer.write_text(separate_line);
    writer.write_bytes(theirs);
    if (!theirs.empty() && theirs.back() != std::byte{'\n'}) {
        writer.write_text("\n");
    }
    writer.write_text(to_right_arrow);
    writer.write_text(theirs_label);
    writer.write_text("\n");
    return {
        .kind = BlobConflictKind::Text,
        .content = writer.get_all(),
    };
}

#pragma once

#include <compare>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <vector>

namespace edt {
namespace fs = std::filesystem;

struct AnnotationPosition {
    std::size_t line;
    std::size_t byte_column;
    auto operator<=>(const AnnotationPosition&) const = default;
};

struct AnnotationRange {
    AnnotationPosition start, end;
    auto operator<=>(const AnnotationRange&) const = default;
};

struct Annotation {
    fs::path source;
    fs::path file;
    std::optional<AnnotationRange> range;
};

fs::path annotation_path(const fs::path& source, const std::optional<AnnotationRange>& range);
std::optional<Annotation> parse_annotation_path(const fs::path& file);
std::vector<Annotation> list_annotations(const fs::path& root);

} // namespace edt

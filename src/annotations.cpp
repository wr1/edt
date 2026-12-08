#include "annotations.hpp"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <string>
#include <string_view>
#include <tuple>

namespace edt {
namespace {
const fs::path annotation_dir = ".edt/annotations";

std::string range_name(const AnnotationRange& range) {
    auto position = [](AnnotationPosition pos) {
        return std::to_string(pos.line) + "-" + std::to_string(pos.byte_column);
    };
    return position(range.start) + "_" + position(range.end) + ".md";
}

std::optional<AnnotationRange> parse_range(const fs::path& file) {
    const auto name = file.string();
    std::string_view remaining = name;
    auto read = [&](std::string_view separator, std::size_t& number) {
        auto result = std::from_chars(remaining.data(), remaining.data() + remaining.size(), number);
        if (result.ec != std::errc{} || number == 0) return false;
        remaining.remove_prefix(result.ptr - remaining.data());
        if (!remaining.starts_with(separator)) return false;
        remaining.remove_prefix(separator.size());
        return true;
    };
    AnnotationRange range{};
    if (!read("-", range.start.line) || !read("_", range.start.byte_column) ||
        !read("-", range.end.line) || !read(".md", range.end.byte_column) ||
        !remaining.empty() || range.start >= range.end || range_name(range) != name)
        return std::nullopt;
    return range;
}
} // namespace

fs::path annotation_path(const fs::path& source, const std::optional<AnnotationRange>& range) {
    auto directory = annotation_dir;
    for (const auto& part : source) directory = directory / "children" / part;
    return range ? directory / "selections" / range_name(*range) : directory / "note.md";
}

std::optional<Annotation> parse_annotation_path(const fs::path& file) {
    auto [base, part] = std::mismatch(annotation_dir.begin(), annotation_dir.end(), file.begin(), file.end());
    if (base != annotation_dir.end()) return std::nullopt;

    fs::path source;
    while (part != file.end() && *part == "children") {
        ++part;
        if (part == file.end() || part->empty() || *part == "." || *part == ".." || *part == ".git")
            return std::nullopt;
        source /= *part++;
    }

    if (part == file.end()) return std::nullopt;
    if (*part == "note.md" && std::next(part) == file.end())
        return Annotation{source, file, std::nullopt};
    if (*part == "selections" && ++part != file.end() && std::next(part) == file.end()) {
        if (auto range = parse_range(*part)) return Annotation{source, file, range};
    }
    return std::nullopt;
}

std::vector<Annotation> list_annotations(const fs::path& root) {
    std::vector<Annotation> notes;
    std::error_code error;
    if (!fs::is_directory(fs::symlink_status(root / ".edt", error)) ||
        !fs::is_directory(fs::symlink_status(root / annotation_dir, error)))
        return notes;

    fs::recursive_directory_iterator it(root / annotation_dir, fs::directory_options::skip_permission_denied, error);
    for (; !error && it != fs::recursive_directory_iterator{}; it.increment(error)) {
        std::error_code type_error;
        if (!fs::is_regular_file(it->symlink_status(type_error))) continue;
        if (auto note = parse_annotation_path(it->path().lexically_relative(root)))
            notes.push_back(std::move(*note));
    }
    std::sort(notes.begin(), notes.end(), [](const Annotation& a, const Annotation& b) {
        return std::tie(a.source, a.range) < std::tie(b.source, b.range);
    });
    return notes;
}

} // namespace edt

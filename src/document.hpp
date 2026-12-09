#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <cpptui/syntax.hpp>

namespace edt {

struct NonTextFile : std::runtime_error {
    explicit NonTextFile(const std::filesystem::path& path);
};

struct Document {
    struct Heading {
        std::size_t row;
        std::size_t level;
    };

    std::filesystem::path file;
    std::string title;
    cpptui::Text text;
    cpptui::EditorState editor;
    cpptui::syntax::Highlighter syntax;

    Document(std::filesystem::path path, std::string label, cpptui::syntax::Language language,
             const cpptui::syntax::Palette& palette, bool annotation = false);
    bool dirty() const;
    bool has_saved_version() const { return original.has_value(); }
    const std::vector<Heading>& headings() const;
    std::size_t gutter_width() const;
    void place_caret(std::size_t row, std::size_t column, bool extend);
    void key(cpptui::event::KeyEvent key);
    void paste(std::string_view value);
    void save();

private:
    std::optional<std::string> original;
    std::size_t saved_revision = 0;
    bool crlf = false;
    mutable std::optional<std::size_t> heading_revision;
    mutable std::vector<Heading> heading_index;

    void unindent();
    bool edit_bullet(cpptui::event::KeyCode key);
};

} // namespace edt

#include "document.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <vector>

#include <treedit/io.hpp>

namespace edt {
namespace fs = std::filesystem;
using namespace cpptui;
using event::KeyCode;
using event::KeyEvent;
using syntax::Language;

namespace {
constexpr std::string_view indent_step = "    ";

std::size_t bullet_prefix_length(std::string_view item) {
    if (item.size() < 2 || (item[0] != '*' && item[0] != '-') ||
        (item[1] != ' ' && item[1] != '\t')) return 0;
    return std::min(item.find_first_not_of(" \t", 1), item.size());
}

std::string normalize_newlines(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '\r' || i + 1 == value.size() || value[i + 1] != '\n')
            result += value[i];
    }
    return result;
}

bool has_external_extension(const fs::path& file) {
    auto extension = file.extension().string();
    for (auto& ch : extension) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    constexpr std::string_view extensions[] = {
        ".pdf", ".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp", ".tif", ".tiff",
        ".ico", ".avif", ".heic", ".mp3", ".mp4", ".wav", ".mkv", ".mov",
        ".docx", ".xlsx", ".pptx", ".odt", ".ods", ".epub", ".zip",
    };
    return std::find(std::begin(extensions), std::end(extensions), extension) != std::end(extensions);
}

bool binary_content(std::string_view text) {
    constexpr std::string_view pdf_header = "%PDF-";
    return text.find('\0') != text.npos ||
           (text.starts_with(pdf_header) && text.size() > pdf_header.size() &&
            std::isdigit(static_cast<unsigned char>(text[pdf_header.size()])));
}

std::string read_document(const fs::path& path) {
    const auto size = fs::file_size(path);
    if (size != 0 && has_external_extension(path)) throw NonTextFile(path);
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open " + path.filename().string());
    if (size > 16 * 1024 * 1024) {
        std::array<char, 8192> sample;
        input.read(sample.data(), sample.size());
        if (binary_content({sample.data(), static_cast<std::size_t>(input.gcount())})) throw NonTextFile(path);
        throw std::runtime_error("File exceeds the 16 MiB editing limit");
    }
    std::string value((std::istreambuf_iterator<char>(input)), {});
    if (binary_content(value)) throw NonTextFile(path);
    return value;
}
} // namespace

NonTextFile::NonTextFile(const fs::path& path)
    : std::runtime_error("Non-text file: " + path.filename().string()) {}

Document::Document(fs::path path, std::string label, Language language,
                   const syntax::Palette& palette, bool annotation)
    : file(std::move(path)), title(std::move(label)), syntax(language, palette) {
    if (fs::exists(file)) {
        original = annotation ? treedit::read_file(file) : read_document(file);
        crlf = original->find("\r\n") != std::string::npos;
    }
    text = Text::raw(normalize_newlines(original.value_or("")));
}

bool Document::dirty() const { return editor.revision != saved_revision; }

const std::vector<Document::Heading>& Document::headings() const {
    static const std::vector<Heading> empty;
    if (syntax.language() != Language::Markdown) return empty;
    if (heading_revision == editor.revision) return heading_index;

    heading_index.clear();
    char fence = '\0';
    std::size_t fence_length = 0;
    for (std::size_t row = 0; row < text.lines.size(); ++row) {
        auto content = EditorState::content(text.lines[row]);
        const auto indent = content.find_first_not_of(' ');
        if (indent > 3) continue;

        auto line = std::string_view(content).substr(indent);
        const char marker = line.front();
        if (marker != '#' && marker != '`' && marker != '~') continue;
        const auto count = std::min(line.find_first_not_of(marker), line.size());
        const auto rest = line.substr(count);
        if (fence) {
            if (marker == fence && count >= fence_length && rest.find_first_not_of(" \t") == rest.npos)
                fence = '\0';
        } else if (marker == '#') {
            if (count <= 6 && (rest.empty() || rest.starts_with(' ') || rest.starts_with('\t')))
                heading_index.push_back({row, count});
        } else if (count >= 3 && (marker == '~' || rest.find('`') == rest.npos)) {
            fence = marker;
            fence_length = count;
        }
    }
    heading_revision = editor.revision;
    return heading_index;
}

void Document::unindent() {
    auto [first, last] = editor.selection();
    if (last.row > first.row && last.byte == 0) --last.row;
    auto caret = EditorState::Cursor{editor.selected, editor.column};
    auto anchor = editor.anchor;
    std::vector<Line> lines;
    bool changed = false;
    for (auto row = first.row; row <= last.row; ++row) {
        const auto& line = text.lines[row];
        auto value = EditorState::content(line);
        std::size_t remove = 0;
        while (remove < value.size() && remove < indent_step.size() && value[remove] == ' ') ++remove;
        if (remove < value.size() && remove < indent_step.size() && value[remove] == '\t') ++remove;
        changed |= remove != 0;
        lines.push_back(EditorState::slice(line, remove));
        if (caret.row == row) caret.byte -= std::min(caret.byte, remove);
        if (anchor && anchor->row == row) anchor->byte -= std::min(anchor->byte, remove);
    }
    if (!changed) return;
    auto count = lines.size();
    editor.commit(text, first.row, count, std::move(lines), caret);
    editor.anchor = anchor;
    syntax.invalidate(first.row, count, count);
}

bool Document::edit_bullet(KeyCode key) {
    const auto row = editor.selected;
    const auto& original_line = text.lines[row];
    const auto value = EditorState::content(original_line);
    const auto indent = value.find_first_not_of(" \t");
    if (indent == value.npos) return false;
    const auto prefix = bullet_prefix_length(std::string_view(value).substr(indent));
    if (prefix == 0) return false;

    if (key == KeyCode::Backspace) {
        if (editor.column != indent + prefix) return false;
        if (indent != 0) {
            unindent();
            return true;
        }
        editor.commit(text, row, 1, {EditorState::slice(original_line, prefix)}, {row, 0});
    } else {
        auto line = original_line;
        line.spans.emplace(line.spans.begin(), std::string(indent_step));
        editor.commit(text, row, 1, {std::move(line)}, {row, editor.column + indent_step.size()});
    }
    syntax.invalidate(row, 1, 1);
    return true;
}

void Document::key(KeyEvent key) {
    if (key.code == KeyCode::Enter && !key.ctrl && !key.alt) {
        const auto start = editor.selection().first;
        const auto line = EditorState::content(text.lines[start.row]);
        const auto before = std::string_view(line).substr(0, start.byte);
        auto prefix = std::min(before.find_first_not_of(" \t"), before.size());
        prefix += bullet_prefix_length(before.substr(prefix));
        paste("\n" + std::string(before.substr(0, prefix)));
        return;
    }
    if (key.code == KeyCode::BackTab || (key.code == KeyCode::Tab && key.shift)) {
        unindent();
        return;
    }
    if (!key.ctrl && !key.alt && !editor.has_selection() &&
        (key.code == KeyCode::Tab || key.code == KeyCode::Backspace) && edit_bullet(key.code))
        return;
    bool redo = key.ctrl && (key.ch == U'y' || (key.ch == U'z' && key.shift));
    bool history = key.ctrl && (key.ch == U'z' || redo);
    if (history) {
        const auto& stack = redo ? editor.redo_stack : editor.undo_stack;
        if (stack.empty()) return;
        const auto& edit = stack.back();
        syntax.invalidate(edit.row, redo ? edit.before.size() : edit.after.size(),
                          redo ? edit.after.size() : edit.before.size());
        editor.history(text, redo);
        return;
    }

    auto revision = editor.revision;
    editor.handle(text, key);
    if (revision != editor.revision) {
        const auto& edit = editor.undo_stack.back();
        syntax.invalidate(edit.row, edit.before.size(), edit.after.size());
    }
}

void Document::paste(std::string_view value) {
    const auto revision = editor.revision;
    editor.insert_text(text, normalize_newlines(value));
    if (editor.revision != revision) {
        const auto& edit = editor.undo_stack.back();
        syntax.invalidate(edit.row, edit.before.size(), edit.after.size());
    }
}

void Document::save() {
    if (!dirty()) return;
    const auto current = fs::exists(file) ? std::optional(treedit::read_file(file)) : std::nullopt;
    if (current != original) throw std::runtime_error("Changed on disk: " + title);
    std::string value;
    for (std::size_t i = 0; i < text.lines.size(); ++i) {
        if (i) value += crlf ? "\r\n" : "\n";
        value += EditorState::content(text.lines[i]);
    }
    treedit::write_file(file, value);
    original = std::move(value);
    saved_revision = editor.revision;
    editor.grouping = false;
}

std::size_t Document::gutter_width() const {
    return std::to_string(text.lines.size()).size() + 3;
}

void Document::place_caret(std::size_t row, std::size_t column, bool extend) {
    if (!extend) editor.anchor.reset();
    else if (!editor.anchor) editor.anchor = EditorState::Cursor{editor.selected, editor.column};
    auto gutter = gutter_width();
    editor.selected = row;
    editor.column = EditorState::byte_at(EditorState::content(text.lines[row]),
        editor.horizontal + (column > gutter ? column - gutter : 0));
    editor.grouping = false;
    editor.preferred_column.reset();
}

} // namespace edt

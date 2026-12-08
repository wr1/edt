// Styled text primitives: Span (one styled string), Line (a row of spans)
// and Text (a collection of lines).
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "style.hpp"

namespace cpptui {

enum class Alignment { Left, Center, Right };

namespace detail {

struct Codepoint {
    char32_t value = 0;
    std::size_t bytes = 0;
};

inline Codepoint decode_utf8(std::string_view s) {
    if (s.empty()) return {0, 0};
    const auto c = static_cast<unsigned char>(s[0]);
    if (c < 0x80) return {c, 1};

    int len = 0;
    char32_t cp = 0;
    if ((c & 0xE0) == 0xC0) {
        len = 2;
        cp = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
        len = 3;
        cp = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        len = 4;
        cp = c & 0x07;
    } else {
        return {0xFFFD, 1};
    }
    if (s.size() < static_cast<std::size_t>(len)) return {0xFFFD, 1};
    for (int i = 1; i < len; ++i) {
        const auto cc = static_cast<unsigned char>(s[static_cast<std::size_t>(i)]);
        if ((cc & 0xC0) != 0x80) return {0xFFFD, 1};
        cp = (cp << 6) | (cc & 0x3F);
    }
    return {cp, static_cast<std::size_t>(len)};
}

/// Number of terminal columns used by a single code point.
inline std::uint16_t codepoint_width(char32_t cp) {
    if (cp == 0 || cp < 32) return 0;
    // Combining marks and variation selectors are zero width.
    if ((cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x1AB0 && cp <= 0x1AFF) ||
        (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0x20D0 && cp <= 0x20FF) ||
        (cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0xFE20 && cp <= 0xFE2F))
        return 0;
    // East Asian wide / fullwidth and emoji.
    if ((cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0x303E) ||
        (cp >= 0x3041 && cp <= 0x33FF) || (cp >= 0x3400 && cp <= 0x4DBF) ||
        (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0xA000 && cp <= 0xA4CF) ||
        (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) ||
        (cp >= 0xFE30 && cp <= 0xFE4F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
        (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x1F300 && cp <= 0x1F64F) ||
        (cp >= 0x1F900 && cp <= 0x1F9FF) || (cp >= 0x20000 && cp <= 0x3FFFD))
        return 2;
    return 1;
}

/// Display width of a UTF-8 string in terminal columns.
inline std::uint16_t width(std::string_view s) {
    std::uint32_t w = 0;
    while (!s.empty()) {
        const Codepoint cp = decode_utf8(s);
        w += codepoint_width(cp.value);
        s.remove_prefix(cp.bytes);
    }
    return static_cast<std::uint16_t>(w);
}

} // namespace detail

/// A contiguous run of text sharing one style.
struct Span {
    std::string content;
    Style style;

    Span() = default;
    Span(std::string text) : content(std::move(text)) {}
    Span(std::string text, Style st) : content(std::move(text)), style(st) {}

    static Span raw(std::string text) { return Span(std::move(text)); }
    static Span styled(std::string text, Style st) { return Span(std::move(text), st); }

    std::uint16_t width() const { return detail::width(content); }
    bool empty() const { return content.empty(); }

    Span& fg(Color c) { style = style.fg(c); return *this; }
    Span& bg(Color c) { style = style.bg(c); return *this; }
    Span& bold() { style = style.bold(); return *this; }
    Span& dim() { style = style.dim(); return *this; }
    Span& italic() { style = style.italic(); return *this; }
    Span& underlined() { style = style.underlined(); return *this; }
};

/// One logical row of styled spans.
struct Line {
    std::vector<Span> spans;
    Style style;
    Alignment alignment = Alignment::Left;

    Line() = default;
    Line(Span span) { spans.push_back(std::move(span)); }
    Line(std::string text) { spans.emplace_back(std::move(text)); }

    static Line raw(std::string text) { return Line(std::move(text)); }
    static Line styled(std::string text, Style st) { return Line(Span(std::move(text), st)); }

    std::uint16_t width() const {
        std::uint32_t w = 0;
        for (const Span& s : spans) w += s.width();
        return static_cast<std::uint16_t>(w);
    }

    bool empty() const { return spans.empty(); }

    Line& fg(Color c) { style = style.fg(c); return *this; }
    Line& bg(Color c) { style = style.bg(c); return *this; }
    Line& bold() { style = style.bold(); return *this; }
    Line& dim() { style = style.dim(); return *this; }
    Line& italic() { style = style.italic(); return *this; }
    Line& underlined() { style = style.underlined(); return *this; }
    Line& left_aligned() { alignment = Alignment::Left; return *this; }
    Line& centered() { alignment = Alignment::Center; return *this; }
    Line& right_aligned() { alignment = Alignment::Right; return *this; }
};

/// A block of lines, e.g. the body of a paragraph or the content of a list
/// item.
struct Text {
    std::vector<Line> lines;
    Alignment alignment = Alignment::Left;

    Text() = default;
    Text(Line line) { lines.push_back(std::move(line)); }
    Text(std::string text) {
        std::size_t start = 0;
        while (true) {
            const std::size_t end = text.find('\n', start);
            if (end == std::string::npos) {
                lines.emplace_back(text.substr(start));
                break;
            }
            lines.emplace_back(text.substr(start, end - start));
            start = end + 1;
        }
    }

    static Text raw(std::string text) { return Text(std::move(text)); }

    std::size_t height() const { return lines.size(); }
    bool empty() const { return lines.empty(); }

    std::uint16_t width() const {
        std::uint16_t w = 0;
        for (const Line& l : lines) w = std::max(w, l.width());
        return w;
    }

    Text& fg(Color c) {
        for (Line& l : lines) l.fg(c);
        return *this;
    }
    Text& bold() {
        for (Line& l : lines) l.bold();
        return *this;
    }
    Text& centered() {
        alignment = Alignment::Center;
        for (Line& l : lines) l.centered();
        return *this;
    }
    Text& right_aligned() {
        alignment = Alignment::Right;
        for (Line& l : lines) l.right_aligned();
        return *this;
    }
};

} // namespace cpptui

// The cell grid that widgets render into, plus the frame-to-frame diff used
// by the terminal backend.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "layout.hpp"
#include "style.hpp"
#include "text.hpp"

namespace cpptui {

/// One terminal cell. `symbol` is a UTF-8 grapheme; continuation cells of a
/// wide character keep an empty symbol.
struct Cell {
    std::string symbol = " ";
    Style style;

    friend bool operator==(const Cell&, const Cell&) = default;
};

class Buffer {
public:
    Buffer() = default;
    explicit Buffer(Rect area) : area_(area), cells_(static_cast<std::size_t>(area.area())) {}

    Rect area() const { return area_; }
    std::uint16_t width() const { return area_.width; }
    std::uint16_t height() const { return area_.height; }

    Cell& cell(std::uint16_t x, std::uint16_t y) {
        return cells_[static_cast<std::size_t>(y - area_.y) * area_.width + (x - area_.x)];
    }

    const Cell& cell(std::uint16_t x, std::uint16_t y) const {
        return cells_[static_cast<std::size_t>(y - area_.y) * area_.width + (x - area_.x)];
    }

    /// Restore every cell to a blank, unstyled default.
    void reset() {
        for (Cell& c : cells_) {
            c.symbol = " ";
            c.style = Style{};
        }
    }

    /// Write `text` starting at (x, y), never exceeding `max_width` columns.
    void set_string(std::uint16_t x, std::uint16_t y, std::string_view text, Style style,
                    std::uint16_t max_width) {
        if (x < area_.x || x >= area_.right() || y < area_.y || y >= area_.bottom()) return;
        std::uint32_t col = 0;
        while (!text.empty()) {
            const detail::Codepoint cp = detail::decode_utf8(text);
            const std::uint16_t w = detail::codepoint_width(cp.value);

            if (w == 0) {
                // Combining marks attach to the previous cell; control
                // characters are dropped.
                if (cp.value >= 0x20 && cp.value != 0x7F && col > 0) {
                    std::uint32_t back = col - 1;
                    while (back > 0 && cell(x + back, y).symbol.empty()) --back;
                    cell(static_cast<std::uint16_t>(x + back), y).symbol.append(
                        text.substr(0, cp.bytes));
                }
                text.remove_prefix(cp.bytes);
                continue;
            }
            if (col + w > max_width) break;

            if (static_cast<std::uint32_t>(x) + col < area_.right() && y < area_.bottom()) {
                Cell& target = cell(static_cast<std::uint16_t>(x + col), y);
                target.symbol.assign(text.substr(0, cp.bytes));
                target.style = style;
                if (w == 2 && static_cast<std::uint32_t>(x) + col + 1 < area_.right()) {
                    Cell& continuation = cell(static_cast<std::uint16_t>(x + col + 1), y);
                    continuation.symbol.clear();
                    continuation.style = style;
                }
            }
            text.remove_prefix(cp.bytes);
            col += w;
        }
    }

    void set_string(std::uint16_t x, std::uint16_t y, std::string_view text, Style style) {
        set_string(x, y, text, style, area_.width);
    }

    /// Write a styled line at (x, y), aligned within `max_width` columns.
    void set_line(std::uint16_t x, std::uint16_t y, const Line& line, std::uint16_t max_width,
                  Alignment alignment) {
        if (max_width == 0) return;
        if (x >= area_.right() || y < area_.y || y >= area_.bottom()) return;
        const std::uint16_t line_width = line.width();
        std::uint32_t offset = 0;
        if (line_width < max_width) {
            if (alignment == Alignment::Center)
                offset = (max_width - line_width) / 2;
            else if (alignment == Alignment::Right)
                offset = max_width - line_width;
        }

        const Style base = line.style;
        std::uint32_t cursor = static_cast<std::uint32_t>(x) + offset;
        for (const Span& span : line.spans) {
            if (cursor >= static_cast<std::uint32_t>(x) + max_width) break;
            const std::uint16_t left =
                static_cast<std::uint16_t>(static_cast<std::uint32_t>(x) + max_width - cursor);
            set_string(static_cast<std::uint16_t>(cursor), y, span.content, base.patch(span.style),
                       left);
            cursor += span.width();
        }
    }

    void set_line(std::uint16_t x, std::uint16_t y, const Line& line, std::uint16_t max_width) {
        set_line(x, y, line, max_width, line.alignment);
    }

    void set_line(std::uint16_t x, std::uint16_t y, const Line& line) {
        set_line(x, y, line, area_.width, line.alignment);
    }

    /// Write a multi-line text starting at (x, y).
    void set_text(std::uint16_t x, std::uint16_t y, const Text& text) {
        for (std::size_t i = 0; i < text.lines.size(); ++i) {
            if (static_cast<std::uint32_t>(y) + i >= area_.bottom()) break;
            const std::uint16_t max_width =
                area_.right() > x ? static_cast<std::uint16_t>(area_.right() - x) : 0;
            set_line(x, static_cast<std::uint16_t>(y + i), text.lines[i], max_width,
                     text.alignment);
        }
    }

    /// Apply a style to every cell inside `target`.
    void set_style(const Rect& target, Style style) {
        const Rect clip = target.intersection(area_);
        for (std::uint16_t y = clip.y; y < clip.bottom(); ++y)
            for (std::uint16_t x = clip.x; x < clip.right(); ++x) cell(x, y).style = style;
    }

    /// Blank every cell inside `target`.
    void clear(const Rect& target) {
        const Rect clip = target.intersection(area_);
        for (std::uint16_t y = clip.y; y < clip.bottom(); ++y) {
            for (std::uint16_t x = clip.x; x < clip.right(); ++x) {
                Cell& c = cell(x, y);
                c.symbol = " ";
                c.style = Style{};
            }
        }
    }

    /// Produce the ANSI byte sequence that turns `previous` into this buffer.
    /// Cells are compared row by row; contiguous runs reuse cursor movement and
    /// styles are emitted only when they change.
    std::string diff(const Buffer& previous) const {
        static const Cell blank;
        std::string out;
        const bool comparable = previous.area_ == area_;
        const bool can_reuse_cursor = previous.area_.x == area_.x && previous.area_.y == area_.y;

        int cursor_col = -1;
        bool have_style = false;
        Style current_style;

        for (std::uint16_t y = 0; y < area_.height; ++y) {
            cursor_col = -1; // Cursor columns cannot be reused across terminal rows.
            for (std::uint16_t x = 0; x < area_.width; ++x) {
                const std::uint32_t index =
                    static_cast<std::uint32_t>(y) * area_.width + x;
                const Cell& next = cells_[index];
                const Cell& old = comparable ? previous.cells_[index] : blank;
                if (next == old) continue;
                if (next.symbol.empty()) continue; // continuation of a wide glyph

                if (!can_reuse_cursor || cursor_col != static_cast<int>(x)) {
                    out += "\x1b[";
                    out += std::to_string(area_.y + y + 1);
                    out += ';';
                    out += std::to_string(area_.x + x + 1);
                    out += 'H';
                }
                if (!have_style || !(next.style == current_style)) {
                    out += ansi_style(next.style);
                    current_style = next.style;
                    have_style = true;
                }
                out += next.symbol;
                cursor_col = static_cast<int>(x) + detail::width(next.symbol);
            }
        }
        return out;
    }

private:
    Rect area_;
    std::vector<Cell> cells_;
};

} // namespace cpptui

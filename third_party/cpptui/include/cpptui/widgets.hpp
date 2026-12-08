// Widgets: Block, Paragraph, List, Gauge, Tabs and Clear.
//
// Widgets are stateless value objects. Render them with
// `frame.render_widget(widget, area)`; `List` additionally uses a `ListState`.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

#include "buffer.hpp"
#include "layout.hpp"
#include "style.hpp"
#include "terminal.hpp"
#include "text.hpp"

namespace cpptui {

// ---------------------------------------------------------------------------
// Block
// ---------------------------------------------------------------------------

struct Borders {
    bool top = false;
    bool right = false;
    bool bottom = false;
    bool left = false;

    static const Borders NONE;
    static const Borders ALL;

    constexpr Borders operator|(const Borders& other) const {
        return {top || other.top, right || other.right, bottom || other.bottom,
                left || other.left};
    }

    constexpr Borders operator&(const Borders& other) const {
        return {top && other.top, right && other.right, bottom && other.bottom,
                left && other.left};
    }

    constexpr bool any() const { return top || right || bottom || left; }
};

inline const Borders Borders::NONE{};
inline const Borders Borders::ALL{true, true, true, true};

enum class BorderType { Plain, Rounded, Double, Thick };

struct Padding {
    std::uint16_t left = 0;
    std::uint16_t right = 0;
    std::uint16_t top = 0;
    std::uint16_t bottom = 0;

    constexpr Padding() = default;
    constexpr Padding(std::uint16_t horizontal, std::uint16_t vertical)
        : left(horizontal), right(horizontal), top(vertical), bottom(vertical) {}
};

struct BorderSet {
    std::string_view top_left;
    std::string_view top_right;
    std::string_view bottom_left;
    std::string_view bottom_right;
    std::string_view horizontal;
    std::string_view vertical;
};

inline BorderSet border_set(BorderType type) {
    switch (type) {
    case BorderType::Rounded:
        return {"╭", "╮", "╰", "╯", "─", "│"};
    case BorderType::Double:
        return {"╔", "╗", "╚", "╝", "═", "║"};
    case BorderType::Thick:
        return {"┏", "┓", "┗", "┛", "━", "┃"};
    case BorderType::Plain:
    default:
        return {"┌", "┐", "└", "┘", "─", "│"};
    }
}

struct Title {
    Line content;
    Alignment alignment = Alignment::Left;
    bool bottom = false;
};

/// A bordered, styled container. `Block::inner()` gives the area left for
/// content, which other widgets use.
class Block {
public:
    Block() = default;

    Block& borders(Borders borders) {
        borders_ = borders;
        return *this;
    }

    Block& border_type(BorderType type) {
        border_type_ = type;
        return *this;
    }

    Block& border_style(Style style) {
        border_style_ = style;
        return *this;
    }

    Block& style(Style style) {
        style_ = style;
        return *this;
    }

    Block& title_style(Style style) {
        title_style_ = style;
        return *this;
    }

    Block& title(Line line, Alignment alignment = Alignment::Left) {
        titles_.push_back(Title{std::move(line), alignment, false});
        return *this;
    }

    Block& title_bottom(Line line, Alignment alignment = Alignment::Left) {
        titles_.push_back(Title{std::move(line), alignment, true});
        return *this;
    }

    Block& padding(Padding padding) {
        padding_ = padding;
        return *this;
    }

    Block& padding(std::uint16_t horizontal, std::uint16_t vertical) {
        padding_ = Padding(horizontal, vertical);
        return *this;
    }

    Rect inner(const Rect& area) const {
        const std::uint16_t left = static_cast<std::uint16_t>((borders_.left ? 1 : 0) + padding_.left);
        const std::uint16_t right = static_cast<std::uint16_t>((borders_.right ? 1 : 0) + padding_.right);
        const std::uint16_t top = static_cast<std::uint16_t>((borders_.top ? 1 : 0) + padding_.top);
        const std::uint16_t bottom =
            static_cast<std::uint16_t>((borders_.bottom ? 1 : 0) + padding_.bottom);
        return Rect(static_cast<std::uint16_t>(area.x + left),
                    static_cast<std::uint16_t>(area.y + top),
                    area.width > left + right ? static_cast<std::uint16_t>(area.width - left - right) : 0,
                    area.height > top + bottom ? static_cast<std::uint16_t>(area.height - top - bottom) : 0);
    }

    void render(Frame& frame, const Rect& area) const {
        if (area.is_empty()) return;
        Buffer& buffer = frame.buffer();
        buffer.set_style(area, style_);

        if (borders_.any()) {
            const BorderSet set = border_set(border_type_);
            const Style border = style_.patch(border_style_);
            const std::uint16_t right = static_cast<std::uint16_t>(area.right() - 1);
            const std::uint16_t bottom = static_cast<std::uint16_t>(area.bottom() - 1);

            if (borders_.top)
                for (std::uint16_t x = area.x; x <= right; ++x)
                    buffer.set_string(x, area.y, set.horizontal, border, 1);
            if (borders_.bottom)
                for (std::uint16_t x = area.x; x <= right; ++x)
                    buffer.set_string(x, bottom, set.horizontal, border, 1);
            if (borders_.left)
                for (std::uint16_t y = static_cast<std::uint16_t>(area.y + 1); y < bottom; ++y)
                    buffer.set_string(area.x, y, set.vertical, border, 1);
            if (borders_.right)
                for (std::uint16_t y = static_cast<std::uint16_t>(area.y + 1); y < bottom; ++y)
                    buffer.set_string(right, y, set.vertical, border, 1);

            if (borders_.top && borders_.left) buffer.set_string(area.x, area.y, set.top_left, border, 1);
            if (borders_.top && borders_.right) buffer.set_string(right, area.y, set.top_right, border, 1);
            if (borders_.bottom && borders_.left) buffer.set_string(area.x, bottom, set.bottom_left, border, 1);
            if (borders_.bottom && borders_.right)
                buffer.set_string(right, bottom, set.bottom_right, border, 1);
        }

        // Titles sit on the border lines so they visually cut the frame open.
        const std::uint16_t title_left =
            static_cast<std::uint16_t>(area.x + (borders_.left ? 1 : 0));
        const std::uint16_t title_right =
            static_cast<std::uint16_t>(area.right() - (borders_.right ? 1 : 0));
        const std::uint16_t title_width = title_right > title_left
                                              ? static_cast<std::uint16_t>(title_right - title_left)
                                              : 0;
        std::uint16_t left_cursor = title_left;
        std::uint16_t right_cursor = title_right;

        for (const Title& title : titles_) {
            const std::uint16_t width = title.content.width();
            std::uint16_t x = title_left;
            if (title.alignment == Alignment::Center) {
                x = title_width > width
                        ? static_cast<std::uint16_t>(title_left + (title_width - width) / 2)
                        : title_left;
            } else if (title.alignment == Alignment::Right) {
                x = right_cursor > width ? static_cast<std::uint16_t>(right_cursor - width) : title_left;
                right_cursor = x > 0 ? static_cast<std::uint16_t>(x - 1) : 0;
            } else {
                x = left_cursor;
                left_cursor = static_cast<std::uint16_t>(left_cursor + width + 1);
            }

            const std::uint16_t y = title.bottom
                                        ? static_cast<std::uint16_t>(area.bottom() - 1)
                                        : area.y;
            Line line = title.content;
            line.style = style_.patch(title_style_).patch(title.content.style);
            if (title_width > 0)
                buffer.set_line(x, y, line,
                                static_cast<std::uint16_t>(title_right - x), Alignment::Left);
        }
    }

private:
    Borders borders_;
    BorderType border_type_ = BorderType::Plain;
    Style style_;
    Style border_style_;
    Style title_style_;
    Padding padding_;
    std::vector<Title> titles_;
};

// ---------------------------------------------------------------------------
// Paragraph
// ---------------------------------------------------------------------------

namespace widget_detail {

struct Glyph {
    std::string symbol;
    std::uint8_t width = 1;
    Style style;
};

inline std::vector<Glyph> flatten(const Line& line, const Style& base) {
    std::vector<Glyph> glyphs;
    const Style line_style = base.patch(line.style);
    for (const Span& span : line.spans) {
        const Style style = line_style.patch(span.style);
        std::string_view rest = span.content;
        while (!rest.empty()) {
            const detail::Codepoint cp = detail::decode_utf8(rest);
            glyphs.push_back(Glyph{std::string(rest.substr(0, cp.bytes)),
                                   static_cast<std::uint8_t>(detail::codepoint_width(cp.value)),
                                   style});
            rest.remove_prefix(cp.bytes);
        }
    }
    return glyphs;
}

inline Line line_from_glyphs(const std::vector<Glyph>& glyphs, std::size_t begin,
                             std::size_t end) {
    Line line;
    for (std::size_t i = begin; i < end; ++i) {
        if (!line.spans.empty() && line.spans.back().style == glyphs[i].style)
            line.spans.back().content += glyphs[i].symbol;
        else
            line.spans.emplace_back(glyphs[i].symbol, glyphs[i].style);
    }
    return line;
}

/// Split glyphs into rows no wider than `max_width`, breaking on the last
/// space of each row when possible.
inline std::vector<Line> wrap(const std::vector<Glyph>& glyphs, std::uint16_t max_width) {
    std::vector<Line> rows;
    if (glyphs.empty()) {
        rows.emplace_back();
        return rows;
    }
    if (max_width == 0) return rows;

    std::size_t start = 0;
    while (start < glyphs.size()) {
        std::uint32_t width = 0;
        std::size_t i = start;
        std::size_t last_space = std::string::npos;
        while (i < glyphs.size()) {
            if (glyphs[i].symbol == " ") last_space = i;
            if (width + glyphs[i].width > max_width) break;
            width += glyphs[i].width;
            ++i;
        }

        std::size_t end = i;
        std::size_t next = i;
        if (i < glyphs.size() && last_space != std::string::npos && last_space > start) {
            end = last_space;
            next = last_space + 1;
        }
        if (end == start) {
            // A single glyph wider than the row: keep it and move on.
            end = start + 1;
            next = end;
        }
        rows.push_back(line_from_glyphs(glyphs, start, end));
        start = next;
    }
    return rows;
}

} // namespace widget_detail

/// A block of text with optional wrapping, alignment, scrolling and an
/// enclosing block.
class Paragraph {
public:
    Paragraph() = default;
    explicit Paragraph(Text text) : text_(std::move(text)) {}
    explicit Paragraph(Line line) { text_.lines.push_back(std::move(line)); }
    explicit Paragraph(std::string text) : text_(std::move(text)) {}

    Paragraph& text(Text text) {
        text_ = std::move(text);
        return *this;
    }

    Paragraph& block(Block block) {
        block_ = std::move(block);
        return *this;
    }

    Paragraph& style(Style style) {
        style_ = style;
        return *this;
    }

    Paragraph& alignment(Alignment alignment) {
        alignment_ = alignment;
        return *this;
    }

    Paragraph& centered() {
        alignment_ = Alignment::Center;
        return *this;
    }

    Paragraph& right_aligned() {
        alignment_ = Alignment::Right;
        return *this;
    }

    Paragraph& wrap(bool enabled = true) {
        wrap_ = enabled;
        return *this;
    }

    Paragraph& scroll(std::uint16_t lines) {
        scroll_ = lines;
        return *this;
    }

    void render(Frame& frame, const Rect& area) const {
        Buffer& buffer = frame.buffer();
        const Rect inner = block_.inner(area);
        block_.render(frame, area);
        if (inner.is_empty()) return;
        buffer.set_style(inner, style_);

        std::int32_t row = static_cast<std::int32_t>(inner.y) - static_cast<std::int32_t>(scroll_);

        for (const Line& source : text_.lines) {
            const Alignment alignment = alignment_.value_or(source.alignment);

            if (!wrap_) {
                if (row >= inner.y && row < inner.bottom())
                    buffer.set_line(inner.x, static_cast<std::uint16_t>(row), source, inner.width,
                                    alignment);
                ++row;
                continue;
            }

            for (const Line& visual : widget_detail::wrap(widget_detail::flatten(source, style_),
                                                          inner.width)) {
                if (row >= inner.y && row < inner.bottom()) {
                    Line line = visual;
                    line.style = style_;
                    buffer.set_line(inner.x, static_cast<std::uint16_t>(row), line, inner.width,
                                    alignment);
                }
                ++row;
            }
        }
    }

private:
    Text text_;
    Block block_;
    Style style_;
    std::optional<Alignment> alignment_;
    bool wrap_ = false;
    std::uint16_t scroll_ = 0;
};

// ---------------------------------------------------------------------------
// List
// ---------------------------------------------------------------------------

struct ListItem {
    Text content;
    Style style;

    ListItem() = default;
    explicit ListItem(Text text) : content(std::move(text)) {}
    explicit ListItem(Line line) : content(std::move(line)) {}
    explicit ListItem(std::string text) : content(std::move(text)) {}
    explicit ListItem(Span span) : content(Line(std::move(span))) {}
};

/// Selection and scroll position for a `List`.
struct ListState {
    std::size_t selected = 0;
    std::size_t offset = 0;

    void select_next(std::size_t len) {
        if (len == 0) {
            selected = 0;
            return;
        }
        selected = std::min(selected + 1, len - 1);
    }

    void select_previous() {
        if (selected > 0) --selected;
    }
};

/// A vertical list of items with a highlighted selection.
class List {
public:
    List() = default;
    explicit List(std::vector<ListItem> items) : items_(std::move(items)) {}

    List& items(std::vector<ListItem> items) {
        items_ = std::move(items);
        return *this;
    }

    List& block(Block block) {
        block_ = std::move(block);
        return *this;
    }

    List& style(Style style) {
        style_ = style;
        return *this;
    }

    List& highlight_style(Style style) {
        highlight_style_ = style;
        return *this;
    }

    List& highlight_symbol(std::string symbol) {
        highlight_symbol_ = std::move(symbol);
        return *this;
    }

    void render(Frame& frame, const Rect& area) const { render_impl(frame, area, nullptr); }

    void render(Frame& frame, const Rect& area, ListState& state) const {
        render_impl(frame, area, &state);
    }

private:
    void render_impl(Frame& frame, const Rect& area, ListState* state) const {
        Buffer& buffer = frame.buffer();
        const Rect inner = block_.inner(area);
        block_.render(frame, area);
        if (inner.is_empty()) return;
        buffer.set_style(inner, style_);
        if (items_.empty()) return;

        ListState local;
        ListState& st = state ? *state : local;
        const bool show_selection = state != nullptr;

        const std::size_t count = items_.size();
        if (st.selected >= count) st.selected = count - 1;
        if (st.offset > st.selected) st.offset = st.selected;

        auto height_of = [&](std::size_t index) -> std::size_t {
            const auto& lines = items_[index].content.lines;
            return lines.empty() ? 1 : lines.size();
        };

        // Scroll just enough that the selected item is fully visible.
        if (show_selection) {
            for (;;) {
                std::size_t used = 0;
                for (std::size_t i = st.offset; i <= st.selected; ++i) used += height_of(i);
                if (used <= inner.height || st.offset >= st.selected) break;
                ++st.offset;
            }
        }

        const std::uint16_t symbol_width =
            show_selection ? detail::width(highlight_symbol_) : 0;
        std::uint16_t y = inner.y;

        for (std::size_t i = st.offset; i < count && y < inner.bottom(); ++i) {
            const ListItem& item = items_[i];
            const bool selected = show_selection && i == st.selected;
            Style row_style = style_.patch(item.style);
            if (selected) row_style = row_style.patch(highlight_style_);

            const std::size_t rows = height_of(i);
            const std::uint16_t row_count = static_cast<std::uint16_t>(
                std::min<std::size_t>(rows, static_cast<std::size_t>(inner.bottom() - y)));
            buffer.set_style(Rect(inner.x, y, inner.width, row_count), row_style);

            if (selected)
                buffer.set_string(inner.x, y, highlight_symbol_,
                                  row_style.patch(highlight_style_), inner.width);

            const std::uint16_t text_x = static_cast<std::uint16_t>(inner.x + symbol_width);
            const std::uint16_t text_width =
                inner.width > symbol_width ? static_cast<std::uint16_t>(inner.width - symbol_width) : 0;

            std::uint16_t row = y;
            for (const Line& line : item.content.lines) {
                if (row >= inner.bottom()) break;
                Line styled = line;
                styled.style = row_style.patch(line.style);
                buffer.set_line(text_x, row, styled, text_width, item.content.alignment);
                ++row;
            }
            y = static_cast<std::uint16_t>(y + rows);
        }
    }

private:
    std::vector<ListItem> items_;
    Block block_;
    Style style_;
    Style highlight_style_ = Style{}.add_modifier(Modifier::Reversed).bold();
    std::string highlight_symbol_ = "> ";
};

// ---------------------------------------------------------------------------
// Gauge
// ---------------------------------------------------------------------------

/// A progress bar. `ratio` is clamped to [0, 1].
class Gauge {
public:
    Gauge() = default;
    explicit Gauge(double ratio) : ratio_(ratio) {}

    Gauge& ratio(double ratio) {
        ratio_ = ratio;
        return *this;
    }

    Gauge& percent(std::uint16_t percent) {
        ratio_ = static_cast<double>(percent) / 100.0;
        return *this;
    }

    Gauge& label(std::string label) {
        label_ = std::move(label);
        return *this;
    }

    Gauge& style(Style style) {
        style_ = style;
        return *this;
    }

    Gauge& gauge_style(Style style) {
        gauge_style_ = style;
        return *this;
    }

    Gauge& block(Block block) {
        block_ = std::move(block);
        return *this;
    }

    void render(Frame& frame, const Rect& area) const {
        Buffer& buffer = frame.buffer();
        const Rect inner = block_.inner(area);
        block_.render(frame, area);
        if (inner.is_empty()) return;
        buffer.set_style(inner, style_);

        const double ratio = std::clamp(ratio_, 0.0, 1.0);
        const std::uint16_t filled =
            static_cast<std::uint16_t>(std::lround(ratio * static_cast<double>(inner.width)));
        if (filled > 0)
            buffer.set_style(Rect(inner.x, inner.y, filled, inner.height), gauge_style_);

        std::string label = label_;
        if (label.empty())
            label = std::to_string(static_cast<int>(std::lround(ratio * 100.0))) + "%";
        const std::uint16_t label_width = detail::width(label);
        if (label_width > inner.width) return;
        const std::uint16_t x =
            static_cast<std::uint16_t>(inner.x + (inner.width - label_width) / 2);
        const std::uint16_t fill_end = static_cast<std::uint16_t>(inner.x + filled);

        // Draw the label glyph by glyph so the filled/unfilled background
        // behind it is preserved.
        std::string_view rest = label;
        std::uint16_t cursor = x;
        while (!rest.empty() && cursor < inner.right()) {
            const detail::Codepoint cp = detail::decode_utf8(rest);
            const Style style =
                cursor < fill_end ? style_.patch(gauge_style_) : style_;
            buffer.set_string(cursor, inner.y, rest.substr(0, cp.bytes), style, 1);
            cursor = static_cast<std::uint16_t>(cursor + detail::codepoint_width(cp.value));
            rest.remove_prefix(cp.bytes);
        }
    }

private:
    double ratio_ = 0.0;
    std::string label_;
    Style style_;
    Style gauge_style_;
    Block block_;
};

// ---------------------------------------------------------------------------
// Tabs
// ---------------------------------------------------------------------------

/// A horizontal row of tab titles with the active one highlighted.
class Tabs {
public:
    Tabs() = default;
    explicit Tabs(std::vector<Line> titles) : titles_(std::move(titles)) {}
    Tabs(std::initializer_list<std::string> titles) {
        for (const std::string& title : titles) titles_.emplace_back(title);
    }
    Tabs(std::initializer_list<Line> titles) : titles_(titles) {}

    Tabs& selected(std::size_t index) {
        selected_ = index;
        return *this;
    }

    Tabs& divider(std::string divider) {
        divider_ = std::move(divider);
        return *this;
    }

    Tabs& style(Style style) {
        style_ = style;
        return *this;
    }

    Tabs& highlight_style(Style style) {
        highlight_style_ = style;
        return *this;
    }

    Tabs& block(Block block) {
        block_ = std::move(block);
        return *this;
    }

    void render(Frame& frame, const Rect& area) const {
        Buffer& buffer = frame.buffer();
        const Rect inner = block_.inner(area);
        block_.render(frame, area);
        if (inner.is_empty()) return;
        buffer.set_style(inner, style_);

        const std::uint16_t divider_width = detail::width(divider_);
        std::uint32_t x = inner.x;

        for (std::size_t i = 0; i < titles_.size(); ++i) {
            if (x >= inner.right()) break;
            const Line& title = titles_[i];
            const bool active = i == selected_;
            Style line_style = style_.patch(title.style);
            if (active) line_style = line_style.patch(highlight_style_);

            Line line = title;
            line.style = line_style;
            buffer.set_line(static_cast<std::uint16_t>(x), inner.y, line,
                            static_cast<std::uint16_t>(inner.right() - x), Alignment::Left);
            x += title.width();
            if (i + 1 < titles_.size() && divider_width > 0 && x + divider_width <= inner.right()) {
                buffer.set_string(static_cast<std::uint16_t>(x), inner.y, divider_,
                                  style_.patch(title.style), divider_width);
                x += divider_width;
            }
        }
    }

private:
    std::vector<Line> titles_;
    std::size_t selected_ = 0;
    std::string divider_ = "│";
    Style style_;
    Style highlight_style_ = Style{}.add_modifier(Modifier::Bold);
    Block block_;
};

// ---------------------------------------------------------------------------
// Clear
// ---------------------------------------------------------------------------

/// Blank a rectangular area, typically before drawing a popup on top.
struct Clear {
    void render(Frame& frame, const Rect& area) const { frame.buffer().clear(area); }
};

} // namespace cpptui

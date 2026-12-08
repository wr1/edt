// Geometry and the constraint based layout engine.
#pragma once

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace cpptui {

struct Position {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
};

struct Margin {
    std::uint16_t horizontal = 0;
    std::uint16_t vertical = 0;

    constexpr Margin() = default;
    constexpr Margin(std::uint16_t horizontal, std::uint16_t vertical)
        : horizontal(horizontal), vertical(vertical) {}
};

/// An axis aligned rectangle of terminal cells.
struct Rect {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint16_t width = 0;
    std::uint16_t height = 0;

    constexpr Rect() = default;
    constexpr Rect(std::uint16_t x, std::uint16_t y, std::uint16_t width, std::uint16_t height)
        : x(x), y(y), width(width), height(height) {}

    static constexpr Rect from_size(std::uint16_t width, std::uint16_t height) {
        return Rect(0, 0, width, height);
    }

    constexpr std::uint16_t left() const { return x; }
    constexpr std::uint16_t right() const { return static_cast<std::uint16_t>(x + width); }
    constexpr std::uint16_t top() const { return y; }
    constexpr std::uint16_t bottom() const { return static_cast<std::uint16_t>(y + height); }
    constexpr std::uint32_t area() const { return std::uint32_t(width) * height; }
    constexpr bool is_empty() const { return width == 0 || height == 0; }

    constexpr bool contains(std::uint16_t px, std::uint16_t py) const {
        return px >= x && px < right() && py >= y && py < bottom();
    }

    /// Shrink by `margin` on every side.
    constexpr Rect inner(Margin margin) const {
        const std::uint16_t dh = static_cast<std::uint16_t>(margin.horizontal * 2);
        const std::uint16_t dv = static_cast<std::uint16_t>(margin.vertical * 2);
        return Rect(static_cast<std::uint16_t>(x + margin.horizontal),
                    static_cast<std::uint16_t>(y + margin.vertical),
                    width > dh ? static_cast<std::uint16_t>(width - dh) : 0,
                    height > dv ? static_cast<std::uint16_t>(height - dv) : 0);
    }

    constexpr Rect intersection(const Rect& other) const {
        const std::uint16_t nx = std::max(x, other.x);
        const std::uint16_t ny = std::max(y, other.y);
        const std::uint16_t nr = std::min(right(), other.right());
        const std::uint16_t nb = std::min(bottom(), other.bottom());
        return Rect(nx, ny, nr > nx ? static_cast<std::uint16_t>(nr - nx) : 0,
                    nb > ny ? static_cast<std::uint16_t>(nb - ny) : 0);
    }

    friend constexpr bool operator==(const Rect&, const Rect&) = default;
};

enum class Direction { Horizontal, Vertical };

/// One requirement for a segment produced by `Layout::split`.
struct Constraint {
    enum class Kind : std::uint8_t { Length, Percentage, Ratio, Min, Max, Fill };

    Kind kind = Kind::Length;
    std::uint16_t a = 0; // length / percentage / ratio numerator / bound / weight
    std::uint16_t b = 1; // ratio denominator

    static constexpr Constraint length(std::uint16_t n) { return {Kind::Length, n, 1}; }
    static constexpr Constraint percentage(std::uint16_t p) { return {Kind::Percentage, p, 1}; }
    static constexpr Constraint ratio(std::uint16_t numerator, std::uint16_t denominator) {
        return {Kind::Ratio, numerator, denominator == 0 ? std::uint16_t(1) : denominator};
    }
    static constexpr Constraint min(std::uint16_t n) { return {Kind::Min, n, 1}; }
    static constexpr Constraint max(std::uint16_t n) { return {Kind::Max, n, 1}; }
    static constexpr Constraint fill(std::uint16_t weight = 1) {
        return {Kind::Fill, weight == 0 ? std::uint16_t(1) : weight, 1};
    }
};

/// Splits a `Rect` into segments following a list of constraints, in the same
/// spirit as ratatui's `Layout`.
///
/// Fixed constraints (`Length`, `Percentage`, `Ratio`, `Max`) take their size
/// first, `Min` takes at least its bound, and the remaining space is shared
/// between `Fill` segments according to their weights — or, when there is no
/// `Fill`, equally between the `Min` segments.
class Layout {
public:
    Layout() = default;
    explicit Layout(std::vector<Constraint> constraints) : constraints_(std::move(constraints)) {}

    static Layout vertical(std::initializer_list<Constraint> constraints) {
        Layout layout{std::vector<Constraint>(constraints)};
        layout.direction_ = Direction::Vertical;
        return layout;
    }

    static Layout horizontal(std::initializer_list<Constraint> constraints) {
        Layout layout{std::vector<Constraint>(constraints)};
        layout.direction_ = Direction::Horizontal;
        return layout;
    }

    Layout& direction(Direction d) {
        direction_ = d;
        return *this;
    }

    Layout& margin(Margin m) {
        margin_ = m;
        return *this;
    }

    Layout& spacing(std::uint16_t s) {
        spacing_ = s;
        return *this;
    }

    std::vector<Rect> split(const Rect& target) const {
        std::vector<Rect> rects;
        const std::size_t n = constraints_.size();
        if (n == 0) return rects;

        const Rect area = target.inner(margin_);
        const std::uint32_t total =
            direction_ == Direction::Vertical ? area.height : area.width;
        const std::uint32_t gaps =
            static_cast<std::uint32_t>(spacing_) * static_cast<std::uint32_t>(n - 1);
        const std::uint32_t available = total > gaps ? total - gaps : 0;
        const std::uint32_t origin = direction_ == Direction::Vertical ? area.y : area.x;

        std::vector<std::uint32_t> sizes(n, 0);
        std::vector<std::uint32_t> minimums(n, 0);
        std::vector<std::uint32_t> weights(n, 0);

        std::uint32_t fixed = 0;
        std::uint32_t min_sum = 0;
        std::uint32_t min_count = 0;
        std::uint32_t weight_sum = 0;
        bool only_proportional = true;

        for (std::size_t i = 0; i < n; ++i) {
            const Constraint& c = constraints_[i];
            switch (c.kind) {
            case Constraint::Kind::Length:
                sizes[i] = c.a;
                fixed += sizes[i];
                only_proportional = false;
                break;
            case Constraint::Kind::Percentage:
                sizes[i] = static_cast<std::uint32_t>(available) * c.a / 100;
                fixed += sizes[i];
                break;
            case Constraint::Kind::Ratio:
                sizes[i] = static_cast<std::uint32_t>(available) * c.a / c.b;
                fixed += sizes[i];
                break;
            case Constraint::Kind::Max:
                sizes[i] = c.a;
                fixed += sizes[i];
                only_proportional = false;
                break;
            case Constraint::Kind::Min:
                sizes[i] = c.a;
                minimums[i] = c.a;
                min_sum += c.a;
                ++min_count;
                break;
            case Constraint::Kind::Fill:
                weights[i] = c.a == 0 ? 1 : c.a;
                weight_sum += weights[i];
                break;
            }
        }

        const std::int64_t leftover =
            static_cast<std::int64_t>(available) - static_cast<std::int64_t>(fixed) -
            static_cast<std::int64_t>(min_sum);

        if (leftover > 0 && weight_sum > 0) {
            const std::uint32_t extra = static_cast<std::uint32_t>(leftover);
            std::uint32_t given = 0;
            for (std::size_t i = 0; i < n; ++i) {
                if (weights[i] == 0) continue;
                const std::uint32_t share = extra * weights[i] / weight_sum;
                sizes[i] = minimums[i] + share;
                given += share;
            }
            // Hand the rounding remainder to the last flexible segment.
            for (std::size_t i = n; i-- > 0;) {
                if (weights[i] != 0) {
                    sizes[i] += extra - given;
                    break;
                }
            }
        } else {
            for (std::size_t i = 0; i < n; ++i) {
                if (weights[i] != 0 || minimums[i] != 0) sizes[i] = minimums[i];
            }
            if (leftover > 0) {
                const std::uint32_t extra = static_cast<std::uint32_t>(leftover);
                if (min_count > 0) {
                    // Without Fill segments, `Min` sections absorb the rest.
                    const std::uint32_t share = extra / min_count;
                    const std::uint32_t remainder = extra % min_count;
                    std::uint32_t last_min = 0;
                    std::uint32_t seen = 0;
                    for (std::size_t i = 0; i < n; ++i) {
                        if (constraints_[i].kind != Constraint::Kind::Min) continue;
                        sizes[i] = minimums[i] + share;
                        last_min = static_cast<std::uint32_t>(i);
                        ++seen;
                    }
                    if (seen > 0) sizes[last_min] += remainder;
                } else if (only_proportional) {
                    // With only proportional constraints, hand the flooring
                    // remainder to the last of them so percentages tile the
                    // area completely.
                    for (std::size_t i = n; i-- > 0;) {
                        const Constraint::Kind kind = constraints_[i].kind;
                        if (kind == Constraint::Kind::Percentage ||
                            kind == Constraint::Kind::Ratio) {
                            sizes[i] += extra;
                            break;
                        }
                    }
                }
            }
        }

        // Fit pass: never hand out more cells than the area has. Segments are
        // clamped in order so the first ones keep their requested size.
        std::uint32_t used = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const std::uint32_t remaining = available - used;
            const std::uint32_t size = std::min<std::uint32_t>(sizes[i], remaining);
            const std::uint32_t offset = used + static_cast<std::uint32_t>(spacing_) * i;
            if (direction_ == Direction::Vertical) {
                rects.emplace_back(area.x, static_cast<std::uint16_t>(origin + offset), area.width,
                                   static_cast<std::uint16_t>(size));
            } else {
                rects.emplace_back(static_cast<std::uint16_t>(origin + offset), area.y,
                                   static_cast<std::uint16_t>(size), area.height);
            }
            used += size;
        }
        return rects;
    }

private:
    Direction direction_ = Direction::Vertical;
    std::vector<Constraint> constraints_;
    Margin margin_;
    std::uint16_t spacing_ = 0;
};

} // namespace cpptui

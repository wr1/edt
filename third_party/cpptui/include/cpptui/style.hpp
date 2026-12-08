// cpptui - a minimal ratatui-inspired TUI library.
//
// Colors, text modifiers and the composable Style used by every widget.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace cpptui {

/// A terminal color: one of the 16 named ANSI colors, an entry of the 256
/// color palette, or a 24-bit RGB value.
struct Color {
    enum Named : std::uint8_t {
        Reset = 0,
        Black,
        Red,
        Green,
        Yellow,
        Blue,
        Magenta,
        Cyan,
        Gray,
        DarkGray,
        LightRed,
        LightGreen,
        LightYellow,
        LightBlue,
        LightMagenta,
        LightCyan,
        White,
    };

    enum class Kind : std::uint8_t { Named, Indexed, Rgb };

    Kind kind = Kind::Named;
    std::uint8_t named = Named::Reset;
    std::uint8_t index = 0;
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;

    constexpr Color() = default;
    constexpr Color(Named n) : kind(Kind::Named), named(static_cast<std::uint8_t>(n)) {}

    static constexpr Color indexed(std::uint8_t i) {
        Color c;
        c.kind = Kind::Indexed;
        c.index = i;
        return c;
    }

    static constexpr Color rgb(std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
        Color c;
        c.kind = Kind::Rgb;
        c.r = red;
        c.g = green;
        c.b = blue;
        return c;
    }

    friend constexpr bool operator==(const Color&, const Color&) = default;
};

/// Text attributes. Values are bit flags and can be combined with `|`.
enum class Modifier : std::uint16_t {
    None = 0,
    Bold = 1u << 0,
    Dim = 1u << 1,
    Italic = 1u << 2,
    Underlined = 1u << 3,
    SlowBlink = 1u << 4,
    RapidBlink = 1u << 5,
    Reversed = 1u << 6,
    Hidden = 1u << 7,
    CrossedOut = 1u << 8,
};

constexpr Modifier operator|(Modifier a, Modifier b) {
    return static_cast<Modifier>(static_cast<std::uint16_t>(a) | static_cast<std::uint16_t>(b));
}

constexpr Modifier operator&(Modifier a, Modifier b) {
    return static_cast<Modifier>(static_cast<std::uint16_t>(a) & static_cast<std::uint16_t>(b));
}

constexpr Modifier operator~(Modifier a) {
    return static_cast<Modifier>(~static_cast<std::uint16_t>(a));
}

constexpr Modifier& operator|=(Modifier& a, Modifier b) {
    a = a | b;
    return a;
}

constexpr bool has_modifier(Modifier set, Modifier m) {
    return (set & m) != Modifier::None;
}

namespace detail {

inline std::string ansi_fg(const Color& color) {
    switch (color.kind) {
    case Color::Kind::Named: {
        static constexpr const char* table[] = {
            "39", "30", "31", "32", "33", "34", "35", "36", "37",
            "90", "91", "92", "93", "94", "95", "96", "97",
        };
        return table[color.named % 17];
    }
    case Color::Kind::Indexed:
        return "38;5;" + std::to_string(color.index);
    case Color::Kind::Rgb:
        return "38;2;" + std::to_string(color.r) + ";" + std::to_string(color.g) + ";" +
               std::to_string(color.b);
    }
    return "39";
}

inline std::string ansi_bg(const Color& color) {
    switch (color.kind) {
    case Color::Kind::Named: {
        static constexpr const char* table[] = {
            "49", "40", "41", "42", "43", "44", "45", "46", "47",
            "100", "101", "102", "103", "104", "105", "106", "107",
        };
        return table[color.named % 17];
    }
    case Color::Kind::Indexed:
        return "48;5;" + std::to_string(color.index);
    case Color::Kind::Rgb:
        return "48;2;" + std::to_string(color.r) + ";" + std::to_string(color.g) + ";" +
               std::to_string(color.b);
    }
    return "49";
}

} // namespace detail

/// An absolute cell style. Every cell in a `Buffer` carries a complete Style,
/// so rendering a style always begins with a full reset.
struct Style {
    std::optional<Color> fg_color;
    std::optional<Color> bg_color;
    Modifier add = Modifier::None;
    Modifier sub = Modifier::None;

    constexpr Style fg(Color color) const {
        Style s = *this;
        s.fg_color = color;
        return s;
    }

    constexpr Style bg(Color color) const {
        Style s = *this;
        s.bg_color = color;
        return s;
    }

    constexpr Style add_modifier(Modifier m) const {
        Style s = *this;
        s.add |= m;
        return s;
    }

    constexpr Style sub_modifier(Modifier m) const {
        Style s = *this;
        s.sub |= m;
        return s;
    }

    constexpr Style bold() const { return add_modifier(Modifier::Bold); }
    constexpr Style dim() const { return add_modifier(Modifier::Dim); }
    constexpr Style italic() const { return add_modifier(Modifier::Italic); }
    constexpr Style underlined() const { return add_modifier(Modifier::Underlined); }
    constexpr Style reversed() const { return add_modifier(Modifier::Reversed); }
    constexpr Style crossed_out() const { return add_modifier(Modifier::CrossedOut); }

    /// Overlay `other` on top of this style. Colors of `other` win when set,
    /// modifiers are accumulated.
    constexpr Style patch(const Style& other) const {
        Style s = *this;
        if (other.fg_color) s.fg_color = other.fg_color;
        if (other.bg_color) s.bg_color = other.bg_color;
        s.add |= other.add;
        s.sub |= other.sub;
        return s;
    }

    friend constexpr bool operator==(const Style&, const Style&) = default;
};

/// The ANSI SGR sequence that renders `style` from a clean state.
inline std::string ansi_style(const Style& style) {
    std::string codes = "0";
    if (style.fg_color && *style.fg_color != Color::Reset) codes += ";" + detail::ansi_fg(*style.fg_color);
    if (style.bg_color && *style.bg_color != Color::Reset) codes += ";" + detail::ansi_bg(*style.bg_color);

    Modifier active = style.add & ~style.sub;
    auto add = [&](Modifier m, const char* code) {
        if (!has_modifier(active, m)) return;
        codes += ';';
        codes += code;
    };
    add(Modifier::Bold, "1");
    add(Modifier::Dim, "2");
    add(Modifier::Italic, "3");
    add(Modifier::Underlined, "4");
    add(Modifier::SlowBlink, "5");
    add(Modifier::RapidBlink, "6");
    add(Modifier::Reversed, "7");
    add(Modifier::Hidden, "8");
    add(Modifier::CrossedOut, "9");
    return "\x1b[" + codes + "m";
}

} // namespace cpptui

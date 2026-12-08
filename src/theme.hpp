#pragma once

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string_view>

#include <cpptui/syntax.hpp>

namespace edt::theme {

struct Palette {
    std::string_view name, label;
    cpptui::Style paper, panel, active, muted, accent, success, annotation, error;
    std::array<cpptui::Style, 6> section_levels;
    cpptui::syntax::Palette syntax;
};

constexpr cpptui::Color rgb(std::uint32_t hex) {
    return cpptui::Color::rgb((hex >> 16) & 0xff, (hex >> 8) & 0xff, hex & 0xff);
}

constexpr cpptui::Style foreground(std::uint32_t color) { return cpptui::Style{}.fg(rgb(color)); }
constexpr cpptui::Style background(std::uint32_t color) { return cpptui::Style{}.bg(rgb(color)); }

inline constexpr Palette tokyo_night{
    .name = "tokyo-night",
    .label = "Tokyo Night",
    .paper = foreground(0xcad3f5).bg(rgb(0x1a1b26)),
    .panel = foreground(0xcad3f5).bg(rgb(0x24283b)),
    .active = background(0x333b53),
    .muted = foreground(0x97a4ca),
    .accent = foreground(0x7aa2f7),
    .success = foreground(0x9ece6a),
    .annotation = foreground(0xff9ec0),
    .error = foreground(0xff9ec0),
    .section_levels = {foreground(0x7aa2f7), foreground(0x8a9ef7), foreground(0x9c99f5),
                       foreground(0xae94f0), foreground(0xc090e9), foreground(0xd18de1)},
    .syntax = {.text = foreground(0xcad3f5), .keyword = foreground(0x7aa2f7).bold(),
               .string = foreground(0x9ece6a), .number = foreground(0xff9ec0),
               .comment = foreground(0x97a4ca).italic(), .punctuation = foreground(0x97a4ca),
               .function = foreground(0x7dcfff).bold()},
};

inline constexpr Palette github{
    .name = "github",
    .label = "GitHub",
    .paper = foreground(0xe6edf3).bg(rgb(0x0d1117)),
    .panel = foreground(0xe6edf3).bg(rgb(0x161b22)),
    .active = background(0x252d39),
    .muted = foreground(0x9198a1),
    .accent = foreground(0x58a6ff),
    .success = foreground(0x56d364),
    .annotation = foreground(0xd2a8ff),
    .error = foreground(0xff7b72),
    .section_levels = {foreground(0x58a6ff), foreground(0x719fff), foreground(0x9399ff),
                       foreground(0xaf93ff), foreground(0xc794ff), foreground(0xdf9cff)},
    .syntax = {.text = foreground(0xe6edf3), .keyword = foreground(0xff7b72).bold(),
               .string = foreground(0xa5d6ff), .number = foreground(0x79c0ff),
               .comment = foreground(0x9198a1).italic(), .punctuation = foreground(0xb1bac4),
               .function = foreground(0xd2a8ff).bold()},
};

inline constexpr Palette codex{
    .name = "codex",
    .label = "Codex",
    .paper = foreground(0xededed).bg(rgb(0x181818)),
    .panel = foreground(0xededed).bg(rgb(0x232323)),
    .active = background(0x34343a),
    .muted = foreground(0xa5a5ad),
    .accent = foreground(0xb6c4f1),
    .success = foreground(0x96d5ad),
    .annotation = foreground(0xe1b4e8),
    .error = foreground(0xf2a6a6),
    .section_levels = {foreground(0xb6c4f1), foreground(0xbdbeec), foreground(0xc7b6e8),
                       foreground(0xd1aee4), foreground(0xdca9dd), foreground(0xe3acd1)},
    .syntax = {.text = foreground(0xededed), .keyword = foreground(0xcdbdf3).bold(),
               .string = foreground(0xb9d8bd), .number = foreground(0xe7bd9e),
               .comment = foreground(0xa5a5ad).italic(), .punctuation = foreground(0xb8b8bf),
               .function = foreground(0xb6c4f1).bold()},
};

inline constexpr std::array palettes{&tokyo_night, &github, &codex};

inline const Palette& named(std::string_view name) {
    for (const auto* palette : palettes)
        if (palette->name == name) return *palette;
    throw std::invalid_argument("Unknown theme");
}

} // namespace edt::theme

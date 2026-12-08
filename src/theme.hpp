#pragma once

#include <cpptui/style.hpp>

namespace edt::theme {

inline const auto paper = cpptui::Style{}.fg(cpptui::Color::rgb(202, 211, 245)).bg(cpptui::Color::rgb(26, 27, 38));
inline const auto panel = cpptui::Style{}.fg(cpptui::Color::rgb(202, 211, 245)).bg(cpptui::Color::rgb(36, 40, 59));
inline const auto active = cpptui::Style{}.bg(cpptui::Color::rgb(51, 59, 83));
inline const auto muted = cpptui::Style{}.fg(cpptui::Color::rgb(151, 164, 202));
inline const auto blue = cpptui::Style{}.fg(cpptui::Color::rgb(122, 162, 247));
inline const auto green = cpptui::Style{}.fg(cpptui::Color::rgb(158, 206, 106));
inline const auto pink = cpptui::Style{}.fg(cpptui::Color::rgb(255, 158, 192));
inline const cpptui::Style section_levels[] = {
    blue,
    cpptui::Style{}.fg(cpptui::Color::rgb(138, 158, 247)),
    cpptui::Style{}.fg(cpptui::Color::rgb(156, 153, 245)),
    cpptui::Style{}.fg(cpptui::Color::rgb(174, 148, 240)),
    cpptui::Style{}.fg(cpptui::Color::rgb(192, 144, 233)),
    cpptui::Style{}.fg(cpptui::Color::rgb(209, 141, 225)),
};

} // namespace edt::theme

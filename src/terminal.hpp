#pragma once

#include <filesystem>
#include <string_view>
#include <sys/types.h>

namespace edt {
namespace theme { struct Palette; }
void run(const std::filesystem::path& path, const theme::Palette& palette);
void copy_to_system_clipboard(std::string_view value);
pid_t launch_file_viewer(const std::filesystem::path& path);
}

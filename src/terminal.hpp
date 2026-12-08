#pragma once

#include <filesystem>
#include <string_view>
#include <sys/types.h>

namespace edt {
void run(const std::filesystem::path& path);
void copy_to_system_clipboard(std::string_view value);
pid_t launch_file_viewer(const std::filesystem::path& path);
}

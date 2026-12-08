#include "annotations.hpp"
#include "terminal.hpp"
#include "theme.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <treedit/io.hpp>
#include <treeparsepp/treeparsepp.hpp>

namespace {
struct Open {
    std::string path;
    std::string theme;
};

struct GetAnnotations {
    std::string path;
    std::string workspace;
};

std::string json_string(std::string_view value) {
    std::string result = "\"";
    constexpr char hex[] = "0123456789abcdef";
    for (unsigned char ch : value) {
        if (ch < 0x20) {
            result += "\\u00";
            result += hex[ch >> 4];
            result += hex[ch & 0x0f];
        } else {
            if (ch == '"' || ch == '\\') result += '\\';
            result += static_cast<char>(ch);
        }
    }
    return result + '"';
}

std::string json_position(edt::AnnotationPosition position) {
    return "{\"line\":" + std::to_string(position.line) +
           ",\"byte_column\":" + std::to_string(position.byte_column) + "}";
}

void get_annotations(const GetAnnotations& options) {
    namespace fs = std::filesystem;
    const auto root = fs::canonical(options.workspace);
    if (!fs::is_directory(root)) throw std::runtime_error("Workspace must be a directory");
    auto filter = fs::path(options.path).lexically_normal();
    if (filter.is_absolute() || (!filter.empty() && *filter.begin() == ".."))
        throw std::runtime_error("Use a workspace-relative annotation path");
    if (filter == ".") filter.clear();
    if (!filter.has_filename()) filter = filter.parent_path();

    std::string output = "[";
    for (const auto& note : edt::list_annotations(root)) {
        auto [first, last] = std::mismatch(filter.begin(), filter.end(), note.source.begin(), note.source.end());
        if (first != filter.end()) continue;
        auto range = note.range ? "{\"start\":" + json_position(note.range->start) +
                                  ",\"end\":" + json_position(note.range->end) + "}" : "null";
        if (output.size() > 1) output += ',';
        auto path = note.source.empty() ? "." : note.source.generic_string();
        output += "\n  {\"path\":" + json_string(path) + ",\"range\":" + range +
                  ",\"markdown\":" + json_string(treedit::read_file(root / note.file)) + "}";
    }
    if (output.size() > 1) output += '\n';
    std::cout << output << "]\n";
}
}

int main(int argc, char** argv) {
    std::vector<tp::value> theme_names;
    for (const auto* palette : edt::theme::palettes) theme_names.emplace_back(std::string(palette->name));
    tp::cli cli{.name = "edt", .help = "Edit and annotate a workspace tree in the terminal.",
                .default_ = "open"};
    cli.commands.push_back({
        .name = "open",
        .help = "Open a workspace directory or a file.",
        .callback = tp::bind([](const Open& options) { edt::run(options.path, edt::theme::named(options.theme)); }),
        .arguments = {{.name = "path", .help = "Directory or file", .nargs = "?", .default_ = "."}},
        .options = {{.flags = {"--theme"}, .help = "Editor color theme",
                     .default_ = std::string(edt::theme::tokyo_night.name), .choices = std::move(theme_names)}},
    });
    cli.subgroups.push_back({
        .name = "agent",
        .help = "Commands for programmatic access to the workspace.",
        .commands = {{
            .name = "annotations",
            .help = "Read saved annotations as JSON.",
            .callback = tp::bind(get_annotations),
            .arguments = {{.name = "path", .help = "Workspace-relative file or subtree", .nargs = "?", .default_ = "."}},
            .options = {{.flags = {"--workspace", "-w"}, .help = "Workspace directory", .default_ = "."}},
        }},
    });
    try {
        return cli.run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "edt: " << error.what() << '\n';
        return 1;
    }
}

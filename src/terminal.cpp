#include "terminal.hpp"
#include "app.hpp"

#include <cstdlib>
#include <stdexcept>
#include <system_error>

#include <fcntl.h>
#include <spawn.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cpptui/terminal.hpp>
#include <treedit/io.hpp>

extern char** environ;

namespace edt {
using namespace cpptui;

pid_t launch_file_viewer(const fs::path& path) {
#ifdef __APPLE__
    char opener[] = "open";
#else
    char opener[] = "xdg-open";
#endif
    auto file = path.string();
    char* args[] = {opener, file.data(), nullptr};
    posix_spawn_file_actions_t actions;
    auto error = posix_spawn_file_actions_init(&actions);
    if (error) throw std::system_error(error, std::generic_category(), "Prepare default viewer");
    for (int fd : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) {
        error = posix_spawn_file_actions_addopen(&actions, fd, "/dev/null", O_RDWR, 0);
        if (error) break;
    }
    pid_t pid = 0;
    if (!error) error = posix_spawnp(&pid, opener, &actions, nullptr, args, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error) throw std::system_error(error, std::generic_category(), opener);
    return pid;
}

void copy_to_system_clipboard(std::string_view value) {
    if (std::getenv("WAYLAND_DISPLAY") && treedit::command_stdin({"wl-copy"}, value)) return;
    if (std::getenv("DISPLAY") && treedit::command_stdin({"xclip", "-selection", "clipboard"}, value)) return;
    if (!::isatty(STDOUT_FILENO)) return;

    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string sequence = "\x1b]52;c;";
    unsigned bits = 0;
    int count = 0;
    for (unsigned char byte : value) {
        bits = (bits << 8) | byte;
        count += 8;
        while (count >= 6) {
            count -= 6;
            sequence += alphabet[(bits >> count) & 63];
        }
    }
    if (count) sequence += alphabet[(bits << (6 - count)) & 63];
    constexpr std::size_t prefix_length = sizeof("\x1b]52;c;") - 1;
    while ((sequence.size() - prefix_length) % 4) sequence += '=';
    cpptui::detail::write_all(sequence + '\x07');
}

void run(const fs::path& path, const theme::Palette& palette) {
    if (!::isatty(STDIN_FILENO) || !::isatty(STDOUT_FILENO))
        throw std::runtime_error("Interactive mode requires a terminal");
    App app(path, palette);
    Terminal terminal;
    bool redraw = true;
    while (app.running) {
        if (app.expire_vim_prompt()) redraw = true;
        if (app.poll_file_viewers()) redraw = true;
        if (redraw) {
            terminal.draw([&](Frame& frame) { app.render(frame); });
            redraw = false;
        }
        if (event::poll(100)) {
            int batch = 0;
            do {
                auto event = event::read();
                try {
                    switch (event.type) {
                    case event::Event::Type::Key: app.key(event.key); break;
                    case event::Event::Type::Mouse: app.mouse(event.mouse); break;
                    case event::Event::Type::Paste: app.paste(event.text); break;
                    case event::Event::Type::Resize: break;
                    }
                } catch (const std::exception& error) {
                    app.status = error.what();
                }
            } while (app.running && ++batch < 128 && event::poll(0));
            redraw = true;
        }
        if (event::detail::eof()) break;
        winsize size{};
        if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col && size.ws_row &&
            (size.ws_col != terminal.viewport().width || size.ws_row != terminal.viewport().height)) redraw = true;
    }
    app.finish();
}

} // namespace edt

#include "app.hpp"
#include "terminal.hpp"

#include <algorithm>
#include <cerrno>
#include <iterator>
#include <stdexcept>
#include <system_error>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/fs.h>
#include <sys/syscall.h>
#endif

#include <treedit/io.hpp>

namespace edt {
using cpptui::syntax::Language;

namespace {
const fs::path last_file_path = ".edt/last-file";

std::string label(const fs::path& path) {
    return path.empty() ? "." : path.generic_string();
}

bool within_path(const fs::path& parent, const fs::path& path) {
    return std::mismatch(parent.begin(), parent.end(), path.begin(), path.end()).first == parent.end();
}

void rename_path(const fs::path& source, const fs::path& destination) {
#if defined(SYS_renameat2) && defined(RENAME_NOREPLACE)
    if (::syscall(SYS_renameat2, AT_FDCWD, source.c_str(), AT_FDCWD, destination.c_str(), RENAME_NOREPLACE) != 0)
        throw fs::filesystem_error("Cannot move", source, destination, std::error_code(errno, std::generic_category()));
#else
    if (fs::exists(fs::symlink_status(destination)))
        throw std::runtime_error("Destination already exists: " + destination.string());
    fs::rename(source, destination);
#endif
}
} // namespace

App::App(const fs::path& path, const theme::Palette& palette) : colors(palette) {
    auto absolute = fs::canonical(path);
    const bool directory = fs::is_directory(absolute);
    root = directory ? absolute : absolute.parent_path();
    auto file = directory ? fs::path{} : absolute.filename();
    if (directory) {
        try {
            const auto state = checked_path(last_file_path);
            if (fs::is_regular_file(state)) {
                auto previous = fs::path(treedit::read_file(state));
                if (!previous.empty() && *previous.begin() != ".edt") {
                    show(previous);
                    file = std::move(previous);
                    for (auto parent = file.parent_path(); !parent.empty(); parent = parent.parent_path())
                        expanded.insert(parent);
                }
            }
        } catch (const std::runtime_error&) {
            // A missing, unreadable, or invalid previous file leaves the tree open.
        }
    } else {
        open_file(file);
    }
    refresh(file);
    refresh_annotations();
}

fs::path App::checked_path(const fs::path& path) const {
    // Refuse symlinks, including dangling links, before inspecting or writing a path.
    auto current = root;
    for (const auto& part : path) {
        if (part == "." || part == ".." || part == ".git" || part.has_root_path())
            throw std::runtime_error("Invalid workspace path");
        current /= part;
        if (fs::is_symlink(fs::symlink_status(current)))
            throw std::runtime_error("Symbolic link: " + label(path));
    }
    return current;
}

fs::file_time_type App::modification_time(const fs::path& path) {
    auto [entry, added] = tree_modified.try_emplace(path);
    if (added) {
        std::error_code error;
        entry->second = fs::last_write_time(root / path, error);
    }
    return entry->second;
}

bool App::newer_first(const fs::path& left, const fs::path& right) {
    const auto left_time = modification_time(left);
    const auto right_time = modification_time(right);
    return left_time == right_time ? left < right : left_time > right_time;
}

void App::scan(const fs::path& path, int depth) {
    std::vector<Entry> entries;
    std::error_code error;
    fs::directory_iterator it(root / path, fs::directory_options::skip_permission_denied, error);
    for (; !error && it != fs::directory_iterator{}; it.increment(error)) {
        const auto name = it->path().filename();
        if (name == ".git" || (path.empty() && name == ".edt")) continue;
        std::error_code type_error;
        auto type = it->symlink_status(type_error);
        if (fs::is_regular_file(type) || fs::is_directory(type))
            entries.push_back({path / name, depth, fs::is_directory(type)});
    }
    std::sort(entries.begin(), entries.end(), [&](const Entry& a, const Entry& b) {
        return newer_first(a.path, b.path);
    });
    for (auto& entry : entries) {
        tree.push_back(entry);
        if (entry.directory && expanded.contains(entry.path)) scan(entry.path, depth + 1);
    }
}

void App::refresh(fs::path focus) {
    tree_modified.clear();
    tree = {{fs::path{}, 0, true}};
    if (expanded.contains(fs::path{})) scan({}, 1);
    auto found = std::find_if(tree.begin(), tree.end(), [&](const Entry& row) { return row.path == focus; });
    tree_row = found == tree.end() ? std::min(tree_row, tree.size() - 1) : found - tree.begin();
}

Document& App::load(const fs::path& path) {
    auto absolute = checked_path(path);
    if (!fs::is_regular_file(absolute))
        throw std::runtime_error("Cannot open " + label(path));
    return documents.try_emplace(path, absolute, label(path), cpptui::syntax::for_path(path.string()),
                                 colors.syntax).first->second;
}

void App::refresh_annotations() {
    annotation_index.clear();
    for (const auto& [key, document] : documents) {
        if (!document.dirty()) continue;
        if (auto annotation = parse_annotation_path(key))
            annotation_index[annotation->source][annotation->range] = &document;
    }
    for (const auto& annotation : list_annotations(root))
        annotation_index[annotation.source][annotation.range] = nullptr;
}

App::AnnotationMarkers App::annotation_markers(const fs::path& path) const {
    AnnotationMarkers markers;
    auto found = annotation_index.find(path);
    if (found == annotation_index.end()) return markers;
    for (const auto& [range, draft] : found->second) {
        if (draft && !draft->dirty() && !draft->has_saved_version()) continue;
        if (range) markers.lines[range->start.line].push_back(*range);
        else markers.whole_path = true;
    }
    return markers;
}

std::vector<App::AnnotationTarget> App::AnnotationMarkers::targets(const fs::path& path) const {
    std::vector<AnnotationTarget> result;
    if (whole_path) result.push_back({path, std::nullopt});
    for (const auto& [line, ranges] : lines)
        for (const auto& range : ranges) result.push_back({path, range});
    return result;
}

std::string App::annotation_location(const AnnotationTarget& target) const {
    if (!target.range) return "Note";
    const auto source = documents.find(target.path);
    auto display_position = [&](AnnotationPosition position) {
        auto column = position.byte_column;
        if (source != documents.end() && position.line <= source->second.text.lines.size()) {
            using cpptui::EditorState;
            auto line = EditorState::content(source->second.text.lines[position.line - 1]);
            column = EditorState::width(std::string_view(line).substr(0, position.byte_column - 1)) + 1;
        }
        return std::to_string(position.line) + ":" + std::to_string(column);
    };
    return display_position(target.range->start) + "–" + display_position(target.range->end);
}

Document& App::load_annotation(const AnnotationTarget& target) {
    auto title = "Annotation · " + label(target.path);
    if (target.range) title += " · " + annotation_location(target);
    auto key = annotation_path(target.path, target.range);
    auto& document = documents.try_emplace(key, checked_path(key), title, Language::Markdown,
                                          colors.syntax, true).first->second;
    annotation_index[target.path].try_emplace(target.range, &document);
    return document;
}

void App::show(const fs::path& path) {
    auto& doc = load(path);
    std::set<fs::path> paths{path};
    status.clear();
    handoff_closed_file(paths);
    selected = std::move(paths);
    view = {&doc};
    active_doc = top = 0;
    tree_focus = false;
    follow = true;
}

void App::open_file(const fs::path& path) {
    try {
        show(path);
    } catch (const NonTextFile&) {
        const auto absolute = checked_path(path);
        file_viewers.emplace_back(launch_file_viewer(absolute), path);
        status = "Sent to default viewer · " + label(path);
    }
}

bool App::poll_file_viewers() {
    bool failed = false;
    std::erase_if(file_viewers, [&](const auto& viewer) {
        int result = 0;
        const auto waited = ::waitpid(viewer.first, &result, WNOHANG);
        if (waited == 0 || (waited < 0 && errno == EINTR)) return false;
        if (waited < 0 || !WIFEXITED(result) || WEXITSTATUS(result) != 0) {
            status = "Default viewer could not open " + label(viewer.second);
            failed = true;
        }
        return true;
    });
    return failed;
}

void App::handoff_closed_file(const std::set<fs::path>& remaining) {
    if (view.empty()) return;
    auto* closed = view[active_doc];
    auto removed = [&](const Document* document) {
        return !remaining.contains(document->file.lexically_relative(root));
    };
    if (!removed(closed)) {
        auto found = std::find_if(view.rbegin(), view.rend(), removed);
        if (found == view.rend()) return;
        closed = *found;
    }

    copy_to_system_clipboard("consider " + closed->file.string());
    try {
        treedit::write_file(checked_path(last_file_path), closed->file.lexically_relative(root).string());
    } catch (const std::runtime_error& error) {
        status = error.what();
    }
}

void App::finish() {
    handoff_closed_file({});
}

void App::delete_file() {
    const auto path = tree[tree_row].path;
    const auto absolute = checked_path(path);
    if (!fs::is_regular_file(fs::symlink_status(absolute)))
        throw std::runtime_error("File is no longer available: " + label(path));
    if (::unlink(absolute.c_str()) != 0)
        throw std::system_error(errno, std::generic_category(), "Delete " + label(path));

    auto current = documents.find(path);
    if (current != documents.end()) {
        auto open = std::find(view.begin(), view.end(), &current->second);
        if (open != view.end()) {
            const auto index = static_cast<std::size_t>(open - view.begin());
            view.erase(open);
            if (active_doc > index) --active_doc;
            active_doc = view.empty() ? 0 : std::min(active_doc, view.size() - 1);
            top = std::min(top, last_top());
            follow = true;
        }
        documents.erase(current);
    }
    selected.erase(path);
    if (range_anchor == path) range_anchor.reset();
    refresh(path);
    prompt = Prompt::None;
    status = "Deleted " + label(path);
}

std::optional<fs::path> App::drop_destination(const fs::path& source, const Entry& target) const {
    if (source.empty() || !target.directory || within_path(source, target.path)
        || target.path == source.parent_path()) return std::nullopt;
    return target.path / source.filename();
}

void App::move_path(const fs::path& source, const fs::path& destination) {
    const auto from = source;
    const auto to = destination;
    if (from.empty() || to.empty() || to.filename().empty() || *to.begin() == ".edt" ||
        to.native().find('\0') != std::string::npos)
        throw std::runtime_error("Use a workspace-relative destination path");
    if (from == to) return;
    if (within_path(from, to)) throw std::runtime_error("Cannot move a folder into itself");
    const auto old_path = checked_path(from);
    const auto new_path = checked_path(to);
    if (fs::exists(new_path)) throw std::runtime_error("Already exists: " + label(to));
    if (!fs::is_directory(new_path.parent_path())) throw std::runtime_error("Destination folder does not exist");

    auto remap = [&](const fs::path& path) {
        if (!within_path(from, path)) return path;
        if (path == from) return to;
        return to / path.lexically_relative(from);
    };
    struct Relocation {
        fs::path old_key, key, file;
        std::string title;
        Language language;
    };
    std::vector<Relocation> changes;
    for (const auto& [key, document] : documents) {
        const auto annotation = parse_annotation_path(key);
        const auto& path = annotation ? annotation->source : key;
        if (within_path(to, path)) throw std::runtime_error("Destination has an open buffer: " + label(path));
        if (!within_path(from, path)) continue;
        const auto moved = remap(path);
        auto new_key = annotation ? annotation_path(moved, annotation->range) : moved;
        auto title = label(moved);
        if (annotation) {
            const auto prefix = "Annotation · " + label(path);
            title = "Annotation · " + title + document.title.substr(prefix.size());
        }
        auto language = annotation ? Language::Markdown : cpptui::syntax::for_path(moved.string());
        auto file = root / new_key;
        changes.push_back({key, std::move(new_key), std::move(file), std::move(title), language});
    }

    const auto old_notes = checked_path(annotation_path(from, std::nullopt).parent_path());
    const auto new_notes = checked_path(annotation_path(to, std::nullopt).parent_path());
    if (fs::exists(new_notes)) throw std::runtime_error("Destination has annotation storage: " + label(to));
    const bool move_notes = fs::is_directory(old_notes);
    if (move_notes) {
        fs::create_directories(new_notes.parent_path());
        rename_path(old_notes, new_notes);
    }
    try {
        rename_path(old_path, new_path);
    } catch (const std::exception& error) {
        if (move_notes) {
            try {
                rename_path(new_notes, old_notes);
            } catch (const std::exception& rollback) {
                refresh_annotations();
                throw std::runtime_error(std::string(error.what()) + " · Annotation rollback failed: " + rollback.what());
            }
        }
        throw;
    }

    for (auto& change : changes) {
        auto node = documents.extract(change.old_key);
        node.key() = std::move(change.key);
        auto& doc = node.mapped();
        doc.file = std::move(change.file);
        doc.title = std::move(change.title);
        if (doc.syntax.language() != change.language) doc.syntax.reset(change.language);
        documents.insert(std::move(node));
    }
    auto remap_set = [&](std::set<fs::path>& paths) {
        std::set<fs::path> mapped;
        for (const auto& path : paths) mapped.insert(remap(path));
        paths.swap(mapped);
    };
    remap_set(selected);
    remap_set(expanded);
    if (range_anchor) range_anchor = remap(*range_anchor);
    for (auto parent = to.parent_path(); !parent.empty(); parent = parent.parent_path()) expanded.insert(parent);
    expanded.insert(fs::path{});
    refresh(to);
    refresh_annotations();
    status = "Moved to " + label(to);
    try {
        const auto state = checked_path(last_file_path);
        if (fs::is_regular_file(state)) {
            const fs::path previous(treedit::read_file(state));
            if (within_path(from, previous)) treedit::write_file(state, remap(previous).string());
        }
    } catch (const std::runtime_error& error) {
        status += " · " + std::string(error.what());
    }
}

void App::annotate() {
    if (note) {
        note = nullptr;
        return;
    }
    AnnotationTarget target{tree[tree_row].path, std::nullopt};
    if (!tree_focus && !view.empty()) {
        const auto& source = *view[active_doc];
        target.path = source.file.lexically_relative(root);
        if (source.editor.has_selection()) {
            auto [start, end] = source.editor.selection();
            target.range = AnnotationRange{{start.row + 1, start.byte + 1}, {end.row + 1, end.byte + 1}};
        }
    }
    show_annotation(target, false);
}

void App::show_annotation(const AnnotationTarget& target, bool reveal) {
    auto& annotation = load_annotation(target);
    status.clear();
    try {
        if (!fs::is_directory(checked_path(target.path))) {
            auto& doc = load(target.path);
            auto found = std::find(view.begin(), view.end(), &doc);
            if (found == view.end()) show(target.path);
            else active_doc = found - view.begin();
            follow = true;
            if (reveal) {
                auto row = header_row(active_doc);
                if (target.range) row += std::min(target.range->start.line, doc.text.lines.size());
                top = std::min(last_top(), row - std::min(row, static_cast<std::size_t>(edit_area.height / 2)));
                follow = false;
                tree_focus = false;
            }
        }
    } catch (const NonTextFile&) {
        // Binary files can have whole-file notes without opening a viewer.
    } catch (const std::runtime_error& error) {
        status = error.what();
    }
    note = &annotation;
}

void App::select(std::size_t row, bool toggle, bool range) {
    auto entry = tree[row];
    tree_row = row;
    if (entry.directory) {
        if (!expanded.erase(entry.path)) expanded.insert(entry.path);
        refresh(entry.path);
        return;
    }
    if (!toggle && !range) {
        open_file(entry.path);
        range_anchor = entry.path;
        return;
    }

    auto paths = selected;
    if (range) {
        auto anchor = std::find_if(tree.begin(), tree.end(), [&](const Entry& item) {
            return range_anchor && item.path == *range_anchor;
        });
        auto start = anchor == tree.end() ? row : static_cast<std::size_t>(anchor - tree.begin());
        paths.clear();
        for (auto i = std::min(start, row); i <= std::max(start, row); ++i)
            if (!tree[i].directory) paths.insert(tree[i].path);
    } else {
        if (!paths.erase(entry.path)) paths.insert(entry.path);
        range_anchor = entry.path;
    }
    std::vector<Document*> next;
    std::string error;
    // Keep visual tree order, including selected files in collapsed branches.
    std::vector<fs::path> ordered(paths.begin(), paths.end());
    std::sort(ordered.begin(), ordered.end(), [&](const fs::path& a, const fs::path& b) {
        auto [left, right] = std::mismatch(a.begin(), a.end(), b.begin(), b.end());
        if (left == a.end() || right == b.end()) return left == a.end() && right != b.end();
        fs::path parent;
        for (auto part = a.begin(); part != left; ++part) parent /= *part;
        return newer_first(parent / *left, parent / *right);
    });
    for (const auto& path : ordered) {
        try {
            next.push_back(&load(path));
        } catch (const std::exception& reason) {
            paths.erase(path);
            error = reason.what();
        }
    }
    auto target = documents.find(entry.path);
    auto found = target == documents.end() ? next.end() : std::find(next.begin(), next.end(), &target->second);
    status = std::move(error);
    handoff_closed_file(paths);
    active_doc = found == next.end() ? 0 : found - next.begin();
    selected = std::move(paths);
    view = std::move(next);
    follow = true;
}

bool App::save_all() {
    std::size_t count = 0;
    std::string error;
    bool saved_file = false;
    for (auto& [path, doc] : documents) {
        if (!doc.dirty()) continue;
        try {
            checked_path(path);
            doc.save();
            ++count;
            if (!parse_annotation_path(path)) saved_file = true;
        } catch (const std::exception& reason) {
            if (error.empty()) error = reason.what();
        }
    }
    if (saved_file) refresh(tree[tree_row].path);
    status = "Saved " + std::to_string(count);
    if (!error.empty()) status += " · " + error;
    return error.empty();
}

void App::act(Action action) {
    switch (action) {
    case Action::New:
    case Action::NewHere: {
        fs::path folder;
        if (action == Action::NewHere) {
            const auto& entry = tree[tree_row];
            folder = entry.directory ? entry.path : entry.path.parent_path();
        }
        input.set(folder.empty() ? "" : folder.generic_string() + "/");
        status.clear();
        prompt = Prompt::New;
        break;
    }
    case Action::Edit:
        select(tree_row, false, false);
        break;
    case Action::Annotate:
        annotate();
        break;
    case Action::Move:
        input.set(tree[tree_row].path.generic_string());
        status.clear();
        prompt = Prompt::Move;
        break;
    case Action::CopyPath:
        clipboard = (root / tree[tree_row].path).lexically_normal().string();
        copy_to_system_clipboard(*clipboard);
        status = "Copied path";
        break;
    case Action::DeleteFile:
        if (!tree_focus || tree[tree_row].directory) break;
        status.clear();
        prompt = Prompt::Delete;
        break;
    case Action::ConfirmDelete:
        if (prompt == Prompt::Delete) delete_file();
        break;
    case Action::CancelDelete:
        if (prompt == Prompt::Delete) prompt = Prompt::None;
        break;
    case Action::Save:
        if (auto* doc = note ? note : view.empty() ? nullptr : view[active_doc]) {
            checked_path(doc->file.lexically_relative(root));
            const bool dirty = doc->dirty();
            doc->save();
            if (dirty && !note) refresh(tree[tree_row].path);
            status = dirty ? "Saved " + doc->title : "No changes";
        }
        break;
    case Action::SaveAll:
        if (save_all() && prompt == Prompt::Quit) running = false;
        break;
    case Action::Clear:
        status.clear();
        handoff_closed_file({});
        selected.clear();
        range_anchor.reset();
        view.clear();
        top = active_doc = 0;
        tree_focus = true;
        break;
    case Action::Refresh:
        refresh(tree[tree_row].path);
        refresh_annotations();
        status = "Tree refreshed";
        break;
    case Action::Theme:
        open_theme_menu();
        break;
    case Action::Help:
        prompt = Prompt::Help;
        break;
    case Action::FocusTree:
        focus_tree();
        break;
    case Action::FocusEditor:
        focus_editor();
        break;
    case Action::Quit:
        if (std::any_of(documents.begin(), documents.end(), [](const auto& item) { return item.second.dirty(); })) {
            status.clear();
            prompt = Prompt::Quit;
        } else {
            running = false;
        }
        break;
    }
}

void App::run_vim_command() {
    auto command = std::string_view(input.value);
    command = command.substr(0, command.find_last_not_of(" \t") + 1);
    prompt = Prompt::None;
    if (command == ":w" || command == ":write") {
        act(Action::Save);
    } else if (command == ":wa" || command == ":wall") {
        act(Action::SaveAll);
    } else if (command == ":q" || command == ":quit" || command == ":qa" || command == ":qall") {
        act(Action::Quit);
    } else if (command == ":q!" || command == ":quit!" || command == ":qa!" || command == ":qall!") {
        running = false;
    } else if (command == ":wq" || command == ":x") {
        act(Action::Save);
        act(Action::Quit);
    } else if (command == ":wqa" || command == ":wqall" || command == ":xa" || command == ":xall") {
        prompt = Prompt::Quit;
        act(Action::SaveAll);
    } else if (command != ":" && !command.empty()) {
        status = "Unknown Vim command: " + std::string(command);
    }
}

void App::create() {
    fs::path path(input.value);
    bool directory = input.value.ends_with('/');
    if (directory) path = path.parent_path();
    if (path.empty() || path.is_absolute() || *path.begin() == ".edt" ||
        input.value.find_first_of("\r\n\t") != std::string::npos || input.value.find('\0') != std::string::npos)
        throw std::runtime_error("Use a workspace-relative path (trailing / for folders)");
    auto absolute = checked_path(path);
    if (fs::exists(absolute)) throw std::runtime_error("Already exists: " + label(path));
    if (directory) fs::create_directories(absolute);
    else {
        fs::create_directories(absolute.parent_path());
        auto fd = ::open(absolute.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
        if (fd < 0) throw std::system_error(errno, std::generic_category(), "Create " + label(path));
        ::close(fd);
    }
    for (auto parent = path.parent_path(); !parent.empty(); parent = parent.parent_path())
        expanded.insert(parent);
    expanded.insert(fs::path{});
    refresh(path);
    prompt = Prompt::None;
    if (!directory) show(path);
    status = "Created " + label(path);
}

std::size_t App::header_row(std::size_t index) const {
    std::size_t row = 0;
    for (std::size_t i = 0; i < index; ++i) row += 1 + view[i]->text.lines.size();
    return row;
}

std::size_t App::last_top() const {
    auto total = header_row(view.size());
    return total > edit_area.height ? total - edit_area.height : 0;
}

} // namespace edt

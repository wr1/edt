#include "app.hpp"

#include <algorithm>
#include <stdexcept>

namespace edt {
using namespace cpptui;
using event::KeyCode;
using event::KeyEvent;
using event::MouseEvent;

namespace {
using Clock = std::chrono::steady_clock;
constexpr auto vim_timeout = std::chrono::seconds(1);

bool contains(Rect area, int x, int y) {
    return x >= area.x && x < area.right() && y >= area.y && y < area.bottom();
}

std::size_t shift(std::size_t row, int amount, std::size_t end) {
    if (amount < 0) return row - std::min(row, static_cast<std::size_t>(-amount));
    return std::min(end, row + amount);
}
} // namespace

void App::focus_tree() {
    if (tree_focus) return;
    if (!view.empty()) {
        auto& current = *view[active_doc];
        current.editor.grouping = false;
        auto path = current.file.lexically_relative(root);
        auto entry = std::find_if(tree.begin(), tree.end(), [&](const Entry& row) { return row.path == path; });
        if (entry != tree.end()) {
            tree_row = entry - tree.begin();
            range_anchor = path;
        }
    }
    tree_focus = true;
}

void App::focus_editor(bool open_tree_file) {
    if (!tree_focus) return;
    const auto& entry = tree[tree_row];
    if (!entry.directory) {
        auto doc = documents.find(entry.path);
        auto open = doc == documents.end() ? view.end() : std::find(view.begin(), view.end(), &doc->second);
        if (open != view.end()) active_doc = open - view.begin();
        else if (open_tree_file || view.empty()) {
            select(tree_row, false, false);
            return;
        }
    }
    tree_focus = false;
    follow = true;
}

void App::move_document(int direction) {
    auto next = shift(active_doc, direction, view.size() - 1);
    if (next == active_doc) return;
    auto& from = *view[active_doc];
    from.editor.grouping = false;
    auto column = from.editor.display_column(from.text);
    active_doc = next;
    auto& to = *view[active_doc];
    to.editor.selected = direction > 0 ? 0 : to.text.lines.size() - 1;
    to.editor.column = EditorState::byte_at(EditorState::content(to.text.lines[to.editor.selected]), column);
    to.editor.anchor.reset();
    to.editor.preferred_column.reset();
}

bool App::expire_vim_prompt() {
    if (prompt != Prompt::Vim || !vim_deadline || Clock::now() < *vim_deadline) return false;
    dismiss_vim_prompt();
    return true;
}

void App::dismiss_vim_prompt() {
    prompt = Prompt::None;
    if (vim_deadline) {
        vim_deadline.reset();
        if (note) note = nullptr;
        else focus_tree();
    }
}

void App::key(KeyEvent key) {
    tree_drag.reset();
    expire_vim_prompt();
    const bool colon = key.code == KeyCode::Char && key.ch == U':' && !key.ctrl;
    if (prompt == Prompt::Vim) {
        if (key.code == KeyCode::Esc) return dismiss_vim_prompt();
        if (vim_deadline && !colon) {
            dismiss_vim_prompt();
        } else {
            if (key.code == KeyCode::Enter) return run_vim_command();
            if (colon) {
                key.alt = false;
                vim_deadline.reset();
            }
            input.handle(key);
            return;
        }
    }
    if (menu_anchor) {
        switch (key.code) {
        case KeyCode::Esc: menu_anchor.reset(); break;
        case KeyCode::Up: move_menu_selection(-1); break;
        case KeyCode::Down: move_menu_selection(1); break;
        case KeyCode::Enter: choose_menu_item(menu_selection); break;
        default: break;
        }
        return;
    }
    if (prompt == Prompt::Help) {
        prompt = Prompt::None;
        return;
    }
    if (prompt == Prompt::Quit) {
        if (key.ch == U's' || key.ch == U'S' || key.code == KeyCode::F2) return act(Action::SaveAll);
        if (key.code == KeyCode::Esc || key.ch == U'c') prompt = Prompt::None;
        if (key.ch == U'd') running = false;
        return;
    }
    if (prompt == Prompt::Delete) {
        if (key.code == KeyCode::Esc || (!key.ctrl && !key.alt && (key.ch == U'n' || key.ch == U'N')))
            return act(Action::CancelDelete);
        if (!key.ctrl && !key.alt && (key.ch == U'y' || key.ch == U'Y')) return act(Action::ConfirmDelete);
        return;
    }
    if (prompt == Prompt::New || prompt == Prompt::Move) {
        if (key.code == KeyCode::Esc) prompt = Prompt::None;
        else if (key.code == KeyCode::Enter) {
            if (prompt == Prompt::New) create();
            else {
                move_path(tree[tree_row].path, fs::path(input.value));
                prompt = Prompt::None;
            }
        }
        else if (input.handle(key)) status.clear();
        return;
    }
    // Terminals can report an Esc immediately followed by ':' as Alt+':'.
    if (key.code == KeyCode::Esc || (colon && key.alt)) {
        input.set(colon ? ":" : "");
        if (colon) vim_deadline.reset();
        else vim_deadline = Clock::now() + vim_timeout;
        prompt = Prompt::Vim;
        return;
    }
    if (key.ctrl) {
        switch (key.ch) {
        case U'q': case U'w': return act(Action::Quit);
        case U'l': return act(Action::Annotate);
        case U's': return act(key.shift ? Action::SaveAll : Action::Save);
        default: break;
        }
    }
    if (key.code == KeyCode::F1) return act(Action::Help);
    if (key.code == KeyCode::F2) return act(Action::SaveAll);
    if (note) {
        if (key.ctrl && key.code == KeyCode::Enter) return act(Action::Save);
        edit_key(*note, key);
        return;
    }
    if (key.ctrl && key.ch == U'n') return act(Action::New);
    if (key.code == KeyCode::F5) return act(Action::Refresh);
    const bool pane_shortcut = (key.ctrl && key.shift) || key.alt;
    if (pane_shortcut && key.code == KeyCode::Left) return focus_tree();
    if (pane_shortcut && key.code == KeyCode::Right) return focus_editor();
    if (key.code == KeyCode::F6) {
        if (tree_focus) return focus_editor();
        return focus_tree();
    }
    if (tree_focus) {
        if (key.code == KeyCode::Delete && !key.ctrl && !key.alt && !key.shift) return act(Action::DeleteFile);
        if (key.code == KeyCode::Tab && !key.ctrl && !key.shift) return focus_editor();
        if (key.code == KeyCode::Up || key.code == KeyCode::Down) {
            auto row = shift(tree_row, key.code == KeyCode::Up ? -1 : 1, tree.size() - 1);
            if (key.shift && !range_anchor) range_anchor = tree[tree_row].path;
            tree_row = row;
            if (key.shift && !tree[row].directory) select(row, false, true);
        } else if (key.code == KeyCode::Enter) select(tree_row, false, false);
        else if (key.ch == U' ' && !key.ctrl) select(tree_row, true, false);
        else if (key.code == KeyCode::Right) {
            if (!tree[tree_row].directory) return focus_editor(true);
            auto path = tree[tree_row].path;
            if (expanded.insert(path).second) refresh(path);
            else if (tree_row + 1 < tree.size() && tree[tree_row + 1].depth > tree[tree_row].depth) ++tree_row;
        } else if (key.code == KeyCode::Left) {
            auto path = tree[tree_row].path;
            if (expanded.erase(path)) refresh(path);
            else if (!path.empty()) refresh(path.parent_path());
        }
        return;
    }
    if (view.empty()) return;
    auto& doc = *view[active_doc];
    auto& cursor = doc.editor;
    follow = true;
    if (key.ctrl && !key.shift && (key.code == KeyCode::Up || key.code == KeyCode::Down)) {
        cursor.grouping = false;
        active_doc = shift(active_doc, key.code == KeyCode::Up ? -1 : 1, view.size() - 1);
        return;
    }
    if (!key.shift && ((key.code == KeyCode::Up && cursor.selected == 0) ||
        (key.code == KeyCode::Down && cursor.selected + 1 == doc.text.lines.size()))) {
        auto old = active_doc;
        move_document(key.code == KeyCode::Up ? -1 : 1);
        if (old != active_doc) return;
    }
    edit_key(doc, key);
}

void App::edit_key(Document& doc, KeyEvent key) {
    if (key.ctrl && key.shift && (key.ch == U'C' || key.ch == U'V'))
        key.ch = key.ch == U'C' ? U'c' : U'v';
    if (!key.ctrl || (key.ch != U'c' && key.ch != U'x' && key.ch != U'v')) {
        doc.key(key);
    } else if (key.ch == U'v') {
        if (!clipboard || (!key.shift && clipboard->empty())) return;
        if (key.shift && !doc.editor.has_selection()) doc.editor.select_all(doc.text);
        doc.paste(*clipboard);
    } else if (doc.editor.has_selection()) {
        clipboard = doc.editor.selected_text(doc.text);
        if (key.ch == U'x') doc.paste("");
    } else if (key.shift && key.ch == U'c') {
        EditorState whole_document;
        whole_document.select_all(doc.text);
        clipboard = whole_document.selected_text(doc.text);
    }
}

void App::open_edit_menu(const Document& doc, Position anchor) {
    const bool selection = doc.editor.has_selection();
    menu_items = {
        {"Undo", "Ctrl+Z", U'z', !doc.editor.undo_stack.empty()},
        {"Redo", "Ctrl+Y", U'y', !doc.editor.redo_stack.empty()},
        {"Cut", "Ctrl+X", U'x', selection},
        {"Copy", "Ctrl+C", U'c', selection},
        {"Paste", "Ctrl+V", U'v', clipboard && !clipboard->empty()},
        {"Select all", "Ctrl+A", U'a'},
        {"Save", "Ctrl+S", U's'},
    };
    if (!note) menu_items.push_back({"Annotate", "Ctrl+L", U'l'});
    open_menu(anchor);
}

void App::open_tree_menu(const Entry& entry, Position anchor) {
    const auto open_label = entry.directory ? (expanded.contains(entry.path) ? "Collapse" : "Expand") : "Open";
    menu_items = {
        {open_label, "Enter", Action::Edit},
        {"Annotate", "Ctrl+L", Action::Annotate},
        {"New here", "", Action::NewHere},
        {"Rename / move", "", Action::Move, !entry.path.empty()},
        {"Copy path", "", Action::CopyPath},
        {"Refresh", "F5", Action::Refresh},
        {"Delete file", "Del", Action::DeleteFile, !entry.directory},
    };
    open_menu(anchor);
}

void App::open_theme_menu() {
    auto button = std::find_if(buttons.begin(), buttons.end(), [](const auto& item) {
        return item.second == Action::Theme;
    });
    if (button == buttons.end()) return;

    menu_items.clear();
    std::size_t selected_theme = 0;
    for (const auto* palette : theme::palettes) {
        const bool current = palette->name == colors.name;
        if (current) selected_theme = menu_items.size();
        menu_items.push_back({std::string(palette->label), current ? "✓" : "", palette});
    }
    open_menu({button->first.x, button->first.bottom()});
    menu_selection = selected_theme;
}

void App::set_theme(const theme::Palette& palette) {
    if (colors.name == palette.name) return;
    colors = palette;
    for (auto& [path, document] : documents)
        document.syntax = syntax::Highlighter(document.syntax.language(), colors.syntax);
}

void App::open_menu(Position anchor) {
    auto first = std::find_if(menu_items.begin(), menu_items.end(), [](const MenuItem& item) { return item.enabled; });
    menu_selection = first - menu_items.begin();
    menu_top = 0;
    menu_rows = {};
    menu_anchor = anchor;
}

void App::open_annotation_hit(const AnnotationHit& hit, Position anchor) {
    if (hit.targets.size() == 1) return show_annotation(hit.targets.front(), true);
    menu_items.clear();
    for (const auto& target : hit.targets) {
        auto name = target.path.empty() ? "." : target.path.generic_string();
        menu_items.push_back({annotation_location(target) + " · " + name, "", target});
    }
    open_menu(anchor);
}

void App::move_menu_selection(int direction) {
    auto index = static_cast<int>(menu_selection);
    const auto count = static_cast<int>(menu_items.size());
    do {
        index = (index + direction + count) % count;
    } while (!menu_items[index].enabled);
    menu_selection = index;
}

void App::choose_menu_item(std::size_t index) {
    if (index >= menu_items.size() || !menu_items[index].enabled) return;
    menu_anchor.reset();
    const auto& command = menu_items[index].command;
    if (const auto* action = std::get_if<Action>(&command)) act(*action);
    else if (const auto* letter = std::get_if<char32_t>(&command)) key({.ch = *letter, .ctrl = true});
    else if (const auto* target = std::get_if<AnnotationTarget>(&command)) show_annotation(*target, true);
    else set_theme(*std::get<const theme::Palette*>(command));
}

void App::paste(std::string_view value) {
    if (value.find('\0') != value.npos) throw std::runtime_error("Cannot paste binary text");
    menu_anchor.reset();
    expire_vim_prompt();
    if (prompt == Prompt::Vim) {
        if (!vim_deadline || value.starts_with(':')) {
            input.insert(value);
            vim_deadline.reset();
            return;
        }
        dismiss_vim_prompt();
    }
    if (prompt == Prompt::New || prompt == Prompt::Move) input.insert(value);
    else if (prompt == Prompt::None && note) note->paste(value);
    else if (prompt == Prompt::None && !tree_focus && !view.empty()) {
        view[active_doc]->paste(value);
        follow = true;
    }
}

std::optional<std::size_t> App::tree_mouse_row(const MouseEvent& mouse) const {
    if (!contains(tree_area, mouse.x, mouse.y)) return std::nullopt;
    const auto row = tree_top + mouse.y - tree_area.y;
    if (row >= tree.size()) return std::nullopt;
    return row;
}

void App::mouse(const MouseEvent& mouse) {
    using Kind = MouseEvent::Kind;
    using Button = MouseEvent::Button;
    if (prompt != Prompt::None) {
        if (mouse.kind == Kind::Press && mouse.button == Button::Left) {
            for (auto [area, action] : buttons) {
                const bool quit = prompt == Prompt::Quit && action == Action::SaveAll;
                const bool deleting = prompt == Prompt::Delete &&
                    (action == Action::ConfirmDelete || action == Action::CancelDelete);
                if ((quit || deleting) && contains(area, mouse.x, mouse.y)) return act(action);
            }
        }
        return;
    }
    const bool right_click = mouse.kind == Kind::Press && mouse.button == Button::Right;
    if (tree_drag && (mouse.kind == Kind::Move || mouse.kind == Kind::Release)) {
        const auto row = tree_mouse_row(mouse);
        auto& drag = *tree_drag;
        if (mouse.kind == Kind::Move) {
            if (mouse.x == drag.origin.x && mouse.y == drag.origin.y && !drag.moving) return;
            drag.moving = true;
            drag.target.reset();
            if (row && drop_destination(drag.source, tree[*row])) drag.target = tree[*row].path;
            return;
        }
        auto complete = std::move(drag);
        tree_drag.reset();
        if (!row || (mouse.button != Button::Left && mouse.button != Button::None)) return;
        if (!complete.moving && tree[*row].path == complete.source) {
            select(*row, false, false);
        } else if (auto destination = drop_destination(complete.source, tree[*row])) {
            move_path(complete.source, *destination);
        }
        return;
    }
    if (mouse.kind == Kind::Press) tree_drag.reset();
    if (menu_anchor) {
        if (mouse.kind == Kind::Scroll) {
            if (mouse.scroll_y != 0) move_menu_selection(mouse.scroll_y < 0 ? -1 : 1);
            return;
        }
        if (mouse.kind != Kind::Press) return;
        if (mouse.button == Button::Left && contains(menu_rows, mouse.x, mouse.y))
            return choose_menu_item(menu_top + mouse.y - menu_rows.y);
        menu_anchor.reset();
        if (!right_click) return;
    }
    if (note) {
        if (right_click && contains(note_area, mouse.x, mouse.y)) {
            auto row = note->editor.offset + mouse.y - note_area.y;
            if (!note->editor.has_selection() && row < note->text.lines.size())
                note->place_caret(row, mouse.x - note_area.x, false);
            return open_edit_menu(*note, {mouse.x, mouse.y});
        }
        if (mouse.kind != Kind::Press || mouse.button != Button::Left) return;
        if (contains(note_save, mouse.x, mouse.y)) return act(Action::Save);
        if (contains(note_close, mouse.x, mouse.y)) {
            note = nullptr;
        } else if (contains(note_area, mouse.x, mouse.y)) {
            auto row = note->editor.offset + mouse.y - note_area.y;
            if (row < note->text.lines.size())
                note->place_caret(row, mouse.x - note_area.x, mouse.shift);
        } else {
            for (auto [area, action] : buttons)
                if (action == Action::Theme && contains(area, mouse.x, mouse.y)) return act(action);
        }
        return;
    }
    if (mouse.kind == Kind::Scroll) {
        if (contains(edit_area, mouse.x, mouse.y) || contains(minimap_area, mouse.x, mouse.y)) {
            top = shift(top, mouse.scroll_y * 3, last_top());
            follow = false;
        } else if (contains(tree_area, mouse.x, mouse.y)) {
            tree_row = shift(tree_row, mouse.scroll_y * 3, tree.size() - 1);
            tree_focus = true;
        }
        return;
    }
    if (mouse.kind != Kind::Press || (mouse.button != Button::Left && !right_click)) return;
    if (!right_click) {
        for (auto [area, action] : buttons)
            if (contains(area, mouse.x, mouse.y)) return act(action);
        if (!mouse.ctrl && !mouse.shift) {
            auto hit = std::find_if(annotation_hits.begin(), annotation_hits.end(), [&](const AnnotationHit& item) {
                return contains(item.area, mouse.x, mouse.y);
            });
            if (hit != annotation_hits.end()) return open_annotation_hit(*hit, {mouse.x, mouse.y});
        }
    }
    if (contains(tree_area, mouse.x, mouse.y)) {
        if (auto row = tree_mouse_row(mouse)) {
            focus_tree();
            tree_row = *row;
            if (right_click) open_tree_menu(tree[*row], {mouse.x, mouse.y});
            else if (mouse.ctrl || mouse.shift) select(*row, mouse.ctrl, mouse.shift);
            else tree_drag = TreeDrag{tree[*row].path, {mouse.x, mouse.y}, false, std::nullopt};
        }
    } else if (contains(minimap_area, mouse.x, mouse.y)) {
        if (right_click) return;
        auto row = static_cast<std::size_t>(mouse.y - minimap_area.y);
        if (row < minimap_targets.size()) {
            const auto& jump = minimap_targets[row];
            const auto column = mouse.x - minimap_area.x;
            const auto label_column = minimap_area.width - minimap_info_width;
            const bool heading_label = column >= label_column && column < label_column + 2;
            const auto target = heading_label ? jump.heading.value_or(jump.row) : jump.row;
            const auto half = static_cast<std::size_t>(edit_area.height / 2);
            top = std::min(last_top(), target - std::min(target, half));
            follow = false;
        }
    } else if (contains(edit_area, mouse.x, mouse.y)) {
        auto row = top + mouse.y - edit_area.y;
        for (std::size_t index = 0; index < view.size(); ++index) {
            auto& doc = *view[index];
            if (row > doc.text.lines.size()) {
                row -= doc.text.lines.size() + 1;
                continue;
            }
            if (!right_click || index != active_doc || !doc.editor.has_selection()) {
                if (row) doc.place_caret(row - 1, mouse.x - edit_area.x,
                                        !right_click && mouse.shift && index == active_doc);
                else doc.editor.anchor.reset();
            }
            active_doc = index;
            tree_focus = false;
            follow = true;
            break;
        }
        if (right_click && !view.empty()) {
            tree_focus = false;
            open_edit_menu(*view[active_doc], {mouse.x, mouse.y});
        } else if (!right_click && view.empty()) {
            focus_editor();
        }
    }
}

} // namespace edt

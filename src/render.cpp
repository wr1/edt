#include "app.hpp"

#include <algorithm>
#include <iterator>

namespace edt {
using namespace cpptui;

namespace {
Rect rect(int x, int y, int width, int height = 1) {
    return {static_cast<std::uint16_t>(x), static_cast<std::uint16_t>(y),
            static_cast<std::uint16_t>(std::max(0, width)),
            static_cast<std::uint16_t>(std::max(0, height))};
}

void fit_column(Document& doc, std::size_t width) {
    auto gutter = doc.gutter_width();
    if (width <= gutter) return;
    width -= gutter;
    auto& cursor = doc.editor;
    auto column = cursor.display_column(doc.text);
    if (column < cursor.horizontal) cursor.horizontal = column;
    if (column >= cursor.horizontal + width) cursor.horizontal = column - width + 1;
}

void render_line(Frame& frame, const theme::Palette& colors, Rect area, Document& doc, std::size_t line, bool focused, bool show_cursor,
                 bool annotated = false) {
    auto& buffer = frame.buffer();
    auto& state = doc.editor;
    auto gutter = doc.gutter_width();
    auto width = area.width > gutter ? area.width - gutter : 0;
    auto y = area.y;
    bool caret = focused && line == state.selected;
    auto style = caret ? colors.paper.patch(colors.active) : colors.paper;
    buffer.set_style(area, style);
    auto number = std::to_string(line + 1);
    number.insert(0, gutter - 2 - number.size(), ' ');
    buffer.set_string(area.x, y, number + (caret ? " ▎" : "  "), style.patch(colors.muted), area.width);
    if (annotated && area.width >= gutter - 1)
        buffer.set_string(area.x + gutter - 2, y, "✎", style.patch(colors.annotation), 1);
    if (!width) return;
    const auto x = area.x + gutter;
    auto visible = syntax::viewport(doc.syntax.line(doc.text, line), state.horizontal, width);
    visible.style = style;
    buffer.set_line(x, y, visible, width);
    if (focused && state.has_selection()) {
        auto [start, finish] = state.selection();
        if (line >= start.row && line <= finish.row) {
            auto content = EditorState::content(doc.text.lines[line]);
            auto left = line == start.row ? EditorState::width(std::string_view(content).substr(0, start.byte)) : 0;
            auto right = line == finish.row ? EditorState::width(std::string_view(content).substr(0, finish.byte))
                                             : EditorState::width(content) + 1;
            for (auto cell = std::max(left, state.horizontal); cell < std::min(right, state.horizontal + width); ++cell) {
                auto& target = buffer.cell(x + cell - state.horizontal, y);
                target.style = target.style.reversed();
            }
        }
    }
    if (caret && show_cursor)
        frame.set_cursor_position({static_cast<std::uint16_t>(x + state.display_column(doc.text) - state.horizontal),
                                   static_cast<std::uint16_t>(y)});
}
} // namespace

void App::render_tree(Frame& frame) {
    auto& buffer = frame.buffer();
    const bool focused = tree_focus && !note;
    const auto background = focused ? colors.panel : colors.panel.dim();
    const auto directory_style = focused ? colors.accent.bold() : colors.accent;
    buffer.set_style(tree_area, background);
    if (!tree_area.height) return;
    if (tree_row < tree_top) tree_top = tree_row;
    if (tree_row >= tree_top + tree_area.height) tree_top = tree_row - tree_area.height + 1;
    auto end = std::min(tree.size(), tree_top + tree_area.height);
    for (auto i = tree_top; i < end; ++i) {
        const auto& entry = tree[i];
        int y = tree_area.y + i - tree_top;
        const bool drop_target = tree_drag && tree_drag->target == entry.path;
        auto style = drop_target ? background.patch(colors.active).patch(colors.success)
                                 : i == tree_row && focused ? background.patch(colors.active) : background;
        buffer.set_style(rect(0, y, tree_area.width), style);
        auto name = entry.path.empty() ? root.filename().string() : entry.path.filename().string();
        if (name.empty()) name = root.string();
        std::string prefix(std::min<int>(entry.depth * 2, tree_area.width), ' ');
        if (entry.directory) prefix += expanded.contains(entry.path) ? "▾ " : "▸ ";
        else prefix += selected.contains(entry.path) ? "◆ " : "· ";
        auto markers = annotation_markers(entry.path);
        const auto marker_x = EditorState::width(prefix);
        const bool annotated = markers.whole_path || !markers.lines.empty();
        if (annotated) prefix += "✎ ";
        auto doc = documents.find(entry.path);
        if (doc != documents.end() && doc->second.dirty()) name += " *";
        buffer.set_string(0, y, prefix + name,
                          style.patch(drop_target ? colors.success.bold() : entry.directory ? directory_style
                              : selected.contains(entry.path) ? colors.success : Style{}),
                          tree_area.width);
        if (annotated && marker_x < tree_area.width) {
            buffer.set_string(marker_x, y, "✎", style.patch(colors.annotation), 1);
            annotation_hits.push_back({rect(marker_x, y, 1), markers.targets(entry.path)});
        }
    }
}

void App::render_documents(Frame& frame) {
    auto& buffer = frame.buffer();
    if (edit_area.is_empty()) return;
    if (view.empty()) {
        buffer.set_string(edit_area.x + 1, edit_area.y + 1, "Open a file from the tree.", colors.muted,
                          edit_area.width - 1);
        return;
    }
    auto& focused = *view[active_doc];
    auto& cursor = focused.editor;
    auto caret_row = header_row(active_doc) + 1 + cursor.selected;
    cursor.viewport_height = edit_area.height;
    if (follow) {
        if (caret_row <= top && edit_area.height > 1)
            top = caret_row - 1;
        if (caret_row >= top + edit_area.height)
            top = caret_row - edit_area.height + 1;
        follow = false;
    }
    top = std::min(top, last_top());

    std::size_t row = 0;
    for (std::size_t index = 0; index < view.size() && row < top + edit_area.height; ++index) {
        auto& doc = *view[index];
        const auto length = doc.text.lines.size();
        const auto path = doc.file.lexically_relative(root);
        auto markers = annotation_markers(path);
        if (index == active_doc) fit_column(doc, edit_area.width);
        if (row >= top) {
            int y = edit_area.y + row - top;
            auto style = colors.panel.patch(index == active_doc ? colors.success.bold() : colors.accent);
            buffer.set_style(rect(edit_area.x, y, edit_area.width), style);
            std::string caption = "  ";
            if (markers.whole_path) {
                caption += "[Note] ";
                annotation_hits.push_back({rect(edit_area.x + 2, y, std::min<int>(6, edit_area.width - 2)),
                                           {{path, std::nullopt}}});
            } else if (!markers.lines.empty()) {
                caption += "[Range notes] ";
                annotation_hits.push_back({rect(edit_area.x + 2, y, std::min<int>(13, edit_area.width - 2)),
                                           markers.targets(path)});
            }
            caption += doc.title + "  ·  " + syntax::name(doc.syntax.language());
            if (doc.dirty()) caption += "  *";
            buffer.set_string(edit_area.x, y, caption, style, edit_area.width);
        }
        ++row;
        auto first = top > row ? top - row : 0;
        auto end = std::min(length, top + edit_area.height - row);
        const auto gutter = doc.gutter_width();
        for (auto line = first; line < end; ++line) {
            const auto y = edit_area.y + row + line - top;
            const auto ranges = markers.lines.find(line + 1);
            render_line(frame, colors, rect(edit_area.x, y, edit_area.width),
                        doc, line, index == active_doc,
                        !note && !menu_anchor && !tree_focus && prompt == Prompt::None,
                        ranges != markers.lines.end());
            if (ranges != markers.lines.end() && edit_area.width >= gutter - 1) {
                AnnotationHit hit{rect(edit_area.x + gutter - 2, y, 1), {}};
                for (const auto& range : ranges->second) hit.targets.push_back({path, range});
                annotation_hits.push_back(std::move(hit));
            }
        }
        row += length;
    }
    if (!minimap_area.is_empty()) render_minimap(frame, caret_row, header_row(view.size()));
}

void App::render_minimap(Frame& frame, std::size_t caret_row, std::size_t total_rows) {
    struct MapRow {
        bool header = false;
        bool alternate = false;
        std::optional<std::size_t> annotation;
        std::vector<AnnotationTarget> notes;
        std::size_t depth = 0;
        unsigned nesting = 0;
        std::optional<Document::Heading> heading;
    };

    const auto height = std::min<std::size_t>(total_rows, minimap_area.height);
    auto band = [=](std::size_t row) { return row * height / total_rows; };
    std::vector<MapRow> rows(height);
    std::size_t start = 0;
    for (std::size_t index = 0; index < view.size(); ++index) {
        const auto& doc = *view[index];
        const auto length = doc.text.lines.size();
        const auto first = band(start);
        const auto last = band(start + length);
        rows[first].header = true;
        for (auto row = first; row <= last; ++row) {
            rows[row].alternate = index % 2;
            rows[row].depth = 0;
            rows[row].nesting = 0;
        }

        const auto& headings = doc.headings();
        unsigned nesting = 0;
        for (std::size_t i = 0; i < headings.size(); ++i) {
            const auto heading = headings[i];
            const auto heading_row = start + 1 + heading.row;
            const auto from = band(heading_row);
            const auto until = i + 1 < headings.size() ? start + headings[i + 1].row : start + length;
            const auto to = band(until);
            const auto level_bit = 1u << (heading.level - 1);
            nesting = (nesting & (level_bit - 1)) | level_bit;
            for (auto row = from; row <= to; ++row) {
                rows[row].depth = heading.level;
                rows[row].nesting = nesting;
            }
            auto& marker = rows[from].heading;
            if (!marker || heading.level < marker->level) marker = Document::Heading{heading_row, heading.level};
        }

        const auto path = doc.file.lexically_relative(root);
        auto markers = annotation_markers(path);
        if (markers.whole_path) {
            if (!rows[first].annotation) rows[first].annotation = start;
            rows[first].notes.push_back({path, std::nullopt});
        }
        for (const auto& [line, ranges] : markers.lines) {
            if (line > length) break;
            auto& cell = rows[band(start + line)];
            if (!cell.annotation) cell.annotation = start + line;
            for (const auto& range : ranges) cell.notes.push_back({path, range});
        }
        start += length + 1;
    }

    auto& buffer = frame.buffer();
    buffer.set_style(minimap_area, colors.panel);
    minimap_targets.reserve(height);
    const auto first_visible = band(top);
    const auto last_visible = band(std::min(total_rows, top + edit_area.height) - 1);
    const auto caret = band(caret_row);
    const auto x = minimap_area.x;
    const auto label_x = minimap_area.right() - minimap_info_width;
    for (std::size_t row = 0; row < height; ++row) {
        auto& cell = rows[row];
        const auto y = minimap_area.y + row;
        const bool visible = row >= first_visible && row <= last_visible;
        const auto style = visible ? colors.panel.patch(colors.active) : colors.panel;
        buffer.set_style(rect(x, y, minimap_area.width), style);
        buffer.set_string(x, y, visible ? "▐" : "┊", style.patch(visible ? colors.accent : colors.muted), 1);
        for (std::size_t level = 1; level <= cell.depth; ++level) {
            if (!(cell.nesting & (1u << (level - 1)))) continue;
            const bool current = level == cell.depth;
            const auto color = colors.section_levels[level - 1];
            buffer.set_string(x + level, y, current ? "┃" : "│",
                              style.patch(current ? color : color.dim()), 1);
        }
        if (cell.heading) {
            const auto level = cell.heading->level;
            buffer.set_string(label_x, y, "#" + std::to_string(level),
                              style.patch(colors.section_levels[level - 1].bold()), 2);
        } else {
            buffer.set_string(label_x, y, cell.header ? "━╸" : "▪",
                              style.patch(cell.header || cell.alternate ? colors.accent : colors.muted), 2);
        }
        if (cell.annotation) {
            buffer.set_string(label_x + 2, y, "✎", style.patch(colors.annotation), 1);
            annotation_hits.push_back({rect(label_x + 2, y, 1), std::move(cell.notes)});
        }
        if (row == caret) buffer.set_string(label_x + 3, y, "◆", style.patch(colors.success), 1);

        const auto begin = (row * total_rows + height - 1) / height;
        const auto end = ((row + 1) * total_rows + height - 1) / height;
        auto target = begin + (end - begin) / 2;
        if (row == 0) target = 0;
        else if (row + 1 == height) target = total_rows - 1;
        std::optional<std::size_t> heading;
        if (cell.heading) heading = cell.heading->row;
        minimap_targets.push_back({cell.annotation.value_or(heading.value_or(target)), heading});
    }
}

void App::render_annotation(Frame& frame) {
    auto& buffer = frame.buffer();
    auto width = std::clamp<int>(edit_area.width - 1, 17, 64);
    auto height = std::clamp<int>(edit_area.height / 2, 4, 12);
    auto y = std::min<int>(edit_area.y + (edit_area.height - height) / 2,
                           frame.area().height - height - 1);
    auto box = rect(edit_area.right() - width, y, width, height);
    buffer.clear(box);
    auto title = " " + note->title + (note->dirty() ? " * " : " ");
    auto border = Block{}.borders(Borders::ALL).border_type(BorderType::Rounded)
        .style(colors.panel).border_style(colors.accent).title(Line(title).bold());
    border.render(frame, box);

    auto inner = border.inner(box);
    note_area = rect(inner.x, inner.y, inner.width, inner.height - 1);
    auto& editor = note->editor;
    editor.viewport_height = note_area.height;
    if (editor.selected < editor.offset) editor.offset = editor.selected;
    if (editor.selected >= editor.offset + note_area.height)
        editor.offset = editor.selected - note_area.height + 1;
    fit_column(*note, inner.width);
    auto end = std::min(note->text.lines.size(), editor.offset + note_area.height);
    for (auto line = editor.offset; line < end; ++line)
        render_line(frame, colors, rect(inner.x, inner.y + line - editor.offset, inner.width),
                    *note, line, true, !menu_anchor && prompt == Prompt::None);

    note_save = rect(inner.x, inner.bottom() - 1, 6);
    note_close = rect(inner.x + 7, inner.bottom() - 1, 7);
    buffer.set_string(note_save.x, note_save.y, " Save ", colors.panel.patch(colors.success.bold()), note_save.width);
    buffer.set_string(note_close.x, note_close.y, " Close ", colors.panel.patch(colors.accent), note_close.width);
}

void App::render_edit_menu(Frame& frame) {
    const auto area = frame.area();
    int width = 24;
    for (const auto& item : menu_items) {
        const auto columns = EditorState::width(item.label) + EditorState::width(item.hint) + 5;
        width = std::max(width, static_cast<int>(std::min<std::size_t>(columns, area.width)));
    }
    const auto rows = std::min<std::size_t>(menu_items.size(), area.height - 2);
    const int height = rows + 2;
    auto box = rect(std::min<int>(menu_anchor->x, area.width - width),
                    std::min<int>(menu_anchor->y, area.height - height), width, height);
    auto& buffer = frame.buffer();
    buffer.clear(box);
    auto border = Block{}.borders(Borders::ALL).border_type(BorderType::Rounded)
        .style(colors.panel).border_style(colors.accent);
    border.render(frame, box);
    menu_rows = border.inner(box);

    menu_top = std::min(menu_top, menu_items.size() - rows);
    if (menu_selection < menu_top) menu_top = menu_selection;
    if (menu_selection >= menu_top + rows) menu_top = menu_selection + 1 - rows;
    if (menu_top > 0) buffer.set_string(box.right() - 3, box.y, "↑", colors.panel.patch(colors.accent), 1);
    if (menu_top + rows < menu_items.size())
        buffer.set_string(box.right() - 3, box.bottom() - 1, "↓", colors.panel.patch(colors.accent), 1);

    for (std::size_t row = 0; row < rows; ++row) {
        const auto index = menu_top + row;
        const auto& item = menu_items[index];
        auto style = index == menu_selection ? colors.panel.patch(colors.active) : colors.panel;
        const auto y = menu_rows.y + row;
        buffer.set_style(rect(menu_rows.x, y, menu_rows.width), style);
        buffer.set_string(menu_rows.x + 1, y, item.label, item.enabled ? style : style.patch(colors.muted),
                          menu_rows.width - 2);
        const auto hint_width = EditorState::width(item.hint);
        buffer.set_string(menu_rows.right() - 1 - hint_width, y, item.hint,
                          style.patch(item.enabled ? colors.accent : colors.muted), hint_width);
    }
}

void App::render(Frame& frame) {
    auto area = frame.area();
    auto& buffer = frame.buffer();
    buffer.set_style(area, colors.paper);
    buttons.clear();
    annotation_hits.clear();
    note_area = note_save = note_close = {};
    minimap_area = {};
    minimap_targets.clear();
    if (area.height < 6 || area.width < 24) {
        menu_anchor.reset();
        menu_rows = {};
        buffer.set_string(0, 0, "Resize terminal · Ctrl+Q quits", colors.muted, area.width);
        tree_area = edit_area = {};
        return;
    }
    buffer.set_style(rect(0, 0, area.width), colors.panel);
    buffer.set_string(0, 0, " edt / ", colors.panel.patch(colors.success.bold()), area.width);
    buffer.set_string(7, 0, root.string(), colors.panel.patch(colors.muted), area.width - 7);
    int x = 1, y = 1;
    const std::pair<std::string_view, Action> toolbar[] = {
        {"New", Action::New}, {"Edit", Action::Edit}, {"Annotate", Action::Annotate},
        {"Save", Action::Save}, {"Save all", Action::SaveAll}, {"Clear", Action::Clear},
        {"Refresh", Action::Refresh}, {"Theme", Action::Theme}, {"Help", Action::Help}, {"Quit", Action::Quit},
    };
    for (auto [name, action] : toolbar) {
        int width = name.size() + 2;
        if (x + width > area.width) {
            x = 1;
            ++y;
        }
        if (y + 2 >= area.height) break;
        auto button = rect(x, y, width);
        auto style = action == Action::Save || action == Action::SaveAll ? colors.panel.patch(colors.success) : colors.panel.patch(colors.accent);
        buffer.set_string(x, y, " " + std::string(name) + " ", style, width);
        buttons.emplace_back(button, action);
        x += width + 1;
    }
    ++y;
    auto side = std::clamp<int>(area.width / 3, 10, 34);
    tree_area = rect(0, y, side, area.height - y - 1);
    if (edit_area.height != area.height - y - 1) follow = true;
    edit_area = rect(side + 1, y, area.width - side - 1, area.height - y - 1);
    if (!view.empty() && edit_area.width >= 49) {
        const bool has_sections = std::any_of(view.begin(), view.end(), [](const Document* doc) {
            return !doc->headings().empty();
        });
        const int guide_width = has_sections ? std::size(colors.section_levels) : 1;
        const int minimap_width = 1 + guide_width + minimap_info_width;
        edit_area.width -= minimap_width;
        minimap_area = rect(edit_area.right(), y, minimap_width, edit_area.height);
    }
    for (int line = y; line < area.height - 1; ++line)
        buffer.set_string(side, line, "│", colors.muted, 1);
    render_tree(frame);
    render_documents(frame);
    if (note) render_annotation(frame);

    auto bar = rect(0, area.height - 1, area.width);
    buffer.set_style(bar, colors.panel);
    auto tree_button = rect(1, bar.y, 6);
    auto editor_button = rect(tree_button.right() + 1, bar.y, 8);
    auto focus_style = colors.panel.patch(colors.success.bold()).patch(colors.active);
    buffer.set_string(tree_button.x, bar.y, " Tree ", !note && tree_focus ? focus_style : colors.panel.patch(colors.accent), tree_button.width);
    buffer.set_string(editor_button.x, bar.y, " Editor ", !note && !tree_focus ? focus_style : colors.panel.patch(colors.accent), editor_button.width);
    buttons.emplace_back(tree_button, Action::FocusTree);
    buttons.emplace_back(editor_button, Action::FocusEditor);
    auto footer = status;
    if (footer.empty()) {
        if (note) footer = "Ctrl+Enter save · Esc close";
        else if (bar.width < 42) footer = "F6 switch";
        else if (tree_focus) footer = "Ctrl+Shift+→ editor · Space selects";
        else footer = "Ctrl+Shift+← tree · F2 save all";
    }
    auto footer_x = editor_button.right() + 1;
    buffer.set_string(footer_x, bar.y, footer, colors.panel.patch(colors.muted), bar.width - footer_x);
    if (prompt == Prompt::New || prompt == Prompt::Move) {
        if (!status.empty()) {
            buffer.set_style(rect(0, bar.y - 1, bar.width), colors.panel);
            buffer.set_string(1, bar.y - 1, status, colors.panel.patch(colors.error), bar.width - 1);
        }
        buffer.clear(bar);
        buffer.set_style(bar, colors.panel);
        const std::string_view label = prompt == Prompt::New ? "New path: " : "Move to: ";
        buffer.set_string(0, bar.y, label, colors.panel.patch(colors.success), label.size());
        TextInput{}.style(colors.panel).focused(true).placeholder("Workspace-relative path").render(
            frame, rect(label.size(), bar.y, bar.width - label.size()), input);
    } else if (prompt == Prompt::Quit) {
        if (!status.empty()) {
            auto message = rect(0, bar.y - 1, bar.width);
            buffer.clear(message);
            buffer.set_style(message, colors.panel);
            buffer.set_string(0, message.y, status, colors.panel.patch(colors.error), message.width);
        }
        buffer.clear(bar);
        buffer.set_style(bar, colors.panel);
        constexpr std::string_view save_and_quit = "[s] Save all & quit";
        const auto save_button = rect(0, bar.y, std::min<std::size_t>(bar.width, save_and_quit.size()));
        buffer.set_string(save_button.x, bar.y, save_and_quit, colors.panel.patch(colors.success.bold()), save_button.width);
        buffer.set_string(save_button.right(), bar.y, "  [d] Discard  [Esc] Cancel", colors.panel.patch(colors.error),
                          bar.width - save_button.width);
        buttons.emplace_back(save_button, Action::SaveAll);
    } else if (prompt == Prompt::Delete) {
        const auto width = std::min<int>(area.width, 72);
        auto box = rect((area.width - width) / 2, (area.height - 5) / 2, width, 5);
        buffer.clear(box);
        auto border = Block{}.borders(Borders::ALL).border_type(BorderType::Rounded)
            .style(colors.panel).border_style(colors.error).title(Line(" Delete file "));
        border.render(frame, box);
        const auto inner = border.inner(box);
        const auto& entry = tree[tree_row];
        auto document = documents.find(entry.path);
        const bool dirty = document != documents.end() && document->second.dirty();
        buffer.set_string(inner.x, inner.y, entry.path.generic_string(), colors.panel, inner.width);
        auto message = status.empty() ? (dirty ? "Unsaved edits will be discarded." : "Permanently remove this file?") : status;
        buffer.set_string(inner.x, inner.y + 1, message, colors.panel.patch(colors.error), inner.width);
        auto confirm = rect(inner.x, inner.y + 2, 10);
        auto cancel = rect(confirm.right() + 1, confirm.y, 11);
        buffer.set_string(confirm.x, confirm.y, "[y] Delete", colors.panel.patch(colors.error.bold()), confirm.width);
        buffer.set_string(cancel.x, cancel.y, "Esc Cancel", colors.panel.patch(colors.accent), cancel.width);
        buttons.emplace_back(confirm, Action::ConfirmDelete);
        buttons.emplace_back(cancel, Action::CancelDelete);
    } else if (prompt == Prompt::Vim) {
        const auto width = std::min<int>(area.width, 36);
        auto box = rect((area.width - width) / 2, (area.height - 3) / 2, width, 3);
        buffer.clear(box);
        auto border = Block{}.borders(Borders::ALL).border_type(BorderType::Rounded)
            .style(colors.panel).border_style(colors.accent).title(Line(" Vim command "));
        border.render(frame, box);
        TextInput{}.style(colors.panel).focused(true).placeholder(":wqa").render(frame, border.inner(box), input);
    } else if (prompt == Prompt::Help) {
        const std::string_view lines[] = {
            " edt / keys ",
            " Ctrl+Shift+← / →  Focus tree / editor",
            " F6  Switch pane   Alt+← / → also work",
            " ↑↓  Move   Enter  Open   ←→  Fold / expand",
            " In the tree: Tab or → on a file opens the editor",
            " Space / Ctrl+click  Toggle file selection",
            " Shift+↑↓ / Shift+click  Select a range",
            " Ctrl+↑↓  Jump between selected documents",
            " Click the minimap to scroll to a location",
            " Ctrl+N  New path   Ctrl+L  Annotate selection or path",
            " Ctrl+S  Save   F2  Save all   F5  Refresh tree",
            " Shift+Tab  Unindent",
            " Ctrl+C / V  Copy / paste",
            " Ctrl+Shift+C / V  Copy / replace selection or file",
            " Right-click a tree entry or text for actions",
            " Delete  Confirm removal of the highlighted file",
            " Ctrl+Z / Y  Undo / redo   Ctrl+Q  Quit",
            " Esc  Enter a Vim command such as :wqa",
            " Any key  Close help",
        };
        auto width = std::min<int>(area.width, 56);
        auto height = std::min<int>(area.height, std::size(lines));
        auto box = rect((area.width - width) / 2, (area.height - height) / 2, width, height);
        buffer.clear(box);
        buffer.set_style(box, colors.panel);
        for (int i = 0; i < height; ++i)
            buffer.set_string(box.x, box.y + i, lines[i], colors.panel.patch(i ? Style{} : colors.success.bold()), box.width);
    }
    if (menu_anchor) render_edit_menu(frame);
}

} // namespace edt

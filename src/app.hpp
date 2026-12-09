#pragma once

#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>
#include <sys/types.h>

#include "annotations.hpp"
#include "document.hpp"
#include "theme.hpp"

namespace edt {

struct Entry {
    fs::path path;
    int depth;
    bool directory;
};

enum class Action {
    New, NewHere, Edit, Annotate, Move, CopyPath, DeleteFile, ConfirmDelete, CancelDelete,
    Save, SaveAll, Clear, Refresh, Theme, Help, Quit, FocusTree, FocusEditor
};
enum class Prompt { None, New, Move, Delete, Help, Quit, Vim };

class App {
public:
    explicit App(const fs::path& path, const theme::Palette& palette = theme::tokyo_night);
    void render(cpptui::Frame& frame);
    void key(cpptui::event::KeyEvent key);
    void mouse(const cpptui::event::MouseEvent& mouse);
    void paste(std::string_view value);
    bool expire_vim_prompt();
    bool poll_file_viewers();
    void finish();
    bool running = true;
    std::string status;

private:
    theme::Palette colors;
    fs::path root;
    std::set<fs::path> expanded{fs::path{}};
    std::vector<Entry> tree;
    std::size_t tree_row = 0, tree_top = 0;
    bool tree_focus = true;
    std::optional<fs::path> range_anchor;
    std::set<fs::path> selected;
    std::map<fs::path, fs::file_time_type> tree_modified;
    struct TreeDrag {
        fs::path source;
        cpptui::Position origin;
        bool moving = false;
        std::optional<fs::path> target;
    };
    std::optional<TreeDrag> tree_drag;

    std::map<fs::path, Document> documents;
    std::vector<Document*> view;
    std::size_t active_doc = 0, top = 0;
    bool follow = true;
    Document* note = nullptr;
    // A null buffer denotes a note found on disk.
    std::map<fs::path, std::map<std::optional<AnnotationRange>, const Document*>> annotation_index;

    struct AnnotationTarget {
        fs::path path;
        std::optional<AnnotationRange> range;
    };
    struct AnnotationMarkers {
        bool whole_path = false;
        std::map<std::size_t, std::vector<AnnotationRange>> lines;
        std::vector<AnnotationTarget> targets(const fs::path& path) const;
    };
    struct AnnotationHit {
        cpptui::Rect area;
        std::vector<AnnotationTarget> targets;
    };
    std::vector<AnnotationHit> annotation_hits;

    cpptui::Rect tree_area, edit_area, minimap_area;
    struct MinimapTarget {
        std::size_t row;
        std::optional<std::size_t> heading;
    };
    static constexpr int minimap_info_width = 5;
    std::vector<MinimapTarget> minimap_targets;
    cpptui::Rect note_area, note_save, note_close;
    std::vector<std::pair<cpptui::Rect, Action>> buttons;
    Prompt prompt = Prompt::None;
    cpptui::InputState input;
    std::optional<std::chrono::steady_clock::time_point> vim_deadline;
    std::optional<std::string> clipboard;
    std::vector<std::pair<pid_t, fs::path>> file_viewers;

    struct MenuItem {
        std::string label;
        std::string_view hint;
        std::variant<char32_t, Action, AnnotationTarget, const theme::Palette*> command;
        bool enabled = true;
    };
    std::optional<cpptui::Position> menu_anchor;
    cpptui::Rect menu_rows;
    std::vector<MenuItem> menu_items;
    std::size_t menu_selection = 0, menu_top = 0;

    fs::path checked_path(const fs::path& path) const;
    fs::file_time_type modification_time(const fs::path& path);
    bool newer_first(const fs::path& left, const fs::path& right);
    void scan(const fs::path& path, int depth);
    void refresh(fs::path focus);
    void refresh_annotations();
    AnnotationMarkers annotation_markers(const fs::path& path) const;
    Document& load(const fs::path& path);
    std::string annotation_location(const AnnotationTarget& target) const;
    Document& load_annotation(const AnnotationTarget& target);
    void show(const fs::path& path);
    void open_file(const fs::path& path);
    void handoff_closed_file(const std::set<fs::path>& remaining);
    void annotate();
    void show_annotation(const AnnotationTarget& target, bool reveal);
    void open_annotation_hit(const AnnotationHit& hit, cpptui::Position anchor);
    void edit_key(Document& doc, cpptui::event::KeyEvent key);
    void open_edit_menu(const Document& doc, cpptui::Position anchor);
    void open_tree_menu(const Entry& entry, cpptui::Position anchor);
    void open_theme_menu();
    void set_theme(const theme::Palette& palette);
    void open_menu(cpptui::Position anchor);
    void move_path(const fs::path& source, const fs::path& destination);
    void delete_file();
    std::optional<fs::path> drop_destination(const fs::path& source, const Entry& target) const;
    std::optional<std::size_t> tree_mouse_row(const cpptui::event::MouseEvent& mouse) const;
    void move_menu_selection(int direction);
    void choose_menu_item(std::size_t index);
    void select(std::size_t row, bool toggle, bool range);
    bool save_all();
    void act(Action action);
    void dismiss_vim_prompt();
    void run_vim_command();
    void create();
    std::size_t header_row(std::size_t index) const;
    std::size_t last_top() const;
    void focus_tree();
    void focus_editor(bool open_tree_file = false);
    void move_document(int direction);
    void render_tree(cpptui::Frame& frame);
    void render_documents(cpptui::Frame& frame);
    void render_minimap(cpptui::Frame& frame, std::size_t caret_row, std::size_t total_rows);
    void render_annotation(cpptui::Frame& frame);
    void render_edit_menu(cpptui::Frame& frame);
};

} // namespace edt

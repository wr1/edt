// Composable workspace primitives. No filesystem, model providers or network IO.
#pragma once

#include <cmath>
#include <cctype>
#include <compare>
#include <limits>
#include "widgets.hpp"

namespace cpptui {

/// UTF-8 input state; cursor is a byte offset at a codepoint boundary.
struct InputState {
    std::string value;
    std::size_t cursor = 0;
    std::optional<std::size_t> anchor{};
    bool has_selection() const{return anchor&&*anchor!=cursor;}
    std::string selected_text()const{if(!has_selection())return {};auto a=std::min(*anchor,cursor),b=std::max(*anchor,cursor);return value.substr(a,b-a);}
    void insert(std::string_view text){cursor=std::min(cursor,value.size());if(has_selection()){auto start=std::min(*anchor,cursor);value.erase(start,std::max(*anchor,cursor)-start);cursor=start;}anchor.reset();value.insert(cursor,text);cursor+=text.size();}
    void set(std::string text) { value = std::move(text); cursor = value.size();anchor.reset(); }
    bool handle(const event::KeyEvent& key) {
        using event::KeyCode;
        cursor = std::min(cursor, value.size());if(anchor)*anchor=std::min(*anchor,value.size());
        if(key.code==KeyCode::Char&&key.ctrl&&(key.ch=='a'||key.ch=='A')){anchor=0;cursor=value.size();return true;}
        const bool navigation=key.code==KeyCode::Left||key.code==KeyCode::Right||key.code==KeyCode::Home||key.code==KeyCode::End;
        if(navigation){if(key.shift&&!anchor)anchor=cursor;else if(!key.shift){if(has_selection()&&(key.code==KeyCode::Left||key.code==KeyCode::Right)){cursor=key.code==KeyCode::Left?std::min(*anchor,cursor):std::max(*anchor,cursor);anchor.reset();return true;}anchor.reset();}}
        if(has_selection()&&(key.code==KeyCode::Backspace||key.code==KeyCode::Delete)){insert("");return true;}
        auto previous = [&] {
            if (cursor) --cursor;
            while (cursor && (static_cast<unsigned char>(value[cursor]) & 0xC0) == 0x80) --cursor;
        };
        if (key.code == KeyCode::Left) { previous(); return true; }
        if (key.code == KeyCode::Right) {
            if (cursor < value.size()) cursor += detail::decode_utf8(std::string_view(value).substr(cursor)).bytes;
            return true;
        }
        if (key.code == KeyCode::Home) { cursor = 0; return true; }
        if (key.code == KeyCode::End) { cursor = value.size(); return true; }
        if (key.code == KeyCode::Backspace) {
            const auto end = cursor; previous(); value.erase(cursor, end - cursor); return true;
        }
        if (key.code == KeyCode::Delete) {
            if (cursor < value.size()) value.erase(cursor, detail::decode_utf8(std::string_view(value).substr(cursor)).bytes);
            return true;
        }
        if (key.code != KeyCode::Char || key.ctrl || key.alt || key.ch < 32 || key.ch == 127) return false;
        std::string encoded;
        const auto c = key.ch;
        if (c <= 0x7F) encoded += static_cast<char>(c);
        else if (c <= 0x7FF) {
            encoded += static_cast<char>(0xC0 | (c >> 6)); encoded += static_cast<char>(0x80 | (c & 63));
        } else if (c <= 0xFFFF && !(c >= 0xD800 && c <= 0xDFFF)) {
            encoded += static_cast<char>(0xE0 | (c >> 12)); encoded += static_cast<char>(0x80 | ((c >> 6) & 63));
            encoded += static_cast<char>(0x80 | (c & 63));
        } else if (c > 0xFFFF && c <= 0x10FFFF) {
            encoded += static_cast<char>(0xF0 | (c >> 18)); encoded += static_cast<char>(0x80 | ((c >> 12) & 63));
            encoded += static_cast<char>(0x80 | ((c >> 6) & 63)); encoded += static_cast<char>(0x80 | (c & 63));
        }
        insert(encoded);return !encoded.empty();
    }
};

class TextInput {
public:
    TextInput& style(Style value) { style_ = value; return *this; }
    TextInput& placeholder(std::string value) { placeholder_ = std::move(value); return *this; }
    TextInput& focused(bool value) { focused_ = value; return *this; }
    void render(Frame& frame, Rect area, InputState& state) const {
        if (area.is_empty()) return;
        frame.buffer().set_style(area, style_);
        std::string_view text = state.value;
        auto cursor = std::min(state.cursor, text.size());
        // Compute once, then skip whole codepoints in linear time.
        std::size_t caret_width=0;
        auto prefix=text.substr(0,cursor);
        while(!prefix.empty()){auto cp=detail::decode_utf8(prefix);caret_width+=detail::codepoint_width(cp.value);prefix.remove_prefix(cp.bytes);}
        while(caret_width>=area.width&&cursor){
            auto cp=detail::decode_utf8(text);caret_width-=detail::codepoint_width(cp.value);
            text.remove_prefix(cp.bytes);cursor-=cp.bytes;
        }
        frame.buffer().set_string(area.x, area.y, state.value.empty() ? placeholder_ : text,
                                  state.value.empty() ? style_.dim() : style_, area.width);
        if(state.has_selection()&&!state.value.empty()){
            auto skipped=state.value.size()-text.size();auto a=std::min(state.cursor,*state.anchor),b=std::max(state.cursor,*state.anchor);
            auto left=detail::width(std::string_view(state.value).substr(skipped,a>skipped?a-skipped:0));
            auto right=detail::width(std::string_view(state.value).substr(skipped,b>skipped?b-skipped:0));
            for(auto x=left;x<std::min<std::uint16_t>(right,area.width);++x)frame.buffer().cell(area.x+x,area.y).style=frame.buffer().cell(area.x+x,area.y).style.reversed();
        }
        if (focused_) frame.set_cursor_position({static_cast<std::uint16_t>(area.x + detail::width(text.substr(0, cursor))), area.y});
    }
private:
    Style style_;
    std::string placeholder_;
    bool focused_ = false;
};

struct TreeEntry {
    std::string label;
    std::uint16_t depth = 0;
    bool branch = false;
    bool expanded = true;
    Style style{};
};

/// Flat preorder tree; selection indexes visible rows. Collapse is owned by the caller.
class Tree {
public:
    explicit Tree(const std::vector<TreeEntry>& entries) : entries_(entries) {}
    Tree& style(Style value) { style_ = value; return *this; }
    Tree& highlight_style(Style value) { highlight_ = value; return *this; }
    std::vector<std::size_t> visible() const {
        std::vector<std::size_t> result;
        unsigned hidden_below = std::numeric_limits<unsigned>::max();
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const auto& entry = entries_[i];
            if (entry.depth > hidden_below) continue;
            hidden_below = std::numeric_limits<unsigned>::max();
            result.push_back(i);
            if (entry.branch && !entry.expanded) hidden_below = entry.depth;
        }
        return result;
    }
    void render(Frame& frame, Rect area, ListState& state) const {
        std::vector<ListItem> items;
        for (auto index : visible()) {
            const auto& e = entries_[index];
            std::string prefix(std::min<unsigned>(e.depth * 2, area.width), ' ');
            prefix += e.branch ? (e.expanded ? "▾ " : "▸ ") : "· ";
            items.emplace_back(Text(Line(Span(prefix + e.label, e.style))));
        }
        List(std::move(items)).style(style_).highlight_style(highlight_).highlight_symbol(" ").render(frame, area, state);
    }
private:
    const std::vector<TreeEntry>& entries_;
    Style style_, highlight_;
};

/// Editable UTF-8 document state. Column is a byte offset; scrolling uses terminal cells.
/// History stores changed lines only, with up to 256 grouped edits per document.
struct EditorState {
    std::size_t selected = 0, offset = 0, column = 0, horizontal = 0;
    std::size_t viewport_height = 10;
    std::optional<std::size_t> preferred_column{};
    struct Cursor {
        std::size_t row = 0, byte = 0;
        friend auto operator<=>(const Cursor&,const Cursor&)=default;
    };
    std::optional<Cursor> anchor{};
    bool has_selection() const { return anchor && *anchor != Cursor{selected,column}; }
    std::pair<Cursor,Cursor> selection() const {
        Cursor caret{selected,column};return anchor&&*anchor<caret?std::pair{*anchor,caret}:std::pair{caret,anchor.value_or(caret)};
    }
    void clear_selection(){anchor.reset();}
    void select_all(Text&text){normalize(text);anchor=Cursor{0,0};selected=text.lines.size()-1;column=content(text.lines.back()).size();grouping=false;}
    std::string selected_text(const Text&text)const{
        if(!has_selection()||text.lines.empty())return {};
        auto[first,last]=selection();std::string value;
        for(auto row=first.row;row<=last.row&&row<text.lines.size();++row){
            auto line=content(text.lines[row]);auto start=row==first.row?std::min(first.byte,line.size()):0;
            auto end=row==last.row?std::min(last.byte,line.size()):line.size();
            if(end>=start)value+=line.substr(start,end-start);
            if(row<last.row)value+='\n';
        }return value;
    }
    struct Edit {
        std::size_t row = 0;
        std::vector<Line> before{}, after{};
        Cursor from{}, to{};
        std::size_t old_revision = 0, new_revision = 0;
        bool typing = false;
    };
    std::vector<Edit> undo_stack{}, redo_stack{};
    std::size_t revision = 0, next_revision = 1;
    bool grouping = false;

    static std::string content(const Line& line) {
        std::string result;
        for (const auto& span : line.spans) result += span.content;
        return result;
    }
    static std::size_t previous(std::string_view text, std::size_t byte) {
        if (byte) --byte;
        while (byte && (static_cast<unsigned char>(text[byte]) & 0xC0) == 0x80) --byte;
        return byte;
    }
    static std::size_t width(std::string_view text) {
        std::size_t cells = 0;
        while (!text.empty()) {
            auto cp = detail::decode_utf8(text); cells += cp.value == U'\t' ? 4 - cells % 4 : detail::codepoint_width(cp.value);
            text.remove_prefix(cp.bytes);
        }
        return cells;
    }
    static std::size_t byte_at(std::string_view text, std::size_t cells) {
        std::size_t byte = 0, col = 0;
        while (byte < text.size()) {
            auto cp = detail::decode_utf8(text.substr(byte));
            auto w = cp.value == U'\t' ? 4 - col % 4 : detail::codepoint_width(cp.value);
            if (col + w > cells) break;
            col += w; byte += cp.bytes;
        }
        return byte;
    }
    void normalize(Text& text) {
        if (text.lines.empty()) text.lines.emplace_back();
        selected = std::min(selected, text.lines.size() - 1);
        if(anchor){anchor->row=std::min(anchor->row,text.lines.size()-1);auto anchored=content(text.lines[anchor->row]);anchor->byte=std::min(anchor->byte,anchored.size());while(anchor->byte<anchored.size()&&anchor->byte&&(static_cast<unsigned char>(anchored[anchor->byte])&0xC0)==0x80)--anchor->byte;}
        auto value = content(text.lines[selected]);
        column = std::min(column, value.size());
        while (column < value.size() && column && (static_cast<unsigned char>(value[column]) & 0xC0) == 0x80) --column;
    }
    bool modified() const { return revision != 0; }
    std::size_t display_column(const Text& text) const {
        if (text.lines.empty()) return 0;
        auto value = content(text.lines[std::min(selected, text.lines.size() - 1)]);
        return width(std::string_view(value).substr(0, std::min(column, value.size())));
    }
    // Styled slices preserve spans around insertions and across split/join operations.
    static Line slice(const Line& line, std::size_t start, std::size_t count = std::string::npos) {
        Line result; result.style = line.style;
        for (const auto& span : line.spans) {
            if (start >= span.content.size()) { start -= span.content.size(); continue; }
            const auto take = std::min(count, span.content.size() - start);
            if (take) result.spans.emplace_back(span.content.substr(start, take), span.style);
            if (count != std::string::npos) count -= take;
            start = 0;
            if (!count) break;
        }
        return result;
    }
    static void append(Line& to, const Line& from) {
        for (auto span : from.spans) {
            span.style = from.style.patch(span.style);
            if (!to.spans.empty() && to.spans.back().style == span.style) to.spans.back().content += span.content;
            else to.spans.push_back(std::move(span));
        }
    }
    static void replace(Text& text, std::size_t row, std::size_t count, const std::vector<Line>& lines) {
        if(count==lines.size()){for(std::size_t i=0;i<count;++i)text.lines[row+i]=lines[i];return;}
        auto at = text.lines.erase(text.lines.begin() + row, text.lines.begin() + row + count);
        text.lines.insert(at, lines.begin(), lines.end());
    }
    void commit(Text& text, std::size_t row, std::size_t count, std::vector<Line> after, Cursor to, bool typing = false) {
        Edit edit;
        edit.row = row; edit.before.assign(text.lines.begin() + row, text.lines.begin() + row + count);
        edit.after = std::move(after); edit.from = {selected, column}; edit.to = to;
        edit.old_revision = revision; edit.new_revision = next_revision++; edit.typing = typing;
        replace(text, row, count, edit.after);
        const bool merge = grouping && typing && redo_stack.empty() && !undo_stack.empty() &&
            undo_stack.back().typing && undo_stack.back().row == row &&
            undo_stack.back().to.row == edit.from.row && undo_stack.back().to.byte == edit.from.byte;
        if (merge) {
            undo_stack.back().after = edit.after; undo_stack.back().to = to;
            undo_stack.back().new_revision = edit.new_revision;
        } else {
            if (undo_stack.size() == 256) undo_stack.erase(undo_stack.begin());
            undo_stack.push_back(edit);
        }
        redo_stack.clear(); revision = edit.new_revision; selected = to.row; column = to.byte;
        preferred_column.reset(); grouping = typing; anchor.reset();
    }
    bool history(Text& text, bool redo) {
        auto& source = redo ? redo_stack : undo_stack;
        auto& target = redo ? undo_stack : redo_stack;
        grouping = false; preferred_column.reset();anchor.reset();
        if (source.empty()) return false;
        auto edit = std::move(source.back()); source.pop_back();
        replace(text, edit.row, redo ? edit.before.size() : edit.after.size(), redo ? edit.after : edit.before);
        auto cursor = redo ? edit.to : edit.from;
        selected = cursor.row; column = cursor.byte; revision = redo ? edit.new_revision : edit.old_revision;
        target.push_back(std::move(edit)); return true;
    }
    /// Insert/replace a selection or paste as one undoable edit.
    void insert_text(Text& text, std::string_view value) {
        normalize(text);
        if(value.empty()&&!has_selection())return;
        auto[first,last]=selection();
        std::vector<Line> lines;
        auto line=slice(text.lines[first.row],0,first.byte);
        auto suffix=slice(text.lines[last.row],last.byte);
        std::size_t end_column=first.byte;
        while(true){
            auto end=value.find('\n');auto piece=value.substr(0,end);
            append(line,Line(std::string(piece)));end_column+=piece.size();lines.push_back(std::move(line));
            if(end==value.npos)break;
            value.remove_prefix(end+1);line=Line{};end_column=0;
        }
        append(lines.back(),suffix);auto last_row=first.row+lines.size()-1;
        commit(text,first.row,last.row-first.row+1,std::move(lines),{last_row,end_column});
    }
    static bool word_char(unsigned char c){return std::isalnum(c)||c=='_'||c>=128;}
    void word_move(const Text&text,bool forward){
        auto value=content(text.lines[selected]);
        if(forward){
            if(column>=value.size()){if(selected+1<text.lines.size()){++selected;column=0;}return;}
            bool category=word_char(static_cast<unsigned char>(value[column]));
            while(column<value.size()&&!std::isspace(static_cast<unsigned char>(value[column]))&&word_char(static_cast<unsigned char>(value[column]))==category)column+=detail::decode_utf8(std::string_view(value).substr(column)).bytes;
            while(column<value.size()&&std::isspace(static_cast<unsigned char>(value[column])))++column;
            if(column==value.size()&&selected+1<text.lines.size()){++selected;column=0;}
        }else{
            if(!column){if(selected){--selected;column=content(text.lines[selected]).size();}return;}
            column=previous(value,column);
            while(column&&std::isspace(static_cast<unsigned char>(value[column])))column=previous(value,column);
            bool category=word_char(static_cast<unsigned char>(value[column]));
            while(column){auto before=previous(value,column);if(std::isspace(static_cast<unsigned char>(value[before]))||word_char(static_cast<unsigned char>(value[before]))!=category)break;column=before;}
        }
        preferred_column.reset();grouping=false;
    }
    bool handle(Text& text, const event::KeyEvent& key) {
        using event::KeyCode;
        normalize(text);
        const bool navigation=key.code==KeyCode::Left||key.code==KeyCode::Right||key.code==KeyCode::Up||key.code==KeyCode::Down||key.code==KeyCode::Home||key.code==KeyCode::End||key.code==KeyCode::PageUp||key.code==KeyCode::PageDown;
        if(navigation){
            if(key.shift&&!anchor)anchor=Cursor{selected,column};
            if(!key.shift){
                if(has_selection()&&!key.ctrl&&(key.code==KeyCode::Left||key.code==KeyCode::Right)){
                    auto[first,last]=selection();auto target=key.code==KeyCode::Left?first:last;
                    selected=target.row;column=target.byte;anchor.reset();grouping=false;return true;
                }
                anchor.reset();
            }
        }
        if(key.ctrl&&(key.code==KeyCode::Left||key.code==KeyCode::Right)){word_move(text,key.code==KeyCode::Right);return true;}
        if(key.ctrl&&(key.code==KeyCode::Home||key.code==KeyCode::End)){
            selected=key.code==KeyCode::Home?0:text.lines.size()-1;column=key.code==KeyCode::Home?0:content(text.lines[selected]).size();grouping=false;return true;
        }
        if(key.ctrl&&(key.code==KeyCode::Backspace||key.code==KeyCode::Delete)){
            if(!has_selection()){anchor=Cursor{selected,column};word_move(text,key.code==KeyCode::Delete);}
            insert_text(text,"");return true;
        }
        if(has_selection()&&!key.ctrl&&!key.alt){
            if(key.code==KeyCode::Backspace||key.code==KeyCode::Delete){insert_text(text,"");return true;}
            if(key.code==KeyCode::Enter){insert_text(text,"\n");return true;}
            if(key.code==KeyCode::Tab){insert_text(text,"    ");return true;}
            if(key.code==KeyCode::Char){InputState input;if(input.handle(key)){insert_text(text,input.value);return true;}}
        }
        if (key.code == KeyCode::Char && key.ctrl) {
            if (key.ch == U'a') {select_all(text);return true;}
            if (key.ch == U'z') { history(text, key.shift); return true; }
            if (key.ch == U'y') { history(text, true); return true; }
            return false;
        }
        if (key.alt) return false;
        auto value = content(text.lines[selected]);
        if (key.code == KeyCode::Up || key.code == KeyCode::Down || key.code == KeyCode::PageUp || key.code == KeyCode::PageDown) {
            if (!preferred_column) preferred_column = width(std::string_view(value).substr(0, column));
            const auto step = key.code == KeyCode::PageUp || key.code == KeyCode::PageDown ? std::max<std::size_t>(1, viewport_height - std::min<std::size_t>(1, viewport_height)) : 1;
            const bool down = key.code == KeyCode::Down || key.code == KeyCode::PageDown;
            selected = down ? selected + std::min(step, text.lines.size() - 1 - selected) : selected - std::min(step, selected);
            column = byte_at(content(text.lines[selected]), *preferred_column);
            grouping = false; return true;
        }
        preferred_column.reset();
        if (key.code == KeyCode::Left || key.code == KeyCode::Right || key.code == KeyCode::Home || key.code == KeyCode::End) {
            grouping = false;
            if (key.code == KeyCode::Home) column = 0;
            else if (key.code == KeyCode::End) column = value.size();
            else if (key.code == KeyCode::Left) {
                if (column) column = previous(value, column);
                else if (selected) { --selected; column = content(text.lines[selected]).size(); }
            } else {
                if (column < value.size()) column += detail::decode_utf8(std::string_view(value).substr(column)).bytes;
                else if (selected + 1 < text.lines.size()) { ++selected; column = 0; }
            }
            return true;
        }
        const auto row = selected;
        const auto& original = text.lines[row];
        if (key.code == KeyCode::Enter) {
            commit(text, row, 1, {slice(original, 0, column), slice(original, column)}, {row + 1, 0});
            return true;
        }
        if (key.code == KeyCode::Backspace) {
            if (column) {
                auto start = previous(value, column);
                auto line = slice(original, 0, start); append(line, slice(original, column));
                commit(text, row, 1, {std::move(line)}, {row, start});
            } else if (row) {
                auto line = text.lines[row - 1]; auto join = content(line).size(); append(line, original);
                commit(text, row - 1, 2, {std::move(line)}, {row - 1, join});
            }
            return true;
        }
        if (key.code == KeyCode::Delete) {
            if (column < value.size()) {
                auto line = slice(original, 0, column);
                append(line, slice(original, column + detail::decode_utf8(std::string_view(value).substr(column)).bytes));
                commit(text, row, 1, {std::move(line)}, {row, column});
            } else if (row + 1 < text.lines.size()) {
                auto line = original; append(line, text.lines[row + 1]);
                commit(text, row, 2, {std::move(line)}, {row, column});
            }
            return true;
        }
        InputState input;
        std::string inserted;
        if (key.code == KeyCode::Tab) inserted = std::string(4 - display_column(text) % 4, ' ');
        else if (input.handle(key)) inserted = input.value;
        if (inserted.empty()) return false;
        auto line = slice(original, 0, column);
        auto insertion_style = original.style;
        if (!line.spans.empty()) insertion_style = insertion_style.patch(line.spans.back().style);
        append(line, Line(Span(inserted, insertion_style)));
        append(line, slice(original, column));
        commit(text, row, 1, {std::move(line)}, {row, column + inserted.size()}, key.code == KeyCode::Char);
        return true;
    }
};


/// Styled document surface with line numbers, caret and two-axis scrolling.
/// Route keys to EditorState::handle(document, key) to edit the caller-owned Text.
class CodeView {
public:
    explicit CodeView(const Text& document) : document_(document) {}
    CodeView& focused(bool value) { focused_ = value; return *this; }
    CodeView& style(Style value) { style_ = value; return *this; }
    CodeView& gutter_style(Style value) { gutter_ = value; return *this; }
    CodeView& highlight_style(Style value) { highlight_ = value; return *this; }
    void render(Frame& frame, Rect area, EditorState& state) const {
        if (area.is_empty() || document_.lines.empty()) return;
        state.viewport_height = area.height;
        state.selected = std::min(state.selected, document_.lines.size() - 1);
        if (state.selected < state.offset) state.offset = state.selected;
        if (state.selected >= state.offset + area.height) state.offset = state.selected - area.height + 1;
        frame.buffer().set_style(area, style_);
        const auto gutter = static_cast<std::uint16_t>(std::to_string(document_.lines.size()).size() + 3);
        if (area.width > gutter) {
            const auto width = static_cast<std::size_t>(area.width - gutter);
            const auto caret = state.display_column(document_);
            if (caret < state.horizontal) state.horizontal = caret;
            if (caret >= state.horizontal + width) state.horizontal = caret - width + 1;
        }
        for (std::size_t row = 0; row < area.height && row + state.offset < document_.lines.size(); ++row) {
            const auto index = row + state.offset;
            const auto y = static_cast<std::uint16_t>(area.y + row);
            const auto base = index == state.selected ? style_.patch(highlight_) : style_;
            frame.buffer().set_style(Rect(area.x, y, area.width, 1), base);
            auto number = std::to_string(index + 1);
            number.insert(0, gutter - 2 - number.size(), ' ');
            frame.buffer().set_string(area.x, y, number + (index == state.selected ? " ▎" : "  "), base.patch(gutter_), area.width);
            if (area.width > gutter) {
                const auto& line = document_.lines[index];
                const bool has_tabs = std::any_of(line.spans.begin(), line.spans.end(), [](const auto& span) { return span.content.find('\t') != std::string::npos; });
                if (state.horizontal == 0 && !has_tabs) {
                    auto visible = line;
                    visible.style = base.patch(line.style);
                    frame.buffer().set_line(area.x + gutter, y, visible, area.width - gutter);
                    continue;
                }
                std::size_t cell = 0;
                for (const auto& span : line.spans) {
                    std::string_view rest = span.content;
                    const auto style = base.patch(line.style).patch(span.style);
                    while (!rest.empty()) {
                        const auto cp = detail::decode_utf8(rest);
                        const auto w = cp.value == U'\t' ? 4 - cell % 4 : detail::codepoint_width(cp.value);
                        if (cp.value == U'\t') {
                            for (std::size_t pad = 0; pad < w; ++pad)
                                if (cell + pad >= state.horizontal && cell + pad < state.horizontal + area.width - gutter)
                                    frame.buffer().set_string(area.x + gutter + cell + pad - state.horizontal, y, " ", style, 1);
                            cell += w; rest.remove_prefix(cp.bytes); continue;
                        }
                        if (cell >= state.horizontal && cell + w <= state.horizontal + area.width - gutter) {
                            const auto x = static_cast<std::uint16_t>(area.x + gutter + cell - state.horizontal);
                            if (w) frame.buffer().set_string(x, y, rest.substr(0, cp.bytes), style, w);
                            else if (cell > state.horizontal && cp.value >= 0x20 && cp.value != 0x7F) {
                                auto previous = static_cast<std::uint16_t>(x - 1);
                                while (previous > area.x + gutter && frame.buffer().cell(previous, y).symbol.empty()) --previous;
                                frame.buffer().cell(previous, y).symbol.append(rest.substr(0, cp.bytes));
                            }
                        }
                        cell += w; rest.remove_prefix(cp.bytes);
                        if (cell > state.horizontal + area.width - gutter) break;
                    }
                    if (cell > state.horizontal + area.width - gutter) break;
                }
            }
        }
        if (focused_ && area.width > gutter) {
            const auto caret = state.display_column(document_);
            frame.set_cursor_position({static_cast<std::uint16_t>(area.x + gutter + caret - state.horizontal),
                                       static_cast<std::uint16_t>(area.y + state.selected - state.offset)});
        }
    }
private:
    const Text& document_;
    Style style_, gutter_, highlight_;
    bool focused_ = false;
};

class Sparkline {
public:
    explicit Sparkline(const std::vector<double>& values) : values_(values) {}
    Sparkline& style(Style value) { style_ = value; return *this; }
    void render(Frame& frame, Rect area) const {
        static constexpr const char* bars[] = {"▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
        if (area.is_empty()) return;
        const auto count = std::min<std::size_t>(area.width, values_.size());
        double peak = 1;
        for (auto v : values_) if (std::isfinite(v)) peak = std::max(peak, v);
        for (std::size_t i = 0; i < count; ++i) {
            auto v = values_[values_.size() - count + i];
            auto level = std::isfinite(v) ? static_cast<int>(std::clamp(v / peak, 0.0, 1.0) * 7) : 0;
            frame.buffer().set_string(area.x + i, area.y, bars[level], style_, 1);
        }
    }
private:
    const std::vector<double>& values_;
    Style style_;
};

} // namespace cpptui

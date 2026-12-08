// Immediate-mode terminal: the Frame handed to the draw closure and the
// double-buffered Terminal that drives it.
#pragma once

#include <optional>
#include <utility>

#include "backend.hpp"
#include "buffer.hpp"
#include "layout.hpp"

namespace cpptui {

class Frame;

/// A type that can be drawn into the frame, like ratatui's `Widget`.
template <typename T>
concept Widget = requires(const T& widget, Frame& frame, const Rect& area) {
    widget.render(frame, area);
};

/// A type that additionally needs external state, e.g. a selected list row.
template <typename T, typename S>
concept StatefulWidget = requires(const T& widget, Frame& frame, const Rect& area, S& state) {
    widget.render(frame, area, state);
};

/// The drawing surface passed to `Terminal::draw`.
class Frame {
public:
    Frame(Buffer& buffer, Rect area) : buffer_(buffer), area_(area) {}

    /// The whole area available to this frame.
    Rect area() const { return area_; }

    Buffer& buffer() { return buffer_; }
    const Buffer& buffer() const { return buffer_; }

    /// Ask the terminal to place the hardware cursor at `position` after the
    /// frame has been painted (useful for text inputs).
    void set_cursor_position(Position position) { cursor_ = position; }

    const std::optional<Position>& cursor() const { return cursor_; }

    template <typename W>
        requires Widget<W>
    void render_widget(W widget, Rect area) {
        widget.render(*this, area);
    }

    template <typename W, typename S>
        requires StatefulWidget<W, S>
    void render_stateful_widget(W widget, Rect area, S& state) {
        widget.render(*this, area, state);
    }

private:
    Buffer& buffer_;
    Rect area_;
    std::optional<Position> cursor_;
};

/// Owns the backend and the two buffers needed for incremental repaints.
///
/// ```cpp
/// cpptui::Terminal terminal;
/// terminal.draw([&](cpptui::Frame& frame) {
///     frame.render_widget(my_widget, frame.area());
/// });
/// ```
class Terminal {
public:
    Terminal() {
        const Size size = backend_.size();
        viewport_ = Rect::from_size(size.width, size.height);
        current_ = Buffer(viewport_);
        previous_ = Buffer(viewport_);
    }

    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    Rect viewport() const { return viewport_; }

    template <typename F>
    void draw(F&& render) {
        sync_size();
        current_.reset();

        Frame frame(current_, viewport_);
        render(frame);

        if (dirty_) {
            backend_.clear();
            backend_.draw(current_, Buffer(viewport_));
            dirty_ = false;
        } else {
            backend_.draw(current_, previous_);
        }

        if (frame.cursor())
            backend_.set_cursor(*frame.cursor());
        else
            backend_.hide_cursor();

        std::swap(previous_, current_);
    }

    void clear() {
        backend_.clear();
        current_.reset();
        previous_ = current_;
        dirty_ = true;
    }

private:
    void sync_size() {
        const Size size = backend_.size();
        const Rect next = Rect::from_size(size.width, size.height);
        if (!(next == viewport_)) {
            viewport_ = next;
            current_ = Buffer(viewport_);
            previous_ = Buffer(viewport_);
            dirty_ = true;
        }
    }

    AnsiBackend backend_;
    Buffer current_;
    Buffer previous_;
    Rect viewport_;
    bool dirty_ = true;
};

} // namespace cpptui

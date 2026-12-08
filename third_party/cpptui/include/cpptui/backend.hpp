// POSIX terminal backend: raw mode, alternate screen, diff rendering and
// keyboard event polling.
#pragma once

#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

#include "buffer.hpp"

namespace cpptui {

struct Size {
    std::uint16_t width = 80;
    std::uint16_t height = 24;

    friend constexpr bool operator==(const Size&, const Size&) = default;
};

namespace detail {

inline void write_all(std::string_view bytes) {
    while (!bytes.empty()) {
        const ssize_t written = ::write(STDOUT_FILENO, bytes.data(), bytes.size());
        if (written < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (written == 0) break;
        bytes.remove_prefix(static_cast<std::size_t>(written));
    }
}

} // namespace detail

/// Owns the terminal: switches to the alternate screen and raw mode on
/// construction, restores the previous state on destruction.
class AnsiBackend {
public:
    AnsiBackend() { enable(); }
    ~AnsiBackend() { disable(); }

    AnsiBackend(const AnsiBackend&) = delete;
    AnsiBackend& operator=(const AnsiBackend&) = delete;

    Size size() const {
        winsize ws{};
        if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0)
            return Size{ws.ws_col, ws.ws_row};
        if (const char* cols = std::getenv("COLUMNS")) {
            if (const char* rows = std::getenv("LINES")) {
                const int c = std::atoi(cols);
                const int r = std::atoi(rows);
                if (c > 0 && r > 0) return Size{static_cast<std::uint16_t>(c), static_cast<std::uint16_t>(r)};
            }
        }
        return Size{};
    }

    /// Update the screen. When the two buffers have different dimensions the
    /// screen is cleared and repainted from scratch.
    void draw(const Buffer& current, const Buffer& previous) {
        std::string out;
        const bool same_size = current.area().width == previous.area().width &&
                               current.area().height == previous.area().height &&
                               current.area().x == previous.area().x &&
                               current.area().y == previous.area().y;
        if (same_size) {
            out = current.diff(previous);
        } else {
            out = "\x1b[0m\x1b[2J";
            out += current.diff(Buffer(current.area()));
        }
        if (!out.empty()) {
            out += "\x1b[0m";
            detail::write_all(out);
        }
    }

    void clear() {
        detail::write_all("\x1b[0m\x1b[2J\x1b[H");
        cursor_visible_ = false;
    }

    void set_cursor(Position position) {
        if (!cursor_visible_) {
            detail::write_all("\x1b[?25h");
            cursor_visible_ = true;
        }
        std::string out = "\x1b[" + std::to_string(position.y + 1) + ";" +
                          std::to_string(position.x + 1) + "H";
        detail::write_all(out);
    }

    void hide_cursor() {
        if (cursor_visible_) {
            detail::write_all("\x1b[?25l");
            cursor_visible_ = false;
        }
    }

private:
    void enable() {
        if (::isatty(STDIN_FILENO)) {
            if (::tcgetattr(STDIN_FILENO, &original_) == 0) {
                termios raw = original_;
                raw.c_lflag &= static_cast<tcflag_t>(~(ECHO | ICANON | IEXTEN | ISIG));
                raw.c_iflag &= static_cast<tcflag_t>(~(BRKINT | ICRNL | INPCK | ISTRIP | IXON));
                raw.c_cflag |= static_cast<tcflag_t>(CS8);
                raw.c_oflag &= static_cast<tcflag_t>(~(OPOST));
                raw.c_cc[VMIN] = 0;
                raw.c_cc[VTIME] = 0;
                if (::tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) raw_enabled_ = true;
            }
        }
        if (::isatty(STDOUT_FILENO)) {
            detail::write_all("\x1b[?1049h\x1b[?2004h\x1b[?1000h\x1b[?1002h\x1b[?1006h\x1b[>1u\x1b[?25l\x1b[0m\x1b[2J\x1b[H");
            alternate_screen_ = true;
        }
        cursor_visible_ = false;
    }

    void disable() {
        detail::write_all("\x1b[0m\x1b[?25h");
        if (alternate_screen_) detail::write_all("\x1b[<u\x1b[?1006l\x1b[?1002l\x1b[?1000l\x1b[?2004l\x1b[0 q\x1b[?1049l");
        if (raw_enabled_) ::tcsetattr(STDIN_FILENO, TCSAFLUSH, &original_);
    }

    termios original_{};
    bool raw_enabled_ = false;
    bool alternate_screen_ = false;
    bool cursor_visible_ = false;
};

/// Keyboard input. Events are parsed lazily from a small pending byte buffer so
/// that escape sequences split across reads still work.
namespace event {

enum class KeyCode {
    Char,
    Enter,
    Tab,
    BackTab,
    Esc,
    Backspace,
    Delete,
    Insert,
    Left,
    Right,
    Up,
    Down,
    Home,
    End,
    PageUp,
    PageDown,
    F1,F2,F3,F4,F5,F6,F7,F8,F9,F10,F11,F12,
};

struct KeyEvent {
    KeyCode code = KeyCode::Char;
    char32_t ch = 0;
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
};

struct MouseEvent {
    enum class Kind { Press,Release,Move,Scroll } kind=Kind::Press;
    enum class Button { Left,Middle,Right,None } button=Button::None;
    std::uint16_t x=0,y=0;
    int scroll_x=0,scroll_y=0;
    bool shift=false,alt=false,ctrl=false;
};
struct Event {
    enum class Type { Key, Resize, Paste, Mouse } type = Type::Key;
    std::string text;
    KeyEvent key;
    MouseEvent mouse;
    std::uint16_t width = 0;
    std::uint16_t height = 0;
};

namespace detail {

enum class ParseResult { Complete, Incomplete, Invalid };

inline std::string& buffer() {
    static std::string bytes;
    return bytes;
}

inline bool& eof() {
    static bool reached = false;
    return reached;
}

inline std::optional<Event>& pending() {
    static std::optional<Event> event;
    return event;
}

inline std::optional<std::chrono::steady_clock::time_point>& escape_since(){static std::optional<std::chrono::steady_clock::time_point> value;return value;}
inline bool fill(int timeout_ms) {
    if (eof()) return false;
    pollfd pfd{STDIN_FILENO, POLLIN, 0};
    const int ready = ::poll(&pfd, 1, timeout_ms);
    if (ready <= 0) return false;
    char chunk[64];
    const ssize_t n = ::read(STDIN_FILENO, chunk, sizeof chunk);
    if (n < 0) return false;
    if (n == 0) {
        eof() = true;
        return false;
    }
    if(buffer().empty()){if(static_cast<unsigned char>(chunk[0])==0x1b)escape_since()=std::chrono::steady_clock::now();else escape_since().reset();}
    buffer().append(chunk, static_cast<std::size_t>(n));
    return true;
}

/// Parse one event off the front of `bytes`, removing its bytes when
/// successful. Returns Incomplete when more bytes are needed.
inline ParseResult parse(std::string& bytes, Event& ev) {
    if (bytes.empty()) return ParseResult::Incomplete;
    ev = Event{};
    ev.type = Event::Type::Key;
    auto key = KeyEvent{};
    key.code = KeyCode::Char;

    const auto byte = static_cast<unsigned char>(bytes[0]);

    if (byte == 0x1b) {
        if (bytes.starts_with("\x1b[200~")) {
            auto end = bytes.find("\x1b[201~", 6);
            if (end == std::string::npos) return ParseResult::Incomplete;
            ev.type = Event::Type::Paste; ev.text = bytes.substr(6, end-6);
            bytes.erase(0, end+6); return ParseResult::Complete;
        }
        if (bytes.size() == 1) return ParseResult::Incomplete;
        if (bytes[1] == '[' || bytes[1] == 'O') {
            std::size_t end = 2;
            while (end < bytes.size() &&
                   !(static_cast<unsigned char>(bytes[end]) >= 0x40 &&
                     static_cast<unsigned char>(bytes[end]) <= 0x7e))
                ++end;
            if (end >= bytes.size()) return ParseResult::Incomplete;

            const std::string params = bytes.substr(2, end - 2);
            const char final = bytes[end];
            if(params.starts_with('<')&&(final=='M'||final=='m')){
                auto a=params.find(';'),b=a==params.npos?params.npos:params.find(';',a+1);
                bytes.erase(0,end+1);
                if(a==params.npos||b==params.npos)return ParseResult::Invalid;
                int button=std::atoi(params.c_str()+1),x=std::atoi(params.c_str()+a+1),y=std::atoi(params.c_str()+b+1);
                if(x<1||y<1||x>65535||y>65535)return ParseResult::Invalid;
                ev.type=Event::Type::Mouse;ev.mouse.x=x-1;ev.mouse.y=y-1;
                ev.mouse.shift=button&4;ev.mouse.alt=button&8;ev.mouse.ctrl=button&16;
                ev.mouse.button=(button&3)==0?MouseEvent::Button::Left:(button&3)==1?MouseEvent::Button::Middle:(button&3)==2?MouseEvent::Button::Right:MouseEvent::Button::None;
                if(button&64){ev.mouse.kind=MouseEvent::Kind::Scroll;if((button&3)<2)ev.mouse.scroll_y=(button&1)?1:-1;else ev.mouse.scroll_x=(button&1)?1:-1;}
                else ev.mouse.kind=final=='m'||(button&3)==3?MouseEvent::Kind::Release:(button&32)?MouseEvent::Kind::Move:MouseEvent::Kind::Press;
                return ParseResult::Complete;
            }
            bool recognized = true;
            const auto separator = params.find(';');
            if (separator != std::string::npos) {
                const int modifiers = std::max(1, std::atoi(params.c_str()+separator+1))-1;
                key.shift = modifiers & 1; key.alt = modifiers & 2; key.ctrl = modifiers & 4;
            }
            switch (final) {
            case 'A': key.code = KeyCode::Up; break;
            case 'B': key.code = KeyCode::Down; break;
            case 'C': key.code = KeyCode::Right; break;
            case 'D': key.code = KeyCode::Left; break;
            case 'H': key.code = KeyCode::Home; break;
            case 'F': key.code = KeyCode::End; break;
            case 'Z': key.code = KeyCode::BackTab; break;
            case 'P': key.code=KeyCode::F1;break;
            case 'Q': key.code=KeyCode::F2;break;
            case 'R': key.code=KeyCode::F3;break;
            case 'S': key.code=KeyCode::F4;break;
            case 'u': {
                const int code = std::atoi(params.c_str());
                if(code>=57364&&code<=57375)key.code=static_cast<KeyCode>(static_cast<int>(KeyCode::F1)+code-57364);
                else if(code>=57344&&code<=57357){
                    static constexpr KeyCode functional[]={KeyCode::Esc,KeyCode::Enter,KeyCode::Tab,KeyCode::Backspace,KeyCode::Insert,KeyCode::Delete,KeyCode::Left,KeyCode::Right,KeyCode::Up,KeyCode::Down,KeyCode::PageUp,KeyCode::PageDown,KeyCode::Home,KeyCode::End};
                    key.code=functional[code-57344];
                }
                else if (code == 13) key.code = KeyCode::Enter;
                else if (code == 9) key.code = key.shift ? KeyCode::BackTab : KeyCode::Tab;
                else if (code == 27) key.code = KeyCode::Esc;
                else if (code == 127) key.code = KeyCode::Backspace;
                else if (code >= 32 && code <= 0x10FFFF) { key.code = KeyCode::Char; key.ch = code; }
                else recognized = false;
                break;
            }
            case '~': {
                const int number = std::atoi(params.c_str());
                if(number==27&&separator!=params.npos){
                    auto second=params.find(';',separator+1);
                    if(second==params.npos){recognized=false;break;}
                    int code=std::atoi(params.c_str()+second+1);
                    if(code==13)key.code=KeyCode::Enter;else if(code==9)key.code=key.shift?KeyCode::BackTab:KeyCode::Tab;else if(code==127)key.code=KeyCode::Backspace;else{key.code=KeyCode::Char;key.ch=code;}
                    break;
                }
                switch (number) {
                case 1: case 7: key.code = KeyCode::Home; break;
                case 2: key.code = KeyCode::Insert; break;
                case 3: key.code = KeyCode::Delete; break;
                case 4: case 8: key.code = KeyCode::End; break;
                case 5: key.code = KeyCode::PageUp; break;
                case 6: key.code = KeyCode::PageDown; break;
                case 11:key.code=KeyCode::F1;break;case 12:key.code=KeyCode::F2;break;
                case 13:key.code=KeyCode::F3;break;case 14:key.code=KeyCode::F4;break;case 15:key.code=KeyCode::F5;break;
                case 17:key.code=KeyCode::F6;break;case 18:key.code=KeyCode::F7;break;case 19:key.code=KeyCode::F8;break;
                case 20:key.code=KeyCode::F9;break;case 21:key.code=KeyCode::F10;break;case 23:key.code=KeyCode::F11;break;case 24:key.code=KeyCode::F12;break;
                default: recognized = false; break;
                }
                break;
            }
            default: recognized = false; break;
            }
            bytes.erase(0, end + 1);
            if(final=='u'&&separator!=params.npos){auto event_type=params.find(':',separator+1);if(event_type!=params.npos&&std::atoi(params.c_str()+event_type+1)==3)return ParseResult::Invalid;}
            if(key.ctrl&&key.ch>=U'A'&&key.ch<=U'Z')key.ch+=U'a'-U'A';
            if (!recognized) return ParseResult::Invalid;
            ev.key = key;
            return ParseResult::Complete;
        }

        // Alt + a printable code point. Retain partial UTF-8 across reads.
        const auto first = static_cast<unsigned char>(bytes[1]);
        const std::size_t needed = first >= 0xC2 && first <= 0xDF ? 2 :
            first >= 0xE0 && first <= 0xEF ? 3 : first >= 0xF0 && first <= 0xF4 ? 4 : 1;
        if (bytes.size() - 1 < needed) return ParseResult::Incomplete;
        const cpptui::detail::Codepoint cp =
            cpptui::detail::decode_utf8(std::string_view(bytes).substr(1));
        if (cp.bytes == 0 || cp.bytes + 1 > bytes.size()) return ParseResult::Incomplete;
        key.alt = true;
        if(cp.value>=1&&cp.value<=26){key.ctrl=true;key.ch=U'a'+cp.value-1;}
        else key.ch = cp.value;
        ev.key = key;
        bytes.erase(0, 1 + cp.bytes);
        return ParseResult::Complete;
    }

    if (byte == 0x0d || byte == 0x0a) {
        key.code = KeyCode::Enter;
        ev.key = key;
        bytes.erase(0, 1);
        return ParseResult::Complete;
    }
    if (byte == 0x09) {
        key.code = KeyCode::Tab;
        ev.key = key;
        bytes.erase(0, 1);
        return ParseResult::Complete;
    }
    if(byte==0){key.ch=' ';key.ctrl=true;ev.key=key;bytes.erase(0,1);return ParseResult::Complete;}
    if(byte==0x08){key.ch='h';key.ctrl=true;ev.key=key;bytes.erase(0,1);return ParseResult::Complete;}
    if(byte==0x1c){key.ch='\\';key.ctrl=true;ev.key=key;bytes.erase(0,1);return ParseResult::Complete;}
    if(byte==0x1d){key.ch=']';key.ctrl=true;ev.key=key;bytes.erase(0,1);return ParseResult::Complete;}
    if(byte==0x1f){key.ch='/';key.ctrl=true;ev.key=key;bytes.erase(0,1);return ParseResult::Complete;}
    if (byte == 0x7f) {
        key.code = KeyCode::Backspace;
        ev.key = key;
        bytes.erase(0, 1);
        return ParseResult::Complete;
    }
    if (byte > 0 && byte < 0x20) {
        key.code = KeyCode::Char;
        key.ch = static_cast<char32_t>('a' + byte - 1);
        key.ctrl = true;
        ev.key = key;
        bytes.erase(0, 1);
        return ParseResult::Complete;
    }

    const std::size_t needed = byte >= 0xC2 && byte <= 0xDF ? 2 :
        byte >= 0xE0 && byte <= 0xEF ? 3 : byte >= 0xF0 && byte <= 0xF4 ? 4 : 1;
    if (bytes.size() < needed) return ParseResult::Incomplete;
    const cpptui::detail::Codepoint cp = cpptui::detail::decode_utf8(bytes);
    if (cp.bytes == 0) return ParseResult::Incomplete;
    if (bytes.size() < cp.bytes) return ParseResult::Incomplete;
    key.code = KeyCode::Char;
    key.ch = cp.value;
    if (cp.value >= 'A' && cp.value <= 'Z') key.shift = true;
    ev.key = key;
    bytes.erase(0, cp.bytes);
    return ParseResult::Complete;
}

} // namespace detail

/// Returns true when an event is ready within `timeout_ms` (0 = poll). The
/// parsed event is kept for the following `read()`.
inline bool poll(int timeout_ms = 0) {
    using clock = std::chrono::steady_clock;
    if (detail::pending()) return true;
    const auto deadline = clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        Event ev;
        const detail::ParseResult result = detail::parse(detail::buffer(), ev);
        if (result == detail::ParseResult::Complete) {
            if(detail::buffer().empty()||static_cast<unsigned char>(detail::buffer()[0])!=0x1b)detail::escape_since().reset();
            else if(!detail::escape_since())detail::escape_since()=clock::now();
            detail::pending() = std::move(ev);
            return true;
        }
        if (result == detail::ParseResult::Invalid) continue;

        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                              deadline - clock::now())
                              .count();
        if (left < 0) {
            // A lone ESC becomes a real key once the timeout has elapsed.
            if (detail::buffer().size()==1 &&
                static_cast<unsigned char>(detail::buffer()[0]) == 0x1b &&
                (!detail::escape_since()||clock::now()-*detail::escape_since()>=std::chrono::milliseconds(10))) {
                detail::buffer().clear();
                Event esc;
                esc.type = Event::Type::Key;
                esc.key.code = KeyCode::Esc;
                detail::pending() = esc;
                return true;
            }
            return false;
        }
        const bool waiting_on_escape = detail::buffer().size()==1 && static_cast<unsigned char>(detail::buffer()[0]) == 0x1b;
        const int wait_ms = waiting_on_escape ? std::min<int>(10, static_cast<int>(left)) : static_cast<int>(left);
        if (!detail::fill(wait_ms)) {
            // poll(2) timing out is the normal path for a standalone Escape.
            // Preserve incomplete UTF-8, but resolve an incomplete escape sequence.
            if (detail::buffer().size()==1 &&
                static_cast<unsigned char>(detail::buffer()[0]) == 0x1b &&
                (!detail::escape_since()||clock::now()-*detail::escape_since()>=std::chrono::milliseconds(10))) {
                detail::buffer().clear();
                Event esc;
                esc.type = Event::Type::Key;
                esc.key.code = KeyCode::Esc;
                detail::pending() = esc;
                return true;
            }
            return false;
        }
    }
}

/// Read one event, blocking until one arrives (or the input stream ends).
inline Event read() {
    if (detail::pending()) {
        Event ev = std::move(*detail::pending());
        detail::pending().reset();
        return ev;
    }
    for (;;) {
        Event ev;
        const detail::ParseResult result = detail::parse(detail::buffer(), ev);
        if (result == detail::ParseResult::Complete) return ev;
        if (result == detail::ParseResult::Invalid) continue;

        // Incomplete: ESC may be a lone escape key. Give the rest of a
        // potential sequence a few milliseconds to arrive first.
        const bool waiting_on_escape =
            detail::buffer().size()==1 && static_cast<unsigned char>(detail::buffer()[0]) == 0x1b;
        const int timeout = detail::buffer().empty() ? -1 : 10;
        if (!detail::fill(timeout)) {
            if (waiting_on_escape || detail::eof()) {
                detail::buffer().clear();
                Event esc;
                esc.type = Event::Type::Key;
                esc.key.code = KeyCode::Esc;
                return esc;
            }
        }
    }
}

} // namespace event

} // namespace cpptui

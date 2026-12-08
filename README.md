# edt

Edit a workspace as a tree in your terminal. Select several files to edit them
in one scrollable pane, with a header and independent undo history for each file.
Markdown headings, inline markup, and fenced code are syntax-highlighted while
you type.

## Build and run

Use a C++20 compiler, CMake 3.20 or newer, and a Unicode terminal on a POSIX
system. The checkout includes the [dependency headers](third_party/README.md)
needed to build offline.

```sh
make                         # list targets
make build
make run FILE=notes/design.md
make install                 # installs edt in ~/.local/bin
```

Run `edt` from your terminal after installing. Use `make install PREFIX=/path`
to choose a different installation directory.

To use CMake directly:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/edt                 # current directory
./build/edt /path/to/tree
./build/edt notes/design.md
```

For development against separate checkouts, configure CMake with
`-DCPPTUI_DIR=../cpptui -DTREEPARSEPP_DIR=../treeparsepp`. To restore the
bundled defaults in an existing build, rerun configuration with
`-UCPPTUI_DIR -UTREEPARSEPP_DIR`.

## Controls

| In the tree | Action |
| --- | --- |
| Click or Enter | Open a file or toggle a folder |
| Up / Down, Left / Right | Move, collapse, or expand |
| Ctrl+click or Space | Add or remove a file from the continuous view |
| Shift+click or Shift+Up/Down | Select a range |
| Annotate or Ctrl+L | Open a Markdown annotation box over the file or folder |
| Drag onto a folder | Move the file or folder there, including its annotations |
| Right-click | Open, annotate, create here, rename or move, copy the path, or refresh |

Each folder lists its files and subfolders by modification time, newest first.
F5 refreshes the order after changes on disk.
Opening a PNG, PDF, or other binary file launches the system’s default viewer.
The edt workspace stays open, and binary files can still have annotations.

Use Ctrl+Shift+Left to focus the tree and Ctrl+Shift+Right to focus the editor.
Alt+Left/Right also works. F6 toggles focus, and the **Tree** and **Editor**
buttons in the status bar switch panes with the mouse. From the tree, Tab
focuses the editor and Right Arrow on a file opens it for editing.

Click a line to place the caret, or use Ctrl+Up/Down to jump between selected
documents. The mouse wheel scrolls the
continuous view. Shift+Tab unindents the current line or selected lines.
Enter keeps the current line’s indentation and continues `*` and `-` bullets.
Ctrl+Z and Ctrl+Y undo and redo in the active document.
Ctrl+C and Ctrl+V copy and paste within edt. Ctrl+Shift+C and Ctrl+Shift+V
also work when the terminal forwards them.
Right-click in a file or annotation for editing actions. Click an item or
use Up, Down, and Enter. Press Esc or click outside to dismiss the menu.

On wide terminals, the minimap shows all open files along the right edge.
Blue shading tracks the viewport, ◆ marks the caret, and ✎ marks annotations.
Click the map to scroll to that area, or click ✎ to open an annotation.
Markdown headings from `#` through `######` get separate
guide columns with slightly different hues. Guides run through the section
body, with a bright line for the current level and dimmer lines for its parent
sections. Click a numbered heading marker to jump to it.

**New** (Ctrl+N) accepts a workspace-relative path. End it with `/` to create a
folder. **Save** (Ctrl+S) writes the active document. **Save all** (F2) writes
every modified buffer, including files outside the current selection. **Refresh**
(F5) rereads the tree. F1 opens key help and Ctrl+Q prompts before discarding
unsaved edits. Choose **Save all & quit** to save every modified buffer and
close edt.

Press Esc for the Vim command box, then type a command and press Enter.
Use `:w` to save the current buffer, `:wa` to save all, `:q` to quit,
`:wq` to save the current buffer and quit, or `:wqa` to save all and quit.
`:q!` quits and discards unsaved edits. Start with `:` within about a second.
Once you start, the box stays open until Enter or Esc. If you leave it unused,
Esc still focuses the tree or closes the annotation box.

Opening a workspace directory restores its last closed file from
`.edt/last-file` when the file is still available. Opening an explicit file
takes precedence. Closing a file, clearing the editor, or quitting copies
`consider <absolute path>` to the system clipboard for pasting into an agent.
Clipboard handoff uses Wayland, X11, or a terminal that supports OSC 52.

The annotation box leaves the source visible behind it. Use Ctrl+Enter, Ctrl+S,
or **Save** to write the note. Use **Close** or Esc to return to the file and
keep any unsaved annotation in memory. In the editor pane, Ctrl+L and **Annotate**
open a note for the selected text range, or for the whole active file if there
is no text selection. Select the same range again to reopen its note. Range
notes use fixed positions in the file, so edits before the range can shift the
text away from those positions.

The tree shows ✎ next to annotated files and folders. In the editor, file
headers label notes and ✎ marks the first line of each annotated range. Saved
notes remain marked across restarts, and draft notes are marked while they
are in memory. F5 refreshes indicators for annotations changed on disk.
Click a ✎ marker or a note label to open its annotation. Shared markers
show a menu of notes to choose from.

Annotations are Markdown files under `.edt/annotations/`. Saving uses local
filesystem writes and checks for external changes before replacing a file.
edt does not run Git commands.

## Agent commands

```sh
edt agent annotations
edt agent annotations notes/design.md --workspace /path/to/workspace
```

The command returns saved notes as a JSON array with `path`, `range`, and
`markdown` fields. The optional path selects a file or a folder and its
descendants. The workspace defaults to the current directory. File and folder
notes have a `null` range. Selection notes have an inclusive start and exclusive
end, each with a one-based `line` and UTF-8 `byte_column`.

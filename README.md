# edt

A terminal editor with a file tree, a continuous view for multiple files, and
Markdown annotations for files, folders, and text selections.

## Build and run

Requires a C++20 compiler, CMake 3.20+, and a Unicode terminal on a POSIX system.
The bundled headers support offline builds. [Dependency details](third_party/README.md)

```sh
make build
./build/edt /path/to/workspace
./build/edt notes/design.md
make install                 # installs to ~/.local/bin
```

Set `PREFIX` to change the install location. For separate dependency checkouts,
set `CPPTUI_DIR` and `TREEPARSEPP_DIR` at CMake configure time.

Use **Theme** in the toolbar to switch palettes for the current session.
Use `edt open --theme github` or `edt open --theme codex` to choose at startup.
The default is `tokyo-night`.

## Controls

| Input | Action |
| --- | --- |
| Click or Enter in the tree | Open a file or toggle a folder |
| Ctrl+click or Space in the tree | Add or remove a file from the editor |
| Shift+click or Shift+Up/Down in the tree | Select a range of files |
| Drag onto a folder | Move an entry and its annotations |
| Delete in the tree | Confirm deletion of the highlighted file |
| Right-click | Open the tree or editor context menu |
| F6 | Switch between the tree and editor |
| Ctrl+Up/Down | Jump between open files |
| Ctrl+N | Create a workspace-relative path. End it with `/` for a folder. |
| Ctrl+L | Annotate the selection, active file, or highlighted tree entry |
| Ctrl+S / F2 | Save the current buffer / save all |
| F1 / F5 / Ctrl+Q | Help / refresh / quit |

The tree sorts by modification time, newest first. Binary files such as PNGs
and PDFs open in the system viewer. The right-hand minimap shows the viewport,
heading levels, and annotation markers.

Enter preserves indentation and continues `*` and `-` bullets. Esc opens a
Vim command box. Start with `:` within one second, then press Enter to run the
command. Supported commands include `:w`, `:wa`, `:q`, `:q!`, `:wq`, and `:wqa`.

Opening a directory restores its last file when available. Closing a file copies
`consider <absolute path>` to the system clipboard for use with a CLI agent.

## Annotations

Click ✎ or a note label to open a saved or draft note. Ctrl+Enter saves the
open note. Notes are Markdown files under `.edt/annotations/`. Selection notes
use fixed source positions.

```sh
edt agent annotations
edt agent annotations notes/design.md --workspace /path/to/workspace
```

The command returns saved notes as a JSON array with `path`, `range`, and
`markdown` fields. File and folder notes have a `null` range. Selection ranges
use one-based lines and UTF-8 byte columns, with an exclusive end.

# Bundled dependencies

These are snapshots of the headers used by edt. Each directory includes its
MIT license. The edt build uses these copies by default.

| Dependency | Included files | Source |
| --- | --- | --- |
| cpptui | `include/cpptui/` and `apps/treedit/io.hpp` | Local cpptui working tree. The license comes from commit `d191ea4244d2b9e22c3b621ebd0542db152ff716`. |
| treeparsepp | `include/treeparsepp/treeparsepp.hpp` | Local [treeparsepp](https://github.com/wr1/treeparsepp) working tree based on commit `cc70a008ca43ec4e3cd52be63c9eda2bb3d63d24`. The initial import had Git blob ID `c21b3c55451aa473742da8af4c58666f12a9d512`. |

## Pre-commit check

Enable the hook after cloning with `git config --local core.hooksPath .githooks`.
It compares the staged vendor files with the current working copies in
`../cpptui` and `../treeparsepp`, including uncommitted dependency edits.
Set the `CPPTUI_DIR` or `TREEPARSEPP_DIR` environment variable when a checkout
lives elsewhere. A clone without sibling checkouts skips those comparisons.

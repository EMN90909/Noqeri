# noqeri for VS Code

This extension package registers `.noqeri` files as Noqeri, provides TextMate
highlighting, comments/brackets, snippets and the official Noqeri file-icon
theme.

The extension icon and `.noqeri` file icon use `assets/noqeri-mark.png`, derived from the canonical uploaded wolf/code artwork in `Brand/noqeri-logo.webp`.

After installing the extension, select **Noqeri File Icons** from `File →
Preferences → Theme → File Icon Theme` (or run **Preferences: File Icon Theme**)
to display the wolf/code icon for `.noqeri`, `.nqri`, `project.nqon` and
`noqeri.lock` files. VS Code does not allow an extension to force a global file
icon theme, so registration alone does not activate the icon set.

For development, open this directory as a VS Code extension project. The
compiler-side language server entry point is `noqeri lsp`; transport/client
wiring is intentionally kept separate from the syntax package until the
protocol surface is stabilized.

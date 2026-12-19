# Editor & Language Server Setup

Noqeri includes a built-in JSON-RPC Language Server (`noqeri lsp`) and canonical formatter (`noqeri format`).

## Language Server & Formatting

- **LSP command:** `noqeri lsp` (communicates via JSON-RPC over `stdio`).
- **Format command:** `noqeri format <file.noqeri> --style=compact` (or `--style=readable` / `--style=preserve`, and `--check` in CI).
- **File association:** Associate `*.noqeri` with the `noqeri` language ID and `project.nqon` / `*.nqon` with NQON syntax if supported.

## Editor Integrations in This Repository

| Editor | Location | Notes |
| --- | --- | --- |
| **VS Code / Cursor / Windsurf** | `editors/vscode/` | Extension package with syntax highlighting, snippets, and `noqeri lsp` wiring. |
| **JetBrains IDEs** | `editors/jetbrains/` | TextMate grammar bundle for `.noqeri` files. |
| **Vim / Neovim** | `editors/vim/` (or `editors/`) | Syntax, ftdetect, and LSP client configuration for `noqeri lsp`. |
| **Sublime Text** | `editors/sublime/` | `.sublime-syntax` definition for Noqeri. |

If your editor uses a generic LSP client (such as `nvim-lspconfig` or Helix), point its command to `["noqeri", "lsp"]` for filetype `noqeri` with root markers `["project.nqon", "noqeri.lock", ".git"]`.

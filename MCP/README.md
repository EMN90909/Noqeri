# Noqeri MCP and Prowl

This directory is the compiler-aware MCP integration point for Noqeri. It is
inside the compiler repository so an eventual server can use the language
specification, diagnostics, package metadata and target contracts without
duplicating them in a second project.

## Current status

The repository now ships a dependency-free native `noqeri-mcp` stdio daemon for
Noqeri v0.1.6.1 (language v0.1.6).
It is the local MCP server for AI tools: it can expose the language reference,
discover the complete `Lib/` tree, search versioned documentation, scaffold an
app or web project, write bounded files, and invoke the compiler's explicit
`check` or `build` command. The daemon never executes arbitrary shell
commands, installs packages, or accesses paths outside its workspace.

Available tools:

- `noqeri.project_scaffold` â create an app or web project
- `noqeri.file_write` â write a bounded source/documentation file
- `noqeri.compiler_check` â run compiler checking on a `.noqeri` file
- `noqeri.compiler_build` â run a bounded compiler build
- `noqeri.syntax_reference` â return syntax examples and generation rules
- `noqeri.libraries_list` â enumerate bundled standard-library/framework modules
- `noqeri.docs_search` â search `Doc/`, `Lib/`, and `MCP/`
- `noqeri.capabilities` â report working, partial, and proposed capabilities

- `noqeri.rev_record` - run a Noqeri program under REV record mode and emit `.nqrev`
- `noqeri.rev_replay` - replay a recorded `.nqrev` trace offline with zero live side effects
- `noqeri.rev_verify` - verify `.nqrev` integrity and emit `.nqproof`
- `noqeri.rev_inspect` - inspect trace timeline, causal parents, and event hashes
- `noqeri.rev_diff` - diff two `.nqrev` traces and report the first divergence
- `noqeri.rev_fork` - fork a `.nqrev` trace at a specific event sequence
- `noqeri.rev_effect_schema` - extract `.nqeffect` schemas from a Noqeri file
- `noqeri.rev_explain_divergence` - replay and return structured divergence explanation & remediation

Every successful MCP response uses the JSON-RPC `result` field and every
protocol failure uses the JSON-RPC `error` field. The stdio smoke test checks
this contract before exercising the tools, including the REV workflow.

Resources:

- `noqeri://syntax/reference`
- `noqeri://libraries/standard`
- `noqeri://capabilities`

Build the server with CMake using the `noqeri-mcp` target. GitHub Actions builds this target on changes to the MCP integration. The repository also
contains a protocol, workspace-confinement, scaffold, and resource smoke test.

## Hosted cloud operations

The SDK's cloud-facing Build client uses:

    https://build.noqeri.noethric.xyz

Use the native SDK command for operations that should run in the cloud:

```text
noqeri build --remote --login
noqeri build --remote check src/main.noqeri
noqeri build --remote build src/main.noqeri
noqeri build --remote build-exe src/main.noqeri
noqeri build --remote test src/main.noqeri
```

The endpoint can be overridden for staging or self-hosting with
`NOQERI_CLOUD_URL`, `GANTRY_URL`, or `--url`. Local MCP stdio remains
the default for workspace-confined agent operations; Build is the remote
control plane for cloud compilation and related hosted work.

## Transports

Local stdio is the default because it is easiest to confine to the user's
workspace. Streamable HTTP is provided by Prowl and disabled in this local
daemon. A public deployment must require authentication, a bounded request
body, an explicit bind address, TLS at the ingress, workspace path confinement
and process-level resource limits.

## Security contract

MCP tools must not execute arbitrary shell commands, fetch arbitrary URLs,
read outside the selected workspace, disclose environment secrets, or claim a
feature is working when the compiler reports it as proposed. Documentation
queries and capability queries are read-only. Compilation tools must use an
explicit workspace and bounded input/output sizes. Package operations must not
silently install from the network.

## Example host configuration

```json
{
  "command": "noqeri-mcp",
  "args": [],
  "env": {
    "NOQERI_MCP_WORKSPACE": "/path/to/project"
  }
}
```

`NOQERI_MCP_WORKSPACE` is required in production integrations. The optional
`NOQERI_COMPILER` variable selects the compiler executable used by check/build;
otherwise the daemon looks for `NOQERI_ROOT/build/noqeri` and then
`./build/noqeri`. Public MCP transport is provided by Prowl, the authenticated
Noqeri relay. Configure its endpoint with `PROWL_URL`; `NOEMCP_URL` remains
accepted only as a migration alias.

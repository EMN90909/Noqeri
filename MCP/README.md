# Noqeri MCP

This directory is the compiler-aware MCP integration point for Noqeri. It is
inside the compiler repository so an eventual server can use the language
specification, diagnostics, package metadata and target contracts without
duplicating them in a second project.

## Current status

The `.noqeri` files and `server.json` define a small, reviewable contract and
security boundary. They are a scaffold, not a claim that a production MCP
daemon or remote HTTP service is already linked to every compiler subsystem.
The transport and tool adapters must remain fail-closed until they have
end-to-end tests against the real compiler and package manager.

Planned tool names:

- `docs.search` — search the versioned Noqeri documentation
- `compiler.check` — check source and return structured diagnostics
- `compiler.format` — format or check formatting without executing code
- `compiler.targets` — list qualified target contracts
- `diagnostics.explain` — explain a diagnostic code
- `packages.inspect` — inspect a local manifest/lockfile
- `capabilities.read` — report working, partial and proposed capabilities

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

Local stdio is the default design because it is easiest to confine to the
user's workspace. Streamable HTTP is proposed and disabled by default. A
public deployment must require authentication, a bounded request body, an
explicit bind address, TLS at the ingress, workspace path confinement and
process-level resource limits.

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
  "command": "noqeri",
  "args": ["mcp", "stdio"],
  "workspace": ".",
  "transport": "stdio"
}
```

The command above is a proposed host configuration until the MCP CLI command
is connected to the implementation.

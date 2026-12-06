# MCP contract tests

The `.noqeri` sources in this directory are compiler syntax/contract fixtures.
They are deliberately independent of a network service. The release gate
should additionally check every `MCP/**/*.noqeri` file, validate `server.json`,
exercise stdio framing with oversized and malformed requests, and run the
real compiler/diagnostic/package adapters once those adapters are connected.

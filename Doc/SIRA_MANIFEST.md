# Sira Project Manifest (`project.nqon`)

Parsed and validated by `Tools/sira/manifest.noqeri` (`nqSiraParseManifest`).

## Example

```nqon
project {
  name: "hello"
  version: "0.1.0"
  type: "app"
}
```

- `type` may be `"app"` (default, entry `src/main.noqeri`) or `"lib"` (entry `src/lib.noqeri`, emits `.o` object).
- Dependencies managed by `sira add` / `sira remove` are recorded as `dep "<name>" = "<version>"` and synchronized to `noqeri.lock`.

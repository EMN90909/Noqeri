# Sira Application Packaging (`sira package`)

Sira supports native application packaging into `dist/`:

- `--format tar.gz` (default): Produces `dist/<name>-<version>-<target>.tar.gz` containing `bin/<name>` and `project.nqon`.
- `--format deb`: Generates `DEBIAN/control` directly in pure Noqeri (`nqSiraEmitDebControl` in `Tools/sira/package.noqeri`) and builds `dist/<name>_<version>_<arch>.deb` via `dpkg-deb --build`.

# Noqeri package distribution

The 167 library source modules under Lib/ remain part of the core repository.
Published external packages use their upstream repositories (see
external-nodules.lock.json) and immutable, SHA-256-pinned Nodules releases.
The lock records registry-declared source provenance, not an independent
attestation that the archive was built from a particular upstream commit.

    scripts/release/build-nodules-suite.sh
    scripts/release/build-nodules-suite.sh --all
    scripts/release/build-nodules-suite.sh --all --offline

The default stages the historical 13-package distribution suite from the
pinned public registry commit. --all stages all 27 indexed packages.
NOQERI_NODULE_OUT controls the output directory. A valid local archive is
reused; missing or corrupt archives fail in offline mode. No package code is
executed. Do not hand-edit a digest to make a download pass.

The older local package sources are retained for compatibility and explicit
development builds (scripts/release/build-nodules-suite.sh --local).
They are not the default distribution source. Local development archives
must not be published under an existing immutable release identity.

For a Gcore CDN mirroring the same distribution/ paths, set
NOQERI_NODULE_ARCHIVE_BASE to the HTTPS CDN base (with the pinned content
available under distribution/). Downloads still require the pinned digest.
The native SDK also supports NOQERI_REGISTRY_ARCHIVE_BASE for distribution/
archive paths; API-relative download routes use the API origin.
No live CDN is provisioned by this change. Keep private publish endpoints,
authorization, personalized responses and private objects outside the CDN.

Applications declare dependencies using project.nqon and import package
coordinates, not mutable GitHub branches. The compiler, native SDK and
bootstrap remain independent of network availability. This change routes
release staging, not every native backend's automatic package linkage.

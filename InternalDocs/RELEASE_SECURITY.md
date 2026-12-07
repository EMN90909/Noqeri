# Secure distribution runbook

The distribution workflow no longer publishes early partial releases or publishes automatically from ordinary main pushes. All advertised target jobs, packaging tests, source dependency/secret scan, clean native desktop rebuild comparison, final malware scan, signed checksums and provenance are required. A draft release is downloaded and compared before publication. Never overwrite an existing release. Keep old historical releases unchanged.

## Required repository configuration

Create GitHub environments release-platform-signing and release-publish, limit deployment refs to protected release tags (and main for release-publish previews), require independent maintainers to approve deployments and protect the release tag namespace. release-build must have no signing secrets. Require review of the exact source, pinned actions, dependency report and per-target build environment. The Trivy scan covers recognized manifests, not every native transitive library; reviewers must check the recorded native toolchain and dependency versions and vendor advisories. A scan is not a comprehensive security audit.

release-publish: secret NOQERI_RELEASE_GPG_PRIVATE_KEY (armored OpenPGP private key), optional secret NOQERI_RELEASE_GPG_PASSPHRASE; variable NOQERI_RELEASE_GPG_FINGERPRINT (uppercase full fingerprint). Keep the trusted public key fingerprint on an independently controlled project channel. Rotate/revoke keys with an announced transition.

release-platform-signing: Windows Azure Artifact Signing public-trust profile: secrets AZURE_SIGNING_TENANT_ID, AZURE_SIGNING_CLIENT_ID, AZURE_SIGNING_CLIENT_SECRET and variables AZURE_SIGNING_ENDPOINT, AZURE_SIGNING_ACCOUNT, AZURE_SIGNING_PROFILE. Use a least-privilege signing identity with only certificate profile signer access; migrate to short-lived OIDC where available. macOS: secrets APPLE_CERT_P12_BASE64 (Developer ID Application and Installer identities), APPLE_CERT_PASSWORD, APPLE_NOTARY_KEY_BASE64; variables APPLE_SIGN_IDENTITY, APPLE_INSTALL_IDENTITY, APPLE_NOTARY_KEY_ID, APPLE_NOTARY_ISSUER. Exact version tags require these services; previews remain clearly labeled platform-unsigned. Version tags require the separately signed production APK; preview APKs use org.noqeri.mobile.debug, not the production application ID.

The desktop reproducibility gate now requires a same-runner clean rebuild and a third build on an independent GitHub-hosted runner for all eight desktop targets. All raw unsigned installed binary/library hashes must match. Native dependency evidence records actual binary imports, direct CMake link inputs, selected implicit GNU libraries, available package ownership/version and SHA-256. Unknown owners or unresolved references remain explicit review items, not a clean bill of health. Android NDK and BSD SDK targets now have the same clean rebuild and independent-runner gates; APK byte reproducibility and independently pinned operating-system toolchains remain outstanding. Signing and notarization add timestamps after reproducibility measurement. Never publish a mismatching build as reproducible. The existing conventional ELF/PE/Mach-O format checks remain mandatory; no packer or obfuscation is introduced.

## Verify a release

Download SHA256SUMS, SHA256SUMS.asc, release-signing-public.asc and the desired SDK. Compare the public key fingerprint against an independently trusted project fingerprint before importing it.

    gpg --show-keys --fingerprint release-signing-public.asc
    gpg --import release-signing-public.asc
    gpg --verify SHA256SUMS.asc SHA256SUMS
    gh attestation verify SHA256SUMS --repo EMN90909/Noqeri --signer-workflow EMN90909/Noqeri/.github/workflows/distribution.yml

For a full download, sha256sum -c SHA256SUMS; for a single artifact compare its computed SHA-256 with the matching signed line. On Windows also check Authenticode; on macOS verify Developer ID and Gatekeeper for tagged releases. An attestation is signed provenance, not a guarantee of safe software.

## Antivirus incident / suspected false positive

Stop publication. Retain the exact detected file, SHA-256, source commit, build evidence, scanner name/version/signature date, detection label and output. Isolate and investigate before classifying as a false positive; never exclude the file, disable protections, alter it to avoid detection or submit confidential files. Confirm a clean source/build and independently review behavior. With maintainer approval submit the unchanged suspected benign artifact through the detecting vendor's official software developer/false-positive channel:

- Microsoft Defender: https://www.microsoft.com/en-us/wdsi/filesubmission
- ClamAV: https://docs.clamav.net/faq/faq-malware-fp-reports.html

Record submission ID, date, exact digest and vendor disposition in the private security incident tracker; never claim vendor clearance before written confirmation. Rerun fresh-signature scans and qualification on the exact release bytes before publishing. The CI gate never uploads binaries to third-party portals automatically. Use SECURITY.md for confirmed vulnerabilities. No certificate or scanner result is fabricated.

Historical specialized publishing jobs have been frozen (read-only permissions and false job conditions). Their historical artifacts are not rewritten. Use the secure distribution workflow for all new SDK publications.

Each release SDK archive must match the post-signing staged payload inventory byte for byte. Secret scan reports are not uploaded to public artifacts. The independent-build and native dependency comparison runs for PR qualification as well as release runs; signing remains confined to primary release-tag jobs.

Ubuntu builds also gate on Trivy high/critical advisories for the resolved, package-owned native build inputs using a minimal package database. This does not cover unowned libraries, all statically linked transitive inputs, or macOS/Windows vendor advisories. The credential-free candidate scan runs before the protected release publisher rescans the final repackaged payload. The downloaded release verifier rejects unexpected unsigned files and a public key bundle that does not match the independently trusted fingerprint.

## Noethric publisher and Android production setup

Publisher metadata is Noethric in SDK manifests, PE version resources, packages and Android application metadata. This does not establish legal ownership of a verified certificate. Set NOETHRIC_WINDOWS_PUBLISHER to the exact independently verified Authenticode certificate subject. Apple Developer ID identities must be the project's verified legal entity. Set protected environment secrets ANDROID_KEYSTORE_BASE64, ANDROID_KEYSTORE_PASSWORD, ANDROID_KEY_PASSWORD, and variables ANDROID_KEY_ALIAS and ANDROID_SIGNER_SHA256 (the independently verified production certificate digest). Retain the same signing key across upgrades, with an offline backup; never commit it. The production APK is aligned and signed using v2/v3 and verified against the pinned certificate; no private key enters the Gradle build. Existing historical debug APKs cannot be upgraded in place to a different certificate. Play App Signing and device acceptance are separate requirements.

Native auditing now traverses recursively resolved binary imports, CMake dependencies, static archive member names and Ubuntu installed package relationships; FreeBSD package advisories gate builds. macOS shared cache, Windows API-set and SDK libraries, Android device-provided libraries, OpenBSD base OS advisories and static third-party provenance cannot be completely established from these inspections. Maintainers must review unresolved references and vendor advisories before approval. No claim of comprehensive vulnerability coverage or antivirus clearance is made.

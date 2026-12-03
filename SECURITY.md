# Security Policy

## Reporting a vulnerability

Please report security vulnerabilities privately by emailing **[report@noqeri.noethric.xyz](mailto:report@noqeri.noethric.xyz)**.

Do not disclose vulnerabilities in public GitHub issues, discussions, pull requests, or social posts. Please allow the maintainers a reasonable opportunity to investigate and prepare a fix before making a public disclosure.

Include as much of the following information as you can:

- The affected Noqeri version, commit, or build.
- The affected platform and environment.
- The relevant command, feature, package, or component.
- Clear steps to reproduce the issue.
- A minimal `.noqeri` example or other proof of concept, if safe to share.
- The potential security impact and any suggested mitigation.

Please do not include real user data, live credentials, or secrets in a report. If credentials or tokens have been exposed, revoke or rotate them immediately and explain the exposure without sending the secret itself.

## What to report

Examples of issues worth reporting include:

- Compiler or runtime memory-safety vulnerabilities.
- Unexpected code execution or privilege-boundary failures.
- Malicious source files or packages that compromise a user's system.
- Package, registry, or filesystem path traversal.
- Unsafe handling of untrusted input by compiler, tooling, or language-server components.
- Release, build, or distribution-chain compromise.
- Authentication, authorization, or secret-handling flaws in project services.

This list is not exhaustive. If you are unsure whether an issue is security-sensitive, email us privately and we will help assess it.

## Response and disclosure

The maintainers will make a reasonable effort to acknowledge reports, investigate valid findings, keep the reporter informed, and coordinate a fix and disclosure timeline. Response times may vary depending on severity and maintainer availability.

Please avoid publishing exploit details while a report is being investigated. Once a fix is available and users have had a reasonable opportunity to update, the maintainers may publish an advisory and credit the reporter if the reporter agrees.

## Supported versions

Security fixes are currently targeted at the `main` branch while Noqeri is on its 1.0 production track. Older commits or unofficial builds may not receive fixes; users should update to the latest supported release or commit where possible.

## Contact

**Security reports:** [report@noqeri.noethric.xyz](mailto:report@noqeri.noethric.xyz)

# Security Policy

The Noqeri project takes the security of the language implementation, compiler, runtime, and associated tooling seriously. We appreciate responsible security research and coordinated vulnerability disclosure.

This document describes how to report security vulnerabilities affecting the Noqeri project and how those reports are handled.

## Reporting a Vulnerability

**Do not report undisclosed security vulnerabilities through public GitHub issues, discussions, pull requests, or social media.**

Send vulnerability reports privately to:

**[noqeri-report@noethric.xyz](mailto:noqeri-report@noethric.xyz)**

Use the following subject format:

`Security: <affected component>: <short description>`

Please submit one vulnerability per email. A concise report with a reproducible test case is more useful than a long report containing unverified speculation.

Include as much of the following information as is practical:

- A clear description of the vulnerability and its security impact.
- The affected Noqeri component, command, package, or subsystem.
- The affected version, release, commit, or build.
- The operating system, architecture, and relevant environment details.
- Steps to reproduce the issue.
- A minimal source file, test case, or proof of concept, where safe.
- Any known prerequisites, limitations, or mitigations.
- Your preferred name or handle for public attribution, if you want credit.

Do not send real user data, passwords, access tokens, private keys, or other secrets. If a secret has been exposed, revoke or rotate it and describe the exposure without including the secret itself.

If you are unsure whether an issue is security-sensitive, contact us privately and explain your concern.

## Scope

This policy covers security vulnerabilities in software maintained as part of the Noqeri project, including:

- **Compiler and language implementation:** parsing, type checking, semantic analysis, intermediate representations, code generation, optimization, and compiler diagnostics.
- **Runtime and virtual machine:** NQRI execution, memory handling, bytecode validation, runtime isolation boundaries, and native interfaces.
- **Standard libraries and bundled components:** security-sensitive functionality shipped and maintained in this repository.
- **Developer tools:** the Noqeri CLI, package and project tooling, language server, build tools, and related utilities.
- **Distribution and build infrastructure:** official release artifacts, packaging, update mechanisms, and project-controlled build or release workflows.
- **Project-controlled services and integrations:** Noqeri infrastructure or services directly maintained by the project.

### Examples of security issues

Examples include, but are not limited to:

- Memory corruption, out-of-bounds access, use-after-free, or other memory-safety failures in the compiler or runtime.
- Unexpected code execution caused by processing input that the affected component is expected to handle safely.
- Compiler or bytecode validation flaws that bypass an intended security boundary.
- Filesystem or path-handling vulnerabilities, including unintended file access or overwrite.
- Package installation, dependency resolution, or registry flaws that compromise the user's environment.
- Authentication, authorization, or secret-handling failures in project-controlled services.
- Release artifact tampering, compromised build pipelines, or distribution-chain attacks.
- Denial of service caused by malformed input where the affected component is expected to handle that input safely.

### Out of scope

The following are generally not vulnerabilities in the Noqeri project:

- Bugs in applications written by Noqeri users, unless the issue originates in a Noqeri-maintained component.
- Vulnerabilities in third-party packages, dependencies, hosting providers, or services that Noqeri does not maintain. Report these to the relevant upstream project as well.
- A program performing an operation explicitly requested by its author, where no security boundary is violated.
- Expected crashes or errors caused by unsupported, invalid, or deliberately resource-intensive programs, unless they expose a separate vulnerability in a component that should safely handle the input.
- Feature requests, ordinary compiler bugs, performance issues, and coding-style concerns without a security impact.

These distinctions are not absolute. The maintainers may assess an issue individually where the security impact is unclear.

## Handling and Response

Reports are reviewed by the Noqeri maintainers. The handling process is expected to follow these stages:

1. **Acknowledgement:** We will make a reasonable effort to confirm that the report was received.
2. **Initial assessment:** We will determine whether the report affects a Noqeri-maintained component and whether it represents a security vulnerability.
3. **Investigation:** We will attempt to reproduce the issue, identify affected versions and configurations, and assess its impact.
4. **Remediation:** Where appropriate, we will prepare a fix or mitigation and review related code for similar weaknesses.
5. **Release coordination:** We will determine which releases or users are affected and prepare the appropriate update or advisory.
6. **Disclosure:** Once disclosure is appropriate, we will publish relevant information so users can understand the impact and update their installations.

We will make reasonable efforts to keep the reporter informed during the process. Response and remediation times depend on the severity and complexity of the issue, the availability of maintainers, and coordination with affected upstream or downstream projects. This policy does not establish a guaranteed response-time commitment.

## Coordinated Disclosure

Please give the maintainers a reasonable opportunity to investigate the report and prepare a fix before publicly disclosing details that could put users at risk.

The disclosure date and level of technical detail will be coordinated with the reporter where practical. The maintainers may disclose an issue earlier if it is already public, is being actively exploited, or requires an urgent warning to protect users.

If a fix cannot be prepared, the maintainers may publish an advisory describing the issue and available mitigations.

We appreciate being credited for the report where appropriate. Reporters may request to remain anonymous or decline public attribution.

## Security Advisories and Updates

Confirmed vulnerabilities may be published through GitHub Security Advisories for this repository, release notes, or other official Noqeri project channels.

An advisory will include relevant information where available:

- A description of the vulnerability and its impact.
- Affected and fixed versions or commits.
- Mitigations or workarounds, if available.
- References to relevant fixes and releases.
- Reporter attribution, where permission has been given.

A CVE identifier may be requested or assigned when appropriate and available. Not every security report will result in a CVE.

Users should follow the [Noqeri GitHub repository](https://github.com/EMN90909/Noqeri) and its [releases](https://github.com/EMN90909/Noqeri/releases) for project updates and security announcements.

## Supported Versions

Noqeri is currently an experimental developer-preview project. Security fixes are primarily targeted at the current `main` branch and the latest published release where practical.

Older releases, historical commits, unofficial builds, and forks may not receive security fixes. Users should upgrade to the latest supported release or commit and rebuild affected artifacts where necessary.

The existence of a security policy does not mean that every component or release has undergone a security audit or is suitable for safety-critical or production use.

## Security Contact

For security vulnerabilities affecting Noqeri:

**[noqeri-report@noethric.xyz](mailto:noqeri-report@noethric.xyz)**

For non-security conduct, harassment, or abuse reports, see the [Code of Conduct](CODE_OF_CONDUCT.md).

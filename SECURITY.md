# Security Policy

Qafl takes security vulnerabilities seriously and appreciates responsible disclosure.

## Reporting a Vulnerability in Qafl

If you discover a security vulnerability in **Qafl** (UI, cloud sync, QR scanner, DPAPI token handling, packaging, or Qafl-specific code), please report it privately:

- **GitHub Security Advisory (Preferred):** Use the [Report a Vulnerability](https://github.com/SHR1F/Qafl/security/advisories/new) form on `SHR1F/Qafl`.

Please **do not** open a public GitHub issue for unpatched security vulnerabilities.

## Upstream KeePassXC Vulnerabilities

Qafl builds on the cryptographic engine, KDBX 4 format implementation, and native browser protocol of [KeePassXC](https://keepassxc.org/). If a vulnerability affects upstream KeePassXC core cryptography, KDBX parsing, or KeePassXC-Browser, please report it directly to the KeePassXC security team via [KeePassXC Security Advisories](https://github.com/keepassxreboot/keepassxc/security/advisories/new) so all KeePassXC users receive coordinated fixes, and notify Qafl privately if Qafl is also affected.

## Scope & Examples

Valid security reports include:

- Unauthorized exposure or leakage of master passwords, key files, entry secrets, TOTP secrets, passkeys, or OAuth/WebDAV tokens.
- Plaintext secret writes to disk (`qafl.ini`, logs, temporary files, or un-scrubbed QR capture buffers).
- Bypassing vault lock, authentication, TLS certificate verification, or OAuth PKCE/state validation.
- Remote code execution or privilege escalation.

Out of scope (please open a regular [GitHub Issue](https://github.com/SHR1F/Qafl/issues) instead):

- Normal UI crashes or layout bugs without security impact.
- Bugs caused by local binary tampering or third-party DLL injection.
- Pre-release test builds being unsigned prior to public code-signing setup.

## Response & Disclosure

We aim to acknowledge private vulnerability reports within 72 hours and coordinate a fix and advisory before public disclosure. Please do not request a CVE or publish exploit details before we have confirmed the report or 30 days have passed without response.

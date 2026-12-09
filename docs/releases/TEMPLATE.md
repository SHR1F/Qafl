<!--
  Qafl release notes layout. Copy to docs/releases/v<version>.md and fill in.
  The release workflow publishes docs/releases/v<version>.md as the GitHub release body.

  Writing rules:
  - Lead with what the user gets, not with what we changed in code.
  - One line per item, starting with a verb or the thing that changed. No internal ticket names (S1, B4...).
  - Only claim what the release actually does. No "military-grade", no "fastest ever".
  - Keep "Before you update" for anything a user must do or will notice. Omit the section if empty.
  - Remove any section that has no items. Keep the order below.
-->

> **{One sentence: what this release is for.}**

{Release type: Feature release | Security and stability release | Maintenance release} · {Month D, YYYY} · Windows 10/11 x64

## Highlights

- **{Headline}.** {One sentence on what it means for the user.}

## Security

- {What is now protected, and from what.}

## Fixed

- {Symptom the user saw, in the user's words.}

## Improved

- {What is faster, clearer or easier.}

## Before you update

- {Anything the user must do once, or will notice.}

## Downloads

| File | Use it for |
|---|---|
| `Qafl-Setup-{version}-x64.exe` | Installing or updating Qafl on Windows (recommended) |
| `Qafl-{version}-win64-portable.zip` | Running Qafl without installing it |
| `Qafl-Browser-{version}-chromium.zip` | The Qafl browser extension for Chrome, Edge and Brave |
| `SHA256SUMS.txt` / `SHA256SUMS.txt.sig` | Checking that your download is genuine (see below) |

## Verify your download

Every release is signed with the Qafl release key. The in-app updater checks this signature automatically and refuses
anything unsigned. To check a manual download yourself (PowerShell with OpenSSL 3; Git for Windows includes it):

```powershell
Invoke-WebRequest https://raw.githubusercontent.com/SHR1F/Qafl/main/docs/security/qafl-release-key.pem -OutFile qafl-release-key.pem
certutil -f -decode SHA256SUMS.txt.sig SHA256SUMS.sig.bin
openssl pkeyutl -verify -rawin -pubin -inkey qafl-release-key.pem -in SHA256SUMS.txt -sigfile SHA256SUMS.sig.bin
Get-FileHash .\Qafl-Setup-{version}-x64.exe -Algorithm SHA256
```

`Signature Verified Successfully` means `SHA256SUMS.txt` came from us; the file hash must then match its line in that file.
Key fingerprint (SHA-256 of the PEM): `{fingerprint}`.

## Compatibility

- Vaults stay standard KDBX 4 and open in KeePassXC and other KeePass apps.
- {Any change in requirements, or "No change in system requirements."}

**Full changelog:** https://github.com/SHR1F/Qafl/compare/{previous-tag}...v{version}

# Contributing to Qafl

Thank you for your interest in contributing to Qafl. Qafl is an independent, open-source password manager for Windows built on KeePassXC's KDBX 4 engine with a native Qt 6 / C++20 interface and full English + Arabic (RTL) support.

## Ways to Contribute

- **Bug reports and feature requests:** Open an issue on [GitHub Issues](https://github.com/SHR1F/Qafl/issues) in English or Arabic. Search existing issues first to avoid duplicates. Never attach real `.kdbx` vaults, passwords, tokens, or unredacted screenshots (use `View -> Allow Screen Capture` only with a demo or test vault).
- **Security vulnerabilities:** Do not open a public issue. Follow [SECURITY.md](../SECURITY.md).
- **Translations:** Arabic translations live in `share/translations/keepassxc_ar.ts`. See the i18n workflow below.
- **Code and UI/UX improvements:** Fork the repository, create a focused branch, run the verification checks, and open a pull request.

## Architecture and Guardrails

Qafl intentionally keeps KeePassXC's audited cryptographic, vault-format, and protocol engines intact so `.kdbx` files stay 100% compatible with KeePassXC, KeePassDX, and Strongbox.

- **Protected upstream core directories:** `.github/qafl/guardrails.sh` guards `src/crypto/`, `src/format/`, `src/keys/`, `src/core/`, `src/browser/`, `src/fdosecrets/`, and `src/sshagent/`. Avoid touching these unless a change is explicitly scoped and allowlisted.
- **Design system:** Read [DESIGN.md](../DESIGN.md) before changing UI surfaces, tokens, typography, or motion. Never bypass Qafl's typography tokens with direct font setters (enforced by `TestQaflType`), and keep all colors WCAG-compliant (`docs/design/contrast_check.py`).
- **Right-to-Left (RTL) and i18n:** Every user-visible string must be wrapped in `tr()` or `QCoreApplication::translate()` with complete Arabic translations in `share/translations/keepassxc_ar.ts`. Layouts, icons, and mixed LTR-in-RTL fields (URLs, emails, TOTP codes, file paths) must work cleanly in both English and Arabic.
- **No secrets in git:** Optional OAuth client credentials belong in `cmake/QaflOAuthConfig.cmake` (gitignored; copy from `cmake/QaflOAuthConfig.cmake.example`) or CI secrets — never committed to the repository.

## Required Local Checks

Before opening a pull request, run the relevant checks from the repository root:

```bash
# Guardrails (protected directories, icon licensing, WCAG contrast)
bash .github/qafl/guardrails.sh HEAD

# Contrast verification
python docs/design/contrast_check.py

# i18n & Arabic translation completeness audit
python scripts/i18n_audit.py

# Rebrand translation consistency check
python docs/design/rebrand_translations.py --check
```

When changing C++ or Qt code, build with tests enabled (`-DWITH_TESTS=ON -DWITH_GUI_TESTS=ON`) and run `ctest --test-dir build --output-on-failure` (including `TestQaflType`, `TestQaflShell`, `TestQaflLayout`, `TestQaflWelcome`, and `TestQaflCloudSync` where applicable).

## Coding Style and Commits

- **Formatting:** Follow `.clang-format` (4 spaces for C++, 2 spaces for `.ui` files, `lowerCamelCase` functions/variables, `m_` prefix for member variables, `int* ptr` / `const QString& ref`).
- **Commits:** Use concise imperative present-tense subject lines under 72 characters (for example, `Fix RTL alignment in entry details panel`). Reference issues with `Fixes #123` in the PR description.
- **AI-assisted contributions:** If you used Generative AI for a substantial part of your PR, state the tool/model briefly in the PR description. All contributions undergo the same build, test, and code-review standards.
- **Licensing:** All contributions are licensed under GPL-2.0 or GPL-3.0, matching [COPYING](../COPYING). Please review our [Code of Conduct](../CODE-OF-CONDUCT.md).

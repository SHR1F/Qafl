# Qafl redesign, speed and bugs: handoff (2026-12-15)

The owner wants Qafl to be the best password manager on Android, Windows and the browser extension: a premium look, everything fast with no delay, and no bugs.

## Read first
- `spec.md`: what each screen contains.
- `polish-guide.md`: how it should feel (details taken from Revolut, Wise, Linear and 1Password; nothing copied).
- `android-override.md`: **owner decision.** Android keeps the tabs Vault · Codes · Safety · Settings. Do not switch to Home/Items/Search.
- `audits/`: the gap matrix, the bug list and the proposed tasks for each platform. Their claims are unverified, so check each one in code.
- `mockups/`: static HTML visual targets. Open them in a browser.

## Hard rules
- Never change vault encryption, key derivation, the KDBX format, sync integrity, or backward compatibility.
- No new network calls. Android must never get the INTERNET permission.
- Locked dirs (`src/core`, `src/crypto`, `src/format`, `src/keys`, `src/streams`, `src/browser`, `src/quickunlock`, `src/cloud`) need an entry in `.github/qafl/guardrail-allowlist.txt` that lands on main first.
- Never log secrets. Keep GPL headers. Keep every existing settings key working.
- Commit messages and PR bodies carry no AI or tool attribution lines.
- `main` is protected. Use one PR per branch, and merge only after CI is green: Guardrails, Browser extension, and "Windows build + tests (PR, read-only cache) / Build and test".
- Android is distributed from GitHub releases only.

## Branches pushed with work in progress (all UNVERIFIED: nothing has been built or tested yet)
| Branch | Content | State |
|---|---|---|
| `redesign/android-t1` | Android Task 1: tokens, `QaflMetrics`, contrast, focus, logo, Arabic tracking | Implementer reported it done. Not built: the local `JAVA_HOME` was broken. |
| `redesign/desktop-t1` | Windows Task 1: unified tokens, the system font (Segoe UI Variable) as default, a shared 2 px focus ring, toggle/menu zoom fixes, warning callout, live theme | **Does not compile:** `QaflPainter.cpp` lines 341 and 1149, `'combo' was not declared in this scope`. Fix this first. |
| `redesign/ext-t1` | Extension Task 1: tokens, font, logo, contrast | Checked: it typechecks, all 519 unit tests pass, and it builds for Chromium and Firefox. Playwright e2e has not run yet. |
| `redesign/android-speed` | The brief `brief-android-speed.txt` | Interrupted partway (quota). Review it and finish it. |
| `redesign/desktop-bugs` | The brief `brief-desktop-bugs.txt` | Interrupted partway. Review it and finish it. |
| `redesign/ext-autosignin` | The brief `brief-ext-autosignin.txt`: one pick signs in through email → Continue → password → Sign in → code, with a fixture corpus and Playwright tests, plus 13 bugs | Interrupted partway. Review it and finish it. |

Each WIP branch is one commit on top of `origin/main`. Expect merge conflicts between the `*-t1` branches and the speed/bug branches on the same platform. Merge `*-t1` first, then rebase the others onto it.

## What is left after these six
Screen tasks 2–7 for each platform, as listed in `audits/` (Android follows `android-override.md`), each applying `polish-guide.md`:
- **Android:** unlock; the Vault tab with Home-style sections on top; Codes; Safety and item detail; Settings; autofill limited to 3 chips; a scroll-jank test.
- **Windows:** the three-pane shell with an inset content panel; the item pane; the Ctrl K palette; Settings in 8 sections; Safety; copy fixes and screenshots at two sizes.
- **Extension:** inline menu; popup; options page; copy and Arabic; the full e2e suite.
- **Then:** a release with hand-written notes in the `docs/releases` layout, signed assets verified, published (not left as a draft).

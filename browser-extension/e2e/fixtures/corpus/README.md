# Fill corpus

Pages that reproduce the structure of common sign-in pages, for the
Playwright spec `e2e/corpus.spec.ts`. Each one is filled the way a person
fills it: hover the field, click the Qafl icon, choose in the menu. The spec
checks the field values and what the page's own code received (`#state`).

- `NN-*.html`: the pages, written by `generate.py` (edit the script, then run `python3 -I generate.py .`).
- `frames/`: pages loaded inside iframes; `42-idp.html` is served from another site (`idp.qafl-auth.test`).
- `corpus.css`, `report.js`: shared styling, and the listener that mirrors input events into `#state` on plain pages.
- Framework builds come from `../vendor` (see its README). Nothing is fetched from the network.

| Kind | Pages |
|---|---|
| Plain login forms, 8 languages | 01-10, 46, 52 |
| Identifier first (username, then password) | 11-18, 23, 25, 32, 33, 35, 37 |
| React | 19-28, 43, 47, 51 |
| Vue | 29-34, 44, 48 |
| Angular | 35-39, 45, 49 |
| Open shadow roots | 40 |
| Same-origin and cross-origin iframes | 41, 42 |
| One-time codes (split boxes and single field) | 43-46 |
| Sign-up and change password | 47-49 |
| Client-side navigation, modal, no form element | 08, 09, 26, 34, 50, 56 |
| Unlinked and floating labels, unstyled inputs, phone-number login, Traditional Chinese | 53-58 |

A page the extension does not handle yet gets `"known": "<why>"` in its
manifest. It then runs as an expected failure and counts against the score,
which must stay at or above 95 %.

# Extension screens

Pictures of the popup, the inline menu and the save card in light, dark,
Arabic and Arabic in the dark, taken by `e2e/screens.spec.ts` in headless Chromium with the fake
desktop host. `before/` is the extension before the identity C polish;
`after/` is the polished one. A fresh set is written to
`e2e/test-results/screens/` on every browser-test run.

## The matrix

Every surface is taken in `light`, `dark`, `ar` (Arabic, right to left) and `ar-dark`:

| Surface | Files |
| --- | --- |
| Popup, small | `popup-home`, `popup-focus`, `popup-copied`, `popup-accounts`, `popup-none`, `popup-look-alike`, `popup-off-site`, `popup-empty`, `popup-site`, `popup-new`, `popup-generator` |
| Popup, wide | `popup-item`, `popup-search`, `popup-nothing` |
| Popup, the door | `popup-locked`, `popup-waiting`, `popup-disconnected`, `popup-unassociated` |
| Settings | `options-none`, `options`, `options-narrow`, `logo-options`, `logo-popup` |
| Inline menu | `menu-logins`, `menu-generated`, `menu-code`, `menu-cross-site`, `menu-account`, `menu-no-account`, `menu-focus`, `menu-search`, `menu-other-site`, `menu-nothing-saved`, `menu-look-alike`, `menu-passkey`, `menu-is-right`, `menu-locked`, `menu-not-running`, `menu-not-paired` |
| Save card | `save-card`, `save-which`, `save-update`, `save-kept`, `save-done`, `save-undone` |

The lock's motions are there too, one picture every 40 ms, in Arabic in the dark: `motion-open-000` to
`motion-open-520` and `motion-lock-000` to `motion-lock-400`.

The not connected, not paired and empty popups are drawn by rewriting the
background's replies in the test page, because the fake desktop host does
not reach those states on its own.

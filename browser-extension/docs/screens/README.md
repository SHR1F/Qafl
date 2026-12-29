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
| Popup, 360 px wide | `popup-home`, `popup-focus`, `popup-detail`, `popup-generator`, `popup-locked`, `popup-disconnected`, `popup-unassociated`, `popup-empty` |
| Settings | `popup-settings` (opened from the popup), `options`, `logo-options`, `logo-popup` |
| Inline menu | `menu-logins`, `menu-generated`, `menu-code`, `menu-cross-site`, `menu-account`, `menu-no-account`, `menu-focus`, `menu-search`, `menu-other-site`, `menu-nothing-saved`, `menu-locked`, `menu-not-running`, `menu-not-paired` |
| Save card | `save-card` |

The not connected, not paired and empty popups are drawn by rewriting the
background's replies in the test page, because the fake desktop host does
not reach those states on its own.

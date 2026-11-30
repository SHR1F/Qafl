# Upstream touch points

Every place where Qafl changes a file that came from upstream KeePassXC. Code hooks are tagged
`// QAFL-HOOK: <reason>`, so `git grep QAFL-HOOK` must list the same places. When merging upstream,
re-apply any of these by hand if they conflict (DESIGN.md section 12).

All Qafl logic lives in `src/gui/styles/qafl/`. The hooks below only call into it.

| File | Hook | Why |
|---|---|---|
| `src/CMakeLists.txt` | adds `QaflPalette.cpp`, `QaflPainter.cpp`, `QaflMotion.cpp`, `QaflIcons.cpp` and `../share/icons/qaflicons.qrc` | build the Qafl styling, motion and icon theme |
| `src/gui/Application.cpp` | `Qafl::setTheme(...)` in `applyTheme` | tell Qafl which theme is active (light/dark; classic = off) |
| `src/gui/styles/light/LightStyle.cpp`, `dark/DarkStyle.cpp` | `Qafl::fillPalette`, `Qafl::styleSheet`, `Qafl::polishWidget` | Qafl color tokens, extra stylesheet, hover tracking |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::Painter::drawPrimitive` at the top of `drawPrimitive` | rounded controls, focus ring, row highlight and bar |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::Painter::drawControl` + `adjustControlOption` at the top of `drawControl` | tab shapes; button and tab label colors |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::Painter::drawComplexControl` at the top of `drawComplexControl` | slim scrollbars |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::adjustAppStyleSheet` in `polish(QApplication*)` | skip upstream `QPushButton` QSS rules so Qafl can paint (and later animate) buttons |
| `src/gui/styles/StateColorPalette.cpp` | `Qafl::fillStateColors` | status colors from Qafl tokens |
| `src/gui/Icons.cpp` | `Qafl::IconTheme::name()` in the two `setThemeName` calls | use the `qafl` icon theme (inherits `application`, so unreplaced icons stay upstream) |
| `src/gui/Icons.cpp` | `Qafl::IconTheme::selectedIconColor` in `AdaptiveIconEngine::paint` | icons on selected rows use text.primary on the soft tint |
| `src/gui/Icons.cpp` | `Qafl::IconTheme::disabledIconColor` in `AdaptiveIconEngine::paint` | disabled icons use icon.disabled (visible, still clearly lighter) |
| `src/gui/Icons.cpp` | `Qafl::IconTheme::withBadge` in `Icons::icon` | two-tone `lock-open-alert` (badge in warning.icon) |
| `src/gui/KMessageWidget.cpp` | `Qafl::styleMessageBanner` at the end of `setMessageType` | soft status-tinted banners, 8px radius |
| `src/gui/tag/TagsEdit.cpp` | `Qafl::chipBrush`, `chipCloseBackground`, `chipCloseGlyph` | tag chip color, calm delete x |
| `src/gui/styles/styles.qrc` | `qafl/qafl.qss` | ship the Qafl stylesheet |
| `tests/gui/CMakeLists.txt` | `testqaflnewvaultdefaults`, `testqaflmotion`, `testqaflicons` | guardrail test (new-vault defaults identical to upstream); motion engine test; icon theme test |
| `tests/CMakeLists.txt` | `QAFL_NO_MOTION=1` in `add_unit_test`'s test environment | animations off in every test |
| `COPYING` | `share/icons/qafl/*` block (Lucide ISC, Feather MIT) | license for the Qafl icon theme |

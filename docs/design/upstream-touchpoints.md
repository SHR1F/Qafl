# Upstream touch points

Every place where Qafl changes a file that came from upstream KeePassXC. Code hooks are tagged
`// QAFL-HOOK: <reason>`, so `git grep QAFL-HOOK` must list the same places. When merging upstream,
re-apply any of these by hand if they conflict (DESIGN.md section 12).

All Qafl logic lives in `src/gui/styles/qafl/`. The hooks below only call into it.

| File | Hook | Why |
|---|---|---|
| `src/CMakeLists.txt` | adds `QaflPalette.cpp`, `QaflPainter.cpp`, `QaflMotion.cpp` | build the Qafl styling and motion code |
| `src/gui/Application.cpp` | `Qafl::setTheme(...)` in `applyTheme` | tell Qafl which theme is active (light/dark; classic = off) |
| `src/gui/styles/light/LightStyle.cpp`, `dark/DarkStyle.cpp` | `Qafl::fillPalette`, `Qafl::styleSheet`, `Qafl::polishWidget` | Qafl color tokens, extra stylesheet, hover tracking |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::Painter::drawPrimitive` at the top of `drawPrimitive` | rounded controls, focus ring, row highlight and bar |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::Painter::drawControl` + `adjustControlOption` at the top of `drawControl` | tab shapes; button and tab label colors |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::Painter::drawComplexControl` at the top of `drawComplexControl` | slim scrollbars |
| `src/gui/styles/base/BaseStyle.cpp` | `Qafl::adjustAppStyleSheet` in `polish(QApplication*)` | skip upstream `QPushButton` QSS rules so Qafl can paint (and later animate) buttons |
| `src/gui/styles/StateColorPalette.cpp` | `Qafl::fillStateColors` | status colors from Qafl tokens |
| `src/gui/tag/TagsEdit.cpp` | `Qafl::chipBrush`, `chipCloseBackground`, `chipCloseGlyph` | tag chip color, calm delete x |
| `src/gui/styles/styles.qrc` | `qafl/qafl.qss` | ship the Qafl stylesheet |
| `tests/gui/CMakeLists.txt` | `testqaflnewvaultdefaults`, `testqaflmotion` | guardrail test (new-vault defaults identical to upstream); motion engine test |
| `tests/CMakeLists.txt` | `QAFL_NO_MOTION=1` in `add_unit_test`'s test environment | animations off in every test |

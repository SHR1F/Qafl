# Framework builds for the fill corpus (test only)

These files are loaded by the pages in `e2e/fixtures/` and by
`tests/fillFrameworks.test.ts`, so fills are checked against the real
framework code that sites ship. They are served by the local e2e server;
nothing is fetched from the network during tests. They are never part of the
built extension.

| File | Source | License |
|---|---|---|
| `react-18.3.1.min.js` | `react@18.3.1`, `umd/react.production.min.js`, unmodified | MIT, `LICENSE.react.txt` |
| `react-dom-18.3.1.min.js` | `react-dom@18.3.1`, `umd/react-dom.production.min.js`, unmodified | MIT, `LICENSE.react.txt` |
| `vue-3.5.13.global.prod.js` | `vue@3.5.13`, `dist/vue.global.prod.js`, unmodified | MIT, `LICENSE.vue.txt` |
| `angular-20.3.min.js` | Built from `angular-src/` with Angular 20.3.36 (`angular-src/build.sh`) | MIT, `LICENSE.angular.txt` |

React 18 is the last React with single-file browser builds; React 19 sites
use the same change tracking for inputs, so React 18 covers them.

`angular-20.3.min.js` exposes `QaflAngular.mount(selector, { template, fields, updateOn })`,
which compiles a standalone component with `FormsModule` and
`ReactiveFormsModule` at runtime. Each field name becomes both a
template-driven model property (`model.name`) and a reactive control
(`form.controls.name`).

## Summary

[NOTE]: # ( Describe your changes clearly and explain non-obvious decisions. )
[NOTE]: # ( If this closes an open issue, add "Fixes #XXX". )
[NOTE]: # ( If you used Generative AI for a substantial part of this change, note the tool/model briefly. )


## Screenshots (if UI changed)

[NOTE]: # ( Never include screenshots of a real vault or personal credentials. )
[TIP]:  # ( Use a demo/test database and verify both Warm Light / Night Dark and English / Arabic RTL when applicable. )


## Testing and Verification

[NOTE]: # ( List the tests, builds, and scripts you ran locally. )

- [ ] Built and ran relevant CTest suites (`ctest --test-dir build --output-on-failure`)
- [ ] Ran `python scripts/i18n_audit.py` (no missing `tr()` or untranslated Arabic strings)
- [ ] Ran `python docs/design/contrast_check.py` (if UI/theme tokens changed)
- [ ] Verified English (LTR) and Arabic (RTL) layouts (if UI changed)
- [ ] Confirmed no secrets, tokens, or real vault data are included


## Type of Change

- [ ] Bug fix (non-breaking change that fixes an issue)
- [ ] New feature (non-breaking change that adds functionality)
- [ ] Refactor or performance improvement
- [ ] Translation / i18n / RTL improvement
- [ ] Documentation or CI update
- [ ] Breaking change (explain impact above)

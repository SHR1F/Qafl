#!/usr/bin/env bash
# Qafl guardrails: our changes (relative to upstream KeePassXC) must stay in the UI layer.
#
# How it works: we diff HEAD against its merge-base with the *real* upstream develop branch,
# fetched directly from keepassxreboot/keepassxc. That isolates exactly what Qafl changed on top of
# upstream. Upstream's own changes (brought in by sync merges) are part of the merge-base and are
# therefore never flagged, so no branch-name exception is needed (and none exists to be abused).
#
# Approved exceptions live in .github/qafl/guardrail-allowlist.txt. The allowlist is always read from a
# trusted ref outside the change being checked (PR base branch, or the commit before a push; see
# qafl-ci.yml), so a change can never allowlist itself.
#
# Usage: guardrails.sh <trusted-ref-for-allowlist>
set -euo pipefail

PROTECTED=(src/crypto src/format src/keys src/streams src/quickunlock src/core src/browser src/fdosecrets src/sshagent)
ALLOWLIST_PATH=.github/qafl/guardrail-allowlist.txt
ALLOWLIST_REF="${1:?usage: guardrails.sh <trusted-ref-for-allowlist>}"
UPSTREAM_URL=https://github.com/keepassxreboot/keepassxc.git
UPSTREAM_REF=refs/remotes/qafl-upstream/develop

echo "::group::Fetch upstream KeePassXC develop"
git fetch --no-tags --quiet "$UPSTREAM_URL" "+refs/heads/develop:${UPSTREAM_REF}"
echo "::endgroup::"

base=$(git merge-base HEAD "$UPSTREAM_REF")
echo "Qafl changes are measured against upstream merge-base: $base"

allow=$(git show "${ALLOWLIST_REF}:${ALLOWLIST_PATH}" 2>/dev/null | sed -e 's/#.*//' -e 's/[[:space:]]*$//' -e '/^$/d' || true)

fail=0
while IFS= read -r f; do
    [ -z "$f" ] && continue
    if printf '%s\n' "$allow" | grep -Fxq -- "$f"; then
        echo "ALLOWED   $f   (approved exception in ${ALLOWLIST_REF}:${ALLOWLIST_PATH})"
    else
        echo "::error file=$f::Qafl must not modify protected (non-UI) code: $f"
        fail=1
    fi
done < <(git diff --name-only "$base" HEAD -- "${PROTECTED[@]}")

# Licensing: if the Qafl icon theme exists, COPYING must describe it.
if [ -d share/icons/qafl ] && ! grep -q "share/icons/qafl" COPYING; then
    echo "::error file=COPYING::share/icons/qafl exists but COPYING has no entry for it (Lucide ISC / Feather MIT)."
    fail=1
fi

# Design tokens: every required WCAG contrast pair must pass.
"${PYTHON:-python3}" -I docs/design/contrast_check.py > /tmp/contrast.txt || { cat /tmp/contrast.txt; echo "::error::contrast_check.py failed"; fail=1; }
tail -1 /tmp/contrast.txt

# Metrics tokens: no new unscaled size literals in Qafl layout calls.
"${PYTHON:-python3}" -I scripts/check_qafl_metrics.py > /tmp/metrics.txt 2>&1 || { cat /tmp/metrics.txt; echo "::error::check_qafl_metrics.py failed"; fail=1; }
tail -1 /tmp/metrics.txt

if [ "$fail" -ne 0 ]; then
    echo "Guardrails FAILED"
    exit 1
fi
echo "Guardrails passed"

#!/usr/bin/env bash
# Checks run by .github/workflows/ci.yml on every push to main and every pull request.
# Extend this file with your own build and test steps. Exit non-zero on failure.
set -euo pipefail

cd "$(dirname "$0")/.."

fail=0

scan() {
  local label="$1" pattern="$2" hits
  hits=$(grep -rInE "$pattern" . \
    --exclude-dir=.git \
    --exclude-dir=node_modules \
    --exclude-dir=dist \
    --exclude=ci.sh 2>/dev/null || true)
  if [ -n "$hits" ]; then
    echo "::error::$label found:"
    echo "$hits"
    fail=1
  else
    echo "ok: no $label"
  fi
}

# Common secret shapes. Add your own provider patterns here.
scan "private key material" "BEGIN [A-Z ]*PRIVATE KEY"
scan "GitHub token" "gh[pousr]_[A-Za-z0-9]{20,}"
scan "API key (oc_sk_)" "oc_sk_[A-Za-z0-9]+"
scan "AWS access key id" "AKIA[0-9A-Z]{16}"

# Absolute home directories leak a person's name on a public repository.
scan "personal absolute path" "/Users/[A-Za-z0-9._-]+/"

# Keep the template's placeholder from coming back after the repository is named.
scan "unreplaced template placeholder" "PROJECT_NAME"

# --- TODO: build + test your project ---
# Add the real commands below, for example:
#   npm ci && npm test
#   cargo build --locked && cargo test
# Keep this block: CI fails if this script exits non-zero.

if [ "$fail" -ne 0 ]; then
  exit 1
fi

echo "ci: all checks passed"

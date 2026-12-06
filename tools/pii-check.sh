#!/usr/bin/env bash
# Blocks commits/pushes that contain personal data or secrets.
# Usage: tools/pii-check.sh --staged | --range <git-range> | --all
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"

user="${USER:-$(id -un)}"
home="${HOME:-/home/$user}"
# Patterns are built at run time so this file never contains the values it looks for.
patterns=(
  "$home"
  "/home/$user"
  "$(git config user.email || true)"
)

case "${1:---staged}" in
  --staged) mapfile -t added < <(git diff --cached -U0 --no-color | grep -E '^\+[^+]' || true) ;;
  --range)  mapfile -t added < <(git log -p -U0 --no-color "$2" | grep -E '^\+[^+]' || true) ;;
  --all)    mapfile -t added < <(git grep -I -h '' -- . || true) ;;
  *) echo "usage: $0 --staged | --range <range> | --all" >&2; exit 2 ;;
esac

fail=0
for p in "${patterns[@]}"; do
  [ -n "$p" ] || continue
  if printf '%s\n' "${added[@]}" | grep -F -q -- "$p"; then
    echo "pii-check: found personal data pattern ($(printf '%s' "$p" | cut -c1-6)...)" >&2
    fail=1
  fi
done

# Personal config must never be tracked.
if git diff --cached --name-only 2>/dev/null | grep -E -q '(^|/)illogical-impulse/config\.json$'; then
  echo "pii-check: personal config.json is staged" >&2
  fail=1
fi

if command -v gitleaks >/dev/null 2>&1; then
  case "${1:---staged}" in
    --staged) gitleaks protect --staged --no-banner --redact || fail=1 ;;
    --range)  gitleaks detect --no-banner --redact --log-opts="$2" || fail=1 ;;
    --all)    gitleaks detect --no-banner --redact --no-git || fail=1 ;;
  esac
else
  echo "pii-check: gitleaks not installed, secret scan skipped" >&2
fi

exit "$fail"

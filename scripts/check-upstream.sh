#!/bin/bash
# Check whether ACK or KernelSU has something newer than UPSTREAM pins; nothing is fetched into a tree.
#
# Usage:  scripts/check-upstream.sh
# Exit codes: 0 = up to date, 1 = an update is available (or a check failed), 2 = network/parse error.
# Reports to $GITHUB_STEP_SUMMARY too when set (the weekly .github/workflows/upstream-check.yml).
# UPSTREAM_REF is either a release branch (android13-5.15-YYYY-MM) or the development branch itself.
# To move: scripts/update-upstream.sh <branch> (see README).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/UPSTREAM"
die() { echo "ERROR: $*" >&2; exit 2; }
out=(); update=0
say() { out+=("$1"); echo "$1"; }
gitiles() { curl -fsSL "$UPSTREAM_URL/+/refs/heads/$1/$2?format=TEXT" | base64 -d; }

heads=$(git ls-remote --heads "$UPSTREAM_URL" "refs/heads/$UPSTREAM_BRANCH*") || die "cannot list $UPSTREAM_URL"
newest=$(sed -n "s#.*refs/heads/\($UPSTREAM_BRANCH-[0-9]\{4\}-[0-9]\{2\}\)\$#\1#p" <<<"$heads" | sort | tail -1)
[ -n "$newest" ] || die "no $UPSTREAM_BRANCH-YYYY-MM release branch found"
tip=$(awk -v r="refs/heads/$UPSTREAM_BRANCH" '$2 == r {print $1}' <<<"$heads")
sub_of() { gitiles "$1" Makefile | sed -n 's/^SUBLEVEL = //p'; }
kmi_of() { gitiles "$1" build.config.common | sed -n 's/^KMI_GENERATION=//p'; }

say "pinned:  $UPSTREAM_REF ($UPSTREAM_VERSION, ${UPSTREAM_COMMIT:0:12})"
if [ "$UPSTREAM_REF" = "$UPSTREAM_BRANCH" ]; then
  say "tracking the $UPSTREAM_BRANCH development branch; newest release branch: $newest"
elif [[ "$newest" > "$UPSTREAM_REF" ]]; then
  update=1
  say "NEW ACK release branch: $newest (5.15.$(sub_of "$newest"), KMI_GENERATION=$(kmi_of "$newest"))"
  say "  -> scripts/update-upstream.sh $newest"
else
  say "newest release branch: $newest (no newer one)"
fi
cur=$(awk -v r="refs/heads/$UPSTREAM_REF" '$2 == r {print $1}' <<<"$heads")
if [ -n "$cur" ] && [ "$cur" != "$UPSTREAM_COMMIT" ]; then
  update=1; say "NEW commits on $UPSTREAM_REF: ${cur:0:12} -> scripts/update-upstream.sh $UPSTREAM_REF"
fi
[ "$UPSTREAM_REF" = "$UPSTREAM_BRANCH" ] || say "$UPSTREAM_BRANCH tip: ${tip:0:12} (5.15.$(sub_of "$UPSTREAM_BRANCH")), not a release; for information only"

ksu=$(git ls-remote --tags --sort=-v:refname "$KSU_URL" 'v*' | grep -v '\^{}' | head -1 | sed 's#.*refs/tags/##') \
  || die "cannot list $KSU_URL"
if [ "$ksu" != "$KSU_TAG" ]; then
  update=1; say "NEW KernelSU tag: $ksu (pinned $KSU_TAG) -> update KSU_TAG/KSU_COMMIT in UPSTREAM and the Manager on the device"
else
  say "KernelSU: $KSU_TAG is the newest tag"
fi

if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
  { echo "### Upstream check"; echo '```'; printf '%s\n' "${out[@]}"; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
fi
exit $update

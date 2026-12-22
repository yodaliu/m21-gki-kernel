#!/bin/bash
# Move the M21 patches onto a newer ACK commit/tag and refresh patches/, config/ and UPSTREAM.
#
# Usage:  scripts/update-upstream.sh <ref> [--accept-config]
#   <ref>  the development branch android13-5.15, a release branch (e.g. android13-5.15-2027-03), a tag or a commit SHA
#   --accept-config  write the olddefconfig result to config/m21.config instead of stopping for review
# Environment (optional): SRC (default $HOME/kernel-common), CLANG (default $HOME/toolchains/clang-r450784e)
#
# Exit codes: 0 = done, 2 = config changed (review config/m21.config.new), 1 = error/conflict.
# After a conflict: resolve it in $SRC, 'git am --continue', then run the script again with the same
# <ref>: it keeps the branch m21-<new sha> and continues after the patches already on it. A resume is
# only allowed for the same run: the new base and the SHA-256 of every input patch are recorded in
# <git dir>/m21-update-upstream when the branch is created, and must still match. An existing branch
# without that record, or with another base or patch set, stops the script; RESTART=1 drops the branch
# and starts again from the new base.
# After success: scripts/build.sh, scripts/verify-all-modules.py, boot test, then commit this repo.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/UPSTREAM"
REF=${1:?usage: $0 <tag|branch|commit> [--accept-config]}; ACCEPT=${2:-}
SRC=${SRC:-$HOME/kernel-common}; CLANG=${CLANG:-$HOME/toolchains/clang-r450784e}
export PATH=$CLANG/bin:$PATH
export GIT_COMMITTER_NAME=${GIT_COMMITTER_NAME:-$(git config user.name || echo m21-build)}
export GIT_COMMITTER_EMAIL=${GIT_COMMITTER_EMAIL:-$(git config user.email || echo m21-build@localhost)}
die() { echo "ERROR: $*" >&2; exit 1; }

if [ ! -d "$SRC/.git" ]; then git init -q "$SRC"; git -C "$SRC" remote add origin "$UPSTREAM_URL"; fi
[ ! -d "$(git -C "$SRC" rev-parse --absolute-git-dir)/rebase-apply" ] \
  || die "a 'git am' is in progress in $SRC: resolve it and run 'git am --continue' (or 'git am --abort') first"
[ -z "$(git -C "$SRC" status --short --untracked-files=no)" ] || die "$SRC has uncommitted changes"

# 1. fetch only the requested commit (shallow) plus the current base (needed for --3way)
case "$REF" in
  [0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]*) SPEC=$REF ;;
  android*-*-*_r*) SPEC=refs/tags/$REF ;;
  *) SPEC=refs/heads/$REF ;;
esac
git -C "$SRC" fetch -q --depth 1 origin "$SPEC" || die "cannot fetch $REF"
NEW=$(git -C "$SRC" rev-parse FETCH_HEAD^{commit})
git -C "$SRC" cat-file -e "$UPSTREAM_COMMIT^{commit}" 2>/dev/null || git -C "$SRC" fetch -q --depth 1 origin "$UPSTREAM_COMMIT"
echo "current base: $UPSTREAM_COMMIT ($UPSTREAM_VERSION)"
echo "new base:     $NEW ($REF)"

# 2. KMI guard: the stock vendor modules only work with the same KMI generation
NEWKMI=$(git -C "$SRC" show "$NEW:build.config.common" | sed -n 's/^KMI_GENERATION=//p')
NEWBR=$(git -C "$SRC" show "$NEW:build.config.constants" | sed -n 's/^BRANCH=//p')
[ "$NEWKMI" = "$KMI_GENERATION" ] || die "KMI_GENERATION changed ($KMI_GENERATION -> $NEWKMI): stock modules will not load"
[ "$NEWBR" = "$UPSTREAM_BRANCH" ] || die "BRANCH changed ($UPSTREAM_BRANCH -> $NEWBR)"
VER=$(git -C "$SRC" show "$NEW:Makefile" | awk '/^VERSION =/{v=$3}/^PATCHLEVEL =/{p=$3}/^SUBLEVEL =/{s=$3}END{print v"."p"."s}')
echo "new version:  $VER, KMI generation $NEWKMI"

# 3. replay the patches on the new base
BR=m21-${NEW:0:12}
STATE=$(git -C "$SRC" rev-parse --absolute-git-dir)/m21-update-upstream
want_state() { echo "base $NEW $BR"; (cd "$ROOT/patches" && sha256sum -- *.patch); }
if [ "${RESTART:-}" != 1 ] && git -C "$SRC" rev-parse -q --verify "refs/heads/$BR" >/dev/null; then
  # only resume the run that created the branch: same base, same patch files (a patch with the same
  # subject but other content must not count as applied)
  [ -f "$STATE" ] || die "$BR exists but was not started by this script run (no $STATE); RESTART=1 rebuilds it"
  cmp -s "$STATE" <(want_state) || die "$BR was started from another base or patch set (see $STATE); RESTART=1 rebuilds it"
  git -C "$SRC" switch -q "$BR"
  git -C "$SRC" merge-base --is-ancestor "$NEW" HEAD || die "$BR does not start at $NEW (RESTART=1 rebuilds it)"
  echo "continuing on the existing branch $BR (RESTART=1 starts again from $NEW)"
else
  git -C "$SRC" switch -q -C "$BR" "$NEW"
  want_state > "$STATE"
fi
mapfile -t DONE < <(git -C "$SRC" log --reverse --format=%s "$NEW..HEAD")
i=0
for p in "$ROOT"/patches/*.patch; do
  subj=$(git -C "$SRC" mailinfo /dev/null /dev/null < "$p" | sed -n 's/^Subject: //p')
  if [ $i -lt ${#DONE[@]} ]; then
    [ "${DONE[$i]}" = "$subj" ] || die "commit $((i + 1)) on $BR is '${DONE[$i]}', expected '$subj' (RESTART=1 starts again)"
    echo "already applied: $(basename "$p")"; i=$((i + 1)); continue
  fi
  git -C "$SRC" am -q --3way "$p" || die "conflict in $(basename "$p"): resolve in $SRC, 'git am --continue', then re-run this script with ref $NEW"
  echo "applied: $(basename "$p")"; i=$((i + 1))
done
[ $i -ge ${#DONE[@]} ] || die "$BR has ${#DONE[@]} commits on top of $NEW but there are only $i patches"
# write the new series next to the old one; it replaces patches/ only once the config step below passed,
# so a failure leaves patches/, UPSTREAM and the resume record as they were (re-run with the same <ref>)
T=$(mktemp -d); NP=$(mktemp -d "$ROOT/patches.new.XXXXXX"); trap 'rm -rf "$T" "$NP"' EXIT
# the numbers are kept when a leading patch was dropped (the docs refer to patches by number)
first=$(basename "$(ls "$ROOT"/patches/*.patch | head -1)"); first=$((10#${first%%-*}))
git -C "$SRC" format-patch -q -N --start-number "$first" --zero-commit --no-signature "$NEW..HEAD" -o "$NP"
n_new=$(find "$NP" -name '*.patch' | wc -l)
[ "$n_new" = "$i" ] || die "format-patch wrote $n_new patches, expected $i"

# 4. config: carry config/m21.config forward with olddefconfig and report any change
cp "$ROOT/config/m21.config" "$T/.config"
make -s -C "$SRC" O="$T" ARCH=arm64 LLVM=1 BRANCH="$UPSTREAM_BRANCH" KMI_GENERATION="$KMI_GENERATION" olddefconfig >/dev/null \
  || die "olddefconfig failed on $BR; patches/ and UPSTREAM are unchanged: fix it and re-run with ref $NEW"
sed -i '/^# Linux\/arm64 .* Kernel Configuration/d' "$T/.config"
cfgchange=0
if ! diff -q <(grep '^CONFIG_\|^# CONFIG_' "$ROOT/config/m21.config") <(grep '^CONFIG_\|^# CONFIG_' "$T/.config") >/dev/null; then
  cfgchange=1
  echo "config changes from olddefconfig:"
  diff <(grep '^CONFIG_\|^# CONFIG_' "$ROOT/config/m21.config") <(grep '^CONFIG_\|^# CONFIG_' "$T/.config") | grep '^[<>]' | head -40 || true
fi
grep -qx 'CONFIG_I2C_GPIO=y' "$T/.config" || die "CONFIG_I2C_GPIO=y got lost (required on M21)"

# 5. the new series and base, then the resume record (the run is complete)
rm -f "$ROOT"/patches/*.patch; mv "$NP"/*.patch "$ROOT/patches/"
sed -i -e "s|^UPSTREAM_REF=.*|UPSTREAM_REF=$REF|" -e "s|^UPSTREAM_COMMIT=.*|UPSTREAM_COMMIT=$NEW|" \
       -e "s|^UPSTREAM_VERSION=.*|UPSTREAM_VERSION=$VER|" "$ROOT/UPSTREAM"
rm -f "$STATE"
echo "UPSTREAM updated; patches regenerated; source tree on branch $BR"
if [ $cfgchange = 1 ]; then
  if [ "$ACCEPT" = --accept-config ]; then cp "$T/.config" "$ROOT/config/m21.config"; echo "config/m21.config updated"
  else cp "$T/.config" "$ROOT/config/m21.config.new"; echo "review config/m21.config.new, then mv it to config/m21.config"; exit 2; fi
fi
echo "next: scripts/build.sh && verify && boot test (see README)"

#!/bin/bash
# Rebuild the stock vendor modules of FiiO M21 FW 1.1.1: the Qualcomm ones from public sources, the
# FiiO/Quectel ones from vendor/fiio-modules.
#   1. msm-kernel with gki_defconfig + vendor/bengal_GKI.config + vendor/bengal-m21.config  -> in-tree modules
#   2. each techpack as an external module against that build                                -> techpack modules
#   3. the FiiO/Quectel modules reconstructed in vendor/fiio-modules (last step of "techpacks")
# Sources come from scripts/fetch-vendor-sources.sh.  Output: $VOUT/kernel (in-tree) and $VDIST (all .ko).
# The rebuilt modules are compared with stock (scripts/compare-vendor-modules.py) and carry the fixes in
# vendor/BUGS.md; the regular M21 kernel also loads the stock ones.
# Usage: build-vendor-modules.sh [kernel|techpacks|all]   (default all)
# TP_ONLY="audio kgsl": build only these techpacks; the others must be up to date (see tp_inputs), or dist is not touched.
# SLIM=1: for main's slim kernel (VARIANT=slim scripts/build.sh), whose KMI CRCs differ from stock: also merges
# vendor/bengal-m21-slim.config and uses vendor/symvers/quectel-slim.symvers; output in $VWORK/{out,dist}-slim.
# The modules then replace every stock module, so they are needed, not just for comparison.
set -eu
HERE=$(cd "$(dirname "$0")/.." && pwd)
SLIM=${SLIM:-}
SFX=${SLIM:+-slim}
VWORK=${VWORK:-$HOME/m21-vendor}
VOUT=${VOUT:-$VWORK/out$SFX}
VDIST=${VDIST:-$VWORK/dist$SFX}
CLANG=${CLANG:-$HOME/toolchains/clang-r450784e}
JOBS=${JOBS:-$(nproc)}
SRC=$VWORK/kernel_platform/msm-kernel
V=$VWORK/vendor/qcom/opensource
LOG=$VOUT/logs
STAGE=${1:-all}

[ -d "$SRC" ] || { echo "missing $SRC: run scripts/fetch-vendor-sources.sh first" >&2; exit 1; }
"$CLANG/bin/clang" --version | grep -q 'r450784e' || { echo "need clang r450784e at $CLANG" >&2; exit 1; }
export PATH=$CLANG/bin:$PATH
mkdir -p "$VOUT/kernel" "$LOG" "$VDIST"
# pahole >= 1.22 emits BTF kinds (enum64, decl/type tags) that 5.15.41's resolve_btfids/libbpf cannot load
# ("load BTF from vmlinux: Invalid argument"); 5.15.41 passes no flags to turn them off, so wrap pahole.
PAHOLE_W=$VOUT/pahole-5.15
cat > "$PAHOLE_W" <<'EOF'
#!/bin/sh
[ "$1" = --version ] && exec pahole --version
exec pahole --skip_encoding_btf_enum64 --skip_encoding_btf_decl_tag --skip_encoding_btf_type_tag "$@"
EOF
chmod +x "$PAHOLE_W"
# KCFLAGS as in msm-kernel build.config.common (qcacld keys its cfg80211 MLO API on it)
K=(make -C "$SRC" O="$VOUT/kernel" ARCH=arm64 LLVM=1 LLVM_IAS=1 -j"$JOBS" KCFLAGS=-D__ANDROID_COMMON_KERNEL__
   PAHOLE="$PAHOLE_W")

# vendor/patches/<checkout path>/*.patch: upstream fixes the stock modules carry beyond the pinned commit, and
# FiiO/Quectel changes reconstructed from the stock modules.  The series applies to the commit pinned in
# vendor/SOURCES; its result is computed in a temporary index, and the files it adds, changes or deletes
# are then written into the working tree.  A file is only written when it holds the pinned version, what
# the last run wrote (recorded in <git dir>/m21-vendor-patches) or already the result, and has nothing
# staged: anything else is a local edit, and the build stops before writing anything, in any checkout.
#   vendor_patches check <dir>   compute and verify (no writes)     vendor_patches write <dir>   update
vendor_patches() {
  local mode=$1 dir=$2 pd="$HERE/vendor/patches/$2" ps base tree idx rec w f c t r m bad=() changed=()
  [ -d "$pd" ] || return 0
  ps=("$pd"/*.patch)
  base=$(awk -F'|' -v d="$dir" '{sub(/\r$/, "")} $1 == d {print $3}' "$HERE/vendor/SOURCES")
  [ -n "$base" ] || { echo "$dir: not in vendor/SOURCES" >&2; exit 1; }
  w=$VWORK/$dir
  idx=$(mktemp)
  tree=$(cd "$w" && export GIT_INDEX_FILE=$idx && git read-tree "$base" &&
         git apply --cached "${ps[@]}" && git write-tree) || { rm -f "$idx"; echo "$dir: the series does not apply to $base" >&2; exit 1; }
  rm -f "$idx"
  rec=$(cd "$w" && realpath -m "$(git rev-parse --git-path m21-vendor-patches)")
  blob() { git -C "$w" rev-parse -q --verify "$1:$2" || echo -; }        # <tree-ish> <path>; "-" if absent
  # every path the series adds, changes or deletes, and every path the last run wrote
  for f in $( { git -C "$w" diff --name-only --no-renames "$base" "$tree"; cut -d' ' -f1 "$rec" 2>/dev/null || true; } | sort -u); do
    # a symbolic link on the path (the file or a directory above it) would send the write outside the checkout
    if [ -n "$(vendor_patch_link "$w" "$f")" ]; then bad+=("$f (symbolic link: $(vendor_patch_link "$w" "$f"))"); continue; fi
    if [ -e "$w/$f" ]; then c=$(cd "$w" && git hash-object --no-filters -- "$f"); else c=-; fi
    t=$(blob "$tree" "$f")
    [ "$c" = "$t" ] && continue
    r=$(awk -v f="$f" '$1 == f {print $2}' "$rec" 2>/dev/null || true)
    if [ "$c" != "$(blob "$base" "$f")" ] && [ "$c" != "${r:-none}" ]; then bad+=("$f")
    elif ! git -C "$w" diff --cached --quiet HEAD -- "$f"; then bad+=("$f (staged)")
    else changed+=("$f"); fi
  done
  if [ ${#bad[@]} -gt 0 ]; then
    echo "$dir: local changes, nothing was written (restore them to $base, or commit them as a patch):" >&2
    printf '  %s\n' "${bad[@]}" >&2
    exit 1
  fi
  [ "$mode" = write ] || return 0
  for f in "${changed[@]}"; do
    t=$(blob "$tree" "$f")
    if [ "$t" = - ]; then rm -f "$w/$f"; continue; fi
    mkdir -p "$(dirname "$w/$f")"
    # written next to the file and renamed over it: a link that appeared since the check is replaced, not followed
    git -C "$w" cat-file blob "$t" > "$w/$f.m21-new"
    m=$(git -C "$w" ls-tree "$tree" -- "$f" | cut -c1-6)
    if [ "$m" = 100755 ]; then chmod +x "$w/$f.m21-new"; else chmod -x "$w/$f.m21-new"; fi
    mv -fT "$w/$f.m21-new" "$w/$f"
  done
  # recorded even when nothing had to be written, or the next change to the series would look like a local edit
  git -C "$w" diff --name-only --no-renames "$base" "$tree" | while read -r f; do echo "$f $(blob "$tree" "$f")"; done > "$rec"
  [ ${#changed[@]} -eq 0 ] || echo "$dir: applied ${#ps[@]} patches (${#changed[@]} files written)"
}
apply_vendor_patches() { vendor_patches check "$1"; vendor_patches write "$1"; }
# vendor_patch_link <checkout> <path>: the first symbolic link among <path> and its parent directories, if any
vendor_patch_link() {
  local p=$2
  while [ -n "$p" ] && [ "$p" != . ]; do
    [ -L "$1/$p" ] && { echo "$p"; return 0; }
    p=$(dirname "$p")
  done
}

build_kernel() {
  apply_vendor_patches kernel_platform/msm-kernel
  # lets the host tool extract-cert build with OpenSSL 3; made against ACK, whose file is a few lines off
  # msm-kernel's, hence patch(1) with fuzz, not git apply
  local p=$HERE/vendor/patches/extract-cert-openssl3.patch
  if ! patch -d "$SRC" -p1 -R -F3 --dry-run -s < "$p" >/dev/null 2>&1; then
    patch -d "$SRC" -p1 -F3 -N -s < "$p"
  fi
  "${K[@]}" gki_defconfig > "$LOG/kernel-config.log"
  (cd "$SRC" && scripts/kconfig/merge_config.sh -m -O "$VOUT/kernel" "$VOUT/kernel/.config" \
      arch/arm64/configs/vendor/bengal_GKI.config "$HERE/vendor/bengal-m21.config" \
      ${SLIM:+"$HERE/vendor/bengal-m21-slim.config"} >> "$LOG/kernel-config.log")
  "${K[@]}" olddefconfig >> "$LOG/kernel-config.log"
  echo "kernel: building in-tree modules (log: $LOG/kernel.log)"
  "${K[@]}" modules > "$LOG/kernel.log" 2>&1 || { tail -20 "$LOG/kernel.log"; exit 1; }
  echo "kernel: $(find "$VOUT/kernel" -name '*.ko' | wc -l) modules"
}

# GNU make >= 4.3 reads tab-indented lines after a rule as recipe lines; several techpack Kbuild files
# indent 'include'/assignments with tabs inside ifeq blocks.  Re-indent with spaces (no code change).
# Kbuild files that define rules keep their tab-indented recipe lines; only directives are re-indented there.
# A bare 'export' (export every variable) makes make >= 4.4 expand kbuild's rule macros into each recipe's
# environment (error "prerequisites cannot be defined in recipes" and near-endless runs); every audio
# sub-Kbuild includes its own config/*.conf, so the bare exports are dropped.
untab() {
  local f
  while IFS= read -r -d '' f; do
    sed -i -E '/^[[:space:]]*export[[:space:]]*$/d' "$f"
    if grep -qE '^[^[:space:]#][^=]*[^:=]:([^=]|$)' "$f"; then
      sed -i -E 's/^\t+((include|ifeq|ifneq|ifdef|ifndef|else|endif|export|[A-Za-z_][A-Za-z0-9_-]*[[:space:]]*[:+?]?=))/    \1/' "$f"
    else
      sed -i -E 's/^\t+/    /' "$f"
    fi
  done < <(find "$1" -name Kbuild -print0)
}

TP_FAILED=()
TP_DIRS=()      # name:dir of every techpack, built this run or not (for the variant check before dist)
VARIANT_TAG=${SLIM:+slim}; VARIANT_TAG=${VARIANT_TAG:-regular}
STAMP=.m21-variant   # written into a techpack's tree after it builds: techpacks build in the shared source trees
# what a techpack's build takes from this repo and the kernel stage, as one hash: the variant, the kernel's
# Module.symvers, vendor/SOURCES, vendor/symvers, the FiiO headers other techpacks copy interfaces from
# (vendor/fiio-modules/include), the patch series of its checkout, and for fiio its whole source tree.
# The stamp holds "<variant> <hash>"; dist takes only techpacks whose stamp matches the current inputs, so
# a TP_ONLY run cannot combine modules built from different revisions (msm_drm and fiio_primary_modules
# share structures that no CRC covers).
tp_inputs() {  # tp_inputs <name> <dir>
  local n=$1 d=$2 pd
  {
    echo "$VARIANT_TAG"
    sha256sum < "$VOUT/kernel/Module.symvers"
    cd "$HERE"
    find vendor/SOURCES vendor/symvers vendor/fiio-modules/include -type f | LC_ALL=C sort | xargs sha256sum
    for pd in $(cd vendor/patches && find vendor -name '*.patch' -printf '%h\n' | LC_ALL=C sort -u); do
      case "$d/" in "$VWORK/$pd/"*) find "vendor/patches/$pd" -type f | LC_ALL=C sort | xargs sha256sum ;; esac
    done
    if [ "$n" = fiio ]; then find vendor/fiio-modules -type f | LC_ALL=C sort | xargs sha256sum; fi
  } | sha256sum | cut -c1-16
}
tp_selected() { [ -z "${TP_ONLY:-}" ] || [[ " $TP_ONLY " == *" $1 "* ]]; }   # TP_ONLY="audio kgsl": only these
tp() {  # tp <name> <dir> [kbuild args...]; a failure is recorded and stops the script before dist
  local n=$1 d=$2 rc=0 inputs; shift 2
  TP_DIRS+=("$n:$d")
  tp_selected "$n" || return 0
  untab "$d"
  rm -f "$d/$STAMP"
  inputs=$(tp_inputs "$n" "$d")    # taken before the build: an edit during it makes the result stale
  "${K[@]}" M="$d" KERNEL_SRC="$SRC" modules "$@" > "$LOG/$n.log" 2>&1 || rc=$?
  if [ $rc = 0 ]; then
    echo "$VARIANT_TAG $inputs" > "$d/$STAMP"
    echo "ok     $n: $(find "$d" -name '*.ko' | wc -l) modules"
  else
    echo "FAIL   $n (make exit $rc, log: $LOG/$n.log)"
    grep -m3 -E 'error:|No rule' "$LOG/$n.log" | sed 's/^/         /' || true
    TP_FAILED+=("$n")
  fi
}
sym() { echo "$V/$1/Module.symvers"; }

build_techpacks() {
  [ -f "$VOUT/kernel/Module.symvers" ] || { echo "build the kernel stage first" >&2; exit 1; }
  local pd pds
  pds=$(cd "$HERE/vendor/patches" && find vendor -name '*.patch' -printf '%h\n' | sort -u)
  # every checkout is verified before any is written
  for pd in $pds; do vendor_patches check "$pd"; done
  for pd in $pds; do vendor_patches write "$pd"; done
  # mmrm_test_module's source (test/) is not public; build the driver only
  [ -f "$V/mmrm-driver/test/Kbuild" ] || { mkdir -p "$V/mmrm-driver/test"; : > "$V/mmrm-driver/test/Kbuild"; }
  tp securemsm "$V/securemsm-kernel" SSG_MODULE_ROOT="$V/securemsm-kernel" BOARD_PLATFORM=bengal
  tp mmrm "$V/mmrm-driver" MMRM_ROOT="$V/mmrm-driver" BOARD_PLATFORM=bengal
  # khaje WLAN platform (WCN3990 over SNOC); qcacld picks its bus (CONFIG_ROME_IF=snoc) from the same options
  local wp=(CONFIG_CNSS_OUT_OF_TREE=y CONFIG_ICNSS2=m CONFIG_ICNSS2_QMI=y CONFIG_CNSS_GENL=m
            CONFIG_WCNSS_MEM_PRE_ALLOC=m CONFIG_CNSS_UTILS=m CONFIG_CNSS_QMI_SVC=m)
  tp wlan-platform "$V/wlan/platform" WLAN_PLATFORM_ROOT="$V/wlan/platform" "${wp[@]}" \
     KBUILD_EXTRA_SYMBOLS="$(sym securemsm-kernel)"
  # qca_cld3_wlan.ko (Android renames wlan.ko); khaje pairs with WCN3990 = profile "adrastea".
  # Stock is a user build (no crash inject/pktlog/dup-detect debug) with WLAN_CTRL_NAME set,
  # which adds the qcwlanstate char device the framework uses for Wi-Fi on/off.
  tp wlan "$V/wlan/qcacld-3.0" WLAN_ROOT="$V/wlan/qcacld-3.0" WLAN_COMMON_ROOT=cmn \
     TARGET_BUILD_VARIANT=user WLAN_CTRL_NAME=wlan \
     WLAN_COMMON_INC="$V/wlan/qcacld-3.0/cmn" WLAN_FW_API="$V/wlan/fw-api" WLAN_PLATFORM_INC="$V/wlan/platform/inc" \
     WLAN_PROFILE=adrastea MODNAME=wlan DEVNAME=wlan CONFIG_QCA_CLD_WLAN=m BOARD_PLATFORM=bengal "${wp[@]}" \
     KBUILD_EXTRA_SYMBOLS="$(sym wlan/platform)"
  tp bt "$V/bt-kernel" BT_ROOT="$V/bt-kernel" CONFIG_MSM_BT_POWER=m CONFIG_BTFM_SLIM=m CONFIG_I2C_RTC6226_QCA=m \
     KBUILD_EXTRA_SYMBOLS="$(sym wlan/platform)"
  tp audio "$V/audio-kernel" AUDIO_ROOT="$V/audio-kernel" MODNAME=audio
  tp kgsl "$V/graphics-kernel" KGSL_PATH="$V/graphics-kernel" MODNAME=msm_kgsl BOARD_PLATFORM=bengal
  # msm_drm imports fiio_device_register/fiio_device_get_data_by_name from the FiiO private module
  # fiio_primary_modules, which is only built in the fiio-modules pass below; vendor/symvers/fiio-private.symvers
  # holds its export CRCs (the same as the rebuilt module's)
  tp display "$V/display-drivers/msm" DISPLAY_ROOT="$V/display-drivers" MODNAME=msm_drm BOARD_PLATFORM=bengal \
     KBUILD_EXTRA_SYMBOLS="$(sym mmrm-driver) $(sym securemsm-kernel) $HERE/vendor/symvers/fiio-private.symvers"
  tp video "$V/video-driver" VIDEO_ROOT="$V/video-driver" MODNAME=msm_video BOARD_PLATFORM=bengal \
     KBUILD_EXTRA_SYMBOLS="$(sym mmrm-driver)"
  # camera.ko imports from gpiolib-quectel and quectel_cci_driver, built in the fiio-modules pass below;
  # vendor/symvers/quectel.symvers holds their export CRCs (quectel-slim.symvers for SLIM=1: the CRCs follow the KMI)
  tp camera "$V/camera-kernel" CAMERA_KERNEL_ROOT="$V/camera-kernel" KERNEL_ROOT="$SRC" MODNAME=camera BOARD_PLATFORM=bengal \
     KBUILD_EXTRA_SYMBOLS="$HERE/vendor/symvers/quectel$SFX.symvers"
  tp dataipa "$V/dataipa" KBUILD_EXTRA_SYMBOLS="$(sym securemsm-kernel)"
  tp rmnet-core "$V/datarmnet/core" KBUILD_EXTRA_SYMBOLS="$(sym dataipa)"
  tp rmnet-wlan "$V/datarmnet-ext/wlan" RMNET_CORE_PATH="$V/datarmnet/core" RMNET_CORE_INC_DIR="$V/datarmnet/core" \
     KBUILD_EXTRA_SYMBOLS="$(sym datarmnet/core)"
  tp nfc "$VWORK/vendor/nxp/opensource/driver" NFC_ROOT="$VWORK/vendor/nxp/opensource/driver" CONFIG_NXP_NFC_I2C=m \
     KBUILD_EXTRA_SYMBOLS="$(sym securemsm-kernel)"
  # (skipped with a TP_ONLY that leaves fiio out, so the last fiio build is kept)
  tp_selected fiio || TP_DIRS+=("fiio:$VWORK/fiio-modules")
  if tp_selected fiio; then
    # FiiO/Quectel modules reconstructed from the stock binaries (vendor/fiio-modules), built out of
    # the repo in one pass, so the others resolve their imports from fiio_primary_modules
    rm -rf "$VWORK/fiio-modules"; cp -r "$HERE/vendor/fiio-modules" "$VWORK/fiio-modules"
    # without the stock firmware the modules are built for comparison only: the marker follows them into
    # dist and scripts/mkimg.sh refuses to pack them
    local zero_fw=
    # the FPGA bitstream and the touch firmware are not kept in the repo: their headers are generated from the
    # local stock modules
    gwko=$(find "$VWORK/stock/" -name gw-fpga.ko 2>/dev/null | head -1)
    if [ -z "$gwko" ]; then
      echo "warning: no stock gw-fpga.ko under $VWORK/stock, building gw-fpga with a zero FPGA bitstream" >&2
      zero_fw="gw-fpga.ko (FPGA bitstream)"
    fi
    hynko=$(find "$VWORK/stock/" -name hynitron_touch.ko 2>/dev/null | head -1)
    if [ -z "$hynko" ]; then
      echo "warning: no stock hynitron_touch.ko under $VWORK/stock, building it with zero touch firmware" >&2
      zero_fw="${zero_fw:+$zero_fw, }hynitron_touch.ko (touch firmware)"
    fi
    [ -z "$zero_fw" ] || echo "$zero_fw" > "$VWORK/fiio-modules/COMPARISON_ONLY"
    python3 "$HERE/scripts/module-firmware.py" extract gw-fpga "${gwko:--}" "$VWORK/fiio-modules/fpga/gowin/gw_fpga_firmware.h"
    python3 "$HERE/scripts/module-firmware.py" extract hynitron "${hynko:--}" "$VWORK/fiio-modules/input/touchscreen/hynitron_cst/hyn_chips"
    tp fiio "$VWORK/fiio-modules"
  fi
}

case $STAGE in
  kernel) build_kernel ;;
  techpacks) build_techpacks ;;
  all) build_kernel; build_techpacks ;;
  *) echo "usage: $0 [kernel|techpacks|all]" >&2; exit 2 ;;
esac

# the kernel stage only updates $VOUT/kernel: dist is assembled by the techpacks stage, which checks its sources
if [ "$STAGE" = kernel ]; then
  echo "kernel stage done: $VOUT/kernel; $VDIST is left as it was (run the techpacks stage to update it)"
  exit 0
fi

# dist takes every techpack's .ko from its source tree, which holds what built it last: a TP_ONLY run for
# one variant after a run for the other, or after the repo changed, would mix modules (see tp_inputs)
stale=()
for e in "${TP_DIRS[@]}"; do
  [ "$(cat "${e#*:}/$STAMP" 2>/dev/null)" = "$VARIANT_TAG $(tp_inputs "${e%%:*}" "${e#*:}")" ] || stale+=("${e%%:*}")
done
if [ ${#stale[@]} -gt 0 ] && [ ${#TP_FAILED[@]} = 0 ]; then
  echo "ERROR: not built for the $VARIANT_TAG kernel from the current sources: ${stale[*]};" \
       "rebuild them (TP_ONLY=\"${stale[*]}\"${SLIM:+ SLIM=1}); $VDIST is left as it was" >&2
  exit 1
fi

if [ ${#TP_FAILED[@]} -gt 0 ]; then
  echo "ERROR: techpacks failed: ${TP_FAILED[*]}; $VDIST is left as it was" >&2
  exit 1
fi
rm -rf "$VDIST"; mkdir -p "$VDIST"
find "$VOUT/kernel" "$V" "$VWORK/vendor/nxp" "$VWORK/fiio-modules" -name '*.ko' -exec cp {} "$VDIST/" \;
# file names as shipped on the device
[ -f "$VDIST/wlan.ko" ] && mv "$VDIST/wlan.ko" "$VDIST/qca_cld3_wlan.ko"
if [ -f "$VWORK/fiio-modules/COMPARISON_ONLY" ]; then
  cp "$VWORK/fiio-modules/COMPARISON_ONLY" "$VDIST/"
  echo "note: built without stock firmware ($(cat "$VDIST/COMPARISON_ONLY")): for comparison only, not packable"
fi
# what scripts/mkimg.sh packs must be this set: a module copied in later is refused there
{ echo "# m21 dist $VARIANT_TAG"; (cd "$VDIST" && sha256sum -- *.ko); } > "$VDIST/m21-dist.sha256"
echo "dist: $(ls "$VDIST"/*.ko | wc -l) modules in $VDIST"

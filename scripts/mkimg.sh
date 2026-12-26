#!/bin/bash
# Pack partition images that carry the rebuilt vendor modules (scripts/build-vendor-modules.sh):
#   vendor_dlkm (SLIM=1: and system_dlkm)  stock ext4 tree, every .ko replaced by its rebuilt copy (debug info
#                             stripped), stock SELinux labels, UUID, hash seed, size and inode count; AVB hashtree
#   vendor_boot               stock image with the .ko files in its ramdisk replaced; AVB hash footer
#   vbmeta                    stock vbmeta with the descriptors above replaced (signature goes stale:
#                             accepted on an unlocked bootloader only)
#   SLIM=1: boot              boot.img from the slim Image (scripts/pack.sh)
# Default: for main's regular kernel, whose KMI matches stock. Only the vendor modules change; boot is the one
# from main's scripts/build.sh + pack.sh, and system_dlkm (GKI zram, zsmalloc) stays stock.
# SLIM=1: for main's slim kernel (VARIANT=slim scripts/build.sh), whose KMI CRCs differ from stock, so every
# module must be the rebuilt one (SLIM=1 scripts/build-vendor-modules.sh), the GKI ones in system_dlkm included.
# Every layout value (sizes, salts, UUIDs, props, mkbootimg arguments) is read from the stock images at run time;
# nothing from the firmware is kept in the repo. mmrm_test_module (no source) always stays the stock file,
# even if VDIST has one; it is blocklisted and never loads. Every other .ko in a repacked partition must be
# replaced (duplicates included); gw-fpga and hynitron_touch must carry the stock firmware data
# (scripts/module-firmware.py check), and scripts/verify-all-modules.py must pass on the packed trees
# (SLIM=1 only: the known CRC findings of the stock mmrm_test_module in vendor_dlkm, each with its stock and
# slim CRC, are tolerated; the regular kernel matches stock and tolerates none) before anything is written
# to OUT. Nothing is flashed.
#
# Usage: [SLIM=1] scripts/mkimg.sh
# Environment (optional):
#   FW             stock firmware (extracted/*.img, vb/vbmeta.img)   default: $HOME/m21-fw
#   VDIST          rebuilt vendor modules                           default: $HOME/m21-vendor/dist (SLIM=1: dist-slim)
#   KOUT           kernel build output the modules are checked against (and SLIM=1: boot is packed from)
#                                                                   default: $HOME/out-m21 (SLIM=1: $HOME/out-m21-slim)
#   OUT            output directory                                 default: $HOME/m21-vendor/images (SLIM=1: images-slim)
#   AVBTOOL, MKBOOTIMG_DIR, CLANG                                   defaults: ~/tools/avbtool.py, ~/tools/mkbootimg,
#                                                                   ~/toolchains/clang-r450784e
# Needs debugfs, mke2fs, e2fsck, dumpe2fs (e2fsprogs), fakeroot, lz4, python3.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
SLIM=${SLIM:-}; SFX=${SLIM:+-slim}
FW=${FW:-$HOME/m21-fw}; VDIST=${VDIST:-$HOME/m21-vendor/dist$SFX}; KOUT=${KOUT:-$HOME/out-m21$SFX}
ALLOW_STOCK=mmrm_test_module.ko   # no source; blocklisted on the device; always the stock file
# SLIM=1: the vmlinux CRCs the slim KMI changes for the stock mmrm_test_module, as symbol:stock:slim
# (the regular kernel matches stock, so it tolerates nothing)
MMRM_SLIM_CRCS="module_layout:0x0222dd63:0xe8c496b5 clk_get:0x1140fc73:0x2e8f1de1
  kmalloc_caches:0xea0fd5fe:0xcb682111 platform_driver_unregister:0xb68b66dd:0x1ea020c2
  kmem_cache_alloc_trace:0x5239aaef:0xed2c7607 _dev_info:0x6aefebc3:0xafeff682
  of_device_is_compatible:0xb953c4ef:0x3e444972 __platform_driver_register:0xfc45e713:0x4698d57e
  devm_kmalloc:0x8dbcad91:0x0f9bc9e3 of_property_read_string_helper:0xb97233e8:0x7dae473b
  of_property_read_u32_index:0x13b3fcf3:0x2925bf64"
OUT=${OUT:-$HOME/m21-vendor/images$SFX}
AVBTOOL=${AVBTOOL:-$HOME/tools/avbtool.py}; MKBOOTIMG_DIR=${MKBOOTIMG_DIR:-$HOME/tools/mkbootimg}
CLANG=${CLANG:-$HOME/toolchains/clang-r450784e}
E2=/usr/sbin; [ -x $E2/debugfs ] || E2=$(dirname "$(command -v debugfs)")
die() { echo "ERROR: $*" >&2; exit 1; }
avb() { python3 "$AVBTOOL" "$@"; }
for f in $FW/extracted/{vendor_dlkm,system_dlkm,vendor_boot}.img $FW/vb/vbmeta.img "$AVBTOOL" \
         "$MKBOOTIMG_DIR/mkbootimg.py" "$KOUT/.config" "$KOUT/vmlinux.symvers" \
         ${SLIM:+"$KOUT/arch/arm64/boot/Image"}; do
  [ -f "$f" ] || die "missing $f"; done
[ -n "$(ls "$VDIST"/*.ko 2>/dev/null)" ] || die "no modules in $VDIST (run ${SLIM:+SLIM=1 }scripts/build-vendor-modules.sh)"
# the set build-vendor-modules.sh assembled, for this variant: no module added, replaced or left out since
[ -f "$VDIST/m21-dist.sha256" ] || die "$VDIST has no m21-dist.sha256 (assembled by an older build-vendor-modules.sh?); rerun ${SLIM:+SLIM=1 }scripts/build-vendor-modules.sh techpacks"
vtag=regular; [ -z "$SLIM" ] || vtag=slim
[ "$(head -1 "$VDIST/m21-dist.sha256")" = "# m21 dist $vtag" ] ||
  die "$VDIST was assembled for another variant ($(head -1 "$VDIST/m21-dist.sha256"))"
(cd "$VDIST" && sed 1d m21-dist.sha256 | sha256sum --quiet --check --strict -) ||
  die "modules in $VDIST changed since it was assembled; rerun ${SLIM:+SLIM=1 }scripts/build-vendor-modules.sh techpacks"
[ "$(cd "$VDIST" && ls -- *.ko | LC_ALL=C sort)" = "$(sed 1d "$VDIST/m21-dist.sha256" | sed 's/^[0-9a-f]*  //' | LC_ALL=C sort)" ] ||
  die "$VDIST holds modules that are not in m21-dist.sha256"
[ ! -f "$VDIST/COMPARISON_ONLY" ] || die "$VDIST was built without stock firmware ($(cat "$VDIST/COMPARISON_ONLY"));" \
  "it is for comparison only: put the stock modules under \$VWORK/stock and rebuild the techpacks"
# a slim set and a regular set differ in the KMI CRCs: KOUT must be the matching kernel
grep -q '^CONFIG_DEBUG_INFO_BTF_MODULES=y' "$KOUT/.config" && kslim= || kslim=1   # slim turns it off
[ "$kslim" = "${SLIM:+1}" ] || die "KOUT=$KOUT is a ${kslim:+slim}${kslim:-regular} kernel; use ${SLIM:+SLIM=1 with }a matching KOUT"
GKI=(); PARTS=(vendor_dlkm vendor_boot); IMGS=(vendor_dlkm vendor_boot vbmeta)
if [ -n "$SLIM" ]; then
  GKI=("$KOUT/drivers/block/zram/zram.ko" "$KOUT/mm/zsmalloc.ko")
  for f in "${GKI[@]}"; do [ -f "$f" ] || die "missing $f: build the modules of the slim kernel (command in vendor/README_EN.md, \"Modules for the slim kernel\")"; done
  PARTS+=(system_dlkm); IMGS+=(system_dlkm boot-slim)
fi

W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/strip"
for f in "$VDIST"/*.ko ${GKI[@]+"${GKI[@]}"}; do "$CLANG/bin/llvm-strip" --strip-debug -o "$W/strip/$(basename "$f")" "$f"; done
for b in $ALLOW_STOCK; do
  [ ! -f "$W/strip/$b" ] || { rm "$W/strip/$b"; echo "note: $b in $VDIST is ignored: the stock file is kept"; }
done
echo "stripped modules: $(ls "$W/strip" | wc -l)"

# value of "<key>:" in `avbtool info_image` (first match)
avbinfo() { avb info_image --image "$1" | sed -n "s/^ *$2: *//p" | head -1; }
# avbtool add_*_footer arguments copied from a stock image: salt, hash algorithm, props, partition size
avbargs() {
  local img=$1   # one argument per line
  printf '%s\n' --partition_size "$(avbinfo "$img" 'Image size' | cut -d' ' -f1)" \
       --salt "$(avbinfo "$img" Salt)" --hash_algorithm "$(avbinfo "$img" 'Hash Algorithm')"
  avb info_image --image "$img" | sed -n "s/^ *Prop: \(.*\) -> '\(.*\)'$/--prop\n\1:\2/p"
}
# the stock images say 'avbtool 1.2.0'; keep that release string (same length) so the footers match stock
fix_release() {
  local want; want=$(avbinfo "$2" 'Release String' | tr -d "'")
  python3 - "$1" "$want" <<'EOF'
import sys
p, want = sys.argv[1], sys.argv[2].encode()
d = bytearray(open(p, 'rb').read()); i = d.rfind(b'avbtool ')
if i > 0 and d[i:i + len(want)] != want and d[i + len(want):i + len(want) + 1] == b'\0':
    d[i:i + len(want)] = want; open(p, 'wb').write(d)
EOF
}

# mkext4 <name>: rebuild the stock ext4 partition with the rebuilt modules
mkext4() {
  local n=$1 img=$FW/extracted/$1.img D=$W/$1 hdr feat c=0 b f p i=0 missing
  mkdir -p "$D/root" "$D/ea"; cd "$D"
  fakeroot -s fr.state "$E2/debugfs" -R "rdump / $D/root" "$img" >/dev/null 2>&1
  cp -a root new
  while IFS= read -r -d '' f; do b=$(basename "$f")
    [ -f "$W/strip/$b" ] && { cp "$W/strip/$b" "$f"; c=$((c + 1)); }
  done < <(find new -name '*.ko' -print0)
  missing=$(find new -name '*.ko' -printf '%f\n' | while read -r b; do
    [ -f "$W/strip/$b" ] || [[ " $ALLOW_STOCK " == *" $b "* ]] || printf '%s ' "$b"; done)
  [ -z "$missing" ] || die "$n: no rebuilt module for $missing"
  echo "$n: replaced $c of $(find new -name '*.ko' | wc -l) modules"
  # stock SELinux labels, path by path
  (cd root && find . | sed 's|^\.||; s|^$|/|') > paths.txt
  : > ea.cmd
  while read -r p; do i=$((i + 1))
    "$E2/debugfs" -R "ea_get -f $D/ea/$i \"$p\" security.selinux" "$img" >/dev/null 2>&1 || true
    [ -s ea/$i ] && echo "ea_set -f $D/ea/$i \"$p\" security.selinux" >> ea.cmd
  done < paths.txt
  echo "$n: SELinux labels $(wc -l < ea.cmd)/$(wc -l < paths.txt)"
  hdr=$("$E2/dumpe2fs" -h "$img" 2>/dev/null); h() { sed -n "s/^$1: *//p" <<< "$hdr"; }
  # stock features minus shared_blocks (written by the Android build's e2fsdroid dedupe, not by mke2fs)
  feat=none,$(h 'Filesystem features' | tr ' ' '\n' | grep -vx shared_blocks | paste -sd,)
  E2FSPROGS_FAKE_TIME=$(date -d "$(h 'Filesystem created')" +%s) fakeroot -i fr.state "$E2/mke2fs" -q -t ext4 \
    -b "$(h 'Block size')" -I "$(h 'Inode size')" -g "$(h 'Blocks per group')" -m 0 -N "$(h 'Inode count')" \
    -O "$feat" -L "$(h 'Filesystem volume name')" -U "$(h 'Filesystem UUID')" \
    -E "root_owner=0:0,hash_seed=$(h 'Directory Hash Seed')" -d new "$n.img" "$(h 'Block count')"
  "$E2/debugfs" -w -f ea.cmd "$n.img" >/dev/null 2>&1
  "$E2/e2fsck" -fn "$n.img" >/dev/null || die "$n: e2fsck failed"
  mkdir chk; "$E2/debugfs" -R "rdump / $D/chk" "$n.img" >/dev/null 2>&1
  diff -r new chk >/dev/null || die "$n: image content differs from the tree"
  mapfile -t args < <(avbargs "$img")
  avb add_hashtree_footer --image "$n.img" --partition_name "$n" --do_not_generate_fec "${args[@]}"
  fix_release "$n.img" "$img"
  cp "$n.img" "$W/"; cd "$W"
}
mkext4 vendor_dlkm
[ -z "$SLIM" ] || mkext4 system_dlkm

## vendor_boot: same mkbootimg arguments as stock, ramdisk .ko files replaced
VB=$FW/extracted/vendor_boot.img
python3 "$MKBOOTIMG_DIR/unpack_bootimg.py" --boot_img "$VB" --out "$W/vbu" --format=mkbootimg > "$W/vb.args"
ls "$W"/vbu/vendor_ramdisk* | grep -q 'vendor_ramdisk00$' && [ "$(ls "$W"/vbu/vendor_ramdisk* | wc -l)" = 1 ] \
  || die "expected one vendor ramdisk fragment"
lz4 -dc "$W/vbu/vendor_ramdisk00" > "$W/stock.cpio"
python3 "$HERE/scripts/cpio-swap.py" "$W/stock.cpio" "$W/new.cpio" "$W/strip" $ALLOW_STOCK
lz4 -l -12 -f "$W/new.cpio" "$W/vbu/vendor_ramdisk00" >/dev/null 2>&1
eval "args=($(cat "$W/vb.args"))"
python3 "$MKBOOTIMG_DIR/mkbootimg.py" "${args[@]}" --vendor_boot "$W/vendor_boot.img"
mapfile -t args < <(avbargs "$VB")
avb add_hash_footer --image "$W/vendor_boot.img" --partition_name vendor_boot \
  --algorithm NONE --rollback_index 0 --rollback_index_location 0 --flags 0 "${args[@]}"
fix_release "$W/vendor_boot.img" "$VB"
python3 "$MKBOOTIMG_DIR/unpack_bootimg.py" --boot_img "$W/vendor_boot.img" --out "$W/chk_vb" >/dev/null
lz4 -dc "$W/chk_vb/vendor_ramdisk00" | cmp -s - "$W/new.cpio" || die "vendor_boot ramdisk check failed"

## vbmeta: stock, with the descriptors of the rebuilt partitions replaced
python3 "$HERE/scripts/patch-vbmeta.py" "$AVBTOOL" "$FW/vb/vbmeta.img" "$W/vbmeta.img" \
  $(printf "$W/%s.img " "${PARTS[@]}")
for p in "${PARTS[@]}"; do
  avb verify_image --image "$W/$p.img" >/dev/null || die "$p: avbtool verify_image failed"
done

## offline check of the packed module trees against KOUT, before anything is published
mkdir -p "$W/vrd"; (cd "$W/vrd" && cpio -idm --quiet < "$W/new.cpio")
SDROOT=$W/system_dlkm/new
if [ -z "$SLIM" ]; then   # system_dlkm stays stock
  mkdir -p "$W/sd"; "$E2/debugfs" -R "rdump / $W/sd" "$FW/extracted/system_dlkm.img" >/dev/null 2>&1; SDROOT=$W/sd
fi
# firmware data: a build without the stock firmware has zero arrays (its COMPARISON_ONLY marker is lost
# when only the .ko files are copied), so check the bytes against the stock modules
mapfile -t fwko < <(find "$W/vrd" "$W/vendor_dlkm/new" \( -name gw-fpga.ko -o -name hynitron_touch.ko \) | sort)
[ ${#fwko[@]} -ge 3 ] || die "expected gw-fpga.ko in vendor_boot and vendor_dlkm and hynitron_touch.ko, found: ${fwko[*]}"
python3 "$HERE/scripts/module-firmware.py" check "$W/vendor_dlkm/root" "${fwko[@]}" \
  || die "firmware data check failed: rebuild with the stock modules under \$VWORK/stock"
for b in $ALLOW_STOCK; do   # tolerated only while the device blocklists it
  grep -rqx "blocklist ${b%.ko}" "$W/vendor_dlkm/new" --include=modules.blocklist \
    || die "$b is kept from stock but not in vendor_dlkm's modules.blocklist"
done
python3 "$HERE/scripts/verify-all-modules.py" --kernel-config "$KOUT/.config" "$KOUT/vmlinux.symvers" \
  --vendor-boot-root "$W/vrd/lib/modules" --vendor-dlkm-root "$W/vendor_dlkm/new" \
  --system-dlkm-root "$SDROOT" --json "$W/verify.json" > "$W/verify.txt" 2>&1 || true
python3 - "$W/verify.json" "${SLIM:+$MMRM_SLIM_CRCS}" "$W/vendor_dlkm/new/" <<'EOF' || { sed -n '1,40p' "$W/verify.txt" >&2; die "offline module check failed"; }
import json, os, sys
try:
    r = json.load(open(sys.argv[1]))
except Exception as e:
    sys.exit(f'cannot read the verifier report: {e}')
known = {t.split(':')[0]: tuple(t.split(':')[1:]) for t in sys.argv[2].split()}
dlkm = sys.argv[3]
if r.get('input_errors') or not r.get('candidates'):
    sys.exit(f"verifier input errors: {r.get('input_errors')}")
bad, ok = [], 0
for c in r['candidates']:
    for f in c.get('findings', []):
        if f.get('severity') != 'error':
            continue
        mod = os.path.basename(str(f.get('file') or f.get('module') or ''))
        mod = mod[:-3] if mod.endswith('.ko') else mod
        crcs = known.get(f.get('symbol'))
        provs = {p.get('crc') for p in f.get('providers') or []}
        if (mod == 'mmrm_test_module' and f.get('code') == 'crc_mismatch' and str(f.get('file', '')).startswith(dlkm)
                and crcs and f.get('expected') == crcs[0] and provs == {crcs[1]}):
            ok += 1
        else:
            bad.append(f"{f.get('code')}: {f.get('file', f.get('module', ''))} {f.get('symbol', '')}")
if bad:
    print('\n'.join(bad[:40]), file=sys.stderr)
    sys.exit(f'{len(bad)} errors besides the {ok} tolerated CRC findings of mmrm_test_module')
print(f'offline module check: PASS ({ok} tolerated CRC findings of mmrm_test_module)')
EOF

## SLIM=1: boot.img from the slim Image
[ -z "$SLIM" ] || bash "$HERE/scripts/pack.sh" "$KOUT/arch/arm64/boot/Image" "$W/boot-slim.img" >/dev/null

mkdir -p "$OUT"
for i in "${IMGS[@]}"; do cp "$W/$i.img" "$OUT/"; done
cd "$OUT"; ls -l $(printf '%s.img ' "${IMGS[@]}")
if [ -n "$SLIM" ]; then
  echo "flash in fastbootd (adb reboot fastboot): boot_<slot>, vendor_boot_<slot>, vendor_dlkm, system_dlkm, vbmeta_<slot>"
else
  echo "flash vendor_dlkm in fastbootd (adb reboot fastboot), vendor_boot_<slot> and vbmeta_<slot>;" \
       "system_dlkm and boot stay as they are (stock system_dlkm, boot from main)"
fi

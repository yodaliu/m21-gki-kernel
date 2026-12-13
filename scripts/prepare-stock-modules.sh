#!/bin/bash
# Prepare ALL stock module trees for scripts/verify-all-modules.py (safe to re-run):
#   vendor_boot ramdisk -> /tmp/rv/rd/lib/modules   (first-stage modules, 259 .ko)
#   vendor_dlkm.img     -> /mnt/vdlkm  (read-only)  (227 .ko)
#   system_dlkm.img     -> /mnt/sdlkm  (read-only)  (2 .ko)
# Images are taken from $FW/extracted/ when present, otherwise extracted from payload.bin into
# /tmp/rv/ex/<id>, one directory per payload.bin (path, size and time), so firmware versions never mix.
# A mount point already in use must be backed by this firmware's image; otherwise the script stops
# and leaves it mounted (unmount it yourself: sudo umount /mnt/vdlkm /mnt/sdlkm).
# Note: WSL drops loop mounts when the distro shuts down -- just run this script again.
set -euo pipefail
FW=${FW:-$HOME/m21-fw}
SCRATCH=/tmp/rv
die() { echo "ERROR: $*" >&2; exit 1; }
mkdir -p "$SCRATCH"
EX=
if [ -f "$FW/payload.bin" ]; then
  EX=$SCRATCH/ex/$( (realpath "$FW/payload.bin"; stat -c '%s %Y' "$FW/payload.bin") | sha1sum | cut -c1-12)
fi

img() {  # img <partition> -> prints path of <partition>.img
  local p="$FW/extracted/$1.img"
  if [ ! -f "$p" ]; then
    [ -n "$EX" ] || die "neither $p nor $FW/payload.bin exists"
    p="$EX/$1.img"
    if [ ! -f "$p" ]; then
      mkdir -p "$EX"
      "$FW/payload-dumper-go" -partitions "$1" -o "$EX" "$FW/payload.bin" >/dev/null
      [ -f "$p" ] || die "payload-dumper-go did not produce $p"
    fi
  fi
  realpath "$p"
}

VB=$(img vendor_boot)
VD=$(img vendor_dlkm)
SD=$(img system_dlkm)

# mount first: a mount of another firmware stops the script before the ramdisk tree is replaced
# mnt <image> <dir>: mount read-only, or reuse an existing mount only if its loop device is backed by
# this very file (same inode and device, not deleted): a file replaced at the same path is another firmware
mnt() {
  local src back ino maj
  if mountpoint -q "$2"; then
    src=$(findmnt -n -o SOURCE --target "$2")
    local hint="unmount it with 'sudo umount $2' if nothing else uses it, then re-run"
    case $src in /dev/loop*) ;; *) die "$2 is mounted from $src, not a loop device of $1; $hint" ;; esac
    read -r back < <(sudo losetup -n -O BACK-FILE "$src")
    read -r ino maj < <(sudo losetup -n -O BACK-INO,BACK-MAJ:MIN "$src")
    case $back in *" (deleted)") die "$2 is backed by a deleted file ($back): the image was replaced; $hint" ;; esac
    [ "$back" = "$1" ] || die "$2 is mounted from $back, not $1 (another firmware or job?); $hint"
    [ "$ino" = "$(stat -c %i "$1")" ] && [ "$maj" = "$(stat -c '%Hd:%Ld' "$1")" ] \
      || die "$2 is backed by another file than $1 (inode $ino on $maj); $hint"
  else
    sudo mount -o ro,loop "$1" "$2"
  fi
}
sudo mkdir -p /mnt/vdlkm /mnt/sdlkm
mnt "$VD" /mnt/vdlkm
mnt "$SD" /mnt/sdlkm

# vendor_boot v3/v4 header: page_size @8+4, vendor_ramdisk_size @24, header_size after cmdline[2048]+tags_addr+name[16]
python3 - "$VB" "$SCRATCH/ramdisk.bin" <<'EOF'
import struct, sys
d = open(sys.argv[1], 'rb').read()
assert d[:8] == b'VNDRBOOT', 'not a vendor_boot image'
ver, page = struct.unpack_from('<II', d, 8)
rd_size = struct.unpack_from('<I', d, 24)[0]
hdr_size = struct.unpack_from('<I', d, 28 + 2048 + 4 + 16)[0]
start = -(-hdr_size // page) * page
open(sys.argv[2], 'wb').write(d[start:start + rd_size])
print(f'vendor_boot v{ver}: ramdisk {rd_size} bytes @ {start}')
EOF
# separate commands so that set -e stops here: if cd were skipped, cpio would unpack into the current directory
rm -rf "$SCRATCH/rd" || { echo "ERROR: cannot remove $SCRATCH/rd (owned by root? sudo rm -rf $SCRATCH)" >&2; exit 1; }
mkdir -p "$SCRATCH/rd"
cd "$SCRATCH/rd"
(lz4 -dc "$SCRATCH/ramdisk.bin" 2>/dev/null || gzip -dc "$SCRATCH/ramdisk.bin") | cpio -idm --quiet
echo "vendor_boot modules: $(ls lib/modules/*.ko | wc -l), first-stage modules.load: $(wc -l < lib/modules/modules.load) lines"

echo "vendor_dlkm modules: $(sudo find /mnt/vdlkm -name '*.ko' | wc -l), system_dlkm modules: $(sudo find /mnt/sdlkm -name '*.ko' | wc -l)"

#!/usr/bin/env python3
"""Compare the KMI of a kernel build with a reference.

Usage: check-kmi.py <vmlinux.symvers> <reference.symvers>
Exit 1 if a CRC or namespace differs or an export is gone, or if kernel_read, kernel_write or
filp_open is missing or has a namespace (the stock modules do not import it). New exports are fine.
"""
import sys


def read(path):
    rows = (line.rstrip('\n').split('\t') for line in open(path))
    return {f[1]: (f[0], f[4] if len(f) > 4 else '') for f in rows if f[0].startswith('0x')}


if len(sys.argv) != 3:
    sys.exit(__doc__)
new, ref = read(sys.argv[1]), read(sys.argv[2])
if not new or not ref:
    sys.exit('ERROR: no exports in ' + (sys.argv[2] if new else sys.argv[1]))
common = new.keys() & ref.keys()
crc = sorted(s for s in common if new[s][0] != ref[s][0])
ns = sorted(s for s in common if new[s][1] != ref[s][1])
added = new.keys() - ref.keys()
removed = sorted(ref.keys() - new.keys())
vfs = [s for s in ('kernel_read', 'kernel_write', 'filp_open') if new.get(s, ('', 'missing'))[1]]
print(f'KMI vs reference: exports={len(new)} ref={len(ref)} added={len(added)} removed={len(removed)} '
      f'crc_diff={len(crc)} ns_diff={len(ns)} vfs_ns={vfs or "none"}')
for title, names in (('removed', removed), ('crc_diff', crc), ('ns_diff', ns)):
    if names:
        print(f'  {title}: {", ".join(names[:10])}{" ..." if len(names) > 10 else ""}')
sys.exit(1 if crc or ns or removed or vfs else 0)

# cpio-swap.py <in.cpio> <out.cpio> <dir> [<allowed>...]: rewrite a newc cpio archive, replacing the
# data of every regular .ko file whose basename exists in <dir>; order, names and metadata are kept.
# Exits 1 without writing <out.cpio> if a .ko other than the <allowed> basenames is left unreplaced.
import os, sys

src, dst, rep = sys.argv[1:4]
allowed = set(sys.argv[4:])
kept = []
d = open(src, 'rb').read()
out = bytearray()
pos = 0
replaced = []
pad = lambda n: (4 - n % 4) % 4
while True:
    h = d[pos:pos + 110]
    assert h[:6] in (b'070701', b'070702'), (pos, h[:6])
    f = [int(h[6 + 8 * i: 14 + 8 * i], 16) for i in range(13)]
    mode, fsize, nsize = f[1], f[6], f[11]
    name = d[pos + 110: pos + 110 + nsize - 1].decode()
    npos = pos + 110 + nsize
    npos += pad(110 + nsize)
    data = d[npos: npos + fsize]
    nxt = npos + fsize + pad(fsize)
    base = os.path.basename(name)
    if (mode & 0o170000) == 0o100000 and base.endswith('.ko') and os.path.isfile(os.path.join(rep, base)):
        data = open(os.path.join(rep, base), 'rb').read()
        replaced.append(name)
    elif (mode & 0o170000) == 0o100000 and base.endswith('.ko') and base not in allowed:
        kept.append(name)
    hdr = bytes(h)
    if len(data) != fsize:
        fmt = b'%08x' if h[6:110] == h[6:110].lower() else b'%08X'
        hdr = h[:54] + fmt % len(data) + h[62:110]
    out += hdr + d[pos + 110: pos + 110 + nsize] + b'\0' * pad(110 + nsize)
    out += data + b'\0' * pad(len(data))
    pos = nxt
    if name == 'TRAILER!!!':
        break
out += d[pos:]  # trailing padding after the trailer
if kept:
    sys.exit('vendor_boot: no rebuilt module for ' + ' '.join(kept))
open(dst, 'wb').write(out)
print('replaced', len(replaced))

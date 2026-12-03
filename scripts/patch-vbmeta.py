# patch-vbmeta.py <avbtool.py> <vbmeta_in> <vbmeta_out> <image>...
# For each image, copy the hash/hashtree descriptor of its partition (from the image's AVB footer)
# over the descriptor with the same partition name in a stock vbmeta, in place. Same descriptor
# length, so nothing else moves; the RSA signature becomes stale (accepted when unlocked).
import importlib.util, struct, sys
spec = importlib.util.spec_from_file_location("avbtool", sys.argv[1]); avb = importlib.util.module_from_spec(spec); spec.loader.exec_module(avb)
vbmeta_in, vbmeta_out, images = sys.argv[2], sys.argv[3], sys.argv[4:]
tool = avb.Avb()
KINDS = (avb.AvbHashDescriptor, avb.AvbHashtreeDescriptor)
new = {}
for p in images:
    _, _, descs, _ = tool._parse_image(avb.ImageHandler(p, read_only=True))
    for d in descs:
        if isinstance(d, KINDS):
            new[d.partition_name] = d
blob = bytearray(open(vbmeta_in, "rb").read())
hdr = avb.AvbVBMetaHeader(bytes(blob[:avb.AvbVBMetaHeader.SIZE]))
start = avb.AvbVBMetaHeader.SIZE + hdr.authentication_data_block_size + hdr.descriptors_offset
off, done = start, set()
while off < start + hdr.descriptors_size:
    tag, nbf = struct.unpack("!QQ", blob[off:off + 16]); size = 16 + nbf
    for k in KINDS:
        if tag == k.TAG:
            d = k(bytes(blob[off:off + size]))
            if d.partition_name in new:
                n = new[d.partition_name]
                assert type(n) is k, d.partition_name
                enc = n.encode(); assert len(enc) == size, (d.partition_name, len(enc), size)
                old_dg = getattr(d, 'digest', None) or d.root_digest
                new_dg = getattr(n, 'digest', None) or n.root_digest
                blob[off:off + size] = enc; done.add(d.partition_name)
                print(d.partition_name, "image_size", d.image_size, "->", n.image_size, "digest", old_dg.hex()[:16], "->", new_dg.hex()[:16])
    off += size
assert done == set(new), set(new) - done
open(vbmeta_out, "wb").write(blob)

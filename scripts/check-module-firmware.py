#!/usr/bin/env python3
"""Check that rebuilt modules carry the stock firmware data, not the zero placeholders.

gw-fpga.ko (FPGA_FIRMWARE) and hynitron_touch.ko (the touch firmware arrays) are built with the firmware
taken from the local stock modules (scripts/extract-*-firmware.py); without them the build uses zeros.
Every firmware array of each FILE must be byte-identical to the one in the stock module of the same name.
Usage: check-module-firmware.py STOCK_DIR FILE...   (STOCK_DIR is searched recursively)
"""
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('hynfw', os.path.join(HERE, 'extract-hynitron-firmware.py'))
hynfw = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hynfw)

# module -> [(symbol, size or None)]
FIRMWARE = {
    'gw-fpga.ko': [('FPGA_FIRMWARE', None)],
    'hynitron_touch.ko': [(v, n) for arrays in hynfw.FW.values() for v, _, n, present in arrays if present],
}


def arrays(path, wanted):
    syms = hynfw.symbols(open(path, 'rb').read())
    out = {}
    for name, size in wanted:
        hits = [(k, v) for k, v in syms.items() if k[0] == name and (size is None or k[1] == size)]
        out[(name, size)] = sorted(b for _, blobs in hits for b in blobs)
    return out


def main(stock_dir, files):
    stock = {}
    for root, _, names in os.walk(stock_dir):
        for n in names:
            if n in FIRMWARE:
                stock.setdefault(n, os.path.join(root, n))
    bad = []
    for f in files:
        mod = os.path.basename(f)
        if mod not in FIRMWARE:
            continue
        if mod not in stock:
            bad.append(f'{f}: no stock {mod} under {stock_dir}')
            continue
        want, got = arrays(stock[mod], FIRMWARE[mod]), arrays(f, FIRMWARE[mod])
        for key, blobs in want.items():
            if not blobs:
                bad.append(f'{f}: stock {mod} has no {key[0]}')
            elif got[key] != blobs:
                zero = all(not any(b) for b in got[key])
                bad.append(f'{f}: {key[0]} differs from stock' + (' (all zero: built without the stock firmware)' if zero else ''))
        if not any(b.startswith(f + ':') for b in bad):
            print(f'firmware data: {mod}: {len(want)} arrays match stock')
    if bad:
        sys.exit('\n'.join(bad))


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2:])

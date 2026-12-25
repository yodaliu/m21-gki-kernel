#!/usr/bin/env python3
"""Firmware data built into gw-fpga.ko (FPGA bitstream) and hynitron_touch.ko (touch firmware).

The data belongs to FiiO, Gowin and Hynitron and is not kept in the repo; it is copied from the local stock modules.

Usage:
  module-firmware.py extract gw-fpga STOCK_KO|- OUT_HEADER
  module-firmware.py extract hynitron STOCK_KO|- OUT_HYN_CHIPS_DIR
      Write the header(s) the module is built with. "-": no stock module, write zeros so it still builds.
  module-firmware.py check STOCK_DIR FILE...
      Every firmware array of each FILE must be identical to the one in the stock module of the same
      name (STOCK_DIR is searched recursively); other modules are skipped. Exit 1 on a difference.

An array is found in the symbol table by its name (without the ".N" suffix clang adds to static symbols)
and its size; names, element types, sizes and headers come from the stock DWARF. Arrays the stock build
optimized away (unused) are written as zeros of the stock size.
"""
import os
import struct
import sys

FPGA = ('FPGA_FIRMWARE', 'uint8_t', 9931, True)
# header: [(variable, element type, size, present in the stock module)]
HYNITRON = {
    'cst226se_fw.h': [('fw_bin', 'uint8_t', 7680, True)],
    'cst3240_fw.h': [('fw_bin', 'unsigned char', 16352, True)],
    'cst36xxes_fw.h': [('fw', 'uint8_t', 10240, True), ('fw2', 'uint8_t', 10240, True)],
    'cst3xx_fw.h': [('fw_bin', 'uint8_t', 24600, True)],
    'cst66xx_fw1.h': [('fw_module1', 'uint8_t', 40964, True)],
    'cst66xx_fw2.h': [('fw_module2', 'uint8_t', 40964, True)],
    'cst76xx_fw.h': [('fw_module', 'uint8_t', 77824, True)],
    'cst7xx_fw.h': [('fw_bin_1', 'unsigned char', 15366, True), ('fw_bin_2', 'unsigned char', 6, False),
                    ('fw_bin_3', 'unsigned char', 6, False)],
    'cst840u_fw.h': [('fw_module', 'uint8_t', 45060, True)],
    'cst8xxT_fw.h': [('fw_bin', 'unsigned char', 15366, True)],
    'cst923xx_fw.h': [('fw_bin0', 'u8', 32256, True), ('fw_bin1', 'unsigned char', 32640, False)],
}
# module: the arrays it carries
MODULES = {
    'gw-fpga.ko': [FPGA],
    'hynitron_touch.ko': [a for arrays in HYNITRON.values() for a in arrays],
}


def symbols(path):
    """{(name, size): [bytes, ...]} of the data objects in the symbol table"""
    with open(path, 'rb') as f:
        d = f.read()
    shoff, = struct.unpack_from('<Q', d, 0x28)
    shentsize, shnum = struct.unpack_from('<HH', d, 0x3a)
    secs = [struct.unpack_from('<IIQQQQIIQQ', d, shoff + i * shentsize) for i in range(shnum)]
    out = {}
    for s in secs:
        if s[1] != 2:  # SHT_SYMTAB
            continue
        strtab = secs[s[6]]
        for off in range(s[4], s[4] + s[5], 24):
            name, info, _, shndx, value, size = struct.unpack_from('<IBBHQQ', d, off)
            if info & 0xf != 1 or not 0 < shndx < shnum:  # STT_OBJECT
                continue
            p = strtab[4] + name
            n = d[p:d.index(b'\0', p)].decode().split('.')[0]
            out.setdefault((n, size), []).append(d[secs[shndx][4] + value:secs[shndx][4] + value + size])
    return out


def write_header(path, ko, syms, arrays, storage, prologue=''):
    with open(path, 'w') as f:
        f.write(prologue)
        for var, ctype, size, present in arrays:
            blob = bytes(size)
            if present and syms is not None:
                blobs = syms.get((var, size), [])
                if len(blobs) != 1:
                    sys.exit(f'{ko}: {len(blobs)} stock symbols named {var} of {size} bytes')
                blob = blobs[0]
            f.write(f'{storage} {ctype} {var}[{size}] = {{\n')
            for i in range(0, size, 16):
                f.write('\t' + ', '.join('0x%02x' % b for b in blob[i:i + 16]) + ',\n')
            f.write('};\n')


def extract(module, ko, out):
    syms = None if ko == '-' else symbols(ko)
    if module == 'gw-fpga':
        write_header(out, ko, syms, [FPGA], 'const',
                     '/* Gowin bitstream built into the stock gw-fpga.ko (extracted at build time) */\n'
                     '#include <linux/types.h>\n\n')
        return
    for header, arrays in HYNITRON.items():
        write_header(os.path.join(out, header), ko, syms, arrays, 'static const',
                     '/* firmware built into the stock hynitron_touch.ko (extracted at build time) */\n')


def check(stock_dir, files):
    stock = {}
    for root, _, names in os.walk(stock_dir):
        for n in names:
            if n in MODULES:
                stock.setdefault(n, os.path.join(root, n))
    failed = False
    for f in files:
        mod = os.path.basename(f)
        if mod not in MODULES:
            continue
        if mod not in stock:
            print(f'{f}: no stock {mod} under {stock_dir}', file=sys.stderr)
            failed = True
            continue
        want, got, bad = symbols(stock[mod]), symbols(f), []
        keys = sorted({(var, size) for var, _, size, present in MODULES[mod] if present})
        for key in keys:
            if key not in want:
                bad.append(f'{f}: stock {mod} has no {key[0]} of {key[1]} bytes')
            elif sorted(got.get(key, [])) != sorted(want[key]):
                zero = key in got and not any(any(b) for b in got[key])
                bad.append(f'{f}: {key[0]} differs from stock' + (' (all zero: built without the stock firmware)' if zero else ''))
        if bad:
            print('\n'.join(bad), file=sys.stderr)
            failed = True
        else:
            print(f'firmware data: {mod}: {len(keys)} arrays match stock')
    return 1 if failed else 0


if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) == 4 and a[0] == 'extract' and a[1] in ('gw-fpga', 'hynitron'):
        sys.exit(extract(*a[1:]))
    if len(a) >= 3 and a[0] == 'check':
        sys.exit(check(a[1], a[2:]))
    sys.exit(__doc__)

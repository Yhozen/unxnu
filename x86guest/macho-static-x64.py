#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 Gabriel Perez
"""x86_64 twin of xnu-unkernel's scripts/macho-static.py: turn an x86_64
Mach-O linked by ld64.lld (-no_pie -headerpad 0x400) into a static one with
LC_UNIXTHREAD (x86_THREAD_STATE64: rip = entry, rsp = 0 so the kernel picks
the stack) and without the dyld load commands or the code signature.

    macho-static-x64.py IN OUT
"""
import struct, sys
MH_MAGIC_64 = 0xfeedfacf
MH_DYLDLINK, MH_PIE = 0x4, 0x200000
LC_UNIXTHREAD, LC_MAIN, LC_SEGMENT_64 = 0x5, 0x80000028, 0x19
DROP = {0xe, 0x22, 0x80000022, 0x80000033, 0x80000034, 0x1d}
x86_THREAD_STATE64, x86_THREAD_STATE64_COUNT = 4, 42
CPU_TYPE_X86_64 = 0x01000007

def main(src, dst):
    b = bytearray(open(src, "rb").read())
    magic, cpu, sub, ftype, ncmds, sizeofcmds, flags, _ = struct.unpack_from("<IiiIIIII", b, 0)
    if magic != MH_MAGIC_64 or ftype != 2 or cpu != CPU_TYPE_X86_64:
        sys.exit("%s: not an x86_64 Mach-O executable" % src)
    off, cmds, entry, text, first_sect = 32, [], None, None, len(b)
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", b, off)
        body = bytes(b[off:off + size])
        if cmd == LC_SEGMENT_64:
            name = body[8:24].rstrip(b"\0")
            vmaddr = struct.unpack_from("<Q", body, 24)[0]
            if name == b"__TEXT":
                text = vmaddr
            for i in range(struct.unpack_from("<I", body, 64)[0]):
                so = struct.unpack_from("<I", body, 72 + 80 * i + 48)[0]
                if so:
                    first_sect = min(first_sect, so)
        if cmd == LC_MAIN:
            entry = struct.unpack_from("<Q", body, 8)[0]
        elif cmd not in DROP:
            cmds.append(body)
        off += size
    if entry is None or text is None:
        sys.exit("%s: no LC_MAIN or __TEXT" % src)
    regs = [0] * 21                 # rax..r15, rip, rflags, cs, fs, gs
    regs[16] = text + entry
    state = struct.pack("<21Q", *regs)
    cmds.append(struct.pack("<IIII", LC_UNIXTHREAD, 16 + len(state),
                            x86_THREAD_STATE64, x86_THREAD_STATE64_COUNT) + state)
    blob = b"".join(cmds)
    if 32 + len(blob) > first_sect:
        sys.exit("%s: no room for LC_UNIXTHREAD; link with -headerpad 0x400" % src)
    flags &= ~(MH_DYLDLINK | MH_PIE)
    struct.pack_into("<IiiIIIII", b, 0, magic, cpu, sub, ftype, len(cmds), len(blob), flags, 0)
    b[32:32 + sizeofcmds] = b"\0" * sizeofcmds
    b[32:32 + len(blob)] = blob
    open(dst, "wb").write(b)

if __name__ == "__main__":
    main(*sys.argv[1:3])

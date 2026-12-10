#!/usr/bin/env python3
"""Execute the external class lookup on a 68000 and record what it opens.

Exec's OpenLibrary is modelled and finds nothing, so every name the lookup
tries is recorded. This checks which files Zune68 asks for, not class loading.
"""
import sys
from pathlib import Path

from amitools.binfmt.BinFmt import BinFmt
from amitools.binfmt.Relocate import Relocate
from amitools.vamos.machine.machine import Machine

BASE, STACK, RAM_KIB = 0x100000, 0xf0000, 2048
EXEC, UTILITY, MASTER, TEXT = 0x68000, 0x69000, 0x6a000, 0x6d000
SEARCHED = ['Zune/%s', 'Classes/Zune/%s', 'MUI/%s']


class Harness:
    def __init__(self, path):
        image = BinFmt().load_image(str(path))
        reloc = Relocate(image)
        self.symbols = {s.name.decode(): address + s.offset
                        for seg, address in zip(image.get_segments(),
                                                reloc.get_seq_addrs(BASE))
                        if seg.symtab for s in seg.symtab.symbols}
        self.machine = Machine.from_name('68000', ram_size=RAM_KIB)
        self.mem, self.cpu = self.machine.mem, self.machine.cpu
        self.mem.w_block(BASE, bytes(reloc.relocate_one_block(BASE)))
        self.mem.w32(self.symbols['_SysBase'], EXEC)
        self.mem.w32(self.symbols['_UtilityBase'], UTILITY)
        self.opened = []
        self.trap(EXEC - 552, self.open_library)
        self.trap(EXEC - 294, lambda: self.cpu.w_reg(0, 0))  # FindTask
        self.trap(UTILITY - 162, self.stricmp)
        self.trap(self.symbols['_snprintf'], self.format_name)
        # Which MUI version the loading program sees is not this check's.
        if '_zune_identity_of' in self.symbols:
            self.trap(self.symbols['_zune_identity_of'],
                      lambda: self.cpu.w_reg(0, 0))

    def trap(self, address, fn):
        number = self.machine.traps.alloc(lambda opcode, pc: fn())
        self.mem.w16(address, 0xa000 | number)
        self.mem.w16(address + 2, 0x4e75)

    def string(self, address):
        return self.mem.r_cstr(address)

    def arg(self, index):
        return self.mem.r32(self.cpu.r_reg(15) + 4 + 4 * index)

    def open_library(self):
        self.opened.append(self.string(self.cpu.r_reg(9)))
        self.cpu.w_reg(0, 0)

    def stricmp(self):
        a, b = (self.string(self.cpu.r_reg(reg)).lower() for reg in (8, 9))
        self.cpu.w_reg(0, (a > b) - (a < b) & 0xffffffff)

    def format_name(self):
        name = self.string(self.arg(2)) % self.string(self.arg(3))
        self.mem.w_block(self.arg(0), name.encode() + b'\0')
        self.cpu.w_reg(0, len(name))

    def lookup(self, classname):
        """The library names tried for a class that is not built in."""
        self.opened.clear()
        self.mem.w_block(TEXT, classname.encode() + b'\0')
        self.mem.w32(STACK, TEXT)
        self.mem.w32(STACK + 4, MASTER)
        self.machine.prepare(self.symbols['_ZUNE_GetExternalClass'], STACK)
        result = self.machine.execute(100000)
        assert self.machine.was_exit(result), classname
        assert self.cpu.r_reg(0) == 0, 'no library was found'
        return list(self.opened)


def check(path):
    h = Harness(path)
    try:
        # Third-party classes and this library's own .mui file come from disk.
        for name in ('NList.mcc', 'TheBar.mcp', 'Pixmap.mui'):
            assert h.lookup(name) == [s % name for s in SEARCHED], name
        # A .mui file of MUI 4 or 5 needs that MUI's muimaster.library.
        for name in ('Popfrimage.mui', 'Title.mui', 'SELECTGROUP.MUI'):
            assert h.lookup(name) == [], f'{name}: {h.opened}'
    finally:
        h.machine.cleanup()
    print(f'{path.name}: foreign .mui class files are not loaded')


if __name__ == '__main__':
    check(Path(sys.argv[1]))

#!/usr/bin/env python3
"""Exercise native initialization and every library-open failure on a 68000."""
import sys
from pathlib import Path
from check_class_lifetime import Harness, EXEC, MASTER, STACK, BASE

GRAPHICS = 0x79000


class InitHarness(Harness):
    def __init__(self, path, fail=0, allocation_failure=0):
        super().__init__(path)
        self.mem.w32(self.symbols["_IntuitionBase"], 0)
        self.fail = fail
        self.allocation_failure = allocation_failure
        self.allocation_number = 0
        self.opens = []
        self.live_libraries = set()
        self.font = False
        self.locale = False
        self.trap(EXEC - 198, self.alloc_mem)
        self.trap(EXEC - 204, self.alloc_abs)
        self.trap(EXEC - 210, self.free_mem)
        self.trap(EXEC - 558, lambda: None)
        self.trap(GRAPHICS - 72, self.open_font)
        self.trap(GRAPHICS - 78, self.close_font)
        self.trap(self.symbols['_Locale_Initialize'], self.locale_init)
        self.trap(self.symbols['_Locale_Deinitialize'], self.locale_exit)
        # The in-memory muigfx.library: Forbid/Permit, FindName,
        # MakeLibrary and AddLibrary into a model library list.
        self.trap(EXEC - 132, lambda: None)
        self.trap(EXEC - 138, lambda: None)
        self.trap(EXEC - 276, lambda: self.cpu.w_reg(0, 0))
        self.trap(EXEC - 84, self.make_library)
        self.trap(EXEC - 396, self.add_library)
        self.lib_list = self.alloc(12)
        self.mem.w32(self.lib_list, self.lib_list + 4)
        self.mem.w32(self.lib_list + 8, self.lib_list)
        self.added = []
        # Low memory reads as zero here, so a NULL base goes unnoticed
        # unless its accesses are recorded; with an MMU they crash.
        self.null_accesses = []
        self.mem.set_trace_func(self.trace)
        self.mem.set_trace_mode(True)

    def trace(self, mode, width, address, value, *_):
        if address < 0x400:
            self.null_accesses.append((mode, address, hex(self.cpu.r_pc())))

    def make_library(self):
        vectors, count = self.cpu.r_reg(8), 0
        while self.mem.r32(vectors + 4 * count) != 0xffffffff:
            count += 1
        negative, positive = (count * 6 + 3) & ~3, self.cpu.r_reg(0)
        base = self.alloc(negative + positive) + negative
        self.mem.w16(base + 16, negative)
        self.mem.w16(base + 18, positive)
        self.cpu.w_reg(0, base)

    def add_library(self):
        node = self.cpu.r_reg(9)
        self.added.append(self.mem.r_cstr(self.mem.r32(node + 10)))
        self.link(node, self.lib_list, self.mem.r32(self.lib_list))

    def open_library(self):
        name = self.mem.r_cstr(self.cpu.r_reg(9))
        self.opens.append(name)
        if len(self.opens) == self.fail:
            self.cpu.w_reg(0, 0)
            return
        address = GRAPHICS if name == 'graphics.library' else self.alloc(64)
        self.live_libraries.add(address)
        self.cpu.w_reg(0, address)

    def close_library(self):
        address = self.cpu.r_reg(9)
        if address == GRAPHICS:
            assert not self.font
        assert not self.locale
        self.live_libraries.remove(address)
        if address != GRAPHICS:
            del self.allocations[address]

    def alloc_mem(self):
        self.allocation_number += 1
        value = 0 if self.allocation_number == self.allocation_failure else self.alloc(self.cpu.r_reg(0))
        self.cpu.w_reg(0, value)

    def alloc_abs(self):
        # The trigger address may already be occupied; this is optional.
        self.cpu.w_reg(0, 0)

    def free_mem(self):
        address = self.cpu.r_reg(9)
        assert self.cpu.r_reg(0) == self.allocations.pop(address)

    def open_font(self):
        self.font = True
        self.cpu.w_reg(0, self.alloc(64))

    def close_font(self):
        assert self.font
        del self.allocations[self.cpu.r_reg(9)]
        self.font = False

    def locale_init(self):
        self.locale = True

    def locale_exit(self):
        self.locale = False

    def call(self, name, argument=MASTER):
        self.mem.w32(STACK, argument)
        self.machine.prepare(self.symbols['_' + name], STACK)
        assert self.machine.was_exit(self.machine.execute(200000))
        return self.cpu.r_reg(0)


# Opened on first use by zune_lazylib_open(), in ZUNE_LIB_* order.
LAZY = ['asl.library', 'commodities.library', 'rexxsyslib.library',
        'datatypes.library', 'iffparse.library', 'diskfont.library',
        'icon.library', 'workbench.library', 'mathieeedoubbas.library',
        'mathieeedoubtrans.library']


def check(path):
    h = InitHarness(path)
    # Execute real teardown here, rather than the class harness's stub.
    # Restore the bytes overwritten by Harness.trap at L_ExpungeLib.
    from amitools.binfmt.BinFmt import BinFmt
    from amitools.binfmt.Relocate import Relocate
    image = BinFmt().load_image(str(path))
    data = bytes(Relocate(image).relocate_one_block(BASE))

    def restore_cleanup(h):
        address = h.symbols['_L_ExpungeLib']
        h.mem.w_block(address, data[address - BASE:address - BASE + 4])

    restore_cleanup(h)
    h.null_accesses.clear()
    assert h.call('L_InitLib')
    assert not h.null_accesses, h.null_accesses
    assert 'muiscreen.library' not in h.opens
    assert 'cybergraphics.library' not in h.opens
    assert h.added == ['muigfx.library'], h.added
    count = len(h.opens)
    names = list(h.opens)
    assert not set(names) & set(LAZY), names
    size = h.mem.r32(h.symbols['_LibInitTable'])
    pens = h.mem.r32(MASTER + size - 4)
    for index, expected in enumerate([b's3', b'', b's7', b'', b's4', b's2', b's5', b'rffa997']):
        assert h.mem.r_cstr(pens + 32 * index).encode() == expected, (index, h.mem.r_cstr(pens + 32 * index), expected)
    # A failed optional library is not searched for again; the IEEE
    # transcendental library opens the basic one first; both stay open
    # until expunge.
    h.fail = count + 1
    assert h.call('zune_lazylib_open', LAZY.index('asl.library')) == 0
    assert h.call('zune_lazylib_open', LAZY.index('asl.library')) == 0
    trans = h.call('zune_lazylib_open', LAZY.index('mathieeedoubtrans.library'))
    assert trans and h.call('zune_lazylib_open', LAZY.index('mathieeedoubtrans.library')) == trans
    assert h.call('zune_lazylib_open', LAZY.index('icon.library'))
    assert h.opens[count:] == ['asl.library', 'mathieeedoubbas.library',
                               'mathieeedoubtrans.library', 'icon.library'], h.opens[count:]
    h.call('L_ExpungeLib')
    assert h.mem.r32(h.lib_list) == h.lib_list + 4, 'muigfx.library not removed'
    del h.allocations[h.lib_list]
    assert not h.live_libraries and not h.allocations
    h.machine.cleanup()
    for failed_open in range(1, count + 1):
        h = InitHarness(path, fail=failed_open)
        restore_cleanup(h)
        assert not h.call('L_InitLib')
        assert not h.added
        del h.allocations[h.lib_list]
        assert not h.live_libraries and not h.allocations
        h.machine.cleanup()
    h = InitHarness(path, allocation_failure=1)
    restore_cleanup(h)
    assert not h.call('L_InitLib')
    del h.allocations[h.lib_list]
    assert not h.live_libraries and not h.allocations
    h.machine.cleanup()
    print(f'{path.name}: native startup, pens, muigfx.library, optional libraries on first use and {count} failed opens unwind cleanly')


if __name__ == '__main__':
    for path in sys.argv[1:]:
        check(Path(path))

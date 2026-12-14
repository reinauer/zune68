#!/usr/bin/env python3
"""Execute linked Prefs actions on a 68000 with modeled config/GUI services.

This checks write/reload ownership and action sequences, not a GUI session.
"""
import sys
from pathlib import Path

from amitools.binfmt.BinFmt import BinFmt
from amitools.binfmt.Relocate import Relocate
from amitools.vamos.machine.machine import Machine

BASE, STACK = 0x10000, 0xf0000
MASTER, INTUITION, NAME, PAGE = 0x68000, 0x69000, 0x70000, 0x71000
SAVE, LOAD = 0x90420906, 0x90420907
TO_GADGETS, FROM_GADGETS = 0x80427043, 0x80425242
RETURN_ID, CONFIGDATA = 0x804276ef, 0x90420100
CD_APPLICATION, CD_APPLICATIONBASE = 0x90420900, 0x90420902
APP = 0x75000  # the program whose settings are edited
EXEC, DOS, UTILITY = 0x6a000, 0x6b000, 0x6c000
DEVPROC, ANCHOR = 0x73000, 0x74000
# sizeof(struct page_entry), desc, mcp_drawer
ENTRY, ENTRY_DESC, ENTRY_DRAWER = 318, 20, 28
AP_ENTRY_TYPE, AP_BUF = 24, 280  # ap_Info.fib_DirEntryType, ap_Buf


class PrefsHarness:
    def __init__(self, path):
        image = BinFmt().load_image(str(path))
        reloc = Relocate(image)
        self.symbols = {s.name.decode(): address + s.offset
                        for seg, address in zip(image.get_segments(),
                                                reloc.get_seq_addrs(BASE))
                        if seg.symtab for s in seg.symtab.symbols}
        self.machine = Machine()
        self.mem, self.cpu = self.machine.mem, self.machine.cpu
        self.mem.w_block(BASE, bytes(reloc.relocate_one_block(BASE)))
        self.mem.w32(self.symbols['_MUIMasterBase'], MASTER)
        self.mem.w32(self.symbols['_IntuitionBase'], INTUITION)
        self.mem.w_block(NAME, b'TESTAPP\0')
        entries = self.symbols['_main_page_entries']
        # The first real page is sufficient. Preserve the compiled array
        # stride by terminating it at its existing second entry.
        self.mem.w32(entries + 8, PAGE)
        self.mem.w32(entries + ENTRY, 0)
        self.events, self.configs = [], {}
        # Settings a new Configdata starts from: the program's, or global
        self.env = {'TESTAPP': 10, 'global': 10}
        self.next_config = 0x72000
        self.value = 10
        self.trap(self.symbols['_MUI_NewObject'], self.new_config)
        self.trap(self.symbols['_DoMethod'], self.method)
        self.trap(self.symbols['_snprintf'], self.format_path)
        self.trap(self.symbols['_aslfilerequest'], self.file_request)
        self.trap(MASTER - 36, self.dispose)
        self.trap(INTUITION - 648, self.set_attrs)

    def model_class_drawers(self, drawers):
        """LIBS: is one directory with these files, by drawer ('MUI/': [...])."""
        self.opened, self.matches = [], []
        for name, base in (('_SysBase', EXEC), ('_DOSBase', DOS),
                           ('_UtilityBase', UTILITY)):
            self.mem.w32(self.symbols[name], base)
        # All built-in pages again: their names are set when the GUI is made.
        self.mem.w32(self.symbols['_main_page_entries'] + ENTRY, NAME + 7)

        def result(value=0):
            self.cpu.w_reg(0, value)

        def alloc_anchor():
            self.mem.w_block(ANCHOR, bytes(AP_BUF + 256))
            result(ANCHOR)

        def open_library():
            self.opened.append(self.string(self.cpu.r_reg(9)))
            result()

        def next_match():
            if not self.matches:
                return result(232)  # ERROR_NO_MORE_ENTRIES
            self.mem.w32(ANCHOR + AP_ENTRY_TYPE, 0xfffffffd)  # ST_FILE
            self.mem.w_block(ANCHOR + AP_BUF, self.matches.pop(0).encode() + b'\0')
            result()

        def match_first():
            pattern = self.string(self.cpu.r_reg(1))
            self.matches = list(drawers.get(pattern[:pattern.index('#')], []))
            next_match()

        def file_part():
            path = self.cpu.r_reg(1)
            result(path + self.string(path).rfind('/') + 1)

        def stricmp():
            a, b = (self.string(self.cpu.r_reg(reg)).lower() for reg in (8, 9))
            result((a > b) - (a < b) & 0xffffffff)

        def copy_mem():  # libnix memcpy()
            source, target, size = (self.cpu.r_reg(reg) for reg in (8, 9, 0))
            self.mem.w_block(target, bytes(self.mem.r_block(source, size)))

        for address, callback in (
                (EXEC - 684, alloc_anchor), (EXEC - 690, result),
                (EXEC - 552, open_library), (EXEC - 624, copy_mem),
                (DOS - 126, result),
                (DOS - 642, lambda: result(0 if self.cpu.r_reg(2) else DEVPROC)),
                (DOS - 648, result), (DOS - 822, match_first),
                (DOS - 828, next_match), (DOS - 834, result),
                (DOS - 870, file_part), (UTILITY - 162, stricmp)):
            self.trap(address, callback)

    def external_pages(self):
        """(name, drawer) of the pages that follow the built-in ones."""
        pages = []
        entry = self.symbols['_main_page_entries']
        while self.mem.r32(entry):
            if not self.mem.r32(entry + ENTRY_DESC):
                pages.append((self.string(self.mem.r32(entry)),
                              self.string(self.mem.r32(entry + ENTRY_DRAWER))))
            entry += ENTRY
        return pages

    def trap(self, address, callback):
        index = self.machine.traps.alloc(lambda opcode, pc: callback())
        self.mem.w16(address, 0xa000 | index)
        self.mem.w16(address + 2, 0x4e75)

    def arg(self, index):
        return self.mem.r32(self.cpu.r_sp() + 4 + 4 * index)

    def string(self, address):
        data = bytearray()
        while self.mem.r8(address):
            data.append(self.mem.r8(address))
            address += 1
        return data.decode()

    def new_config(self):
        # MUI_NewObject(MUIC_Configdata, tag, data, ...): an application
        # or base name loads its own settings, nothing or another name the
        # global ones
        tag, data = self.arg(1), self.arg(2)
        source = 'global'
        if (tag == CD_APPLICATION and data == APP) or \
                (tag == CD_APPLICATIONBASE and data and self.string(data) == 'TESTAPP'):
            source = 'TESTAPP'
        config = self.next_config
        self.next_config += 16
        self.configs[config] = self.env[source]
        self.events.append(('new', config))
        self.cpu.w_reg(0, config)

    def dispose(self):
        config = self.cpu.r_reg(8)
        del self.configs[config]
        self.events.append(('dispose', config))

    def set_attrs(self):
        tags = self.cpu.r_reg(9)
        assert self.mem.r32(tags) == CONFIGDATA
        config = self.mem.r32(tags + 4)
        assert config in self.configs
        self.events.append(('reload', config))
        self.cpu.w_reg(0, 1)

    def format_path(self):
        # Exercise the real callers while excluding libc and filesystem I/O.
        template = self.string(self.arg(2))
        value = self.string(self.arg(3)) if self.arg(3) else 'TESTAPP'
        self.mem.w_block(self.arg(0), (template % value).encode() + b'\0')
        self.cpu.w_reg(0, 0)

    def file_request(self):
        self.mem.w_block(self.arg(3), b'RAM:import.prefs\0')
        self.cpu.w_reg(0, 1)

    def method(self):
        obj, method = self.arg(0), self.arg(1)
        if method == TO_GADGETS:
            assert obj == PAGE
            self.value = self.configs[self.arg(2)]
            self.events.append(('gadgets', self.value))
        elif method == FROM_GADGETS:
            assert obj == PAGE
            self.configs[self.arg(2)] = self.value
        elif method == SAVE:
            path = self.string(self.arg(2))
            self.events.append(('save', path, self.configs[obj]))
            if path == 'ENV:zune/TESTAPP.prefs':
                self.env['TESTAPP'] = self.configs[obj]
        elif method == LOAD:
            self.configs[obj] = 30
        elif method == RETURN_ID:
            assert self.arg(2) == 0xffffffff
            self.events.append(('quit',))
        else:
            raise AssertionError(hex(method))
        self.cpu.w_reg(0, 1)

    def call(self, name, *args):
        for index, value in enumerate(args):
            self.mem.w32(STACK + index * 4, value)
        self.machine.prepare(self.symbols['_' + name], STACK)
        result = self.machine.execute(100000)
        assert self.machine.was_exit(result), name
        assert self.cpu.r_sp() == STACK, name

    def changes(self):
        return [event for event in self.events if event[0] in ('save', 'reload')]


def check(path):
    for action in ('main_cancel_pressed', 'main_revert_pressed'):
        h = PrefsHarness(path)
        try:
            h.call('load_prefs', NAME)
            h.events.clear()
            h.value = 20  # Edits to gadgets alone are not a live Test.
            h.call(action)
            assert h.value == 10
            assert h.changes() == [], 'untested edits must not write or reload'
            if 'cancel' in action:
                assert ('quit',) in h.events

            h.value = 20
            h.call('main_test_pressed')
            assert ('save', 'ENV:zune/TESTAPP.prefs', 20) in h.events
            h.events.clear()
            h.call(action)
            assert h.value == 10
            assert h.changes()[0] == ('save', 'ENV:zune/TESTAPP.prefs', 10)
            assert len(h.changes()) == 2, 'restore once and reload own prefs'
            h.events.clear()
            h.call('main_cancel_pressed')
            assert h.changes() == [], 'Revert must clear the live-Test state'
        finally:
            h.machine.cleanup()

    h = PrefsHarness(path)
    try:
        h.call('load_prefs', NAME)
        h.events.clear()
        h.call('main_open_menu')
        assert h.value == 30
        assert ('save', 'ENV:zune/TESTAPP.prefs', 30) in h.events
        created = [event[1] for event in h.events if event[0] == 'new']
        assert len(created) == 3  # import, save, own live configuration
        assert created[0] not in h.configs, 'import must release its temporary'
        assert created[1] not in h.configs, 'save must release its temporary'
        assert created[2] in h.configs, 'Application owns its live configuration'
        h.events.clear()
        h.call('main_cancel_pressed')
        assert h.changes()[0] == ('save', 'ENV:zune/TESTAPP.prefs', 10)

        for action, paths in (
                ('main_use_pressed', ['ENV:zune/TESTAPP.prefs']),
                ('main_save_pressed', ['ENVARC:zune/TESTAPP.prefs',
                                       'ENV:zune/TESTAPP.prefs'])):
            h.events.clear()
            h.value = 40
            h.call(action)
            assert h.changes() == [('save', name, 40) for name in paths]
            assert ('quit',) in h.events
    finally:
        h.machine.cleanup()
    print(f'{path.name}: Cancel/Revert, Test/import restoration and Save/Use OK')


def check_page_scan(path):
    h = PrefsHarness(path)
    try:
        h.model_class_drawers({'Zune/': ['Zune/Second.mcp'],
                               'MUI/': ['MUI/First.mcp', 'MUI/second.mcp']})
        h.call('find_mcps')
        assert h.opened == [], f'start-up must not run the classes: {h.opened}'
        assert h.external_pages() == [('Second', 'Zune/'), ('First', 'MUI/')]
    finally:
        h.machine.cleanup()
    print(f'{path.name}: external pages are listed without opening their classes')


def check_unloaded_page(path):
    """A page not shown yet has no gadgets: Open, Use and Save As must
    carry the file's settings for it, not those in use before."""
    h = PrefsHarness(path)
    try:
        h.mem.w32(h.symbols['_appaddr'], APP)
        h.env['global'] = 5
        h.mem.w32(h.symbols['_main_page_entries'] + 8, 0)
        h.call('load_prefs', NAME)
        h.events.clear()
        h.call('main_open_menu')
        saves = [e for e in h.changes() if e[0] == 'save']
        assert saves and all(e == ('save', 'ENV:zune/TESTAPP.prefs', 30) for e in saves), saves
        h.events.clear()
        h.call('main_use_pressed')
        assert h.changes() == [('save', 'ENV:zune/TESTAPP.prefs', 30)], h.changes()
        h.events.clear()
        h.call('main_saveas_menu')
        assert h.changes() == [('save', 'RAM:import.prefs', 30)], h.changes()
    finally:
        h.machine.cleanup()
    print(f'{path.name}: Open, Use and Save As keep the settings of pages not shown')


if __name__ == '__main__':
    check(Path(sys.argv[1]))
    check_page_scan(Path(sys.argv[1]))
    check_unloaded_page(Path(sys.argv[1]))

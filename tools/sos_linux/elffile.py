"""The few parts of an ELF64 file that preparing the game needs: dynamic symbols, dynamic fields, and writing a stub library.

Read from the program headers and the dynamic table, as the loader does, so files without section headers work and no
binutils are needed on the player's PC.
"""

from __future__ import annotations

import struct
from pathlib import Path

PT_LOAD, PT_DYNAMIC, PT_GNU_STACK = 1, 2, 0x6474E551
DT_NEEDED, DT_HASH, DT_STRTAB, DT_SYMTAB, DT_STRSZ, DT_SYMENT, DT_SONAME = 1, 4, 5, 6, 10, 11, 14
DT_RELA, DT_REL, DT_JMPREL = 7, 17, 23
DT_GNU_HASH, DT_VERSYM = 0x6FFFFEF5, 0x6FFFFFF0
TABLES = (DT_HASH, DT_STRTAB, DT_RELA, DT_REL, DT_JMPREL, DT_GNU_HASH, DT_VERSYM)


class ElfFile:
    def __init__(self, path: Path):
        self.data = data = Path(path).read_bytes()
        if data[:6] != b"\x7fELF\x02\x01":
            raise ValueError(f"{path} is not a little-endian ELF64 file")
        table, = struct.unpack_from("<Q", data, 32)
        size, count = struct.unpack_from("<HH", data, 54)
        self.segments = []
        dynamic = None
        for index in range(count):
            kind, _flags, offset, address, _physical, length = struct.unpack_from("<IIQQQQ", data, table + index * size)
            if kind == PT_LOAD:
                self.segments.append((address, offset, length))
            elif kind == PT_DYNAMIC:
                dynamic = (offset, length)
        self.dynamic: list[tuple[int, int]] = []
        if dynamic:
            for at in range(dynamic[0], dynamic[0] + dynamic[1], 16):
                tag, value = struct.unpack_from("<qQ", data, at)
                if tag == 0:
                    break
                self.dynamic.append((tag, value))
        self.fields = dict(self.dynamic)

    def _offset(self, address: int) -> int:
        for start, offset, length in self.segments:
            if start <= address < start + length:
                return address - start + offset
        raise ValueError(f"address {address:#x} is not in the file")

    def _string(self, index: int) -> str:
        start = self._offset(self.fields[DT_STRTAB]) + index
        return self.data[start:self.data.index(b"\0", start)].decode("latin-1")

    @property
    def needed(self) -> list[str]:
        return [self._string(value) for tag, value in self.dynamic if tag == DT_NEEDED]

    def _symbol_count(self) -> int:
        if DT_HASH in self.fields:
            return struct.unpack_from("<I", self.data, self._offset(self.fields[DT_HASH]) + 4)[0]
        if DT_GNU_HASH not in self.fields:  # as in the relinked executable: the next table ends this one
            return self._bounded_symbol_count()
        at = self._offset(self.fields[DT_GNU_HASH])
        buckets, first, bloom, _shift = struct.unpack_from("<4I", self.data, at)
        at += 16 + bloom * 8
        last = max(struct.unpack_from(f"<{buckets}I", self.data, at), default=0)
        if last < first:
            return first
        chains = at + buckets * 4
        while not struct.unpack_from("<I", self.data, chains + (last - first) * 4)[0] & 1:
            last += 1
        return last + 1

    def _bounded_symbol_count(self) -> int:
        start = self.fields[DT_SYMTAB]
        ends = [value for tag, value in self.dynamic if tag in TABLES and value > start]
        ends += [address + length for address, _offset, length in self.segments if address <= start < address + length]
        return (min(ends) - start) // 24

    def symbols(self, defined: bool) -> set[str]:
        """Names of the global symbols the file defines, or of those it leaves undefined. A name with a version cannot be a PS5 NID."""
        if DT_SYMTAB not in self.fields:
            return set()
        table = self._offset(self.fields[DT_SYMTAB])
        versions = self._offset(self.fields[DT_VERSYM]) if DT_VERSYM in self.fields else None
        names = set()
        for index in range(1, self._symbol_count()):
            name, info, _other, section = struct.unpack_from("<IBBH", self.data, table + index * 24)
            if info >> 4 == 0 or name == 0 or (section != 0) != defined:
                continue
            versioned = versions is not None and struct.unpack_from("<H", self.data, versions + index * 2)[0] & 0x7FFF > 1
            names.add(self._string(name) + ("@" if versioned else ""))
        return names


def symbols(path: Path, defined: bool) -> set[str]:
    try:
        return ElfFile(path).symbols(defined)
    except (OSError, ValueError, struct.error):
        return set()


def needed(path: Path) -> list[str]:
    try:
        return ElfFile(path).needed
    except (OSError, ValueError, struct.error):
        return []


def _hash(name: bytes) -> int:
    value = 0
    for byte in name:
        value = (value << 4) + byte
        high = value & 0xF0000000
        value = (value ^ high >> 24) & ~high
    return value & 0xFFFFFFFF


REPORT_LIMIT = 24
REPORT_TEXT = b"[sos-stub] unimplemented NID import called: "
PAGE = 0x1000


def _stub_code(names: list[bytes], text: int, strings: int, counter: int) -> tuple[bytes, list[int]]:
    """Machine code at address text: a common part, then one function per name.

    A function loads its message and length and calls the common part, which writes the message for the first calls of the
    process, and returns 0. Only registers a call may change are used, and nothing outside this library is.
    """
    code = bytearray()
    code += bytes.fromhex("b801000000")                                        # mov eax, 1
    code += bytes.fromhex("f00fc105") + struct.pack("<i", counter - (text + len(code) + 8))  # lock xadd [rip + counter], eax
    code += bytes.fromhex("83f8") + bytes([REPORT_LIMIT])                      # cmp eax, REPORT_LIMIT
    code += bytes.fromhex("730c")                                              # jae done
    code += bytes.fromhex("b801000000" "bf02000000" "0f05")                    # mov eax, 1 (write); mov edi, 2 (stderr); syscall
    code += bytes.fromhex("31c0" "c3")                                         # done: xor eax, eax; ret
    entries, at = [], strings
    for name in names:
        code += b"\xcc" * (-len(code) % 16)
        entries.append(text + len(code))
        length = len(REPORT_TEXT) + len(name) + 1
        code += bytes.fromhex("488d35") + struct.pack("<i", at - (text + len(code) + 7))     # lea rsi, [rip + message]
        code += b"\xba" + struct.pack("<I", length)                                          # mov edx, length
        code += b"\xe9" + struct.pack("<i", -(len(code) + 5))                                # jmp the common part
        at += length
    return bytes(code), entries


def write_stub_library(path: Path, soname: str, names: list[str]) -> None:
    """A shared library that defines every name as a function that reports the call on stderr and returns 0."""
    raw = [name.encode("latin-1") for name in names]
    string_table = bytearray(b"\0")
    offsets = []
    for name in raw:
        offsets.append(len(string_table))
        string_table += name + b"\0"
    soname_at = len(string_table)
    string_table += soname.encode() + b"\0"
    buckets = max(1, len(raw) // 2) | 1
    heads, chain = [0] * buckets, [0] * (len(raw) + 1)
    for index, name in enumerate(raw, 1):
        slot = _hash(name) % buckets
        chain[index], heads[slot] = heads[slot], index
    hash_table = struct.pack(f"<II{buckets}I{len(chain)}I", buckets, len(chain), *heads, *chain)
    messages = b"".join(REPORT_TEXT + name + b"\n" for name in raw)

    def page(value: int) -> int:
        return (value + PAGE - 1) & ~(PAGE - 1)

    headers = 64 + 5 * 56
    symbols_at = headers + (-headers % 8)
    hash_at = symbols_at + (len(raw) + 1) * 24
    strings_at = hash_at + len(hash_table)
    messages_at = strings_at + len(string_table)
    read_only = messages_at + len(messages)
    text = page(read_only)
    dynamic_at = page(text + len(_stub_code(raw, text, messages_at, text)[0]))
    fields = [(DT_SONAME, soname_at), (DT_HASH, hash_at), (DT_STRTAB, strings_at), (DT_SYMTAB, symbols_at),
              (DT_STRSZ, len(string_table)), (DT_SYMENT, 24), (0, 0)]
    dynamic = b"".join(struct.pack("<qQ", *field) for field in fields)
    counter = dynamic_at + len(dynamic)
    code, entries = _stub_code(raw, text, messages_at, counter)
    symbols_table = bytes(24) + b"".join(
        struct.pack("<IBBHQQ", offset, 0x12, 0, 1, entry, 15) for offset, entry in zip(offsets, entries))

    image = bytearray(counter + 8)
    image[0:64] = struct.pack("<16sHHIQQQIHHHHHH", b"\x7fELF\x02\x01\x01", 3, 62, 1, 0, 64, 0, 0, 64, 56, 5, 64, 0, 0)
    program = [(PT_LOAD, 4, 0, read_only, PAGE), (PT_LOAD, 5, text, len(code), PAGE), (PT_LOAD, 6, dynamic_at, len(dynamic) + 8, PAGE),
               (PT_DYNAMIC, 6, dynamic_at, len(dynamic), 8), (PT_GNU_STACK, 6, 0, 0, 16)]
    for index, (kind, flags, at, length, align) in enumerate(program):
        struct.pack_into("<IIQQQQQQ", image, 64 + index * 56, kind, flags, at, at, at, length, length, align)
    for at, part in ((symbols_at, symbols_table), (hash_at, hash_table), (strings_at, string_table), (messages_at, messages),
                     (text, code), (dynamic_at, dynamic)):
        image[at:at + len(part)] = part
    path.write_bytes(image)

import argparse
from array import array
import json
from pathlib import Path
import struct


LF_CLASS = 0x1504
LF_STRUCTURE = 0x1505
LF_FIELDLIST = 0x1203
LF_MEMBER = 0x150d
LF_BCLASS = 0x1400
LF_STMEMBER = 0x150e
LF_METHOD = 0x150f
LF_NESTTYPE = 0x1510
LF_ONEMETHOD = 0x1511
LF_VFUNCTAB = 0x1409
LF_INDEX = 0x1404
FORWARD_REFERENCE = 0x80


def stream(path, index):
    with path.open("rb") as source:
        header = source.read(56)
        assert header.startswith(b"Microsoft C/C++ MSF 7.00"), "not an MSF 7 PDB"
        block_size, _, _, size, _, block_map = struct.unpack_from("<6I", header, 32)
        count = (size + block_size - 1) // block_size
        source.seek(block_map * block_size)
        blocks = struct.unpack(f"<{count}I", source.read(count * 4))
        directory = bytearray()
        for block in blocks:
            source.seek(block * block_size)
            directory.extend(source.read(block_size))
        count = struct.unpack_from("<I", directory)[0]
        sizes = struct.unpack_from(f"<{count}I", directory, 4)
        cursor = 4 + 4 * count
        for size in sizes[:index]:
            if size != 0xffffffff:
                cursor += ((size + block_size - 1) // block_size) * 4
        size = sizes[index]
        count = (size + block_size - 1) // block_size
        blocks = struct.unpack_from(f"<{count}I", directory, cursor)
        result = bytearray()
        for block in blocks:
            source.seek(block * block_size)
            result.extend(source.read(block_size))
        return result[:size]


def number(data, offset):
    value = struct.unpack_from("<H", data, offset)[0]
    if value < 0x8000:
        return value, offset + 2
    forms = {
        0x8000: "b",
        0x8001: "h",
        0x8002: "H",
        0x8003: "i",
        0x8004: "I",
        0x8009: "q",
        0x800a: "Q",
    }
    form = forms[value]
    return (
        struct.unpack_from("<" + form, data, offset + 2)[0],
        offset + 2 + struct.calcsize(form),
    )


def string(data, offset):
    end = data.index(0, offset)
    return data[offset:end].decode("utf-8"), end + 1


def layouts(path, wanted):
    data = stream(path, 2)
    _, header_size, first, last = struct.unpack_from("<4I", data)
    offsets = array("I")
    cursor = header_size
    found = {}
    for _ in range(first, last):
        size, kind = struct.unpack_from("<HH", data, cursor)
        offsets.append(cursor)
        if kind in (LF_CLASS, LF_STRUCTURE):
            _, flags, fields = struct.unpack_from("<HHI", data, cursor + 4)
            if not flags & FORWARD_REFERENCE:
                byte_size, name_offset = number(data, cursor + 20)
                name, _ = string(data, name_offset)
                if name in wanted:
                    found[name] = {"size": byte_size, "fields_index": fields}
        cursor += size + 2

    def fields(index):
        cursor = offsets[index - first]
        size, kind = struct.unpack_from("<HH", data, cursor)
        assert kind == LF_FIELDLIST, f"expected LF_FIELDLIST: {kind:x}"
        end = cursor + size + 2
        cursor += 4
        members = {}
        bases = []
        while cursor < end:
            if data[cursor] >= 0xf0:
                cursor += data[cursor] & 15
                continue
            kind = struct.unpack_from("<H", data, cursor)[0]
            cursor += 2
            if kind == LF_MEMBER:
                cursor += 6
                offset, cursor = number(data, cursor)
                name, cursor = string(data, cursor)
                members[name] = offset
            elif kind == LF_BCLASS:
                cursor += 6
                offset, cursor = number(data, cursor)
                bases.append(offset)
            elif kind in (LF_STMEMBER, LF_METHOD, LF_NESTTYPE):
                cursor += 6
                _, cursor = string(data, cursor)
            elif kind == LF_ONEMETHOD:
                attributes = struct.unpack_from("<H", data, cursor)[0]
                cursor += 6
                if (attributes >> 2) & 7 in (4, 6):
                    cursor += 4
                _, cursor = string(data, cursor)
            elif kind == LF_VFUNCTAB:
                cursor += 6
            elif kind == LF_INDEX:
                continuation = struct.unpack_from("<I", data, cursor + 2)[0]
                cursor += 6
                more, inherited = fields(continuation)
                members.update(more)
                bases.extend(inherited)
            else:
                raise ValueError(f"unsupported CodeView field kind {kind:x}")
        return members, bases

    for value in found.values():
        value["members"], value["bases"] = fields(value.pop("fields_index"))
    return found


def verify(path):
    expected = json.loads(Path(__file__).with_name("chrome_abi.json").read_text())
    actual = layouts(path, expected)
    for name, checks in expected.items():
        assert name in actual, f"missing type: {name}"
        for kind, value in checks.items():
            if kind == "members":
                for member, offset in value.items():
                    assert actual[name][kind].get(member) == offset, (
                        f"{name}::{member} layout changed"
                    )
            else:
                assert actual[name][kind] == value, f"{name} {kind} layout changed"
    print(f"PASS: {len(expected)} native ABI layout checks")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pdb", type=Path)
    verify(parser.parse_args().pdb)

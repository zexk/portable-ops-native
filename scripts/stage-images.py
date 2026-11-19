#!/usr/bin/env python3
"""Make every stage's code from the disc, as the game has it when it runs.

usage: scripts/stage-images.py po|po-eu|po-jp|pop|pop-eu|pop-jp DISC OUT_DIR

The engine loads a stage PRX, starts it, then links it to itself with the
stage's .rlc file (from its _zar archive): offsets into the engine's text and
data, relocated by the engine's own loader (PO 0x1E04 stores the table, 0x1C0C
applies it) with the same entry format as a PRX's relocations. Both startup
and linked code are written as OUT_DIR/mod<BASE>_mgp_stage_<HASH>.bin, with
module_start in a .entry sidecar, without playing to the stage; a startup
image also gets a .startup sidecar with the only code that runs from it
(startup_ranges). Then: scripts/add-modules.py <edition> OUT_DIR
"""
import pathlib
import struct
import sys
import zlib

# Where the port loads the engine and the stages (the first is the engine's
# text, the second its data segment's address), per edition.
EDITIONS = {
    'po': {'engine': (0x08804000, 0x08804000 + 0x1EED40), 'stage': 0x08B72F00},
    'po-jp': {'engine': (0x08804000, 0x08804000 + 0x1EEE00), 'stage': 0x08B72F00},
    'po-eu': {'engine': (0x08804000, 0x08804000 + 0x1F6DC0), 'stage': 0x08B7D000},
    'pop': {'engine': (0x08804000, 0x08804000 + 0x170480), 'stage': 0x08B10600},
    'pop-jp': {'engine': (0x08804000, 0x08804000 + 0x170540), 'stage': 0x08B11600},
    'pop-eu': {'engine': (0x08804000, 0x08804000 + 0x176D40), 'stage': 0x08B15000},
}


def fnv1a64(data):
    value = 0xCBF29CE484222325
    for byte in data:
        value = ((value ^ byte) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return value


def iso_files(disc):
    """{path: (offset, size)} of every file on an ISO 9660 image."""
    image = open(disc, 'rb')

    def read(sector, size):
        image.seek(sector * 2048)
        return image.read(size)

    files = {}

    def walk(sector, size, prefix):
        data = read(sector, size)
        position = 0
        while position < len(data):
            length = data[position]
            if length == 0:
                position = (position // 2048 + 1) * 2048
                continue
            extent, extent_size = struct.unpack_from('<I', data, position + 2)[0], struct.unpack_from('<I', data, position + 10)[0]
            flags, name_length = data[position + 25], data[position + 32]
            name = data[position + 33:position + 33 + name_length].decode('latin1').split(';')[0].lower()
            if name not in ('\0', '\1'):
                path = prefix + '/' + name
                if flags & 2:
                    walk(extent, extent_size, path)
                else:
                    files[path] = (extent * 2048, extent_size)
            position += length

    root = read(16, 2048)[156:190]
    walk(struct.unpack_from('<I', root, 2)[0], struct.unpack_from('<I', root, 10)[0], '')
    return image, files


def relocate(memory, entries, patch_bases, target_bases, engine):
    """Apply PSP relocation entries (offset, info) to memory, which holds the
    image from patch_bases[0]. A PRX's own HI16 pairs with the next LO16 of
    the same segments (as the port's loader does); the engine's loader pairs
    it with the next LO16 of any and reads that low half at the HI16's
    segment. (The engine also knows 0xFA, a chain of HI16s; no stage uses it.)"""
    def high(value):
        low = value & 0xFFFF
        return ((value - (low - 0x10000 if low & 0x8000 else low)) >> 16) & 0xFFFF

    original = memory if engine else bytes(memory)
    for i, (offset, info) in enumerate(entries):
        kind, segment = info & 0xFF, (info >> 8) & 0xFF
        where = patch_bases[segment] - patch_bases[0] + offset
        base = target_bases[(info >> 16) & 0xFF]
        op = struct.unpack_from('<I', original, where)[0]
        if kind == 2:
            op = (op + base) & 0xFFFFFFFF
        elif kind == 4:
            op = (op & 0xFC000000) | (((op & 0x3FFFFFF) + (base >> 2)) & 0x3FFFFFF)
        elif kind == 5:
            pair = next((j for j in range(i + 1, len(entries)) if entries[j][1] & 0xFF == 6 and
                         (engine or entries[j][1] >> 8 == info >> 8)), None)
            if pair is None and not engine:
                continue
            low_at = patch_bases[segment if engine else (entries[pair][1] >> 8) & 0xFF] - patch_bases[0] + \
                entries[pair if pair is not None else i][0]
            low = struct.unpack_from('<I', original, low_at)[0] & 0xFFFF
            op = (op & 0xFFFF0000) | high(((op & 0xFFFF) << 16) + (low - 0x10000 if low & 0x8000 else low) + base)
        elif kind == 6:
            op = (op & 0xFFFF0000) | ((op + base) & 0xFFFF)
        else:
            continue
        struct.pack_into('<I', memory, where, op)


def stage_code(prx, rlc, edition, *, linked=True):
    """The stage code after PRX relocation, optionally linked to the engine."""
    shoff, = struct.unpack_from('<I', prx, 0x20)
    phoff, = struct.unpack_from('<I', prx, 0x1C)
    phnum, shnum, shstrndx = struct.unpack_from('<HxxHH', prx, 0x2C)
    base = EDITIONS[edition]['stage']
    segments = [struct.unpack_from('<8I', prx, phoff + i * 32) for i in range(phnum)]
    loads = [segment for segment in segments if segment[0] == 1]
    bases = [base + segment[2] for segment in loads]
    size = max(segment[2] + segment[5] for segment in loads)
    memory = bytearray(size)
    for segment in loads:
        memory[segment[2]:segment[2] + segment[4]] = prx[segment[1]:segment[1] + segment[4]]
    sections = [struct.unpack_from('<10I', prx, shoff + i * 40) for i in range(shnum)]
    names = sections[shstrndx][4]

    def name(section):
        return prx[names + section[0]:prx.index(b'\0', names + section[0])].decode()

    for section in sections:
        if section[1] == 0x700000A0:
            entries = list(struct.iter_unpack('<II', prx[section[4]:section[4] + section[5]]))
            relocate(memory, entries, bases, bases, False)
    if linked:
        relocate(memory, list(struct.iter_unpack('<II', rlc[:len(rlc) & ~7])), bases, EDITIONS[edition]['engine'], True)
    by_name = {name(section): section for section in sections}
    # The port's code: the first segment, up to the import stubs.
    end = min(loads[0][5], by_name['.sceStub.text'][3] if '.sceStub.text' in by_name else loads[0][5])
    return bytes(memory[:end])


def startup_ranges(code, base, entry):
    """module_start's static closure in a startup image, as byte ranges.

    Only module_start runs from a startup image: the engine links the stage
    once it returns and flushes the instruction cache, and the runtime then
    identifies the linked image. A closure without computed jumps or calls
    that stays inside the image is all of that code; otherwise None, and the
    image gets a full corpus.
    """
    # Words to compile, and instructions walked (a delay slot is compiled but
    # walked only if a branch also lands on it).
    seen, walked, work = set(), set(), [entry - base]
    while work:
        at = work.pop()
        while at not in walked:
            if not 0 <= at <= len(code) - 8:
                return None
            word, = struct.unpack_from('<I', code, at)
            seen.add(at)
            walked.add(at)
            op, rs, rt = word >> 26, (word >> 21) & 31, (word >> 16) & 31
            branch = at + 4 + (((word & 0xFFFF) ^ 0x8000) - 0x8000) * 4
            jump = (((base + at + 4) & 0xF0000000) | (word & 0x3FFFFFF) << 2) - base
            if op == 0 and (word & 0x3F) in (8, 9):  # jr, jalr
                if (word & 0x3F) == 9 or rs != 31:
                    return None
                seen.add(at + 4)
                break
            if op in (2, 3) or (op == 4 and rs == rt == 0):  # j, jal, b
                seen.add(at + 4)
                target = jump if op in (2, 3) else branch
                if op == 3:
                    work.append(target)
                    at += 8
                else:
                    at = target
                continue
            if op in (4, 5, 6, 7, 0x14, 0x15, 0x16, 0x17) or (op == 1 and rt in (0, 1, 2, 3, 16, 17, 18, 19)) \
                    or (op in (0x11, 0x12) and rs == 8):  # conditional branches and calls, FPU and VFPU too
                seen.add(at + 4)
                work.append(branch)
                at += 8
                continue
            at += 4
    ranges = []
    for at in sorted(seen):
        if ranges and ranges[-1][1] == at:
            ranges[-1][1] = at + 4
        else:
            ranges.append([at, at + 4])
    return [tuple(r) for r in ranges]


def zar_files(zar):
    data = zlib.decompress(zar[4:])
    files, position = {}, 4
    while position < len(data):
        end = data.index(b'\0', position)
        name = data[position:end].decode('latin1')
        if not name:
            break
        position = (end + 1 + 3) & ~3
        size, = struct.unpack_from('<I', data, position)
        position = (position + 1 + 15) & ~15
        files[name] = data[position:position + size]
        position += size + 1
    return files


def main():
    edition, disc, out = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3])
    # Online play loads stages above the network modules: BASE and the stages.
    if len(sys.argv) > 4:
        EDITIONS[edition]['stage'] = int(sys.argv[4], 16)
    only = set(sys.argv[5:])
    out.mkdir(parents=True, exist_ok=True)
    image, files = iso_files(disc)

    def read(path):
        offset, size = files[path]
        image.seek(offset)
        return image.read(size)

    stages = sorted(path.split('/')[-2] for path in files if path.startswith('/psp_game/usrdir/stage/') and path.endswith('.prx'))
    for stage in (s for s in stages if not only or s in only):
        folder = '/psp_game/usrdir/stage/%s/' % stage
        rlc = zar_files(read(folder + '_zar')).get(stage + '.rlc', b'')
        prx = read(folder + stage + '.prx')
        for linked in (False, True):
            code = stage_code(prx, rlc, edition, linked=linked)
            path = out / ('mod%08X_mgp_stage_%016X.bin' % (EDITIONS[edition]['stage'], fnv1a64(code)))
            path.write_bytes(code)
            # The words that change when the stage or the engine moves: the
            # relocated ones, offsets a line (.relocs, for psp_recomp --templates).
            # Linked again with both bases moved by amounts that change every
            # half of a HI16/LO16 pair.
            saved = EDITIONS[edition]
            EDITIONS[edition] = {'stage': saved['stage'] + 0x41234,
                                 'engine': tuple(base + 0x105678 for base in saved['engine'])}
            moved = stage_code(prx, rlc, edition, linked=linked)
            EDITIONS[edition] = saved
            path.with_suffix('.relocs').write_text(''.join(
                '%X\n' % at for at in range(0, len(code) & ~3, 4) if code[at:at + 4] != moved[at:at + 4]))
            # module_start need not have a prologue the analyzer recognises.
            entry = EDITIONS[edition]['stage'] + struct.unpack_from('<I', prx, 0x18)[0]
            path.with_suffix('.entry').write_text('0x%08X\n' % entry)
            # A startup image needs code for module_start only (.startup, START-END
            # a line, as in .stubs); a linked image, or one equal to it, all of it.
            ranges = None if linked else startup_ranges(code, EDITIONS[edition]['stage'], entry)
            if ranges:
                path.with_suffix('.startup').write_text(''.join('%X-%X\n' % r for r in ranges))
            else:
                path.with_suffix('.startup').unlink(missing_ok=True)
            print('%s (%s): %s%s' % (stage, 'linked' if linked else 'startup', path.name,
                                     ' (full: module_start has computed jumps)' if not linked and not ranges else ''))


if __name__ == '__main__':
    main()

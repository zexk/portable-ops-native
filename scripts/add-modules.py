#!/usr/bin/env python3
"""Recompile dumped game modules, one library each.

usage: scripts/add-modules.py po|po-eu|po-jp|pop|pop-eu|pop-jp [DUMP_DIR]
       scripts/add-modules.py --pool-templates GENERATED_DIR POOL_DIR

A run with <prefix>_DUMP_MODULES=DUMP_DIR writes the code of every module it
loads, as it is in memory at its first run (the game patches stage code after
loading it), to DUMP_DIR/mod<BASE>_<NAME>_<HASH>.bin, with the import stubs
inside its code, if any, in a .stubs file beside it. Each dump not yet in
profiles/<edition>/overlays/ is wrapped in an ELF, recompiled at its base with
psp_recomp, and given the meta.txt (size = code_size = the dump's size, hash =
its FNV-1a) the build turns into a library the host installs when that code
runs again. Then its units are pooled (pool_units); without DUMP_DIR only that
runs. Then rebuild: cmake -S . -B out/<edition> && cmake --build out/<edition>.

A dump with a .relocs file beside it (stage-images.py writes one: the words
that change when the stage or the engine moves) is recompiled as function
templates instead (psp_recomp --templates, meta.txt format=templates2): its
library keeps its functions' tables and one dispatcher, and the templates go to
profiles/templates/, one library shared by every edition of both games
(pool_templates). Run one add-modules at a time: the pool is shared.
"""
import concurrent.futures
import hashlib
import os
import pathlib
import re
import subprocess
import sys
import shutil
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
TEMPLATES = ROOT / 'profiles' / 'templates'
# Source per template chunk: big enough to share the headers, small enough to
# compile in the memory a generated unit gets.
CHUNK_BYTES = 1 << 20
# meta.txt of a module built from templates; a module of an older layout is
# built again.
TEMPLATES_FORMAT = 'format=templates2'
# Modules left to the interpreter.
SKIP = set()
NAME = re.compile(r'^mod([0-9A-F]{8})_(.+)_([0-9A-F]{16})$')

def fnv1a64(data):
    value = 0xCBF29CE484222325
    for byte in data:
        value = ((value ^ byte) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return value


def main():
    edition, dumps = sys.argv[1], (sys.argv[2:] or [None])[0]
    recomp = ROOT / 'out' / edition / 'portablekit' / 'psp_recomp'
    wrap = ROOT / 'portablekit' / 'tools' / 'wrap_overlay.py'
    overlays = ROOT / 'profiles' / edition / 'overlays'
    jobs = []  # (prefix, staged directory, its generation), pooled in order
    pool = concurrent.futures.ThreadPoolExecutor(max_workers=max(1, (os.cpu_count() or 2) // 2))
    for dump in sorted(pathlib.Path(dumps).glob('mod*.bin')) if dumps else []:
        match = NAME.match(dump.stem)
        if not match:
            continue
        base, name, digest = int(match.group(1), 16), match.group(2), int(match.group(3), 16)
        if name in SKIP:
            continue
        data = dump.read_bytes()
        assert fnv1a64(data) == digest, '%s: hash does not match its name' % dump.name
        prefix = re.sub(r'\W', '_', dump.stem)
        target = overlays / prefix
        # A stage's startup image runs module_start alone (stage-images.py
        # writes its closure to .startup): coverage=startup compiles only that.
        startup = dump.with_suffix('.startup')
        coverage = 'startup' if startup.exists() else 'full'
        relocs = dump.with_suffix('.relocs')
        if (target / 'meta.txt').exists():
            lines = (target / 'meta.txt').read_text().splitlines()
            # A module moves from units to templates, never back: a dump of
            # a stage taken at run time has no .relocs.
            if 'coverage=' + coverage in lines and (TEMPLATES_FORMAT in lines or not relocs.exists()):
                continue
        overlays.mkdir(parents=True, exist_ok=True)
        # Import stubs inside the code (<id>.stubs, offsets START-END a line)
        # stay out of the corpus: calls to them must reach the HLE.
        stubs = dump.with_suffix('.stubs')
        exclude = []
        if stubs.exists():
            for line in stubs.read_text().split():
                start, end = (int(text, 16) for text in line.split('-'))
                exclude += ['--exclude', '0x%X-0x%X' % (start, end)]
        if startup.exists():
            cursor = 0
            for line in startup.read_text().split() + ['%X-%X' % (len(data), len(data))]:
                start, end = (int(text, 16) for text in line.split('-'))
                if cursor < start:
                    exclude += ['--exclude', '0x%X-0x%X' % (cursor, start)]
                cursor = end
        entry = dump.with_suffix('.entry')
        if entry.exists():
            exclude += ['--entry', entry.read_text().strip()]
        # Full emission covers computed jumps and scheduler continuations that
        # static analysis cannot find. Keep import stubs excluded for the HLE.
        # Generate separately so a failed conversion leaves the old corpus intact.
        staged = pathlib.Path(tempfile.mkdtemp(dir=overlays))
        templates = ['--templates', str(relocs)] if relocs.exists() else []
        meta = ('base=0x%08X\nname=%s\nsize=%d\ncode_size=%d\nhash=0x%016X\nsource=%s\ncoverage=%s\n'
                % (base, name, len(data), len(data), digest, dump.name, coverage) + (TEMPLATES_FORMAT + '\n' if templates else ''))

        def generate(dump=dump, base=base, staged=staged, exclude=exclude, templates=templates, prefix=prefix, meta=meta):
            elf = staged / 'module.elf'
            subprocess.run([sys.executable, str(wrap), str(dump), '0x%08X' % base, str(elf)] + exclude, check=True,
                           stdout=subprocess.DEVNULL)
            subprocess.run([str(recomp), str(elf), '--auto', str(staged), '0x%08X' % base, '--prefix', prefix] + templates,
                           check=True, stdout=subprocess.DEVNULL)
            elf.unlink()
            (staged / 'meta.txt').write_text(meta)
        jobs.append((prefix, staged, pool.submit(generate), len(data), base))
    # Generation runs in parallel; pooling, which shares profiles/templates/,
    # one module at a time.
    for prefix, staged, generation, size, base in jobs:
        try:
            generation.result()
        except Exception:
            shutil.rmtree(staged, ignore_errors=True)
            raise
        pool_templates(staged)
        target = overlays / prefix
        if target.exists():
            shutil.rmtree(target)
        staged.rename(target)
        print('%s: %d bytes at 0x%08X' % (prefix, size, base), flush=True)
    pool.shutdown()
    pool_units(overlays)


def pool_templates(module, pool=TEMPLATES):
    """Move a module's function templates into the shared template library.

    profiles/templates/ holds every template the overlays of any edition use:
    append-only chunk_NNNN.cpp files of about CHUNK_BYTES of source (a new
    edition adds chunks and leaves the old ones, and their objects, alone),
    templates.txt (a template and its chunk a line) and table.cpp, the
    library's table of them sorted by id. A template is named t<id>, 16 hex
    digits of a hash of its text, so one already pooled is not added again.
    """
    files = sorted(module.glob('generated_t*.cpp'))
    if not files:
        return
    pool.mkdir(parents=True, exist_ok=True)
    manifest = pool / 'templates.txt'
    known = dict(line.split() for line in manifest.read_text().splitlines()) if manifest.exists() else {}
    chunks = sorted(pool.glob('chunk_*.cpp'))
    opening, closing = 'namespace psprecomp {\n', '} // namespace psprecomp\n'
    header = None
    pending = {}  # chunk path: [bodies]
    current = chunks[-1] if chunks else None
    size = current.stat().st_size if current else 0
    for path in files:
        name = path.stem[len('generated_'):]
        if name not in known:
            text = path.read_text()
            start = text.index(opening)
            header = header or text[:start]
            body = text[start + len(opening):text.rindex(closing)]
            if current is None or size > CHUNK_BYTES:
                current = pool / ('chunk_%04d.cpp' % len(chunks))
                chunks.append(current)
                size = 0
            pending.setdefault(current, []).append(body)
            size += len(body)
            known[name] = current.stem
        path.unlink()
    for chunk, bodies in pending.items():
        text = chunk.read_text() if chunk.exists() else header + opening + closing
        cut = text.rindex(closing)
        chunk.write_text(text[:cut] + ''.join(bodies) + text[cut:])
    if not pending:
        return
    manifest.write_text(''.join('%s %s\n' % item for item in sorted(known.items())))
    names = sorted(known)
    (pool / 'table.cpp').write_text(
        '// The template library\'s table (host/overlay_module.hpp), written by\n'
        '// scripts/add-modules.py: every template, sorted by id.\n'
        '#define PORTABLEKIT_OVERLAY_MODULE 1\n#include "overlay_module.hpp"\n\nnamespace psprecomp {\n'
        + ''.join('void %s_entry(CorpusRuntime &, AllegrexContext &, std::uint16_t, AotFastView &, const std::uint32_t *);\n'
                  % name for name in names)
        # What the overlays' thunks call: the memory view once here, not in
        # every thunk.
        + ''.join('static void %s(CorpusRuntime &rt, AllegrexContext &ctx, const std::uint32_t *k) '
                  '{ auto m = rt.memory().aot_fast_view(); %s_entry(rt, ctx, 0u, m, k); }\n' % (name, name) for name in names)
        + '} // namespace psprecomp\n\nstatic const portablekit::TemplateEntry kEntries[] = {\n'
        + ''.join('    {0x%sull, &psprecomp::%s},\n' % (name[1:], name) for name in names)
        + '};\nstatic const portablekit::TemplateTable kTable{sizeof(kEntries) / sizeof(kEntries[0]), kEntries};\n\n'
        'const portablekit::TemplateTable *portablekit_template_table() { return &kTable; }\n')


def pool_units(overlays):
    """Compile each recompiled unit once however many modules carry it.

    Copies of a stage differ in a few units only (code the game patches per
    mission), so every unit moves to <profile>/units/, named by a hash of its
    code, into one directory per set of modules that use it. The build makes
    each directory one object library and links it into those modules;
    units.txt in a module lists its units, meta.txt the directories.
    """
    pool = overlays.parent / 'units'
    found = {path.stem: path for path in pool.glob('*/u*.cpp')}
    owners = {}
    for module in sorted(path for path in overlays.iterdir() if (path / 'meta.txt').exists()):
        prefix = module.name
        units = sorted(module.glob('generated_unit_*.cpp'))
        listing = module / 'units.txt'
        names = listing.read_text().split() if listing.exists() else []
        renames = {}
        for unit in units:
            index = int(unit.stem.rsplit('_', 1)[1])
            text = unit.read_text().replace('#include "%s_units.hpp"\n' % prefix, '').replace(prefix, '\0')
            name = 'u' + hashlib.sha1(text.encode()).hexdigest()[:16]
            if name not in found:
                found[name] = pool / 'new' / (name + '.cpp')
                found[name].parent.mkdir(parents=True, exist_ok=True)
                found[name].write_text(text.replace('\0', name))
            renames[index] = name
            names.append(name)
            unit.unlink()
        if renames:
            registry = module / ('%s_registry.cpp' % prefix)
            registry.write_text(re.sub(r'register_%s_unit_(\d+)\b' % prefix,
                                       lambda match: 'register_%s_unit_%s' % (renames[int(match.group(1))], match.group(1)),
                                       registry.read_text()))
            (module / ('%s_units.hpp' % prefix)).unlink(missing_ok=True)
            listing.write_text('\n'.join(names) + '\n')
        for name in names:
            owners.setdefault(name, []).append(prefix)
    groups = {}
    for name, users in owners.items():
        groups.setdefault('g' + hashlib.sha1(' '.join(users).encode()).hexdigest()[:12], []).append(name)
    for group, names in groups.items():
        (pool / group).mkdir(parents=True, exist_ok=True)
        for name in names:
            target = pool / group / (name + '.cpp')
            if found[name] != target:
                found[name].rename(target)
    for path in pool.glob('*/u*.cpp'):
        if path.stem not in groups.get(path.parent.name, ()):
            path.unlink()
    for directory in pool.glob('*'):
        if not any(directory.iterdir()):
            directory.rmdir()
    used = {}
    for group, names in groups.items():
        for user in owners[names[0]]:
            used.setdefault(user, []).append(group)
    for prefix, group_names in used.items():
        meta = overlays / prefix / 'meta.txt'
        text = meta.read_text()
        lines = [line for line in text.splitlines() if not line.startswith('units=')]
        updated = '\n'.join(lines + ['units=' + ' '.join(sorted(group_names))]) + '\n'
        if updated != text:
            meta.write_text(updated)


if __name__ == '__main__':
    if sys.argv[1:2] == ['--pool-templates']:
        if len(sys.argv) != 4:
            sys.exit('usage: add-modules.py --pool-templates GENERATED_DIR POOL_DIR')
        generated = pathlib.Path(sys.argv[2])
        if not generated.is_dir():
            sys.exit(f'Generated template directory does not exist: {generated}')
        pool_templates(generated, pathlib.Path(sys.argv[3]))
    else:
        main()

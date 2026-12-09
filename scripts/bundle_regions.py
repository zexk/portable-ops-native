"""Combine three audited desktop builds into one package for a title."""
import argparse
import gzip
import hashlib
import json
import os
import re
import subprocess
from pathlib import Path
import shutil
import tarfile
import tempfile
import zipfile

from release_audit import TARGETS, verify


ROOT = Path(__file__).resolve().parents[1]


def verify_engine(stage, executable, edition, windows):
    # Reject stale single-region builds and mislabeled engines before packaging.
    args = [str((stage / executable).resolve()), '--supported-discs']
    if windows and os.name != 'nt':
        args.insert(0, 'wine')
    lines = subprocess.check_output(args, timeout=60, text=True).splitlines()
    registry = ROOT / 'profiles' / edition / 'generated/generated_registry.cpp'
    digest = re.search(r'generated_corpus_source_sha256\(\).*?return "([a-f0-9]{64})"', registry.read_text())
    if not lines or not digest:
        raise ValueError(f'No regional engine identification for {edition}')
    supported = dict(line.split() for line in lines[1:])
    if len(supported) != 3 or supported.get(lines[0]) != digest[1]:
        raise ValueError(f'{edition} engine does not match the generated corpus')
    return supported


def bundle(game, stages, archive):
    editions = (game, game + '-eu', game + '-jp')
    archive.parent.mkdir(parents=True, exist_ok=True)
    windows = archive.suffix == '.zip'
    program = TARGETS[game] + ('.exe' if windows else '')
    folder = TARGETS[game]
    with tempfile.TemporaryDirectory(dir=archive.parent) as temp:
        base = Path(temp) / folder
        reports = {}
        files = {}
        supported = None
        for edition, stage in zip(editions, stages, strict=True):
            verify(stage)
            manifest = 'RELEASE-MANIFEST.json'
            report = json.loads((stage / manifest).read_text())
            if report['edition'] != edition:
                raise ValueError(f'Expected {edition}, found {report["edition"]} in {stage}')
            destination = base if edition == game else base / 'engines' / edition
            destination.mkdir(parents=True)
            source_program = program if windows else TARGETS[edition]
            if source_program not in report['files']:
                raise ValueError(f'Missing {edition} engine in manifest')
            discs = verify_engine(stage, source_program, edition, windows)
            if supported is not None and discs != supported:
                raise ValueError(f'Inconsistent supported discs for {edition}')
            supported = discs
            # Copy only audited files. Each engine keeps its original modules,
            # fonts and runtime libraries beside it, including colliding names,
            # except the stage templates and the fonts when they are the first
            # engine's byte for byte: a regional engine then loads the
            # package's (PortableKit shared_package_directory).
            audited = report.pop('files')
            if edition == game:
                first = audited
            else:
                fonts = {n: d for n, d in audited.items() if n.startswith('fonts/')}
                shared = {n for n, d in audited.items()
                          if n.startswith('overlays/templates.') and first.get(n) == d}
                if fonts and fonts == {n: d for n, d in first.items() if n.startswith('fonts/')}:
                    shared |= fonts.keys()
                audited = {n: d for n, d in audited.items() if n not in shared}
            for name, digest in audited.items():
                target = destination / (program if name == source_program else name)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(stage / name, target)
                files[target.relative_to(base).as_posix()] = digest
            reports[edition] = report
        if not windows:
            slug = 'portable-ops-plus-native' if game == 'pop' else 'portable-ops-native'
            launcher = ROOT / 'portablekit/packaging/linux/launcher.sh.in'
            (base / slug).write_text(launcher.read_text().replace('@NAME@', program).replace('@SLUG@', slug))
            (base / slug).chmod(0o755)
            shutil.copy2(ROOT / 'packaging/linux/README.txt', base / 'README.txt')
            icon = ('popn' if game == 'pop' else 'pon') + '.png'
            icon_name = 'io.github.zexk.' + program + '.png'
            shutil.copy2(ROOT / 'packaging/icons' / icon, base / icon_name)
            for name in (slug, 'README.txt', icon_name):
                files[name] = hashlib.sha256((base / name).read_bytes()).hexdigest()
        (base / manifest).write_text(json.dumps({'schema': 2, 'game': game, 'editions': reports,
                                                'files': files}, indent=2) + '\n')
        verify(base)
        packed = Path(temp) / archive.name
        if windows:
            with zipfile.ZipFile(packed, 'w', zipfile.ZIP_DEFLATED) as output:
                for path in sorted(base.rglob('*')):
                    if path.is_file():
                        output.write(path, path.relative_to(base.parent))
            with zipfile.ZipFile(packed) as output:
                if output.testzip():
                    raise ValueError('ZIP integrity check failed')
        else:
            epoch = int(subprocess.check_output(['git', '-C', str(ROOT), 'log', '-1', '--format=%ct']))

            def archive_metadata(entry):
                entry.uid = entry.gid = 0
                entry.uname = entry.gname = ''
                entry.mtime = epoch
                return entry

            with packed.open('wb') as stream, gzip.GzipFile(filename='', fileobj=stream, mode='wb', mtime=0) as compressed:
                with tarfile.open(fileobj=compressed, mode='w|') as output:
                    output.add(base, arcname=folder, filter=archive_metadata)
        with packed.open('rb') as stream:
            digest = hashlib.file_digest(stream, 'sha256').hexdigest()
        packed.replace(archive)
        Path(str(archive) + '.sha256').write_text(f'{digest}  {archive.name}\n')
    print(archive)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', choices=['po', 'pop'])
    parser.add_argument('archive', type=Path)
    parser.add_argument('stages', nargs=3, type=Path)
    args = parser.parse_args()
    bundle(args.game, args.stages, args.archive)

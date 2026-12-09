#!/usr/bin/env python3
from pathlib import Path
import tempfile
import json
import tarfile
from release_audit import check_file, check_modules, check_paths, fingerprint, sha256, verify


def rejects(work):
    try:
        work()
    except ValueError:
        return
    raise AssertionError('Unsafe package accepted')


with tempfile.TemporaryDirectory() as temporary:
    root = Path(temporary)
    profile, stage = root / 'profile', root / 'stage'
    (profile / 'overlays/required').mkdir(parents=True)
    (profile / 'overlays/required/meta.txt').touch()
    (stage / 'overlays').mkdir(parents=True)
    (stage / 'overlays/wrong.so').touch()
    rejects(lambda: check_modules(profile, stage, '.so'))  # Same count, wrong identity.
    (stage / 'overlays/wrong.so').rename(stage / 'overlays/required.so')
    assert check_modules(profile, stage, '.so') == ['required.so']
    file = root / 'renamed.dat'
    for header in (b'~PSP', b'\x00PBP', b'\x00PSF', b'\x7fELF' + bytes(60)):
        file.write_bytes(header)
        rejects(lambda: check_file(file))
    file.write_bytes(bytes(32769) + b'CD001')
    rejects(lambda: check_file(file))
    file.write_bytes(b'x' * (1024 * 1024 - 3) + b'/private/builder/repo')
    rejects(lambda: check_paths(file, [Path('/private/builder')]))
    file.write_bytes(b'license text')
    check_file(file)
    before = fingerprint([file], root)
    file.write_bytes(b'changed license text')
    assert fingerprint([file], root) != before
    manifest = {'files': {'overlays/required.so': sha256(stage / 'overlays/required.so')}}
    (stage / 'RELEASE-MANIFEST.json').write_text(json.dumps(manifest))
    assert verify(stage) == 1
    (stage / 'overlays/required.so').write_bytes(b'changed')
    rejects(lambda: verify(stage))
    manifest['files'] = {'../outside': '0' * 64}
    (stage / 'RELEASE-MANIFEST.json').write_text(json.dumps(manifest))
    rejects(lambda: verify(stage))
print('Release audit checks passed')

# Regional engines may ship different modules with identical filenames.
# Their manifests must survive bundling, relocation and a subsequent audit.
# Templates and fonts identical to the first engine's ship once.
from unittest.mock import patch
import zipfile
import bundle_regions

with tempfile.TemporaryDirectory() as temporary:
    root = Path(temporary)
    stages = []
    for edition in ('po', 'po-eu', 'po-jp'):
        stage = root / edition
        (stage / 'overlays').mkdir(parents=True)
        (stage / 'fonts').mkdir()
        names = ('PortableOpsNative.exe', 'overlays/templates.dll', 'fonts/font.otf')
        for name in names:
            (stage / name).write_text(edition)
        (stage / 'fonts/font.otf').write_text('font')
        if edition == 'po-eu':
            (stage / 'overlays/templates.dll').write_text('po')
        files = {name: sha256(stage / name) for name in names}
        (stage / 'RELEASE-MANIFEST.json').write_text(json.dumps({'edition': edition, 'files': files}))
        stages.append(stage)
    archive = root / 'game.zip'
    with patch.object(bundle_regions, 'verify_engine', return_value={'US': '1', 'EU': '2', 'JP': '3'}):
        bundle_regions.bundle('po', stages, archive)
        rejects(lambda: bundle_regions.bundle('po', stages[::-1], archive))
    with zipfile.ZipFile(archive) as packed:
        packed.extractall(root / 'moved package')
    package = root / 'moved package/PortableOpsNative'
    assert verify(package) == 6
    assert (package / 'engines/po-jp/overlays/templates.dll').read_text() == 'po-jp'
    assert not (package / 'engines/po-eu/overlays').exists()
    assert not (package / 'engines/po-eu/fonts').exists() and not (package / 'engines/po-jp/fonts').exists()
    (package / 'engines/po-eu/PortableOpsNative.exe').unlink()
    rejects(lambda: verify(package))
print('Combined regional package checks passed')

with tempfile.TemporaryDirectory() as temporary:
    root = Path(temporary)
    stages = []
    for edition in ('pop', 'pop-eu', 'pop-jp'):
        stage = root / edition
        stage.mkdir()
        program = bundle_regions.TARGETS[edition]
        (stage / program).write_text(edition)
        (stage / program).chmod(0o755)
        (stage / 'RELEASE-MANIFEST.json').write_text(json.dumps({
            'edition': edition, 'files': {program: sha256(stage / program)},
        }))
        stages.append(stage)
    archive = root / 'game.tar.gz'
    with patch.object(bundle_regions, 'verify_engine', return_value={'US': '1', 'EU': '2', 'JP': '3'}):
        bundle_regions.bundle('pop', stages, archive)
    with tarfile.open(archive) as packed:
        packed.extractall(root / 'moved', filter='data')
    package = root / 'moved/PortableOpsPlusNative'
    verify(package)
    assert (package / 'engines/pop-eu/PortableOpsPlusNative').read_text() == 'pop-eu'
    assert (package / 'portable-ops-plus-native').stat().st_mode & 0o111
print('Linux regional launcher and engine checks passed')

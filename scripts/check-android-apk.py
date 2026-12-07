#!/usr/bin/env python3
"""Check an edition's packaged arm64 libraries against its generated corpora."""
import argparse
from pathlib import Path
from zipfile import ZipFile


def check_apk(profile, apk):
    modules = set()
    for edition in (profile, profile.with_name(profile.name + "-eu"), profile.with_name(profile.name + "-jp")):
        regional = {meta.parent.name for meta in (edition / "overlays").glob("*/meta.txt")}
        if not regional:
            raise ValueError(f"No generated modules in {edition}")
        modules.update(regional)
    prefix = "lib/arm64-v8a/"
    expected = {prefix + name for name in (
        "libmain.so", "libgame_us.so", "libgame_eu.so", "libgame_jp.so", "libSDL3.so", "libavcodec.so", "libavutil.so", "libovl_templates.so",
    )}
    expected.update(prefix + "libovl_" + module + ".so" for module in modules)
    with ZipFile(apk) as archive:
        native = [entry for entry in archive.infolist() if entry.filename.startswith("lib/") and not entry.is_dir()]
        actual = {entry.filename for entry in native}
        if len(actual) != len(native) or expected != actual:
            raise ValueError(f"Native library mismatch: missing={sorted(expected - actual)}, extra={sorted(actual - expected)}")
        for entry in native:
            with archive.open(entry) as library:
                header = library.read(20)
            # Little-endian ELF64, ET_DYN and EM_AARCH64.
            if header[:6] != b"\x7fELF\x02\x01" or header[16:20] != b"\x03\x00\xb7\x00":
                raise ValueError(f"Not an Android arm64 shared library: {entry.filename}")
        for required in ("AndroidManifest.xml", "classes.dex", "assets/fonts/NotoSansCJKjp-Regular.otf"):
            if not archive.getinfo(required).file_size:
                raise ValueError(f"Empty {required}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("apk", type=Path)
    args = parser.parse_args()
    check_apk(args.profile, args.apk)

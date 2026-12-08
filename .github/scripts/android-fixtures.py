"""Generate empty registries for an Android CI build in a clean checkout."""
import argparse
import hashlib
from pathlib import Path


def generate(game):
    profiles = Path("profiles")
    editions = [game, f"{game}-eu", f"{game}-jp"]
    templates = profiles / "templates"
    destinations = [templates]
    for edition in editions:
        destinations.extend(profiles / edition / subdir for subdir in ("generated", "overlays"))
    if any(path.exists() for path in destinations):
        raise SystemExit("Android CI fixtures require a checkout without generated corpora")

    templates.mkdir()
    (templates / "table.cpp").write_text(
        '#define PORTABLEKIT_OVERLAY_MODULE 1\n#include "overlay_module.hpp"\n'
        'const portablekit::TemplateTable *portablekit_template_table() {\n'
        '    static const portablekit::TemplateTable empty{};\n    return &empty;\n}\n'
    )
    stub = Path("portablekit/host/generated_stub.cpp").read_text()
    for edition in editions:
        profile = profiles / edition
        registry = profile / "generated/generated_registry.cpp"
        registry.parent.mkdir(parents=True)
        digest = hashlib.sha256(edition.encode()).hexdigest()
        registry.write_text(stub + f'\nnamespace psprecomp {{\n'
                            f'const char *generated_corpus_source_sha256() {{ return "{digest}"; }}\n}}\n')

        # Use distinct overlay names so omitting any regional build fails the APK audit.
        name = "mod_ci_" + edition.replace("-", "_")
        overlay = profile / "overlays" / name
        overlay.mkdir(parents=True)
        (overlay / "meta.txt").write_text(f"name={name}\nbase=0x1000\nsize=64\ncode_size=0\nhash=1\n")
        (overlay / "registry.cpp").write_text(
            '#include "psprecomp/corpus_abi.hpp"\n'
            f'namespace psprecomp {{ void register_{name}_functions(CorpusRuntime &) {{}} }}\n'
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", choices=["po", "pop"])
    generate(parser.parse_args().game)

#!/usr/bin/env bash
# Build one Linux x86-64 archive per title. Requires Docker or Podman and local corpora.
# Usage: scripts/package-linux.sh [po|pop|all] [--version VERSION] [--jobs N] [--skip-build]
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
if [[ ${1:-} == --help || ${1:-} == -h ]]; then
    sed -n '2,/^set -euo/p' "$0" | sed '$d; s/^# \{0,1\}//'
    exit 0
fi
selection=${1:-all}
[[ $# -eq 0 ]] || shift
case "$selection" in
    po|pop) games=("$selection") ;;
    all) games=(po pop) ;;
    *) echo 'Usage: scripts/package-linux.sh [po|pop|all] [release options...]' >&2; exit 2 ;;
esac
version="$(git -C "$root" describe --tags --always --dirty)"
version=${version#v}
options=()
while (($#)); do
    case "$1" in
        --version) version=${2:?}; shift 2 ;;
        --jobs) options+=("$1" "${2:?}"); shift 2 ;;
        --skip-build) options+=("$1"); shift ;;
        *) echo "Unknown package option: $1" >&2; exit 2 ;;
    esac
done
[[ $version =~ ^[[:alnum:]][[:alnum:]._-]*$ ]] || exit 2
for game in "${games[@]}"; do
    stages=()
    for edition in "$game" "$game-eu" "$game-jp"; do
        export PORTABLEKIT_GAME_EDITION="$edition"
        repo_dir="$root"
        source "$root/packaging/release.env"
        work="$root/out/release-linux-$game/regions/$edition"
        PORTABLEKIT_RELEASE_WORK="$work" bash "$root/portablekit/scripts/release_linux.sh" \
            --game "$root" --no-flatpak --no-tarball --jobs 2 --version "$version" "${options[@]}"
        if [[ $edition == "$game" ]]; then slug=$RELEASE_SLUG; fi
        stages+=("$work/stage/$RELEASE_SLUG")
    done
    dist="$root/out/release-linux-$game/dist"
    mkdir -p "$dist"
    cp "$work/dist"/ffmpeg-*.tar.xz "$dist/"
    for index in "${!stages[@]}"; do
        stage="${stages[$index]}"
        cp "${stage%/stage/*}/dist/BUILDINFO.txt" "$dist/BUILDINFO-${stage##*/}.txt"
    done
    python3 "$root/scripts/bundle_regions.py" "$game" \
        "$root/out/release-linux-$game/dist/$slug-$version-linux-x86_64.tar.gz" "${stages[@]}"
done

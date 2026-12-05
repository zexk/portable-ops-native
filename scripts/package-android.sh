#!/usr/bin/env bash
# Build one Android game from its North American, European and Japanese corpora.
set -euo pipefail
repo_dir=$(cd "$(dirname "$0")/.." && pwd)
cd "$repo_dir"
game=${1:-po}
case "$game" in po|pop) ;; *) echo "Usage: $0 po|pop" >&2; exit 2 ;; esac
: "${ANDROID_HOME:?set ANDROID_HOME to the Android SDK}" "${ANDROID_NDK:?set ANDROID_NDK to the NDK}"
: "${SDL_SRC:?set SDL_SRC to the pinned SDL3 source directory}" "${FONT_DIR:?set FONT_DIR to the pinned Noto font and licence directory}"
source portablekit/packaging/sources.sh
(cd "$FONT_DIR" && echo "$NOTO_CJK_SHA256  NotoSansCJKjp-Regular.otf" | sha256sum -c &&
    echo "$NOTO_CJK_LICENSE_SHA256  NotoSansCJK-LICENSE.txt" | sha256sum -c)
sdl="$repo_dir/out/android-sdl"
toolchain=(-G Ninja "-DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake"
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release)
cmake -S "$SDL_SRC" -B "$sdl" "${toolchain[@]}" -DSDL_TEST_LIBRARY=OFF "-DCMAKE_INSTALL_PREFIX=$sdl/install"
cmake --build "$sdl" --target install
sysroots=("$ANDROID_NDK"/toolchains/llvm/prebuilt/*/sysroot)
output="$repo_dir/out/android/$game"
mkdir -p "$output"
stage=$(mktemp -d "$output/.pack-XXXXXXXX")
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/bin/overlays" "$stage/hosts" "$stage/game-res"
for region in us eu jp; do
    edition=$game
    [[ $region == us ]] || edition+="-$region"
    export PORTABLEKIT_GAME_EDITION=$edition
    source packaging/release.env
    [[ -s $RELEASE_GENERATED_DIR/generated_registry.cpp && -s profiles/templates/table.cpp ]] || {
        echo "Generate the $edition engine corpus and stage templates first" >&2; exit 1;
    }
    build="$repo_dir/out/android-$edition"
    launcher=OFF
    [[ $region != us ]] || launcher=ON
    cmake -S . -B "$build" "${toolchain[@]}" "${RELEASE_CMAKE_ARGS[@]}" \
        "-DMGS_ANDROID_LAUNCHER=$launcher" "-DCMAKE_FIND_ROOT_PATH=$sdl/install" "-DSDL3_DIR=$sdl/install/lib/cmake/SDL3" \
        "-DVulkan_INCLUDE_DIR=${sysroots[0]}/usr/include" -DPORTABLEKIT_ANDROID_APP=ON \
        -DPORTABLEKIT_RELEASE=ON -DPORTABLEKIT_FFMPEG=bundled
    targets=("$RELEASE_TARGET" portablekit_templates)
    overlays=(libovl_templates.so)
    for meta in "profiles/$edition"/overlays/*/meta.txt; do
        module=${meta%/meta.txt}
        targets+=("overlay_${module##*/}")
        overlays+=("libovl_${module##*/}.so")
    done
    [[ $region != us ]] || targets+=(android_launcher)
    cmake --build "$build" --target "${targets[@]}"
    ln -s "$build/bin/libmain.so" "$stage/hosts/libgame_$region.so"
    for lib in "${overlays[@]}"; do
        dest="$stage/bin/overlays/$lib"
        if [[ -e $dest ]]; then
            cmp "$build/bin/overlays/$lib" "$dest" || { echo "Regional module collision: $lib" >&2; exit 1; }
        else
            ln -s "$build/bin/overlays/$lib" "$dest"
        fi
    done
done
export PORTABLEKIT_GAME_EDITION=$game
source packaging/release.env
base="$repo_dir/out/android-$game"
ln -s "$base/launcher/libmain.so" "$stage/bin/libmain.so"
ln -s "$base/bin/lib" "$stage/bin/lib"
export GAME_NATIVE_DIR="$stage/hosts"
export APP_ID=$RELEASE_APP_ID GAME_REPO=$repo_dir NOTICES="$repo_dir/packaging/THIRD_PARTY_NOTICES.md"
export GAME_RES="$stage/game-res"
cp -R "packaging/android/$game/res/." "$GAME_RES/"
name='Portable Ops'
[[ $game != pop ]] || name+='+'
printf '<resources><string name="app_name">%s</string></resources>\n' "$name" >"$GAME_RES/values/strings.xml"
# Preserve the original US test signing key and application ID for updates.
if [[ -z ${KEYSTORE:-} ]]; then
    ln -s "$base/apk-research.keystore" "$stage/apk-research.keystore"
fi
apk="$RELEASE_NAME.apk"
bash portablekit/packaging/android/build_apk.sh "$stage" "$SDL_SRC" "$sdl/install/lib/libSDL3.so" "$stage/$apk"
python3 scripts/check-android-apk.py "profiles/$game" "$stage/$apk"
mv "$stage/$apk" "$output/$apk"
echo "Wrote $output/$apk (US, EU, JP)"

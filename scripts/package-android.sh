#!/usr/bin/env bash
# Build one self-contained Android edition from its generated corpus.
set -euo pipefail
repo_dir=$(cd "$(dirname "$0")/.." && pwd)
cd "$repo_dir"
export PORTABLEKIT_GAME_EDITION=${1:-po}
source packaging/release.env
: "${ANDROID_HOME:?set ANDROID_HOME to the Android SDK}" "${ANDROID_NDK:?set ANDROID_NDK to the NDK}"
: "${SDL_SRC:?set SDL_SRC to the pinned SDL3 source directory}" "${FONT_DIR:?set FONT_DIR to the pinned Noto font and licence directory}"
source portablekit/packaging/sources.sh
(cd "$FONT_DIR" && echo "$NOTO_CJK_SHA256  NotoSansCJKjp-Regular.otf" | sha256sum -c &&
    echo "$NOTO_CJK_LICENSE_SHA256  NotoSansCJK-LICENSE.txt" | sha256sum -c)
[[ -s $RELEASE_GENERATED_DIR/generated_registry.cpp && -s profiles/templates/table.cpp ]] || {
    echo 'Generate the engine corpus and stage templates first' >&2; exit 1;
}

edition=$PORTABLEKIT_GAME_EDITION
build="$repo_dir/out/android-$edition"
sdl="$repo_dir/out/android-sdl"
toolchain=(-G Ninja "-DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake"
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release)
cmake -S "$SDL_SRC" -B "$sdl" "${toolchain[@]}" -DSDL_TEST_LIBRARY=OFF "-DCMAKE_INSTALL_PREFIX=$sdl/install"
cmake --build "$sdl" --target install
sysroots=("$ANDROID_NDK"/toolchains/llvm/prebuilt/*/sysroot)
cmake -S . -B "$build" "${toolchain[@]}" "${RELEASE_CMAKE_ARGS[@]}" \
    "-DCMAKE_FIND_ROOT_PATH=$sdl/install" "-DSDL3_DIR=$sdl/install/lib/cmake/SDL3" \
    "-DVulkan_INCLUDE_DIR=${sysroots[0]}/usr/include" -DPORTABLEKIT_ANDROID_APP=ON \
    -DPORTABLEKIT_RELEASE=ON -DPORTABLEKIT_FFMPEG=bundled

targets=("$RELEASE_TARGET" portablekit_templates)
for meta in "profiles/$edition"/overlays/*/meta.txt; do
    module=${meta%/meta.txt}
    targets+=("overlay_${module##*/}")
done
cmake --build "$build" --target "${targets[@]}"
export APP_ID=$RELEASE_APP_ID GAME_REPO=$repo_dir NOTICES="$repo_dir/packaging/THIRD_PARTY_NOTICES.md"
export GAME_RES="$build/game-res"
mkdir -p "$GAME_RES"
cp -R packaging/android/res/. "$GAME_RES/"
name='Portable Ops'
[[ $edition != pop* ]] || name+='+'
if [[ $edition == *-* ]]; then
    region=${edition##*-}
    name+=" (${region^^})"
fi
printf '<resources><string name="app_name">%s</string></resources>\n' "$name" >"$GAME_RES/values/strings.xml"
apk="$build/$RELEASE_NAME.apk"
bash portablekit/packaging/android/build_apk.sh "$build" "$SDL_SRC" "$sdl/install/lib/libSDL3.so" "$apk"
python3 scripts/check-android-apk.py "profiles/$edition" "$apk"

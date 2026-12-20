#!/usr/bin/env bash
# Run inside the shared Linux-host/macOS-target Qt image.
set -euo pipefail
arch=$1
target=$2
driver=/opt/ci-toolkit/osxcross
qca=/src/qca-sdk
stage=/work/stage

# Report this run, including failed builds, rather than historical cache totals.
ccache --zero-stats
trap 'ccache --show-stats || true' EXIT

lipo "$qca/lib/libqca3-qt6.dylib" -verify_arch "$arch"
OSXCROSS_EXTRA_ROOTS="$qca" OSXCROSS_SOURCE_DIR=/src \
    OSXCROSS_BUILD_DIR=/work/build \
    bash "$driver/configure.sh" "$arch" "$target" \
    -DCMAKE_INSTALL_PREFIX="$stage" -DCMAKE_INSTALL_NAME_DIR=@rpath \
    "-DPLUGINS_INSTALL_PATH=$stage/plugins" \
    -DPLUGINS_ROOT_DIR=/src/_psi/plugins \
    "-DQca3-qt6_DIR=$qca/lib/cmake/Qca3-qt6" \
    -DBUILD_DEV_PLUGINS=OFF -DBUILD_PLUGINS=ALL \
    -DUSE_QT6=ON -DQT_DEFAULT_MAJOR_VERSION=6
cmake --build /work/build --parallel 4
cmake --install /work/build

# Keep the package's existing count/provenance gate and additionally confirm
# that every library is a single-architecture Mach-O with a portable load path.
mapfile -d '' -t plugins < <(find "$stage/plugins" -type f -name '*.dylib' -print0)
(( ${#plugins[@]} >= 20 ))
python3 "$driver/macos_macho.py" "$arch" "$target" "${plugins[@]}"
for library in "${plugins[@]}"; do
    lipo -archs "$library" | grep -Fx "$arch"
    dependencies=$(otool -L "$library")
    printf '%s\n' "$dependencies"
    if grep -E '^[[:space:]]+(/src/|/work/|/opt/qt-target/|/opt/qt-host/|/osxcross/|/usr/lib/x86_64-linux-gnu/)' <<< "$dependencies"; then
        echo "Non-portable cross-build load path in $library" >&2
        exit 1
    fi
done
otr=$(find "$stage/plugins" -type f -name '*otrplugin*.dylib' -print -quit)
test -s "$otr"
otool -L "$otr" | grep -F 'libqca3-qt6'

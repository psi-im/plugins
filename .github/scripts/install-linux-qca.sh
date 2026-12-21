#!/usr/bin/env bash
# Shared Ubuntu QCA SDK preparation for plugin builds and OTR regressions.
set -euo pipefail
qt=$1
runtime=$2
[[ "$runtime" == yes || "$runtime" == no ]]
[[ "${QCA_TAG:?}" =~ ^v3\.[0-9]+\.[0-9]+$ && "${QCA_COMMIT:?}" =~ ^[0-9a-f]{40}$ ]]
case "$qt" in
    6)
        object="$(git ls-remote https://github.com/psi-im/qca.git "refs/tags/$QCA_TAG^{}" | cut -f1)"
        if [[ -z "$object" ]]; then
            object="$(git ls-remote https://github.com/psi-im/qca.git "refs/tags/$QCA_TAG" | cut -f1)"
        fi
        test "$object" = "$QCA_COMMIT"
        mkdir qca-packages
        curl -fL "https://github.com/psi-im/qca/releases/download/$QCA_TAG/qca3-deb-ubuntu-24.04.zip" -o qca3.zip
        unzip -q qca3.zip -d qca-packages
        sudo apt-get install -y ./qca-packages/*.deb
        if [[ "$runtime" == yes ]]; then
            plugin_dir=$(find /usr/lib -type d -path '*/qca3-qt6/crypto' -print -quit)
            test -n "$plugin_dir"
            echo "QCA_PLUGIN_PATH=$(dirname "$plugin_dir")" >> "$GITHUB_ENV"
        fi
        ;;
    5)
        git clone --depth 1 --branch "$QCA_TAG" https://github.com/psi-im/qca.git qca
        test "$(git -C qca rev-parse HEAD)" = "$QCA_COMMIT"
        cmake -S qca -B qca-build -G Ninja \
            -DBUILD_WITH_QT6=OFF -DBUILD_TESTS=OFF -DBUILD_TOOLS=OFF -DBUILD_PLUGINS=ossl \
            -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PWD/qca-install"
        cmake --build qca-build --parallel 2
        cmake --install qca-build
        echo "QCA_PREFIX=$PWD/qca-install" >> "$GITHUB_ENV"
        if [[ "$runtime" == yes ]]; then
            echo "QCA_PLUGIN_PATH=$PWD/qca-install/lib/qca3-qt5" >> "$GITHUB_ENV"
            echo "LD_LIBRARY_PATH=$PWD/qca-install/lib" >> "$GITHUB_ENV"
        fi
        ;;
    *) echo "Unsupported QCA Qt major: $qt" >&2; exit 2 ;;
esac

#!/usr/bin/env bash
# Source this file from Linux builds or the official platform package builder.
# Toolchain-specific flags and staging, tests and audits remain with callers.
plugin_profile() {
    local qt=$1 dev=$2 api=$3 use_qt6
    case "$qt" in
        5) use_qt6=OFF ;;
        6) use_qt6=ON ;;
        *) return 2 ;;
    esac
    [[ "$dev" == ON || "$dev" == OFF ]] || return 2
    [[ -n "$api" ]] || return 2
    PLUGIN_PROFILE_ARGS=(
        -DBUILD_PLUGINS=ALL
        "-DBUILD_DEV_PLUGINS=$dev"
        "-DQT_DEFAULT_MAJOR_VERSION=$qt"
        "-DUSE_QT6=$use_qt6"
        "-DPLUGINS_ROOT_DIR=$api"
    )
}
